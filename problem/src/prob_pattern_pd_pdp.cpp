/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern_pd_pdp.h"

#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "pdm_load_pd_pdp.h"

// ====== implement of PatternPDP ======
Load::UPtr PatternPDP::create_load(LoadContext* context) const {
  return std::make_unique<LoadPDP>(context);
}

Load::UPtr PatternPDP::deep_copy_load(const Load* other) const {
  return std::make_unique<LoadPDP>(other);
}

bool PatternPDP::append_order_to_load(Load* load, const Order* order) const {
  load->reset_route_profile();
  Node* last_drop_node = this->find_load_last_drop_node(load);
  if (last_drop_node == nullptr) {
    NodeFactory::init_empty_load(load, order);
  } else {
    auto [pick_activity, drop_activity] = ActivityFactory::create_pair_activity(order);
    if (last_drop_node->loc != order->drop_loc) {
      auto cur_drop_node = NodeFactory::create_drop_node(order, std::move(drop_activity));
      NodeOps::attach_chain_after(last_drop_node, std::move(cur_drop_node));
    } else {
      last_drop_node->add_back_activity(std::move(drop_activity));
    }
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

std::vector<InsertSlot> PatternPDP::enumerate_insert_slots(Load* load, const Segment*) const {
  return enumerate_chain_gap_slots(load);
}

std::vector<Activity*> PatternPDP::insert_segment_at(Load* load, const Segment* segment,
                                                     const InsertSlot& slot) const {
  if (load->is_empty()) {
    throw std::runtime_error("insert_segment_at: load must not be empty");
  }
  if (segment->order_count == 0) {
    throw std::runtime_error("insert_segment_at: segment must not be empty");
  }
  int node_count = 0;
  for (const Node* node = load->first_node->next.get(); node != load->last_node;
       node = node->next.get()) {
    ++node_count;
  }
  if (slot.pick_gap < 0 || slot.drop_gap < 0 || slot.pick_gap > node_count ||
      slot.drop_gap > node_count || slot.pick_gap > slot.drop_gap) {
    return {};
  }
  return insert_segment_at_chain_gaps(load, segment, slot, this->parameter->load_unload_policy);
}

std::vector<std::int64_t> PatternPDP::estimate_insert_delta_dists(
    Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const {
  return estimate_chain_gap_delta_dists(load, segment, slots, this->parameter->load_unload_policy);
}
