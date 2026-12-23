/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_pd_mpsd.h"

// ====== implement of Load MPSD ======
LoadMPSD::~LoadMPSD() = default;

int LoadMPSD::get_pick_node_count() { return this->get_pick_node_count_mp(); }

int LoadMPSD::get_drop_node_count() { return this->get_drop_node_count_md(); }

const std::vector<std::int64_t>& LoadMPSD::get_peak_load_dims() const {
  return this->get_peak_load_dims_mp();
}

const std::vector<std::int64_t>& LoadMPSD::get_total_load_dims() const {
  (void)this->get_peak_load_dims_mp();
  return this->route_profile->total_load_dims;
}

LabelsetValueBitset* LoadMPSD::get_pick_loc_labelset_value_bitset() {
  return this->get_pick_loc_labelset_value_bitset_mp();
}

LabelsetValueBitset* LoadMPSD::get_drop_loc_labelset_value_bitset() {
  return this->get_drop_loc_labelset_value_bitset_sd();
}

LabelsetValueBitset* LoadMPSD::get_order_labelset_value_bitset() {
  return this->get_order_labelset_value_bitset_mp();
}

void LoadMPSD::fill_orders(std::vector<const Order*>& orders) {
  orders.clear();
  if (!this->last_node->prev->is_drop()) {
    return;
  }
  auto tail_activity = this->last_node->prev->last;
  while (tail_activity != nullptr) {
    orders.push_back(tail_activity->order);
    tail_activity = tail_activity->prev;
  }
}

std::vector<Activity*> LoadMPSD::get_pick_activities() {
  if (this->last_node->prev->activity_type != ActivityType::kDrop) {
    return {};
  }
  std::vector<Activity*> pick_activities;
  auto* tail_activity = this->last_node->prev->last;
  while (tail_activity != nullptr) {
    pick_activities.push_back(tail_activity->related);
    tail_activity = tail_activity->prev;
  }
  return pick_activities;
}

int LoadMPSD::get_order_count() const {
  if (this->last_node->prev->activity_type != ActivityType::kDrop) {
    return 0;
  }
  return this->last_node->prev->get_activity_count();
}

int LoadMPSD::get_activity_count() const {
  if (this->last_node->prev->activity_type != ActivityType::kDrop) {
    return 0;
  }
  return this->last_node->prev->get_activity_count() * 2;
}

bool LoadMPSD::more_pick_nodes() const { return true; }

bool LoadMPSD::more_drop_nodes() const { return false; }
