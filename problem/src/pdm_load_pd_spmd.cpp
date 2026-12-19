/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_pd_spmd.h"

// ====== implement of Load SPMD ======
LoadSPMD::~LoadSPMD() = default;

int LoadSPMD::get_pick_node_count() { return this->get_pick_node_count_sp(); }

int LoadSPMD::get_drop_node_count() { return this->get_drop_node_count_md(); }

const std::vector<std::int64_t>& LoadSPMD::get_peak_load_dims() const {
  return this->get_peak_load_dims_sp();
}

const std::vector<std::int64_t>& LoadSPMD::get_total_load_dims() const {
  (void)this->get_peak_load_dims_sp();
  return this->route_profile->total_load_dims;
}

LabelsetValueBitset* LoadSPMD::get_pick_loc_labelset_value_bitset() {
  return this->get_pick_loc_labelset_value_bitset_sp();
}

LabelsetValueBitset* LoadSPMD::get_drop_loc_labelset_value_bitset() {
  return this->get_drop_loc_labelset_value_bitset_md();
}

LabelsetValueBitset* LoadSPMD::get_order_labelset_value_bitset() {
  return this->get_order_labelset_value_bitset_sp();
}

void LoadSPMD::fill_orders(std::vector<const Order*>& orders, const OrderFillMode mode) {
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

std::vector<Activity*> LoadSPMD::get_pick_activities() {
  if (this->first_node->next->activity_type != ActivityType::kPick) {
    return {};
  }
  std::vector<Activity*> pick_activities;
  auto* tail_activity = this->first_node->next->last;
  while (tail_activity != nullptr) {
    pick_activities.push_back(tail_activity);
    tail_activity = tail_activity->prev;
  }
  return pick_activities;
}

int LoadSPMD::get_order_count() const {
  if (this->first_node->next->activity_type != ActivityType::kPick) {
    return 0;
  }
  return this->first_node->next->get_activity_count();
}

int LoadSPMD::get_activity_count() const {
  if (this->first_node->next->activity_type != ActivityType::kPick) {
    return 0;
  }
  return this->first_node->next->get_activity_count() * 2;
}

bool LoadSPMD::more_pick_nodes() const { return false; }

bool LoadSPMD::more_drop_nodes() const { return true; }
