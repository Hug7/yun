/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern_pd_mpmd.h"

#include <cstdint>
#include <memory>
#include <vector>

#include "pdm_load_pd_mpmd.h"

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
  if (load->is_empty() || segment->orders.empty()) {
    return {};
  }
  const int pick_node_count = load->get_pick_node_count();
  const int drop_node_count = load->get_drop_node_count();
  std::vector<InsertSlot> slots;
  slots.reserve(static_cast<std::size_t>(pick_node_count + 1) *
                static_cast<std::size_t>(drop_node_count + 1));
  for (int pick_ind = 0; pick_ind <= pick_node_count; ++pick_ind) {
    for (int drop_ind = 0; drop_ind <= drop_node_count; ++drop_ind) {
      slots.push_back(InsertSlot{.pick_ind = pick_ind, .drop_ind = drop_ind});
    }
  }
  return slots;
}

std::vector<Activity*> PatternMPMD::insert_segment_at(Load* load, const Segment* segment,
                                                      const InsertSlot& slot) const {
  throw std::logic_error("not implemented");
}

std::vector<std::int64_t> PatternMPMD::estimate_insert_delta_dists(
    Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const {
  throw std::logic_error("not implemented");
}
