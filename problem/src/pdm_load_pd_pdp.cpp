/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_pd_pdp.h"

#include <algorithm>
#include <cstddef>

// ====== implement of Load PDP ======
LoadPDP::~LoadPDP() = default;

int LoadPDP::get_pick_node_count() {
  LoadRouteProfile& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kPickNodeCount)) {
    return profile.pick_node_count;
  }
  int pick_node_count = 0;
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (node->is_pick()) {
      ++pick_node_count;
    }
  }
  profile.pick_node_count = pick_node_count;
  return pick_node_count;
}

int LoadPDP::get_drop_node_count() {
  LoadRouteProfile& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kDropNodeCount)) {
    return profile.drop_node_count;
  }
  int drop_node_count = 0;
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (node->is_drop()) {
      ++drop_node_count;
    }
  }
  profile.drop_node_count = drop_node_count;
  return drop_node_count;
}

const std::vector<std::int64_t>& LoadPDP::get_peak_load_dims() const {
  std::vector<std::int64_t>& peak_load_dims = this->route_profile->peak_load_dims;
  if (this->route_profile->get_set_dirty_mark(LoadRouteProfileField::kPeakLoadDims)) {
    return peak_load_dims;
  }
  std::ranges::fill(peak_load_dims, 0L);
  std::vector<std::int64_t> current_load_dims(peak_load_dims.size(), 0);
  const std::size_t dim_size = peak_load_dims.size();
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (!node->is_pick() && !node->is_drop()) {
      continue;
    }
    const std::int64_t sign = node->is_pick() ? 1 : -1;
    for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      for (std::size_t u = 0; u < dim_size; ++u) {
        current_load_dims[u] += sign * activity->order->dim_vals[u];
      }
    }
    for (std::size_t u = 0; u < dim_size; ++u) {
      peak_load_dims[u] = std::max(peak_load_dims[u], current_load_dims[u]);
    }
  }
  return peak_load_dims;
}

const std::vector<std::int64_t>& LoadPDP::get_total_load_dims() const {
  (void)this->get_peak_load_dims();
  return this->route_profile->total_load_dims;
}

LabelsetValueBitset* LoadPDP::get_pick_loc_labelset_value_bitset() {
  LoadRouteProfile& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kPickLocLabelsetValueBitset)) {
    return &profile.pick_loc_labelset_value_bitset;
  }
  profile.pick_loc_labelset_value_bitset.clear_bitsets();
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (node->is_pick()) {
      profile.pick_loc_labelset_value_bitset.merge(*node->loc->labelset_value_bitset);
    }
  }
  return &profile.pick_loc_labelset_value_bitset;
}

LabelsetValueBitset* LoadPDP::get_drop_loc_labelset_value_bitset() {
  LoadRouteProfile& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kDropLocLabelsetValueBitset)) {
    return &profile.drop_loc_labelset_value_bitset;
  }
  profile.drop_loc_labelset_value_bitset.clear_bitsets();
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (node->is_drop()) {
      profile.drop_loc_labelset_value_bitset.merge(*node->loc->labelset_value_bitset);
    }
  }
  return &profile.drop_loc_labelset_value_bitset;
}

LabelsetValueBitset* LoadPDP::get_order_labelset_value_bitset() {
  LoadRouteProfile& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kOrderLabelsetValueBitset)) {
    return &profile.order_labelset_value_bitset;
  }
  profile.order_labelset_value_bitset.clear_bitsets();
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (!node->is_pick()) {
      continue;
    }
    for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      profile.order_labelset_value_bitset.merge(*activity->order->labelset_value_bitset);
    }
  }
  return &profile.order_labelset_value_bitset;
}

void LoadPDP::fill_orders(std::vector<const Order*>& orders) {
  orders.clear();
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (!node->is_pick()) {
      continue;
    }
    for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      orders.push_back(activity->order);
    }
  }
}

std::vector<Activity*> LoadPDP::get_pick_activities() {
  std::vector<Activity*> pick_activities;
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (!node->is_pick()) {
      continue;
    }
    for (Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      pick_activities.push_back(activity);
    }
  }
  return pick_activities;
}

int LoadPDP::get_order_count() const {
  int order_count = 0;
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (!node->is_pick()) {
      continue;
    }
    for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      ++order_count;
    }
  }
  return order_count;
}

int LoadPDP::get_activity_count() const { return this->get_order_count() * 2; }

bool LoadPDP::more_pick_nodes() const {
  int pick_node_count = 0;
  int drop_node_count = 0;
  for (const Node* node = this->first_node->next.get(); node != this->last_node;
       node = node->next.get()) {
    if (node->is_pick()) {
      ++pick_node_count;
    } else if (node->is_drop()) {
      ++drop_node_count;
    }
  }
  return pick_node_count > drop_node_count;
}

bool LoadPDP::more_drop_nodes() const { return !this->more_pick_nodes(); }
