/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_ls_move_adapter_node.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "algo_ls_move.h"
#include "pdm_activity.h"
#include "pdm_node.h"
#include "pdm_order.h"
#include "pdm_solution.h"
#include "prob_pattern.h"
#include "prob_problem.h"

namespace {

/** @brief 预览哈希的起始种子 */
constexpr std::uint64_t kPreviewSeed = 0x12345678ULL;

// ---- 链与单元查询 ----

constexpr ActivityType other_side(const ActivityType side) {
  return side == ActivityType::kPick ? ActivityType::kDrop : ActivityType::kPick;
}

const Location* counterpart_loc(const Activity* activity, const ActivityType side) {
  return side == ActivityType::kPick ? activity->order->pick_loc : activity->order->drop_loc;
}

const Load* load_at(const Solution& sol, const int load_ind) {
  if (load_ind < 0 || load_ind >= static_cast<int>(sol.loads.size())) {
    return nullptr;
  }
  return sol.loads[static_cast<std::size_t>(load_ind)].get();
}

int side_count(const Load& load, const ActivityType side) {
  return static_cast<int>(LsNodeBlock::collect_side_nodes(load.first_node, side).size());
}

/** @brief 真实节点在链上的序号, START 哨兵为 -1 */
int chain_index(const Node::UPtr& first_node, const Node* target) {
  if (target == first_node.get()) {
    return -1;
  }
  int ind = 0;
  for (const Node* node = first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get(), ++ind) {
    if (node == target) {
      return ind;
    }
  }
  return -2;
}

/** @brief 链上最后一个真实节点; 空链返回 nullptr */
Node* last_real_node(const Node::UPtr& first_node) {
  Node* last = nullptr;
  for (Node* node = first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get()) {
    last = node;
  }
  return last;
}

/** @brief 块在链上覆盖的连续节点区间(含夹在块节点之间的另一侧节点) */
std::vector<const Node*> chain_span(const Load& load, const std::vector<Node*>& block) {
  const int first_pos = chain_index(load.first_node, block.front());
  const int last_pos = chain_index(load.first_node, block.back());
  std::vector<const Node*> span;
  int ind = 0;
  for (const Node* node = load.first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get(), ++ind) {
    if (ind >= first_pos && ind <= last_pos) {
      span.push_back(node);
    }
  }
  return span;
}

/** @brief 区间内是否全是 side 侧的节点 */
bool span_is_single_side(const std::vector<const Node*>& span, const ActivityType side) {
  return std::all_of(span.begin(), span.end(),
                     [side](const Node* node) { return node->activity_type == side; });
}

/** @brief 区间内是否同时含某个订单的 pick 与 drop */
bool span_contains_order_pair(const std::vector<const Node*>& span) {
  const std::set<const Node*> members(span.begin(), span.end());
  for (const Node* node : span) {
    if (!node->is_pick()) {
      continue;
    }
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      if (members.count(activity->related->owner_node) != 0) {
        return true;
      }
    }
  }
  return false;
}

bool both_sides_movable(const PickDropPatternType type) {
  return type == PickDropPatternType::kMpmd || type == PickDropPatternType::kPdp;
}

std::vector<const Node*> to_const_nodes(const std::vector<Node*>& nodes) {
  return {nodes.begin(), nodes.end()};
}

/** @brief 车次全部真实节点, 按链序 */
std::vector<const Node*> real_nodes_of(const Load& load) {
  std::vector<const Node*> nodes;
  for (const Node* node = load.first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get()) {
    nodes.push_back(node);
  }
  return nodes;
}

// ---- 候选预览的站点序列 ----

/** @brief 预览里的一个元素: 现有节点, 或对侧 activity 迁入时将要新建的节点 */
struct SeqItem {
  const Location* loc{nullptr};
  ActivityType side{ActivityType::kPick};
  const Node* node{nullptr};
};

std::vector<SeqItem> items_of(const Load& load) {
  std::vector<SeqItem> items;
  for (const Node* node = load.first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get()) {
    items.push_back(SeqItem{.loc = node->loc, .side = node->activity_type, .node = node});
  }
  return items;
}

std::vector<SeqItem> block_items(const std::vector<const Node*>& nodes) {
  std::vector<SeqItem> items;
  items.reserve(nodes.size());
  for (const Node* node : nodes) {
    items.push_back(SeqItem{.loc = node->loc, .side = node->activity_type, .node = node});
  }
  return items;
}

bool is_block_item(const std::vector<const Node*>& block, const SeqItem& item) {
  return item.node != nullptr && std::find(block.begin(), block.end(), item.node) != block.end();
}

/** @brief node 在 items 里的下标; 不存在返回 -1 */
int item_index_of(const std::vector<SeqItem>& items, const Node* node) {
  for (std::size_t u = 0; u < items.size(); ++u) {
    if (items[u].node == node) {
      return static_cast<int>(u);
    }
  }
  return -1;
}

void insert_block_items(std::vector<SeqItem>* items, const std::size_t pos,
                        const std::vector<Node*>& nodes) {
  const std::vector<SeqItem> inserted = block_items(to_const_nodes(nodes));
  items->insert(items->begin() + static_cast<std::ptrdiff_t>(pos), inserted.begin(),
                inserted.end());
}

/** @brief 把块内元素在序列里的站点顺序反转 */
void reverse_block_items(std::vector<SeqItem>* items, const std::vector<const Node*>& block) {
  std::vector<std::size_t> positions;
  for (std::size_t u = 0; u < items->size(); ++u) {
    if (is_block_item(block, (*items)[u])) {
      positions.push_back(u);
    }
  }
  for (std::size_t u = 0; u < positions.size() / 2; ++u) {
    std::swap((*items)[positions[u]].loc, (*items)[positions[positions.size() - 1 - u]].loc);
  }
}

/** @brief 槽位对应的插入下标: 前面恰有 slot 个同侧元素, 与 LsNodeBlock::slot_anchor 同语义 */
std::size_t insert_pos(const std::vector<SeqItem>& items, const ActivityType side, const int slot) {
  int count = 0;
  std::size_t after_last_same = 0;
  bool seen_same = false;
  for (std::size_t u = 0; u < items.size(); ++u) {
    if (items[u].side != side) {
      continue;
    }
    if (count == slot) {
      return u;
    }
    ++count;
    after_last_same = u + 1;
    seen_same = true;
  }
  // 槽位等于剩余同侧元素数时插在最后一个同侧元素之后
  return seen_same ? after_last_same : 0;
}

/** @brief 站点序列的里程: START -> 节点 -> END; 任一站点缺失返回 nullopt */
std::optional<std::int64_t> route_dist(const Load& load, const std::vector<SeqItem>& items) {
  const DistMatrix* matrix = load.vehicle != nullptr ? load.vehicle->get_dist_matrix() : nullptr;
  if (matrix == nullptr || load.first_node->loc == nullptr || load.last_node == nullptr ||
      load.last_node->loc == nullptr) {
    return std::nullopt;
  }
  std::int64_t total = 0;
  int from_ind = load.first_node->loc->ind;
  for (const SeqItem& item : items) {
    if (item.loc == nullptr) {
      return std::nullopt;
    }
    total += matrix->get_dist(from_ind, item.loc->ind);
    from_ind = item.loc->ind;
  }
  total += matrix->get_dist(from_ind, load.last_node->loc->ind);
  return total;
}

std::uint64_t hash_items(std::uint64_t seed, const int load_ind,
                         const std::vector<SeqItem>& items) {
  std::uint64_t h = seed;
  const auto mix = [&h](const std::uint64_t value) {
    h ^= value + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
  };
  mix(static_cast<std::uint64_t>(load_ind));
  for (const SeqItem& item : items) {
    mix(item.loc != nullptr ? static_cast<std::uint64_t>(item.loc->ind) : 0ULL);
    mix(item.side == ActivityType::kPick ? 1ULL : 2ULL);
  }
  return h;
}

/** @brief 累加一辆车次移动前后的里程差, 并把新序列混入哈希; 站点缺失时返回 false */
bool accumulate_route(const Load& load, const int load_ind, const std::vector<SeqItem>& items,
                      LsMovePreview* out) {
  const std::optional<std::int64_t> old_dist = route_dist(load, items_of(load));
  const std::optional<std::int64_t> new_dist = route_dist(load, items);
  if (!old_dist.has_value() || !new_dist.has_value()) {
    return false;
  }
  out->delta_dist += *new_dist - *old_dist;
  out->hash = hash_items(out->hash, load_ind, items);
  return true;
}

// ---- 块内订单 ----

/** @brief 块内订单的对侧站点, 按块内 activity 首现顺序 */
std::vector<const Location*> counterpart_locs(const std::vector<const Node*>& block,
                                              const ActivityType side) {
  std::vector<const Location*> locs;
  for (const Node* node : block) {
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      const Location* loc = counterpart_loc(activity, side);
      if (std::find(locs.begin(), locs.end(), loc) == locs.end()) {
        locs.push_back(loc);
      }
    }
  }
  return locs;
}

/** @brief 节点上全部 activity 的订单是否都在 orders 内 */
bool node_fully_moved(const Node* node, const std::set<int>& orders) {
  if (node == nullptr || node->first == nullptr) {
    return false;
  }
  for (const Activity* activity = node->first.get(); activity != nullptr;
       activity = activity->next.get()) {
    if (orders.find(activity->order->ind) == orders.end()) {
      return false;
    }
  }
  return true;
}

std::set<int> block_orders(const std::vector<Node*>& block) {
  std::set<int> orders;
  for (const Node* node : block) {
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      orders.insert(activity->order->ind);
    }
  }
  return orders;
}

void erase_items(std::vector<SeqItem>& items, const std::vector<const Node*>& block,
                 const std::set<int>& moved_orders) {
  items.erase(std::remove_if(items.begin(), items.end(),
                             [&](const SeqItem& item) {
                               if (is_block_item(block, item)) {
                                 return true;
                               }
                               return item.node != nullptr &&
                                      node_fully_moved(item.node, moved_orders);
                             }),
              items.end());
}

/** @brief 块在预览序列里占据的下标范围 */
struct ItemSpan {
  int first{-1};
  int last{-1};
};

ItemSpan block_span(const std::vector<SeqItem>& items, const std::vector<const Node*>& block) {
  ItemSpan span;
  for (std::size_t u = 0; u < items.size(); ++u) {
    if (!is_block_item(block, items[u])) {
      continue;
    }
    if (span.first < 0) {
      span.first = static_cast<int>(u);
    }
    span.last = static_cast<int>(u);
  }
  return span;
}

/** @brief 第 u 个元素能否作为对侧 activity 的并入目标: 站点相同, PDP 下 drop 须在块后、pick
 * 须在块前 */
bool can_merge_counterpart(const std::vector<SeqItem>& items, const std::size_t u,
                           const Location* loc, const ActivityType side, const ItemSpan& span,
                           const PickDropPatternType type) {
  if (items[u].side != side || items[u].loc != loc) {
    return false;
  }
  if (type != PickDropPatternType::kPdp) {
    return true;
  }
  const int pos = static_cast<int>(u);
  return side == ActivityType::kDrop ? pos > span.last : pos < span.first;
}

/** @brief 第一个可作为并入目标的对侧元素下标; 没有则返回 items.size() */
std::size_t find_counterpart_item(const std::vector<SeqItem>& items, const Location* loc,
                                  const ActivityType side, const ItemSpan& span,
                                  const PickDropPatternType type) {
  for (std::size_t u = 0; u < items.size(); ++u) {
    if (can_merge_counterpart(items, u, loc, side, span, type)) {
      return u;
    }
  }
  return items.size();
}

/** @brief 新建对侧节点的插入下标: 双侧模式的 pick 从链首依次往后排, 其余放链尾 */
std::size_t new_counterpart_index(const std::vector<SeqItem>& items, const ActivityType side,
                                  const PickDropPatternType type, std::size_t* head) {
  if (side == ActivityType::kPick && both_sides_movable(type)) {
    return (*head)++;
  }
  return items.size();
}

/**
 * @brief 预览里对侧 activity 的落点: 并入同站点节点, 否则 drop 放链尾、pick 放链首
 * @details 与 counterpart_placements + place_counterparts 的规则一一对应
 */
void place_counterpart_items(std::vector<SeqItem>& items, const std::vector<const Node*>& block,
                             const ActivityType side, const PickDropPatternType type) {
  const std::vector<const Location*> locs = counterpart_locs(block, side);
  ItemSpan span = block_span(items, block);
  std::size_t head = 0;
  for (const Location* loc : locs) {
    if (find_counterpart_item(items, loc, side, span, type) != items.size()) {
      continue;
    }
    const std::size_t at = new_counterpart_index(items, side, type, &head);
    items.insert(items.begin() + static_cast<std::ptrdiff_t>(at),
                 SeqItem{.loc = loc, .side = side, .node = nullptr});
    if (at <= static_cast<std::size_t>(span.first)) {
      ++span.first;
      ++span.last;
    }
  }
}

/**
 * @brief 跨车交换后重建一条车次的站点序列
 * @details 去掉被换出的块与随之搬空的对侧节点, 再把换入块插到被换出块的槽位
 */
std::vector<SeqItem> rebuilt_items(const Load& load, const std::vector<const Node*>& block,
                                   const std::set<int>& orders,
                                   const std::vector<SeqItem>& replacement, const ActivityType side,
                                   const int slot) {
  std::vector<SeqItem> items;
  for (const SeqItem& item : items_of(load)) {
    if (is_block_item(block, item) ||
        (item.node != nullptr && node_fully_moved(item.node, orders))) {
      continue;
    }
    items.push_back(item);
  }
  const std::size_t pos = insert_pos(items, side, slot);
  items.insert(items.begin() + static_cast<std::ptrdiff_t>(pos), replacement.begin(),
               replacement.end());
  return items;
}

// ---- PDP 先后关系校验 ----

/** @brief 链序上每个订单的 pick 是否都在它的 drop 之前 */
bool pdp_order_valid(const std::vector<const Node*>& chain) {
  std::set<int> picked;
  for (const Node* node : chain) {
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      if (node->is_pick()) {
        picked.insert(activity->order->ind);
      } else if (picked.find(activity->order->ind) == picked.end()) {
        return false;
      }
    }
  }
  return true;
}

/** @brief 链上 node 之前最近的、不在 exclude 中的节点; 没有则返回 nullptr(START) */
const Node* node_before(const std::vector<const Node*>& chain, const Node* node,
                        const std::vector<const Node*>& exclude) {
  const Node* prev = nullptr;
  for (const Node* cur : chain) {
    if (cur == node) {
      return prev;
    }
    if (std::find(exclude.begin(), exclude.end(), cur) == exclude.end()) {
      prev = cur;
    }
  }
  return prev;
}

/** @brief 把一段节点插到 anchor 之后; anchor 为 nullptr 表示插到链首 */
void insert_nodes_after(std::vector<const Node*>* chain, const Node* anchor,
                        const std::vector<const Node*>& block) {
  std::size_t pos = 0;
  if (anchor != nullptr) {
    const auto it = std::find(chain->begin(), chain->end(), anchor);
    pos = it == chain->end() ? 0 : static_cast<std::size_t>(it - chain->begin()) + 1;
  }
  chain->insert(chain->begin() + static_cast<std::ptrdiff_t>(pos), block.begin(), block.end());
}

/** @brief 同车交换两块后的链序, 与 LsNodeBlock::exchange_intra 同一套规则 */
std::vector<const Node*> exchanged_chain(const Load& load, const std::vector<Node*>& first,
                                         const std::vector<Node*>& second) {
  const std::vector<const Node*> chain = real_nodes_of(load);
  const std::vector<const Node*> first_ref = to_const_nodes(first);
  const std::vector<const Node*> second_ref = to_const_nodes(second);
  std::vector<const Node*> moved = first_ref;
  moved.insert(moved.end(), second_ref.begin(), second_ref.end());

  const Node* anchor_first = node_before(chain, first.front(), moved);
  const Node* anchor_second = node_before(chain, second.front(), moved);
  std::vector<const Node*> result;
  for (const Node* node : chain) {
    if (std::find(moved.begin(), moved.end(), node) == moved.end()) {
      result.push_back(node);
    }
  }
  insert_nodes_after(&result, anchor_first, second_ref);
  if (anchor_second == anchor_first) {
    // 两块相邻: 换出块接在换入块之后
    insert_nodes_after(&result, second_ref.back(), first_ref);
  } else {
    insert_nodes_after(&result, anchor_second, first_ref);
  }
  return result;
}

}  // namespace

NodeMoveAdapter::NodeMoveAdapter(const PickDropPattern* pattern, const PickDropPatternType type)
    : pattern_(pattern), type_(type) {}

// ====== 单元与槽位 ======

NodeMoveAdapter::BlockRef NodeMoveAdapter::block_ref(const Load& load, const LsBlock& block) const {
  BlockRef ref;
  ref.count = block.unit_count;
  const int pick_count = side_count(load, ActivityType::kPick);
  if (this->type_ == PickDropPatternType::kSpmd) {
    ref.side = ActivityType::kDrop;
    ref.first = block.first_unit;
  } else if (this->type_ == PickDropPatternType::kMpsd) {
    ref.side = ActivityType::kPick;
    ref.first = block.first_unit;
  } else if (block.first_unit < pick_count) {
    ref.side = ActivityType::kPick;
    ref.first = block.first_unit;
  } else {
    ref.side = ActivityType::kDrop;
    ref.first = block.first_unit - pick_count;
  }
  ref.nodes = LsNodeBlock::block_nodes(LsNodeBlock::collect_side_nodes(load.first_node, ref.side),
                                       ref.first, ref.count);
  return ref;
}

int NodeMoveAdapter::movable_unit_count(const Solution& sol, const int load_ind) const {
  const Load* load = load_at(sol, load_ind);
  if (load == nullptr) {
    return 0;
  }
  if (this->type_ == PickDropPatternType::kSpmd) {
    return side_count(*load, ActivityType::kDrop);
  }
  if (!both_sides_movable(this->type_)) {
    return side_count(*load, ActivityType::kPick);
  }
  return side_count(*load, ActivityType::kPick) + side_count(*load, ActivityType::kDrop);
}

/** @brief 该模式可移动的节点, 按单元编号顺序: 提货在先、卸货在后 */
std::vector<Node*> movable_nodes_of(const Load& load, const PickDropPatternType type) {
  std::vector<Node*> nodes;
  if (type != PickDropPatternType::kSpmd) {
    nodes = LsNodeBlock::collect_side_nodes(load.first_node, ActivityType::kPick);
  }
  if (type != PickDropPatternType::kMpsd) {
    std::vector<Node*> drops =
        LsNodeBlock::collect_side_nodes(load.first_node, ActivityType::kDrop);
    nodes.insert(nodes.end(), drops.begin(), drops.end());
  }
  return nodes;
}

/** @brief 节点上全部 activity 的订单下标 */
std::vector<int> order_indices_of(const Node& node) {
  std::vector<int> indices;
  for (const Activity* activity = node.first.get(); activity != nullptr;
       activity = activity->next.get()) {
    indices.push_back(activity->order->ind);
  }
  return indices;
}

std::vector<std::vector<int>> NodeMoveAdapter::load_unit_orders(const Solution& sol,
                                                                const int load_ind) const {
  std::vector<std::vector<int>> units;
  const Load* load = load_at(sol, load_ind);
  if (load == nullptr) {
    return units;
  }
  for (const Node* node : movable_nodes_of(*load, this->type_)) {
    units.push_back(order_indices_of(*node));
  }
  return units;
}

int NodeMoveAdapter::pick_unit_count(const Solution& sol, const int load_ind) const {
  const Load* load = load_at(sol, load_ind);
  if (load == nullptr || this->type_ == PickDropPatternType::kSpmd) {
    return 0;
  }
  return side_count(*load, ActivityType::kPick);
}

bool NodeMoveAdapter::target_allowed(const Load& from, const Load& to) const {
  if (this->type_ == PickDropPatternType::kSpmd) {
    const auto picks = LsNodeBlock::collect_side_nodes(to.first_node, ActivityType::kPick);
    const auto from_picks = LsNodeBlock::collect_side_nodes(from.first_node, ActivityType::kPick);
    return !picks.empty() && !from_picks.empty() && picks.front()->loc == from_picks.front()->loc;
  }
  if (this->type_ == PickDropPatternType::kMpsd) {
    const auto drops = LsNodeBlock::collect_side_nodes(to.first_node, ActivityType::kDrop);
    const auto from_drops = LsNodeBlock::collect_side_nodes(from.first_node, ActivityType::kDrop);
    return !drops.empty() && !from_drops.empty() && drops.front()->loc == from_drops.front()->loc;
  }
  return true;
}

std::vector<int> NodeMoveAdapter::candidate_target_loads(const Solution& sol,
                                                         const LsBlock& moved) const {
  std::vector<int> targets;
  const Load* from = load_at(sol, moved.load_ind);
  if (from == nullptr || this->block_ref(*from, moved).nodes.empty()) {
    return targets;
  }
  for (int load_ind = 0; load_ind < static_cast<int>(sol.loads.size()); ++load_ind) {
    if (load_ind == moved.load_ind) {
      continue;
    }
    const Load* to = load_at(sol, load_ind);
    if (to != nullptr && this->target_allowed(*from, *to)) {
      targets.push_back(load_ind);
    }
  }
  return targets;
}

bool NodeMoveAdapter::slot_legal_intra(const Load& load, const BlockRef& ref,
                                       const int slot) const {
  Node* anchor = LsNodeBlock::slot_anchor(load.first_node, ref.side, slot, ref.nodes);
  const int anchor_pos = chain_index(load.first_node, anchor);
  for (const Node* node : ref.nodes) {
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      const int counterpart_pos = chain_index(load.first_node, activity->related->owner_node);
      if (ref.side == ActivityType::kPick ? counterpart_pos <= anchor_pos
                                          : counterpart_pos > anchor_pos) {
        return false;
      }
    }
  }
  return true;
}

std::vector<int> NodeMoveAdapter::target_slots(const Solution& sol, const LsBlock& moved,
                                               const int to_load) const {
  std::vector<int> slots;
  const Load* from = load_at(sol, moved.load_ind);
  const Load* to = load_at(sol, to_load);
  if (from == nullptr || to == nullptr) {
    return slots;
  }
  const BlockRef ref = this->block_ref(*from, moved);
  if (ref.nodes.empty()) {
    return slots;
  }
  const bool intra = to_load == moved.load_ind;
  const int slot_count = intra ? side_count(*to, ref.side) - ref.count : side_count(*to, ref.side);
  for (int slot = 0; slot <= slot_count; ++slot) {
    if (intra && this->type_ == PickDropPatternType::kPdp &&
        !this->slot_legal_intra(*from, ref, slot)) {
      continue;
    }
    slots.push_back(slot);
  }
  return slots;
}

Load::UPtr NodeMoveAdapter::copy_load(const Load& load) const {
  if (this->pattern_ == nullptr) {
    return nullptr;
  }
  return this->pattern_->deep_copy_load(&load);
}

bool NodeMoveAdapter::reverse_span_legal(const Load& load, const BlockRef& ref) const {
  if (!both_sides_movable(this->type_)) {
    return true;
  }
  const std::vector<const Node*> span = chain_span(load, ref.nodes);
  if (this->type_ == PickDropPatternType::kMpmd) {
    return span_is_single_side(span, ref.side);
  }
  return !span_contains_order_pair(span);
}

// ====== 对侧 activity 的落点 ======

Node* NodeMoveAdapter::find_merge_node(const Node::UPtr& first_node, const ActivityType side,
                                       const Location* loc, const int block_first_pos,
                                       const int block_last_pos) const {
  for (Node* node = first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get()) {
    if (node->activity_type != side || node->loc != loc) {
      continue;
    }
    // drop 必须落在块之后, pick 必须落在块之前
    if (this->type_ == PickDropPatternType::kPdp) {
      const int node_pos = chain_index(first_node, node);
      if (side == ActivityType::kDrop ? node_pos <= block_last_pos : node_pos >= block_first_pos) {
        continue;
      }
    }
    return node;
  }
  return nullptr;
}

std::vector<LsNodeBlock::CounterpartPlacement> NodeMoveAdapter::counterpart_placements(
    const Node::UPtr& first_node, const ActivityType side,
    const std::vector<Activity::UPtr>& activities, const int block_first_pos,
    const int block_last_pos) const {
  std::vector<const Location*> locs;
  for (const auto& activity : activities) {
    const Location* loc = counterpart_loc(activity.get(), side);
    if (std::find(locs.begin(), locs.end(), loc) == locs.end()) {
      locs.push_back(loc);
    }
  }
  Node* last = last_real_node(first_node);
  Node* anchor = side == ActivityType::kDrop ? last : nullptr;
  std::vector<LsNodeBlock::CounterpartPlacement> placements;
  placements.reserve(locs.size());
  for (const Location* loc : locs) {
    placements.push_back(LsNodeBlock::CounterpartPlacement{
        .loc = loc,
        .merge_node = this->find_merge_node(first_node, side, loc, block_first_pos, block_last_pos),
        .anchor = anchor,
    });
  }
  return placements;
}

bool NodeMoveAdapter::place_moved_counterparts(Load* target, const std::vector<Node*>& block,
                                               const ActivityType moved_side,
                                               std::vector<Activity::UPtr>& activities) const {
  const int first_pos = chain_index(target->first_node, block.front());
  const int last_pos = chain_index(target->first_node, block.back());
  const ActivityType side = other_side(moved_side);
  const std::vector<LsNodeBlock::CounterpartPlacement> placements =
      this->counterpart_placements(target->first_node, side, activities, first_pos, last_pos);
  return LsNodeBlock::place_counterparts(target->first_node, side, std::move(activities),
                                         placements);
}

// ====== 结构预检 ======

bool NodeMoveAdapter::is_legal(const Solution& sol, const LsMove& move) const {
  return std::visit(
      [this, &sol](const auto& concrete) {
        using MoveType = std::decay_t<decltype(concrete)>;
        if constexpr (std::is_same_v<MoveType, LsRelocateMove>) {
          return this->relocate_legal(sol, concrete);
        } else if constexpr (std::is_same_v<MoveType, LsExchangeMove>) {
          return this->exchange_legal(sol, concrete);
        } else {
          return this->reverse_legal(sol, concrete);
        }
      },
      move);
}

bool NodeMoveAdapter::relocate_legal(const Solution& sol, const LsRelocateMove& move) const {
  const Load* from = load_at(sol, move.block.load_ind);
  if (from == nullptr) {
    return false;
  }
  const BlockRef ref = this->block_ref(*from, move.block);
  if (ref.nodes.empty()) {
    return false;
  }
  if (move.to_load == move.block.load_ind) {
    return move.to_slot != ref.first && (this->type_ != PickDropPatternType::kPdp ||
                                         this->slot_legal_intra(*from, ref, move.to_slot));
  }
  const Load* to = load_at(sol, move.to_load);
  const bool empties = ref.first == 0 && ref.count == side_count(*from, ref.side);
  return to != nullptr && !empties && this->target_allowed(*from, *to);
}

bool NodeMoveAdapter::exchange_legal(const Solution& sol, const LsExchangeMove& move) const {
  const Load* first_load = load_at(sol, move.first.load_ind);
  const Load* second_load = load_at(sol, move.second.load_ind);
  if (first_load == nullptr || second_load == nullptr) {
    return false;
  }
  const BlockRef first = this->block_ref(*first_load, move.first);
  const BlockRef second = this->block_ref(*second_load, move.second);
  if (first.nodes.empty() || second.nodes.empty() || first.side != second.side) {
    return false;
  }
  if (first_load != second_load) {
    return this->target_allowed(*first_load, *second_load);
  }
  const bool disjoint =
      second.first >= first.first + first.count || first.first >= second.first + second.count;
  // 交错链上同侧块的换位可能把某个订单的 pick 挪到 drop 之后
  return disjoint && (this->type_ != PickDropPatternType::kPdp ||
                      pdp_order_valid(exchanged_chain(*first_load, first.nodes, second.nodes)));
}

bool NodeMoveAdapter::reverse_legal(const Solution& sol, const LsReverseMove& move) const {
  const Load* load = load_at(sol, move.block.load_ind);
  if (load == nullptr) {
    return false;
  }
  const BlockRef ref = this->block_ref(*load, move.block);
  return !ref.nodes.empty() && this->reverse_span_legal(*load, ref);
}

// ====== 候选预览 ======

std::optional<LsMovePreview> NodeMoveAdapter::preview(const Solution& sol,
                                                      const LsMove& move) const {
  return std::visit(
      [this, &sol](const auto& concrete) -> std::optional<LsMovePreview> {
        using MoveType = std::decay_t<decltype(concrete)>;
        if constexpr (std::is_same_v<MoveType, LsRelocateMove>) {
          return this->relocate_preview(sol, concrete);
        } else if constexpr (std::is_same_v<MoveType, LsExchangeMove>) {
          return this->exchange_preview(sol, concrete);
        } else {
          return this->reverse_preview(sol, concrete);
        }
      },
      move);
}

std::optional<LsMovePreview> NodeMoveAdapter::relocate_preview(const Solution& sol,
                                                               const LsRelocateMove& move) const {
  const Load* from = load_at(sol, move.block.load_ind);
  const Load* to = load_at(sol, move.to_load);
  if (from == nullptr || to == nullptr || !from->is_feasible() || !to->is_feasible()) {
    return std::nullopt;
  }
  const BlockRef ref = this->block_ref(*from, move.block);
  if (ref.nodes.empty()) {
    return std::nullopt;
  }
  if (from == to) {
    return this->relocate_preview_intra(*from, move.block.load_ind, ref, move.to_slot);
  }
  return this->relocate_preview_cross(*from, move.block.load_ind, *to, move.to_load, ref,
                                      move.to_slot);
}

std::optional<LsMovePreview> NodeMoveAdapter::relocate_preview_intra(const Load& load,
                                                                     const int load_ind,
                                                                     const BlockRef& ref,
                                                                     const int to_slot) const {
  std::optional<LsMovePreview> out = LsMovePreview{.hash = kPreviewSeed, .delta_dist = 0};
  std::vector<SeqItem> items = items_of(load);
  erase_items(items, to_const_nodes(ref.nodes), {});
  const std::size_t pos = insert_pos(items, ref.side, to_slot);
  insert_block_items(&items, pos, ref.nodes);
  if (!accumulate_route(load, load_ind, items, &*out)) {
    return std::nullopt;
  }
  return out;
}

std::optional<LsMovePreview> NodeMoveAdapter::relocate_preview_cross(
    const Load& from, const int from_ind, const Load& to, const int to_ind, const BlockRef& ref,
    const int to_slot) const {
  std::optional<LsMovePreview> out = LsMovePreview{.hash = kPreviewSeed, .delta_dist = 0};
  const std::vector<const Node*> block = to_const_nodes(ref.nodes);
  std::vector<SeqItem> from_items = items_of(from);
  erase_items(from_items, block, block_orders(ref.nodes));
  std::vector<SeqItem> to_items = items_of(to);
  const std::size_t pos = insert_pos(to_items, ref.side, to_slot);
  insert_block_items(&to_items, pos, ref.nodes);
  place_counterpart_items(to_items, block, other_side(ref.side), this->type_);
  if (!accumulate_route(from, from_ind, from_items, &*out) ||
      !accumulate_route(to, to_ind, to_items, &*out)) {
    return std::nullopt;
  }
  return out;
}

std::optional<LsMovePreview> NodeMoveAdapter::exchange_preview(const Solution& sol,
                                                               const LsExchangeMove& move) const {
  const Load* first_load = load_at(sol, move.first.load_ind);
  const Load* second_load = load_at(sol, move.second.load_ind);
  if (first_load == nullptr || second_load == nullptr || !first_load->is_feasible() ||
      !second_load->is_feasible()) {
    return std::nullopt;
  }
  const BlockRef first = this->block_ref(*first_load, move.first);
  const BlockRef second = this->block_ref(*second_load, move.second);
  if (first.nodes.empty() || second.nodes.empty() || first.side != second.side) {
    return std::nullopt;
  }
  if (first_load == second_load) {
    return this->exchange_preview_intra(*first_load, move.first.load_ind, first, second);
  }
  return this->exchange_preview_cross(*first_load, move.first.load_ind, *second_load,
                                      move.second.load_ind, first, second);
}

std::optional<LsMovePreview> NodeMoveAdapter::exchange_preview_intra(
    const Load& load, const int load_ind, const BlockRef& first_ref,
    const BlockRef& second_ref) const {
  std::optional<LsMovePreview> out = LsMovePreview{.hash = kPreviewSeed, .delta_dist = 0};
  std::vector<SeqItem> items = items_of(load);
  const BlockRef* first = &first_ref;
  const BlockRef* second = &second_ref;
  int pos_a = item_index_of(items, first->nodes.front());
  int pos_b = item_index_of(items, second->nodes.front());
  if (pos_b < pos_a) {
    std::swap(first, second);
    std::swap(pos_a, pos_b);
  }
  std::vector<const Node*> both = to_const_nodes(first->nodes);
  both.insert(both.end(), second->nodes.begin(), second->nodes.end());
  erase_items(items, both, {});
  insert_block_items(&items, static_cast<std::size_t>(pos_a), second->nodes);
  // 第二块原位置在两块都移除后的序列里是 pos_b - countA, 插入第二块后再后移 countB
  insert_block_items(&items, static_cast<std::size_t>(pos_b - first->count + second->count),
                     first->nodes);
  if (!accumulate_route(load, load_ind, items, &*out)) {
    return std::nullopt;
  }
  return out;
}

std::optional<LsMovePreview> NodeMoveAdapter::exchange_preview_cross(
    const Load& first_load, const int first_ind, const Load& second_load, const int second_ind,
    const BlockRef& first, const BlockRef& second) const {
  std::optional<LsMovePreview> out = LsMovePreview{.hash = kPreviewSeed, .delta_dist = 0};
  const std::vector<const Node*> first_ptr = to_const_nodes(first.nodes);
  const std::vector<const Node*> second_ptr = to_const_nodes(second.nodes);
  std::vector<SeqItem> first_items =
      rebuilt_items(first_load, first_ptr, block_orders(first.nodes), block_items(second_ptr),
                    first.side, first.first);
  std::vector<SeqItem> second_items =
      rebuilt_items(second_load, second_ptr, block_orders(second.nodes), block_items(first_ptr),
                    second.side, second.first);
  place_counterpart_items(first_items, second_ptr, other_side(first.side), this->type_);
  place_counterpart_items(second_items, first_ptr, other_side(first.side), this->type_);
  if (!accumulate_route(first_load, first_ind, first_items, &*out) ||
      !accumulate_route(second_load, second_ind, second_items, &*out)) {
    return std::nullopt;
  }
  return out;
}

std::optional<LsMovePreview> NodeMoveAdapter::reverse_preview(const Solution& sol,
                                                              const LsReverseMove& move) const {
  const Load* load = load_at(sol, move.block.load_ind);
  if (load == nullptr || !load->is_feasible()) {
    return std::nullopt;
  }
  const BlockRef ref = this->block_ref(*load, move.block);
  if (ref.nodes.empty()) {
    return std::nullopt;
  }
  std::optional<LsMovePreview> out = LsMovePreview{.hash = kPreviewSeed, .delta_dist = 0};
  std::vector<SeqItem> items = items_of(*load);
  reverse_block_items(&items, to_const_nodes(ref.nodes));
  if (!accumulate_route(*load, move.block.load_ind, items, &*out)) {
    return std::nullopt;
  }
  return out;
}

// ====== 结构编辑 ======

bool NodeMoveAdapter::apply(Load* from, Load* to, const LsMove& move) const {
  if (from == nullptr || to == nullptr) {
    return false;
  }
  return std::visit(
      [this, from, to](const auto& concrete) {
        using MoveType = std::decay_t<decltype(concrete)>;
        if constexpr (std::is_same_v<MoveType, LsRelocateMove>) {
          return this->relocate_apply(from, to, concrete);
        } else if constexpr (std::is_same_v<MoveType, LsExchangeMove>) {
          return this->exchange_apply(from, to, concrete);
        } else {
          return this->reverse_apply(from, to, concrete);
        }
      },
      move);
}

bool NodeMoveAdapter::relocate_apply(Load* from, Load* to, const LsRelocateMove& move) const {
  const BlockRef ref = this->block_ref(*from, move.block);
  if (ref.nodes.empty()) {
    return false;
  }
  if (from == to) {
    return LsNodeBlock::relocate_intra(from->first_node, ref.side, ref.first, ref.count,
                                       move.to_slot);
  }
  return this->relocate_apply_cross(from, to, ref, move.to_slot);
}

bool NodeMoveAdapter::relocate_apply_cross(Load* from, Load* to, const BlockRef& ref,
                                           const int to_slot) const {
  std::vector<Activity::UPtr> counterparts = LsNodeBlock::detach_counterparts(ref.nodes);
  Node* anchor = LsNodeBlock::slot_anchor(to->first_node, ref.side, to_slot, {});
  Node::UPtr chain = LsNodeBlock::take_block(ref.nodes);
  LsNodeBlock::attach_block(to->first_node, anchor, std::move(chain));
  LsNodeBlock::remove_empty_nodes(from->first_node);
  LsNodeBlock::remove_empty_nodes(to->first_node);
  return this->place_moved_counterparts(to, ref.nodes, ref.side, counterparts);
}

bool NodeMoveAdapter::exchange_apply(Load* from, Load* to, const LsExchangeMove& move) const {
  const BlockRef first = this->block_ref(*from, move.first);
  const BlockRef second = this->block_ref(*to, move.second);
  if (first.nodes.empty() || second.nodes.empty() || first.side != second.side) {
    return false;
  }
  if (from == to) {
    return LsNodeBlock::exchange_intra(from->first_node, first.side, first.first, first.count,
                                       second.first, second.count);
  }
  return this->exchange_apply_cross(from, to, first, second);
}

bool NodeMoveAdapter::exchange_apply_cross(Load* from, Load* to, const BlockRef& first,
                                           const BlockRef& second) const {
  // 各自插到对方块的原位置
  Node* anchor_first_in_to =
      LsNodeBlock::slot_anchor(to->first_node, first.side, second.first, second.nodes);
  Node* anchor_second_in_from =
      LsNodeBlock::slot_anchor(from->first_node, first.side, first.first, first.nodes);
  std::vector<Activity::UPtr> counterparts_first = LsNodeBlock::detach_counterparts(first.nodes);
  std::vector<Activity::UPtr> counterparts_second = LsNodeBlock::detach_counterparts(second.nodes);
  Node::UPtr chain_first = LsNodeBlock::take_block(first.nodes);
  Node::UPtr chain_second = LsNodeBlock::take_block(second.nodes);
  LsNodeBlock::attach_block(to->first_node, anchor_first_in_to, std::move(chain_first));
  LsNodeBlock::attach_block(from->first_node, anchor_second_in_from, std::move(chain_second));
  LsNodeBlock::remove_empty_nodes(from->first_node);
  LsNodeBlock::remove_empty_nodes(to->first_node);
  const bool ok_first =
      this->place_moved_counterparts(to, first.nodes, first.side, counterparts_first);
  const bool ok_second =
      this->place_moved_counterparts(from, second.nodes, first.side, counterparts_second);
  return ok_first && ok_second;
}

bool NodeMoveAdapter::reverse_apply(Load* from, Load* to, const LsReverseMove& move) const {
  const BlockRef ref = this->block_ref(*from, move.block);
  if (from != to || ref.nodes.empty()) {
    return false;
  }
  return LsNodeBlock::reverse_intra(from->first_node, ref.side, ref.first, ref.count);
}

void NodeMoveAdapter::canonicalize(Load* load) const {
  if (load != nullptr) {
    LsNodeBlock::canonicalize(load->first_node);
  }
}

// ====== 工厂 ======

std::unique_ptr<LsMoveAdapter> create_ls_move_adapter(const Problem* problem) {
  if (problem == nullptr || problem->parameter == nullptr || problem->pd_pattern == nullptr) {
    return nullptr;
  }
  return std::make_unique<NodeMoveAdapter>(problem->pd_pattern.get(),
                                           problem->parameter->pick_drop_pattern);
}
