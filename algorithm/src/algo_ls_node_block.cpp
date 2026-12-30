/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_ls_node_block.h"

#include <algorithm>
#include <utility>

class Order;

namespace {

bool contains(const std::vector<Node*>& nodes, const Node* node) {
  return std::find(nodes.begin(), nodes.end(), node) != nodes.end();
}

/** @brief node 之前最近的未被排除的真实节点；没有则返回 START 哨兵 */
Node* anchor_before(const Node::UPtr& first_node, const Node* node,
                    const std::vector<Node*>& exclude) {
  Node* prev = first_node.get();
  for (Node* cur = first_node->next.get(); cur != nullptr && cur->hase_next();
       cur = cur->next.get()) {
    if (cur == node) {
      return prev;
    }
    if (!contains(exclude, cur)) {
      prev = cur;
    }
  }
  return prev;
}

/** @brief 从 node 的 activity 链上摘下 activity 并转移所有权 */
/** @brief 摘下节点 activity 链的第一个 activity */
Activity::UPtr unlink_head_activity(Node* node) {
  Activity::UPtr owned = std::move(node->first);
  node->first = std::move(owned->next);
  if (node->first != nullptr) {
    node->first->prev = nullptr;
  } else {
    node->last = nullptr;
  }
  return owned;
}

/** @brief 摘下 activity 链中间的 activity */
Activity::UPtr unlink_inner_activity(Node* node, Activity* activity) {
  Activity* prev_activity = activity->prev;
  Activity::UPtr owned = std::move(prev_activity->next);
  prev_activity->next = std::move(owned->next);
  if (prev_activity->next != nullptr) {
    prev_activity->next->prev = prev_activity;
  } else {
    node->last = prev_activity;
  }
  return owned;
}

/** @brief 从 node 的 activity 链上摘下 activity 并转移所有权; 不在该节点上返回空 */
Activity::UPtr detach_activity(Node* node, Activity* activity) {
  if (node == nullptr || activity == nullptr || activity->owner_node != node) {
    return nullptr;
  }
  Activity::UPtr owned = activity->prev == nullptr ? unlink_head_activity(node)
                                                   : unlink_inner_activity(node, activity);
  owned->prev = nullptr;
  owned->next = nullptr;
  owned->owner_node = nullptr;
  node->invalidate_derived_cache();
  return owned;
}

/** @brief 从 owned 中取出指针指向的 activity 并交出所有权 */
Activity::UPtr take_owned(std::vector<Activity::UPtr>& owned, Activity* activity) {
  for (auto it = owned.begin(); it != owned.end(); ++it) {
    if (it->get() == activity) {
      Activity::UPtr result = std::move(*it);
      owned.erase(it);
      return result;
    }
  }
  return nullptr;
}

/** @brief 同站点的对侧 activity 归为一组, 组按站点首现顺序排列 */
struct CounterpartGroup {
  const Location* loc{nullptr};
  std::vector<Activity*> activities;
};

std::vector<CounterpartGroup> group_counterparts(const std::vector<Activity::UPtr>& activities,
                                                 const ActivityType side) {
  std::vector<CounterpartGroup> groups;
  for (const auto& activity : activities) {
    const Location* loc =
        side == ActivityType::kPick ? activity->order->pick_loc : activity->order->drop_loc;
    auto group =
        std::find_if(groups.begin(), groups.end(),
                     [loc](const CounterpartGroup& candidate) { return candidate.loc == loc; });
    if (group == groups.end()) {
      groups.push_back(CounterpartGroup{.loc = loc, .activities = {}});
      group = groups.end() - 1;
    }
    group->activities.push_back(activity.get());
  }
  return groups;
}

const LsNodeBlock::CounterpartPlacement* find_placement(
    const std::vector<LsNodeBlock::CounterpartPlacement>& placements, const Location* loc) {
  for (const LsNodeBlock::CounterpartPlacement& candidate : placements) {
    if (candidate.loc == loc) {
      return &candidate;
    }
  }
  return nullptr;
}

/** @brief 在 after 之后挂一个承载 first_activity 的新节点, 返回该节点 */
Node* attach_new_node(const Node::UPtr& first_node, const ActivityType side, Node* after,
                      const Activity& first_activity, Activity::UPtr owned) {
  Node::UPtr node = side == ActivityType::kPick
                        ? NodeFactory::create_pick_node(first_activity.order, std::move(owned))
                        : NodeFactory::create_drop_node(first_activity.order, std::move(owned));
  LsNodeBlock::attach_block(first_node, after, std::move(node));
  return after->next.get();
}

/**
 * @brief 校验两个块合法且不重叠, 并把较早的块排到前面
 */
bool normalize_block_pair(const std::vector<Node*>& side_nodes, int* first_a, int* count_a,
                          int* first_b, int* count_b) {
  if (!LsNodeBlock::valid_block(side_nodes, *first_a, *count_a) ||
      !LsNodeBlock::valid_block(side_nodes, *first_b, *count_b)) {
    return false;
  }
  if (*first_b < *first_a) {
    std::swap(*first_a, *first_b);
    std::swap(*count_a, *count_b);
  }
  return *first_b >= *first_a + *count_a;
}

/** @brief 记录块内每个节点在整块移除后的锚点 */
std::vector<Node*> block_anchors(const Node::UPtr& first_node, const std::vector<Node*>& block) {
  std::vector<Node*> anchors;
  anchors.reserve(block.size());
  for (const Node* node : block) {
    anchors.push_back(anchor_before(first_node, node, block));
  }
  return anchors;
}

/** @brief 把块内节点逐个摘下, 按原序返回各自的独立链 */
std::vector<Node::UPtr> take_block_nodes(const std::vector<Node*>& block) {
  std::vector<Node::UPtr> owned;
  owned.reserve(block.size());
  for (Node* node : block) {
    owned.push_back(NodeOps::detach_range(node->prev->next, node));
  }
  return owned;
}

/** @brief 把 cur 的 activity 全部并入 prev 并摘除 cur；两者类型或站点不同则不动手 */
bool try_merge_node(Node* prev, Node* cur) {
  if (prev->activity_type != cur->activity_type || prev->loc != cur->loc) {
    return false;
  }
  while (cur->first != nullptr) {
    prev->add_back_activity(detach_activity(cur, cur->first.get()));
  }
  NodeOps::detach_range(prev->next, cur);
  return true;
}

}  // namespace

namespace LsNodeBlock {

std::vector<Node*> collect_side_nodes(const Node::UPtr& first_node, const ActivityType side) {
  std::vector<Node*> nodes;
  for (Node* node = first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get()) {
    if (node->activity_type == side) {
      nodes.push_back(node);
    }
  }
  return nodes;
}

bool valid_block(const std::vector<Node*>& side_nodes, const int first_unit, const int unit_count) {
  return unit_count >= 1 && first_unit >= 0 &&
         first_unit + unit_count <= static_cast<int>(side_nodes.size());
}

std::vector<Node*> block_nodes(const std::vector<Node*>& side_nodes, const int first_unit,
                               const int unit_count) {
  std::vector<Node*> nodes;
  if (!valid_block(side_nodes, first_unit, unit_count)) {
    return nodes;
  }
  nodes.reserve(static_cast<std::size_t>(unit_count));
  for (int ind = first_unit; ind < first_unit + unit_count; ++ind) {
    nodes.push_back(side_nodes[static_cast<std::size_t>(ind)]);
  }
  return nodes;
}

Node* slot_anchor(const Node::UPtr& first_node, const ActivityType side, const int slot,
                  const std::vector<Node*>& exclude) {
  if (slot < 0) {
    return nullptr;
  }
  Node* prev = first_node.get();
  Node* last_same = first_node.get();
  int count = 0;
  for (Node* node = first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get()) {
    if (contains(exclude, node)) {
      continue;
    }
    if (node->activity_type == side) {
      if (count == slot) {
        return prev;
      }
      ++count;
      last_same = node;
    }
    prev = node;
  }
  // 槽位等于剩余同侧节点数时插到最后一个同侧节点之后, 不会越过另一侧的节点
  return last_same;
}

void attach_block(const Node::UPtr& first_node, Node* anchor, Node::UPtr chain) {
  NodeOps::attach_chain_after(anchor != nullptr ? anchor : first_node.get(), std::move(chain));
}

Node::UPtr take_block(const std::vector<Node*>& block) {
  Node::UPtr chain;
  Node* tail = nullptr;
  for (Node* node : block) {
    Node::UPtr single = NodeOps::detach_range(node->prev->next, node);
    if (!chain) {
      chain = std::move(single);
      tail = chain.get();
    } else {
      NodeOps::attach_chain_after(tail, std::move(single));
      tail = tail->next.get();
    }
  }
  return chain;
}

bool relocate_intra(const Node::UPtr& first_node, const ActivityType side, const int first_unit,
                    const int unit_count, const int to_slot) {
  const std::vector<Node*> side_nodes = collect_side_nodes(first_node, side);
  if (!valid_block(side_nodes, first_unit, unit_count) || to_slot == first_unit) {
    return false;
  }
  const std::vector<Node*> block = block_nodes(side_nodes, first_unit, unit_count);
  Node* anchor = slot_anchor(first_node, side, to_slot, block);
  if (anchor == nullptr) {
    return false;
  }
  Node::UPtr chain = take_block(block);
  attach_block(first_node, anchor, std::move(chain));
  return true;
}

bool exchange_intra(const Node::UPtr& first_node, const ActivityType side, int first_a, int count_a,
                    int first_b, int count_b) {
  const std::vector<Node*> side_nodes = collect_side_nodes(first_node, side);
  if (!normalize_block_pair(side_nodes, &first_a, &count_a, &first_b, &count_b)) {
    return false;
  }
  const std::vector<Node*> block_a = block_nodes(side_nodes, first_a, count_a);
  const std::vector<Node*> block_b = block_nodes(side_nodes, first_b, count_b);
  std::vector<Node*> both = block_a;
  both.insert(both.end(), block_b.begin(), block_b.end());
  Node* anchor_a = anchor_before(first_node, block_a.front(), both);
  Node* anchor_b = anchor_before(first_node, block_b.front(), both);
  Node::UPtr chain_a = take_block(block_a);
  Node::UPtr chain_b = take_block(block_b);
  Node* tail_b = NodeOps::tail(chain_b);
  NodeOps::attach_chain_after(anchor_a, std::move(chain_b));
  // 两块相邻时右块已占住左块原位, 左块要接在右块后面
  NodeOps::attach_chain_after(anchor_b == anchor_a ? tail_b : anchor_b, std::move(chain_a));
  return true;
}

bool reverse_intra(const Node::UPtr& first_node, const ActivityType side, const int first_unit,
                   const int unit_count) {
  const std::vector<Node*> side_nodes = collect_side_nodes(first_node, side);
  if (!valid_block(side_nodes, first_unit, unit_count)) {
    return false;
  }
  const std::vector<Node*> block = block_nodes(side_nodes, first_unit, unit_count);
  // 先记录每个位置在全部块节点移除后的锚点
  const std::vector<Node*> anchors = block_anchors(first_node, block);
  std::vector<Node::UPtr> owned = take_block_nodes(block);
  // 第 i 个位置放原第 n-1-i 个节点
  Node* last_anchor = nullptr;
  Node* last_attached = nullptr;
  for (std::size_t i = 0; i < block.size(); ++i) {
    Node::UPtr node = std::move(owned[block.size() - 1 - i]);
    Node* after = anchors[i] == last_anchor ? last_attached : anchors[i];
    Node* raw = node.get();
    NodeOps::attach_chain_after(after, std::move(node));
    last_anchor = anchors[i];
    last_attached = raw;
  }
  return true;
}

std::vector<Activity::UPtr> detach_counterparts(const std::vector<Node*>& block) {
  std::vector<Activity::UPtr> detached;
  for (const Node* node : block) {
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      Activity* counterpart = activity->related;
      Activity::UPtr owned = detach_activity(counterpart->owner_node, counterpart);
      if (owned != nullptr) {
        detached.push_back(std::move(owned));
      }
    }
  }
  return detached;
}

bool place_counterparts(const Node::UPtr& first_node, const ActivityType side,
                        std::vector<Activity::UPtr> activities,
                        const std::vector<CounterpartPlacement>& placements) {
  const std::vector<CounterpartGroup> groups = group_counterparts(activities, side);
  Node* last_anchor = nullptr;
  Node* last_new_node = nullptr;
  for (const CounterpartGroup& group : groups) {
    const CounterpartPlacement* placement = find_placement(placements, group.loc);
    if (placement == nullptr) {
      return false;
    }
    Node* target = placement->merge_node;
    if (target == nullptr) {
      // 同一 anchor 后连续新建节点时, 接在上一个新节点之后
      Node* after = placement->anchor == last_anchor ? last_new_node : placement->anchor;
      if (after == nullptr) {
        after = first_node.get();
      }
      Activity* first = group.activities.front();
      target = attach_new_node(first_node, side, after, *first, take_owned(activities, first));
      last_anchor = placement->anchor;
      last_new_node = target;
    }
    for (Activity* activity : group.activities) {
      if (activity->owner_node == target) {
        continue;
      }
      target->add_back_activity(take_owned(activities, activity));
    }
    target->invalidate_derived_cache();
  }
  return true;
}

void canonicalize(const Node::UPtr& first_node) {
  Node* prev = first_node.get();
  Node* cur = prev->next.get();
  while (cur != nullptr && cur->hase_next()) {
    Node* next = cur->next.get();
    if (cur->first == nullptr) {
      NodeOps::detach_range(prev->next, cur);
    } else if (prev == first_node.get() || !try_merge_node(prev, cur)) {
      prev = cur;
    }
    cur = next;
  }
}

void remove_empty_nodes(const Node::UPtr& first_node) {
  Node* prev = first_node.get();
  Node* cur = prev->next.get();
  while (cur != nullptr && cur->hase_next()) {
    Node* next = cur->next.get();
    if (cur->first == nullptr) {
      NodeOps::detach_range(prev->next, cur);
    } else {
      prev = cur;
    }
    cur = next;
  }
}

}  // namespace LsNodeBlock
