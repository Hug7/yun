/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load.h"

// ====== implement of Load ======
const std::vector<std::int64_t>& Load::get_peak_load_dims_sp() const {
  std::vector<std::int64_t>& peak_load_dims = this->route_profile->peak_load_dims;
  if (this->route_profile->get_set_dirty_mark(LoadRouteProfileField::kPeakLoadDims)) {
    return peak_load_dims;
  }
  std::ranges::fill(peak_load_dims, 0L);
  const size_t dim_size = peak_load_dims.size();
  const Node* head_node = this->first_node->next.get();
  if (head_node->activity_type == ActivityType::kPick) {
    auto tail_activity = head_node->last;
    while (tail_activity != nullptr) {
      auto& cur_load_dims = tail_activity->order->dim_vals;
      for (size_t u = 0; u < dim_size; u++) {
        peak_load_dims[u] += cur_load_dims[u];
      }
      tail_activity = tail_activity->prev;
    }
  }

  return peak_load_dims;
}

const std::vector<std::int64_t>& Load::get_peak_load_dims_sd() const {
  std::vector<std::int64_t>& peak_load_dims = this->route_profile->peak_load_dims;
  if (this->route_profile->get_set_dirty_mark(LoadRouteProfileField::kPeakLoadDims)) {
    return peak_load_dims;
  }
  const size_t dim_size = peak_load_dims.size();
  const Node* tail_node = this->last_node->prev;
  if (tail_node->activity_type == ActivityType::kDrop) {
    auto tail_activity = tail_node->last;
    while (tail_activity != nullptr) {
      auto& cur_load_dims = tail_activity->order->dim_vals;
      for (size_t u = 0; u < dim_size; u++) {
        peak_load_dims[u] += cur_load_dims[u];
      }
      tail_activity = tail_activity->prev;
    }
  }

  return peak_load_dims;
}

const std::vector<std::int64_t>& Load::get_peak_load_dims_mp() const {
  std::vector<std::int64_t>& peak_load_dims = this->route_profile->peak_load_dims;
  if (this->route_profile->get_set_dirty_mark(LoadRouteProfileField::kPeakLoadDims)) {
    return peak_load_dims;
  }
  const size_t dim_size = peak_load_dims.size();
  auto head_node = this->first_node->next.get();
  while (head_node->activity_type == ActivityType::kPick) {
    auto tail_activity = head_node->last;
    while (tail_activity != nullptr) {
      auto& cur_load_dims = tail_activity->order->dim_vals;
      for (size_t u = 0; u < dim_size; u++) {
        peak_load_dims[u] += cur_load_dims[u];
      }
      tail_activity = tail_activity->prev;
    }
    head_node = head_node->next.get();
  }

  return peak_load_dims;
}

int Load::get_pick_node_count_sp() const {
  auto& profile = *this->route_profile.get();
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kPickNodeCount)) {
    return profile.pick_node_count;
  }
  if (this->first_node->next->activity_type == ActivityType::kPick) {
    profile.pick_node_count = 1;
    return 1;
  }
  profile.pick_node_count = 0;
  return 0;
}

int Load::get_pick_node_count_mp() const {
  auto& profile = *this->route_profile.get();
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kPickNodeCount)) {
    return profile.pick_node_count;
  }
  auto head_node = this->first_node->next.get();
  int tmp_pick_node_count = 0;
  while (head_node->activity_type == ActivityType::kPick) {
    head_node = head_node->next.get();
    ++tmp_pick_node_count;
  }
  profile.pick_node_count = tmp_pick_node_count;
  return tmp_pick_node_count;
}

int Load::get_drop_node_count_sd() const {
  auto& profile = *this->route_profile.get();
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kDropNodeCount)) {
    return profile.drop_node_count;
  }
  if (this->last_node->prev->activity_type == ActivityType::kDrop) {
    profile.drop_node_count = 1;
    return 1;
  }
  profile.drop_node_count = 0;
  return 0;
}

int Load::get_drop_node_count_md() const {
  auto& profile = *this->route_profile.get();
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kDropNodeCount)) {
    return profile.drop_node_count;
  }
  int count = 0;
  for (const Node* node = this->last_node->prev; node != nullptr; node = node->prev) {
    if (node->is_pick()) {
      break;
    }
    ++count;
  }
  profile.drop_node_count = count;
  return count;
}

LabelsetValueBitset* Load::get_pick_loc_labelset_value_bitset_sp() const {
  auto& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kPickLocLabelsetValueBitset)) {
    return &profile.pick_loc_labelset_value_bitset;
  }
  profile.pick_loc_labelset_value_bitset.clear_bitsets();
  Node* head_node = this->first_node->next.get();
  if (head_node->activity_type == ActivityType::kPick) {
    profile.pick_loc_labelset_value_bitset.merge(*head_node->loc->labelset_value_bitset);
  }
  return &profile.pick_loc_labelset_value_bitset;
}

LabelsetValueBitset* Load::get_pick_loc_labelset_value_bitset_mp() const {
  auto& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kPickLocLabelsetValueBitset)) {
    return &profile.pick_loc_labelset_value_bitset;
  }
  profile.pick_loc_labelset_value_bitset.clear_bitsets();
  for (const Node* node = this->first_node->next.get(); node != nullptr; node = node->next.get()) {
    if (node->is_drop()) {
      break;
    }
    profile.pick_loc_labelset_value_bitset.merge(*node->loc->labelset_value_bitset);
  }
  return &profile.pick_loc_labelset_value_bitset;
}

LabelsetValueBitset* Load::get_drop_loc_labelset_value_bitset_sd() const {
  auto& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kDropLocLabelsetValueBitset)) {
    return &this->route_profile->drop_loc_labelset_value_bitset;
  }
  profile.drop_loc_labelset_value_bitset.clear_bitsets();
  Node* tail_node = this->last_node->prev;
  if (tail_node->activity_type == ActivityType::kDrop) {
    profile.drop_loc_labelset_value_bitset.merge(*tail_node->loc->labelset_value_bitset);
  }
  return &profile.drop_loc_labelset_value_bitset;
}

LabelsetValueBitset* Load::get_drop_loc_labelset_value_bitset_md() const {
  auto& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kDropLocLabelsetValueBitset)) {
    return &profile.drop_loc_labelset_value_bitset;
  }
  profile.drop_loc_labelset_value_bitset.clear_bitsets();
  for (const Node* node = this->last_node->prev; node != nullptr; node = node->prev) {
    if (node->is_pick()) {
      break;
    }
    profile.drop_loc_labelset_value_bitset.merge(*node->loc->labelset_value_bitset);
  }
  return &profile.drop_loc_labelset_value_bitset;
}

LabelsetValueBitset* Load::get_order_labelset_value_bitset_sp() const {
  auto& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kOrderLabelsetValueBitset)) {
    return &profile.order_labelset_value_bitset;
  }
  profile.order_labelset_value_bitset.clear_bitsets();
  Node* head_node = this->first_node->next.get();
  if (head_node->activity_type == ActivityType::kPick) {
    auto tail_activity = head_node->last;
    while (tail_activity != nullptr) {
      profile.order_labelset_value_bitset.merge(*tail_activity->order->labelset_value_bitset);
      tail_activity = tail_activity->prev;
    }
  }
  return &profile.order_labelset_value_bitset;
}

LabelsetValueBitset* Load::get_order_labelset_value_bitset_sd() const {
  auto& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kOrderLabelsetValueBitset)) {
    return &profile.order_labelset_value_bitset;
  }
  profile.order_labelset_value_bitset.clear_bitsets();
  Node* tail_node = this->last_node->prev;
  if (tail_node->activity_type == ActivityType::kDrop) {
    auto tail_activity = tail_node->last;
    while (tail_activity != nullptr) {
      profile.order_labelset_value_bitset.merge(*tail_activity->order->labelset_value_bitset);
      tail_activity = tail_activity->prev;
    }
    tail_node = tail_node->prev;
  }
  return &profile.order_labelset_value_bitset;
}

LabelsetValueBitset* Load::get_order_labelset_value_bitset_mp() const {
  auto& profile = *this->route_profile;
  if (profile.get_set_dirty_mark(LoadRouteProfileField::kOrderLabelsetValueBitset)) {
    return &profile.order_labelset_value_bitset;
  }
  profile.order_labelset_value_bitset.clear_bitsets();
  for (const Node* node = this->first_node->next.get(); node != nullptr; node = node->next.get()) {
    if (!node->is_pick()) {
      break;
    }
    for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
      profile.order_labelset_value_bitset.merge(*activity->order->labelset_value_bitset);
    }
  }
  return &profile.order_labelset_value_bitset;
}

std::vector<const Order*> Load::get_orders(const OrderFillMode mode) {
  std::vector<const Order*> res;
  this->fill_orders(res, mode);
  return res;
}
