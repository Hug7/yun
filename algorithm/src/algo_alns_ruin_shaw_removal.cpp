/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_shaw_removal.h"

#include <format>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

#include "algo_alns_ruin_related_order.h"
#include "c_random_utils.h"
#include "pdm_activity.h"
#include "pdm_load.h"
#include "pdm_solution.h"

// ====== implement of AlnsRuinShawRemovalParam ======
bool AlnsRuinShawRemovalParam::enabled() const { return this->max_rate > 0.0; }

void AlnsRuinShawRemovalParam::validate(const std::string& operator_code) const {
  if (this->min_rate < 0.0 || this->min_rate > 1.0) {
    throw std::invalid_argument(operator_code + ": `shaw_min_rate` must be in [0, 1], got " +
                                std::to_string(this->min_rate));
  }
  if (this->max_rate < 0.0 || this->max_rate > 1.0) {
    throw std::invalid_argument(operator_code + ": `shaw_max_rate` must be in [0, 1], got " +
                                std::to_string(this->max_rate));
  }
  if (this->min_rate > this->max_rate) {
    throw std::invalid_argument(
        operator_code + ": `shaw_min_rate` (" + std::to_string(this->min_rate) +
        ") must not exceed `shaw_max_rate` (" + std::to_string(this->max_rate) + ")");
  }
  if (this->noise_exponent < 1.0) {
    throw std::invalid_argument(operator_code + ": `shaw_noise_exponent` must be >= 1, got " +
                                std::to_string(this->noise_exponent));
  }
  if (this->spatial_weight < 0.0) {
    throw std::invalid_argument(operator_code + ": `shaw_spatial_weight` must be >= 0, got " +
                                std::to_string(this->spatial_weight));
  }
  if (this->time_weight < 0.0) {
    throw std::invalid_argument(operator_code + ": `shaw_time_weight` must be >= 0, got " +
                                std::to_string(this->time_weight));
  }
  if (this->max_rate > 0.0 && this->spatial_weight == 0.0 && this->time_weight == 0.0) {
    throw std::invalid_argument(operator_code +
                                ": `shaw_spatial_weight` and `shaw_time_weight` "
                                "must not both be 0 when `shaw_max_rate` > 0");
  }
}

std::string AlnsRuinShawRemovalParam::format_parameters() const {
  return std::format(
      "shaw_min_rate={}, shaw_max_rate={}, "
      "shaw_noise_exponent={}, shaw_spatial_weight={}, "
      "shaw_time_weight={}",
      this->min_rate, this->max_rate, this->noise_exponent, this->spatial_weight,
      this->time_weight);
}

// ====== implement of shaw removal helpers ======
std::vector<std::pair<int, Activity*>> collect_pick_activities(const Solution* sol) {
  std::vector<std::pair<int, Activity*>> pick_activities;
  pick_activities.reserve(sol->orders_view.size());
  for (int load_ind = 0; load_ind < static_cast<int>(sol->loads.size()); ++load_ind) {
    for (Activity* pick : sol->loads[static_cast<std::size_t>(load_ind)]->get_pick_activities()) {
      pick_activities.emplace_back(load_ind, pick);
    }
  }
  return pick_activities;
}

std::vector<int> find_pick_indices(const std::vector<std::pair<int, Activity*>>& pick_activities,
                                   const std::vector<Activity*>& picks) {
  const std::unordered_set<Activity*> pick_set(picks.begin(), picks.end());
  std::vector<int> indices;
  for (std::size_t u = 0; u < pick_activities.size(); ++u) {
    if (pick_set.contains(pick_activities[u].second)) {
      indices.push_back(static_cast<int>(u));
    }
  }
  return indices;
}

void append_shaw_removal(const std::vector<std::pair<int, Activity*>>& pick_activities,
                         const std::vector<int>& seed_indices, const AlnsRuinShawRemovalParam& shaw,
                         const OrderRelationshipGraph* graph, RandomUtils& random,
                         std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) {
  if (!shaw.enabled() || pick_activities.empty()) {
    return;
  }
  const int shaw_order_count =
      random.random_int(static_cast<int>(pick_activities.size()), shaw.min_rate, shaw.max_rate);
  const std::vector<int> expanded = select_shaw_removal_indices(
      pick_activities, seed_indices, shaw_order_count, graph, shaw.spatial_weight, shaw.time_weight,
      shaw.noise_exponent, random);
  // 结果中的前 seed_indices.size() 个是种子, 已归集
  for (std::size_t u = seed_indices.size(); u < expanded.size(); ++u) {
    const auto& [load_ind, pick] = pick_activities[static_cast<std::size_t>(expanded[u])];
    auto& load_activities = result[load_ind];
    if (load_activities == nullptr) {
      load_activities = std::make_unique<AlnsRuinLoadActivity>(load_ind);
    }
    load_activities->activities.emplace_back(pick);
    load_activities->activities.emplace_back(pick->related);
  }
}

std::vector<int> select_shaw_removal_indices(
    const std::vector<std::pair<int, Activity*>>& pick_activities,
    const std::vector<int>& seed_indices, const int shaw_order_count,
    const OrderRelationshipGraph* graph, const double spatial_weight, const double time_weight,
    const double noise_exponent, RandomUtils& random) {
  if (shaw_order_count <= 0) {
    return seed_indices;
  }
  // 相近度函数按局部下标访问订单: 下标即 pick_activities 的下标
  std::vector<const Order*> order_of_pick;
  order_of_pick.reserve(pick_activities.size());
  for (const auto& activity : pick_activities | std::views::values) {
    order_of_pick.push_back(activity->order);
  }
  const int target_count = static_cast<int>(seed_indices.size()) + shaw_order_count;
  return select_related_removal_order_indices(
      static_cast<int>(pick_activities.size()), make_shaw_order_distance_func(graph, order_of_pick),
      seed_indices, target_count, spatial_weight, time_weight, noise_exponent, random);
}
