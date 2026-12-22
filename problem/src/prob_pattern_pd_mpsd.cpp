/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern_pd_mpsd.h"

#include <cstdint>
#include <memory>
#include <utility>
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
  const std::vector<const Order*>& orders = segment->orders;
  if (load->is_empty() || orders.empty()) {
    return {};
  }
  Node* drop_node = this->find_load_first_drop_node(load);
  if (drop_node == nullptr) {
    return {};
  }
  for (const Order* order : orders) {
    if (order->drop_loc != drop_node->loc) {
      return {};
    }
  }
  const int pick_node_count = load->get_pick_node_count();
  std::vector<InsertSlot> slots;
  slots.reserve(pick_node_count + 1);
  for (int pick_ind = 0; pick_ind <= pick_node_count; ++pick_ind) {
    slots.push_back(InsertSlot{.pick_ind = pick_ind, .drop_ind = 0});
  }
  return slots;
}

std::vector<Activity*> PatternMPSD::insert_segment_at(Load* load, const Segment* segment,
                                                      const InsertSlot& slot) const {
  const std::vector<const Order*>& orders = segment->orders;
  // 卸货Node
  Node* drop_node = this->find_load_last_drop_node(load);
  // pick node 连续排在路线开头，从头走 pick_ind 个 node 即为 pick 侧锚点。
  Node* pick_cursor = load->first_node.get();
  for (int ind = 0; ind < slot.pick_ind; ++ind) {
    pick_cursor = pick_cursor->next.get();
  }
  Node* pick_successor = pick_cursor->next.get();
  std::vector<Activity*> inserted;
  inserted.reserve(static_cast<std::size_t>(segment->order_count) * 2);
  for (const Order* order : segment->orders) {
    auto [pick_activity, drop_activity] = ActivityFactory::create_pair_activity(order);
    inserted.push_back(pick_activity.get());
    inserted.push_back(drop_activity.get());
    // insert pick activity
    if (pick_cursor->is_pick() && pick_cursor->loc == order->pick_loc) {
      pick_cursor->add_back_activity(std::move(pick_activity));
    } else if (pick_successor->is_pick() && pick_successor->loc == order->pick_loc) {
      pick_successor->add_back_activity(std::move(pick_activity));
      pick_cursor = pick_successor;
      pick_successor = pick_cursor->next.get();
    } else {
      auto pick_node = NodeFactory::create_pick_node(order, std::move(pick_activity));
      Node* new_pick_node = pick_node.get();
      NodeOps::attach_chain_after(pick_cursor, std::move(pick_node));
      pick_cursor = new_pick_node;
    }
    // insert drop activity
    drop_node->add_back_activity(std::move(drop_activity));
  }
  return inserted;
}

std::vector<std::int64_t> PatternMPSD::estimate_insert_delta_dists(
    Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const {
  const int slot_len = static_cast<int>(slots.size());
  std::vector<std::int64_t> delta_dists(slot_len, 0);
  if (slot_len == 0) {
    return delta_dists;
  }

  const Location* first_pick_loc = segment->orders.front()->pick_loc;
  const Location* last_pick_loc = segment->orders.back()->pick_loc;

  const std::vector<const Node*> anchors = collect_pick_anchors(load);

  const DistMatrix& dist_matrix = *load->vehicle->get_dist_matrix();
  for (int u = 0; u < slot_len; ++u) {
    delta_dists[u] = PickDropPattern::connection_delta_dist(dist_matrix, anchors[slots[u].pick_ind],
                                                            first_pick_loc, last_pick_loc);
  }

  return delta_dists;
}
