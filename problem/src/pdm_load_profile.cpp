/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_profile.h"

// ====== implement of LoadAttrBase ======
LoadRouteProfile::LoadRouteProfile(const Scenario* scenario)
    : dirty_marks(static_cast<size_t>(LoadRouteProfileField::FIELDS_COUNT)),
      peak_load_dims(scenario->dim_manager->empty_dim_values()),
      total_load_dims(scenario->dim_manager->empty_dim_values()),
      pick_loc_labelset_value_bitset(scenario->label_manager->location_labelset.get()),
      drop_loc_labelset_value_bitset(scenario->label_manager->location_labelset.get()),
      order_labelset_value_bitset(scenario->label_manager->order_labelset.get()),
      available_vehicle_bitset(scenario->carrier_manager->empty_vehicle_bitset()),
      pick_node_count(0),
      drop_node_count(0),
      total_travel_dist(0),
      total_travel_time(0) {}

LoadRouteProfile::LoadRouteProfile(const LoadRouteProfile::UPtr& other)
    : dirty_marks(other->dirty_marks),
      peak_load_dims(other->peak_load_dims),
      total_load_dims(other->total_load_dims),
      pick_loc_labelset_value_bitset(other->pick_loc_labelset_value_bitset),
      drop_loc_labelset_value_bitset(other->drop_loc_labelset_value_bitset),
      order_labelset_value_bitset(other->order_labelset_value_bitset),
      available_vehicle_bitset(other->available_vehicle_bitset),
      pick_node_count(other->pick_node_count),
      drop_node_count(other->drop_node_count),
      total_travel_dist(other->total_travel_dist),
      total_travel_time(other->total_travel_time) {}

bool LoadRouteProfile::get_set_dirty_mark(LoadRouteProfileField field) {
  const int field_ind = static_cast<int>(field);
  if (this->dirty_marks.test(field_ind)) {
    return true;
  }
  this->dirty_marks.set(field_ind);
  return false;
}

bool LoadRouteProfile::get_dirty_mark(LoadRouteProfileField field) const {
  const int field_ind = static_cast<int>(field);
  return this->dirty_marks.test(field_ind);
}

void LoadRouteProfile::set_dirty_mark(LoadRouteProfileField field) {
  const int field_ind = static_cast<int>(field);
  this->dirty_marks.set(field_ind);
}

void LoadRouteProfile::reset_dirty_marks() { this->dirty_marks.clear_all(); }

void LoadRouteProfile::reset_dirty_mark(LoadRouteProfileField field) {
  const int field_ind = static_cast<int>(field);
  this->dirty_marks.clear(field_ind);
}

// ====== implement of LoadConstraintProfile ======
LoadConstrProfile::LoadConstrProfile(const UPtr& other)
    : total_hard_penalty(other->total_hard_penalty),
      total_soft_penalty(other->total_soft_penalty),
      total_cost(other->total_cost),
      obj_val(other->obj_val),
      infeasible(other->infeasible),
      hard_constr_scores(other->hard_constr_scores),
      soft_constr_scores(other->soft_constr_scores),
      cost_constr_scores(other->cost_constr_scores) {}

void LoadConstrProfile::reset() {
  this->total_hard_penalty = 0;
  this->total_soft_penalty = 0;
  this->total_cost = 0;
  this->infeasible = false;
  this->hard_constr_scores.clear();
  this->soft_constr_scores.clear();
  this->cost_constr_scores.clear();
}

void LoadConstrProfile::update_obj_val() {
  this->obj_val = this->total_hard_penalty + this->total_soft_penalty + this->total_cost;
}

bool LoadConstrProfile::dominate(const LoadConstrProfile::UPtr& other) const {
  if (this->infeasible ^ other->infeasible) {
    return other->infeasible;
  } else {
    return this->obj_val < other->obj_val;
  }
}
