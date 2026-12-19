/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_pd_mpmd.h"

// ====== implement of Load MPMD ======
LoadMPMD::~LoadMPMD() = default;

int LoadMPMD::get_pick_node_count() { return this->get_pick_node_count_mp(); }

int LoadMPMD::get_drop_node_count() { return this->get_drop_node_count_md(); }

const std::vector<std::int64_t>& LoadMPMD::get_peak_load_dims() const {
  return this->get_peak_load_dims_mp();
}

const std::vector<std::int64_t>& LoadMPMD::get_total_load_dims() const {
  (void)this->get_peak_load_dims_mp();
  return this->route_profile->total_load_dims;
}

LabelsetValueBitset* LoadMPMD::get_pick_loc_labelset_value_bitset() {
  return this->get_pick_loc_labelset_value_bitset_mp();
}

LabelsetValueBitset* LoadMPMD::get_drop_loc_labelset_value_bitset() {
  return this->get_drop_loc_labelset_value_bitset_md();
}

LabelsetValueBitset* LoadMPMD::get_order_labelset_value_bitset() {
  return this->get_order_labelset_value_bitset_mp();
}

void LoadMPMD::fill_orders(std::vector<const Order*>& orders, const OrderFillMode mode) {
  orders.clear();
  if (mode == OrderFillMode::kFast) {
    if (this->first_node->next->activity_type != ActivityType::kPick) {
      return;
    }
    auto tail_activity = this->first_node->next->last;
    while (tail_activity != nullptr) {
      orders.push_back(tail_activity->order);
      tail_activity = tail_activity->prev;
    }
  } else if (mode == OrderFillMode::kStandard) {
    for (const Node* node = this->first_node->next.get(); node != nullptr;
         node = node->next.get()) {
      if (node->is_pick()) {
        continue;
      }
      for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
        orders.push_back(activity->order);
      }
    }
  } else {
    throw std::invalid_argument("the OrderFillMode is not supported");
  }
}

std::vector<Activity*> LoadMPMD::get_pick_activities() {
  std::vector<Activity*> pick_activities;
  for (const Node* node = this->first_node->next.get(); node != nullptr; node = node->next.get()) {
    if (!node->is_pick()) {
      break;
    }
    for (Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      pick_activities.push_back(activity);
    }
  }
  return pick_activities;
}

int LoadMPMD::get_order_count() const {
  int order_count = 0;
  for (const Node* node = this->first_node->next.get(); node != nullptr; node = node->next.get()) {
    if (!node->is_pick()) {
      break;
    }
    for (Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      ++order_count;
    }
  }
  return order_count;
}

int LoadMPMD::get_activity_count() const { return this->get_order_count() * 2; }

bool LoadMPMD::more_pick_nodes() const {
  int pick_node_count = 0;
  int drop_node_count = 0;
  for (const Node* node = this->first_node->next.get(); node != nullptr; node = node->next.get()) {
    if (node->is_pick()) {
      ++pick_node_count;
    } else if (node->is_drop()) {
      ++drop_node_count;
    }
  }
  return pick_node_count > drop_node_count;
}

bool LoadMPMD::more_drop_nodes() const { return !this->more_pick_nodes(); }
