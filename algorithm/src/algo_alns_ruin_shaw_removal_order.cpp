/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_shaw_removal_order.h"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>

#include "pdm_activity.h"
#include "pdm_order.h"

// ====== implement of select_shaw_removal_order_indices ======
std::vector<int> select_shaw_removal_order_indices(int order_count,
                                                   const ShawOrderDistanceFunc& order_distance,
                                                   int count, double spatial_weight,
                                                   double time_weight, double noise_exponent,
                                                   RandomUtils& random) {
  if (order_count <= 0 || count <= 0) {
    return {};
  }
  // 随机种子订单
  const int seed_order = random.random_int(0, order_count - 1);
  return select_related_removal_order_indices(order_count, order_distance, {seed_order}, count,
                                              spatial_weight, time_weight, noise_exponent, random);
}

// ====== implement of AlnsRuinShawRemovalOrder ======
AlnsRuinShawRemovalOrder::AlnsRuinShawRemovalOrder(
    const SolverContext* _context, const OrderRelationshipGraph* _order_relationship_graph,
    const AlnsRuinShawRemovalOrderParam& _parameter)
    : AlnsRuinOperator(AlnsRuinOperatorCode::RuinShawRemovalOrder, _context),
      parameter(_parameter),
      order_relationship_graph(_order_relationship_graph) {
  this->select_order_random =
      std::make_unique<RandomUtils>(this->parameter.select_order_random_seed);

  // 校验参数
  if (this->parameter.select_order_min_rate < 0.0 || this->parameter.select_order_min_rate > 1.0) {
    throw std::invalid_argument(this->code + ": `select_order_min_rate` must be in [0, 1], got " +
                                std::to_string(this->parameter.select_order_min_rate));
  }

  if (this->parameter.select_order_max_rate < 0.0 || this->parameter.select_order_max_rate > 1.0) {
    throw std::invalid_argument(this->code + ": `select_order_max_rate` must be in [0, 1], got " +
                                std::to_string(this->parameter.select_order_max_rate));
  }

  if (this->parameter.select_order_min_rate > this->parameter.select_order_max_rate) {
    throw std::invalid_argument(this->code + ": `select_order_min_rate` (" +
                                std::to_string(this->parameter.select_order_min_rate) +
                                ") must not exceed select_order_max_rate (" +
                                std::to_string(this->parameter.select_order_max_rate) + ")");
  }

  if (this->parameter.select_order_noise_exponent < 1.0) {
    throw std::invalid_argument(this->code + ": `select_order_noise_exponent` must be >= 1, got " +
                                std::to_string(this->parameter.select_order_noise_exponent));
  }

  if (this->parameter.select_order_spatial_weight < 0.0 ||
      this->parameter.select_order_time_weight < 0.0) {
    throw std::invalid_argument(
        this->code + ": `select_order_spatial_weight` and `select_order_time_weight` must be >= 0");
  }

  if (this->parameter.select_order_spatial_weight == 0.0 &&
      this->parameter.select_order_time_weight == 0.0) {
    throw std::invalid_argument(
        this->code +
        ": `select_order_spatial_weight` and `select_order_time_weight` must not both be 0");
  }
}

std::string AlnsRuinShawRemovalOrder::format_parameters() const {
  return std::format(
      "select_order_random_seed={}, select_order_min_rate={}, select_order_max_rate={}, "
      "select_order_noise_exponent={}, select_order_spatial_weight={}, "
      "select_order_time_weight={}",
      this->parameter.select_order_random_seed, this->parameter.select_order_min_rate,
      this->parameter.select_order_max_rate, this->parameter.select_order_noise_exponent,
      this->parameter.select_order_spatial_weight, this->parameter.select_order_time_weight);
}

std::unordered_map<int, AlnsRuinLoadActivity::UPtr> AlnsRuinShawRemovalOrder::execute(
    Solution* sol) {
  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> select_order_res;
  // 遍历解中所有的activity, 收集每个订单的提货activity: (所属load索引, pick activity)
  std::vector<std::pair<int, Activity*>> pick_activities;
  // 与 pick_activities 同序的订单, 供相近度按局部下标取订单
  std::vector<const Order*> order_of_pick;
  pick_activities.reserve(sol->orders_view.size());
  order_of_pick.reserve(sol->orders_view.size());
  const int load_count = static_cast<int>(sol->loads.size());
  for (int load_ind = 0; load_ind < load_count; ++load_ind) {
    for (const auto& activity : sol->loads[load_ind]->get_pick_activities()) {
      pick_activities.emplace_back(load_ind, activity);
      order_of_pick.emplace_back(activity->order);
    }
  }
  // 没有要处理的订单
  const int order_count = static_cast<int>(pick_activities.size());
  if (order_count == 0) {
    return select_order_res;
  }
  // 随机确定要移除的订单数
  const int select_order_count = std::max(
      1, this->select_order_random->random_int(order_count, this->parameter.select_order_min_rate,
                                               this->parameter.select_order_max_rate));
  const std::vector<int> selected_orders = select_shaw_removal_order_indices(
      order_count, make_shaw_order_distance_func(this->order_relationship_graph, order_of_pick),
      select_order_count, this->parameter.select_order_spatial_weight,
      this->parameter.select_order_time_weight, this->parameter.select_order_noise_exponent,
      *this->select_order_random);
  // 按所属load归集待移除的activity, 提卸成对移除
  for (const int local_ind : selected_orders) {
    const auto [load_ind, pick_activity] = pick_activities[local_ind];
    auto& load_activities = select_order_res[load_ind];
    if (load_activities == nullptr) {
      load_activities = std::make_unique<AlnsRuinLoadActivity>(load_ind);
    }
    load_activities->activities.emplace_back(pick_activity);
    load_activities->activities.emplace_back(pick_activity->related);
  }

  return select_order_res;
}
