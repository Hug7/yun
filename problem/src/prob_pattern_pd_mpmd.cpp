/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern_pd_mpmd.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "pdm_load_pd_mpmd.h"

namespace {

struct DropNodePickRange {
  const Location* loc;
  int min_pick_ind;
  int max_pick_ind;
};

/**
 * @brief 按节点顺序收集每个卸货节点内订单占用的最小、最大 pick 节点索引
 */
std::vector<DropNodePickRange> collect_drop_node_pick_ranges(const Load* load) {
  std::vector<DropNodePickRange> ranges;
  std::unordered_map<int, int> order_pick_indices;
  int pick_ind = -1;
  for (const Node* node = load->first_node->next.get(); node != load->last_node;
       node = node->next.get()) {
    if (node->is_pick()) {
      ++pick_ind;
      for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
        order_pick_indices.emplace(activity->order->ind, pick_ind);
      }
      continue;
    }
    if (!node->is_drop()) {
      continue;
    }
    int min_pick_ind = pick_ind + 1;
    int max_pick_ind = -1;
    for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      const auto it = order_pick_indices.find(activity->order->ind);
      if (it == order_pick_indices.end()) {
        continue;
      }
      min_pick_ind = std::min(min_pick_ind, it->second);
      max_pick_ind = std::max(max_pick_ind, it->second);
    }
    ranges.push_back({node->loc, min_pick_ind, max_pick_ind});
  }
  return ranges;
}

/**
 * @brief 判定在 drop_gap 处新建卸货节点时，该槽位是否必然违反装载顺序
 */
bool drop_gap_certainly_violates_policy(const std::vector<DropNodePickRange>& ranges,
                                        const LoadUnloadPolicyType policy, const int drop_gap,
                                        const int pick_ind, const Location* first_drop_loc) {
  if (policy != LoadUnloadPolicyType::kFifo && policy != LoadUnloadPolicyType::kFilo) {
    return false;
  }
  const DropNodePickRange* const prev = drop_gap > 0 ? &ranges[drop_gap - 1] : nullptr;
  const DropNodePickRange* const next =
      drop_gap < static_cast<int>(ranges.size()) ? &ranges[drop_gap] : nullptr;
  // 段首卸货点与相邻节点同址时会并入旧节点，此时不筛。
  if ((prev != nullptr && prev->loc == first_drop_loc) ||
      (next != nullptr && next->loc == first_drop_loc)) {
    return false;
  }
  // 新段订单可能并入左侧 pick 节点，因此 pick 索引下界是 pick_ind - 1。
  const int min_new_pick_ind = std::max(0, pick_ind - 1);
  // FIFO 要求相邻卸货节点满足 prev.max_pick_ind <= next.min_pick_ind。
  if (policy == LoadUnloadPolicyType::kFifo) {
    const bool prev_violates = prev != nullptr && prev->max_pick_ind > pick_ind;
    const bool next_violates = next != nullptr && next->min_pick_ind < min_new_pick_ind;
    return prev_violates || next_violates;
  }
  // FILO 要求相邻卸货节点满足 prev.min_pick_ind >= next.max_pick_ind。
  return prev != nullptr && prev->min_pick_ind < min_new_pick_ind;
}

}  // namespace

// ====== implement of PatternMPMD ======
Load::UPtr PatternMPMD::create_load(LoadContext* context) const {
  return std::make_unique<LoadMPMD>(context);
}

Load::UPtr PatternMPMD::deep_copy_load(const Load* other) const {
  return std::make_unique<LoadMPMD>(other);
}

bool PatternMPMD::append_order_to_load(Load* load, const Order* order) const {
  // 重置route profile
  load->reset_route_profile();
  // 找到最后一个 drop node
  Node* last_drop_node = this->find_load_last_drop_node(load);
  if (last_drop_node == nullptr) {
    NodeFactory::init_empty_load(load, order);
  } else {
    auto [pick_activity, drop_activity] = ActivityFactory::create_pair_activity(order);
    // insert drop activity
    if (last_drop_node->loc != order->drop_loc) {
      auto cur_drop_node = NodeFactory::create_drop_node(order, std::move(drop_activity));
      NodeOps::attach_chain_after(last_drop_node, std::move(cur_drop_node));
    } else {
      last_drop_node->add_back_activity(std::move(drop_activity));
    }
    // insert pick activity
    if (this->parameter->load_unload_policy == LoadUnloadPolicyType::kFifo) {
      Node* last_pick_node = this->find_load_last_pick_node(load);
      if (last_pick_node->loc != order->pick_loc) {
        auto cur_pick_node = NodeFactory::create_pick_node(order, std::move(pick_activity));
        NodeOps::attach_chain_after(last_pick_node, std::move(cur_pick_node));
      } else {
        last_pick_node->add_back_activity(std::move(pick_activity));
      }
    } else {
      Node* first_pick_node = this->find_load_first_pick_node(load);
      if (first_pick_node->loc != order->pick_loc) {
        auto cur_pick_node = NodeFactory::create_pick_node(order, std::move(pick_activity));
        NodeOps::attach_chain_after(load->first_node.get(), std::move(cur_pick_node));
      } else {
        first_pick_node->add_back_activity(std::move(pick_activity));
      }
    }
  }
  return true;
}

std::vector<InsertSlot> PatternMPMD::enumerate_insert_slots(Load* load,
                                                            const Segment* segment) const {
  const int pick_node_count = load->get_pick_node_count();
  const int drop_node_count = load->get_drop_node_count();
  const int node_count = pick_node_count + drop_node_count;
  const LoadUnloadPolicyType policy = this->parameter->load_unload_policy;
  // 根据插入前各卸货节点内订单的 pick 索引范围，排除必然违反 FIFO/FILO 的槽位。
  std::vector<DropNodePickRange> drop_ranges;
  if (policy == LoadUnloadPolicyType::kFifo || policy == LoadUnloadPolicyType::kFilo) {
    drop_ranges = collect_drop_node_pick_ranges(load);
  }

  const Location* first_drop_loc = segment->orders.front()->drop_loc;
  std::vector<InsertSlot> slots;
  slots.reserve(static_cast<std::size_t>(pick_node_count + 1) *
                static_cast<std::size_t>(drop_node_count + 1));
  for (int pick_gap = 0; pick_gap <= pick_node_count; ++pick_gap) {
    for (int drop_gap = node_count; drop_gap >= pick_node_count; --drop_gap) {
      const int drop_node_gap = drop_gap - pick_node_count;
      if (drop_gap_certainly_violates_policy(drop_ranges, policy, drop_node_gap, pick_gap,
                                             first_drop_loc)) {
        continue;
      }
      slots.push_back(InsertSlot{.pick_gap = pick_gap, .drop_gap = drop_gap});
    }
  }
  return slots;
}

std::vector<Activity*> PatternMPMD::insert_segment_at(Load* load, const Segment* segment,
                                                      const InsertSlot& slot) const {
  return insert_segment_at_chain_gaps(load, segment, slot, this->parameter->load_unload_policy);
}

std::vector<std::int64_t> PatternMPMD::estimate_insert_delta_dists(
    Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const {
  return estimate_chain_gap_delta_dists(load, segment, slots, this->parameter->load_unload_policy);
}
