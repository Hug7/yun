/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern.h"

#include <memory>

#include "hc_load_unload_policy.h"
#include "pdm_node.h"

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
  Node* node = load->first_node->next.get();
  Node* prev_node = nullptr;
  if (node->is_pick()) {
    prev_node = node;
  }
  while (node != nullptr) {
    if (node->is_drop()) {
      return prev_node;
    }
    prev_node = node;
    node = node->next.get();
  }
  return nullptr;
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

std::vector<const Node*> PickDropPattern::collect_pick_anchors(Load* load) {
  const int pick_node_count = load->get_pick_node_count();
  std::vector<const Node*> anchors(static_cast<std::size_t>(pick_node_count) + 1, nullptr);
  const Node* node = load->first_node.get();
  for (const Node*& anchor : anchors) {
    anchor = node;
    node = node->next.get();
  }
  return anchors;
}

std::vector<const Node*> PickDropPattern::collect_drop_anchors(Load* load) {
  const int drop_node_count = load->get_drop_node_count();
  std::vector<const Node*> anchors(static_cast<std::size_t>(drop_node_count) + 1, nullptr);
  const Node* node = load->last_node->prev;
  for (const Node*& anchor : anchors) {
    anchor = node;
    node = node->prev;
  }
  return anchors;
}

std::int64_t PickDropPattern::connection_delta_dist(const DistMatrix& dist_matrix,
                                                    const Node* anchor, const Location* first_loc,
                                                    const Location* last_loc) {
  const Node* successor = anchor->next.get();
  return dist_matrix.get_dist(anchor->loc->ind, first_loc->ind) +
         dist_matrix.get_dist(last_loc->ind, successor->loc->ind) -
         dist_matrix.get_dist(anchor->loc->ind, successor->loc->ind);
}
