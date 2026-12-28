/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern.h"

#include <cstddef>
#include <memory>
#include <utility>

#include "hc_load_unload_policy.h"
#include "pdm_node.h"

namespace {

bool resolve_chain_gap_anchors(const Load* load, const InsertSlot& slot, Node*& pick_anchor,
                               Node*& drop_anchor) {
  if (slot.pick_gap < 0 || slot.drop_gap < 0 || slot.pick_gap > slot.drop_gap) {
    return false;
  }
  Node* node = load->first_node.get();
  pick_anchor = slot.pick_gap == 0 ? node : nullptr;
  drop_anchor = slot.drop_gap == 0 ? node : nullptr;
  for (int gap = 1; gap <= slot.drop_gap; ++gap) {
    node = node->next.get();
    if (node == nullptr || node == load->last_node) {
      return false;
    }
    if (gap == slot.pick_gap) {
      pick_anchor = node;
    }
    if (gap == slot.drop_gap) {
      drop_anchor = node;
    }
  }
  return pick_anchor != nullptr && drop_anchor != nullptr;
}

}  // namespace

Node* PickDropPattern::find_first_pick_node(Node::UPtr& node) const {
  Node* head_node = node.get();
  while (head_node != nullptr) {
    if (head_node->is_pick()) {
      return head_node;
    }
    head_node = head_node->next.get();
  }
  return nullptr;
}

Node* PickDropPattern::find_last_pick_node(Node::UPtr& node) const {
  Node* head_node = node.get();
  Node* res_node = nullptr;
  while (head_node != nullptr) {
    if (head_node->is_pick()) {
      res_node = head_node;
    }
    head_node = head_node->next.get();
  }
  return res_node;
}

Node* PickDropPattern::find_first_drop_node(Node::UPtr& node) const {
  Node* head_node = node.get();
  while (head_node != nullptr) {
    if (head_node->is_drop()) {
      return head_node;
    }
    head_node = head_node->next.get();
  }
  return nullptr;
}

Node* PickDropPattern::find_last_drop_node(Node::UPtr& node) const {
  Node* head_node = node.get();
  Node* res_node = nullptr;
  while (head_node != nullptr) {
    if (head_node->is_drop()) {
      res_node = head_node;
    }
    head_node = head_node->next.get();
  }
  return res_node;
}

Node* PickDropPattern::find_load_first_pick_node(Load* load) const {
  Node* node = load->first_node->next.get();
  while (node != nullptr) {
    if (node->is_pick()) {
      return node;
    }
    node = node->next.get();
  }
  return nullptr;
}

Node* PickDropPattern::find_load_last_pick_node(Load* load) const {
  Node* last_pick_node = nullptr;
  for (Node* node = load->first_node->next.get(); node != nullptr && node != load->last_node;
       node = node->next.get()) {
    if (node->is_pick()) {
      last_pick_node = node;
    }
  }
  return last_pick_node;
}

Node* PickDropPattern::find_load_first_drop_node(Load* load) const {
  Node* node = load->first_node->next.get();
  while (node != nullptr) {
    if (node->is_drop()) {
      return node;
    }
    node = node->next.get();
  }
  return nullptr;
}

Node* PickDropPattern::find_load_last_drop_node(Load* load) const {
  Node* node = load->last_node->prev;
  while (node != nullptr) {
    if (node->is_drop()) {
      return node;
    }
    node = node->prev;
  }
  return nullptr;
}

Node* PickDropPattern::find_chain_anchor(Load* load, const int gap) {
  Node* anchor = load->first_node.get();
  for (int current_gap = 0; current_gap < gap; ++current_gap) {
    anchor = anchor->next.get();
  }
  return anchor;
}

std::vector<Node*> PickDropPattern::collect_chain_anchors(Load* load) {
  std::vector<Node*> anchors;
  anchors.push_back(load->first_node.get());
  for (Node* node = load->first_node->next.get(); node != load->last_node;
       node = node->next.get()) {
    anchors.push_back(node);
  }
  return anchors;
}

std::vector<InsertSlot> PickDropPattern::enumerate_chain_gap_slots(Load* load) {
  int node_count = 0;
  for (const Node* node = load->first_node->next.get(); node != load->last_node;
       node = node->next.get()) {
    ++node_count;
  }
  std::vector<InsertSlot> slots;
  slots.reserve(static_cast<std::size_t>(node_count + 1) * (node_count + 2) / 2);
  for (int pick_gap = 0; pick_gap <= node_count; ++pick_gap) {
    for (int drop_gap = node_count; drop_gap >= pick_gap; --drop_gap) {
      slots.push_back(InsertSlot{.pick_gap = pick_gap, .drop_gap = drop_gap});
    }
  }
  return slots;
}

std::vector<Activity*> PickDropPattern::insert_segment_at_chain_gaps(
    Load* load, const Segment* segment, const InsertSlot& slot, const LoadUnloadPolicyType policy) {
  Node* pick_anchor = nullptr;
  Node* drop_anchor = nullptr;
  if (!resolve_chain_gap_anchors(load, slot, pick_anchor, drop_anchor)) {
    return {};
  }
  Node* pick_cursor = pick_anchor;
  Node* pick_successor = pick_cursor->next.get();

  std::vector<Activity*> inserted;
  inserted.reserve(static_cast<std::size_t>(segment->order_count) * 2);
  std::vector<std::pair<Activity::UPtr, Activity::UPtr>> activities;
  activities.reserve(static_cast<std::size_t>(segment->order_count));
  for (const Order* order : segment->orders) {
    auto [pick_activity, drop_activity] = ActivityFactory::create_pair_activity(order);
    inserted.push_back(pick_activity.get());
    inserted.push_back(drop_activity.get());
    activities.emplace_back(std::move(pick_activity), std::move(drop_activity));
  }

  bool drop_cursor_follows_pick = slot.pick_gap == slot.drop_gap;
  const bool fifo = policy == LoadUnloadPolicyType::kFifo;
  for (int i = 0; i < segment->order_count; ++i) {
    if (pick_cursor == drop_anchor) {
      drop_cursor_follows_pick = true;
    }
    const int pick_order_ind = fifo ? i : segment->order_count - 1 - i;
    const Order* pick_order = segment->orders[pick_order_ind];
    Activity::UPtr& pick_activity = activities[pick_order_ind].first;
    if (pick_cursor->is_pick() && pick_cursor->loc == pick_order->pick_loc) {
      pick_cursor->add_back_activity(std::move(pick_activity));
    } else if (pick_successor->is_pick() && pick_successor->loc == pick_order->pick_loc) {
      pick_successor->add_back_activity(std::move(pick_activity));
      pick_cursor = pick_successor;
      pick_successor = pick_cursor->next.get();
    } else {
      auto pick_node = NodeFactory::create_pick_node(pick_order, std::move(pick_activity));
      Node* new_pick_node = pick_node.get();
      NodeOps::attach_chain_after(pick_cursor, std::move(pick_node));
      pick_cursor = new_pick_node;
      pick_successor = pick_cursor->next.get();
    }
  }
  if (pick_cursor == drop_anchor) {
    drop_cursor_follows_pick = true;
  }

  Node* drop_cursor = drop_cursor_follows_pick ? pick_cursor : drop_anchor;
  Node* drop_successor = drop_cursor->next.get();
  for (int i = 0; i < segment->order_count; ++i) {
    const Order* drop_order = segment->orders[i];
    Activity::UPtr& drop_activity = activities[i].second;
    if (drop_cursor->is_drop() && drop_cursor->loc == drop_order->drop_loc) {
      drop_cursor->add_back_activity(std::move(drop_activity));
    } else if (drop_successor->is_drop() && drop_successor->loc == drop_order->drop_loc) {
      drop_successor->add_back_activity(std::move(drop_activity));
      drop_cursor = drop_successor;
      drop_successor = drop_cursor->next.get();
    } else {
      auto drop_node = NodeFactory::create_drop_node(drop_order, std::move(drop_activity));
      Node* new_drop_node = drop_node.get();
      NodeOps::attach_chain_after(drop_cursor, std::move(drop_node));
      drop_cursor = new_drop_node;
      drop_successor = drop_cursor->next.get();
    }
  }
  return inserted;
}

std::vector<std::int64_t> PickDropPattern::estimate_chain_gap_delta_dists(
    Load* load, const Segment* segment, const std::vector<InsertSlot>& slots,
    const LoadUnloadPolicyType policy) {
  const int slot_len = static_cast<int>(slots.size());
  std::vector<std::int64_t> delta_dists(slot_len, 0);
  if (slot_len == 0) {
    return delta_dists;
  }
  const Location* first_pick_loc;
  const Location* last_pick_loc;
  if (policy == LoadUnloadPolicyType::kFifo) {
    first_pick_loc = segment->orders.front()->pick_loc;
    last_pick_loc = segment->orders.back()->pick_loc;
  } else {
    first_pick_loc = segment->orders.back()->pick_loc;
    last_pick_loc = segment->orders.front()->pick_loc;
  }
  const Location* first_drop_loc = segment->orders.front()->drop_loc;
  const Location* last_drop_loc = segment->orders.back()->drop_loc;
  const std::vector<Node*> anchors = collect_chain_anchors(load);
  const DistMatrix& dist_matrix = *load->vehicle->get_dist_matrix();
  for (int u = 0; u < slot_len; ++u) {
    const Node* pick_anchor = anchors[slots[u].pick_gap];
    const Node* drop_anchor = anchors[slots[u].drop_gap];
    if (pick_anchor == drop_anchor) {
      delta_dists[u] = PickDropPattern::connection_delta_dist(dist_matrix, pick_anchor,
                                                              first_pick_loc, last_drop_loc) +
                       dist_matrix.get_dist(last_pick_loc->ind, first_drop_loc->ind);
    } else {
      delta_dists[u] += PickDropPattern::connection_delta_dist(dist_matrix, pick_anchor,
                                                               first_pick_loc, last_pick_loc);
      delta_dists[u] += PickDropPattern::connection_delta_dist(dist_matrix, drop_anchor,
                                                               first_drop_loc, last_drop_loc);
    }
  }
  return delta_dists;
}

std::int64_t PickDropPattern::connection_delta_dist(const DistMatrix& dist_matrix,
                                                    const Node* anchor, const Location* first_loc,
                                                    const Location* last_loc) {
  const Node* successor = anchor->next.get();
  return dist_matrix.get_dist(anchor->loc->ind, first_loc->ind) +
         dist_matrix.get_dist(last_loc->ind, successor->loc->ind) -
         dist_matrix.get_dist(anchor->loc->ind, successor->loc->ind);
}
