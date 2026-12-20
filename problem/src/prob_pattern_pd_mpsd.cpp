/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern_pd_mpsd.h"

#include <cstdint>
#include <memory>
#include <vector>

#include "pdm_load_pd_mpsd.h"

// ====== implement of PatternMPSD ======
Node* PatternMPSD::find_load_last_pick_node(Load* load) const {
  Node* node = load->last_node->prev;
  while (node != nullptr) {
    if (node->is_pick()) {
      return node;
    }
    node = node->prev;
  }
  return nullptr;
}

Node* PatternMPSD::find_load_first_drop_node(Load* load) const {
  if (Node* node = load->last_node->prev; node->is_drop()) {
    return node;
  }
  return nullptr;
}

Load::UPtr PatternMPSD::create_load(LoadContext* context) const {
  return std::make_unique<LoadMPSD>(context);
}

Load::UPtr PatternMPSD::deep_copy_load(const Load* other) const {
  return std::make_unique<LoadMPSD>(other);
}

bool PatternMPSD::append_order_to_load(Load* load, const Order* order) const {
  // 重置route profile
  load->reset_route_profile();
  // 找到最后一个 drop node
  Node* first_drop_node = this->find_load_first_drop_node(load);
  if (first_drop_node == nullptr) {
    NodeFactory::init_empty_load(load, order);
  } else {
    // 校验最后一个 drop node 和 order 的 drop loc 是否一致
    if (first_drop_node->loc != order->drop_loc) {
      return false;
    }
    auto [pick_activity, drop_activity] = ActivityFactory::create_pair_activity(order);
    // insert pick activity
    // A->B, insert C to A->C->B
    // A=last pick node, B=first drop node, C=current pick node
    Node* last_pick_node = this->find_load_last_pick_node(load);
    if (last_pick_node->loc != order->pick_loc) {
      auto cur_pick_node = NodeFactory::create_pick_node(order, std::move(pick_activity));
      NodeOps::attach_chain_after(last_pick_node, std::move(cur_pick_node));
    } else {
      last_pick_node->add_back_activity(std::move(pick_activity));
    }
    // insert drop activity
    first_drop_node->add_back_activity(std::move(drop_activity));
  }
  return true;
}

std::vector<InsertSlot> PatternMPSD::enumerate_insert_slots(Load* load,
                                                            const Segment* segment) const {
  throw std::logic_error("not implemented");
}

std::vector<Activity*> PatternMPSD::insert_segment_at(Load* load, const Segment* segment,
                                                      const InsertSlot& slot) const {
  throw std::logic_error("not implemented");
}

std::vector<std::int64_t> PatternMPSD::estimate_insert_delta_dists(
    Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const {
  throw std::logic_error("not implemented");
}
