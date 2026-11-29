/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_related_load_removal.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "pdm_activity.h"
#include "pdm_order.h"

// ====== implement of AlnsRuinRelatedLoadRemoval ======
AlnsRuinRelatedLoadRemoval::AlnsRuinRelatedLoadRemoval(
    const SolverContext* _context, const OrderRelationshipGraph* _order_relationship_graph,
    const AlnsRuinRelatedLoadRemovalParam& _parameter)
    : AlnsRuinOperator(AlnsRuinOperatorCode::RuinRelatedLoadRemoval, _context),
      parameter(_parameter),
      order_relationship_graph(_order_relationship_graph) {
  this->select_random = std::make_unique<RandomUtils>(this->parameter.select_load_random_seed);

  // 校验参数
  if (this->parameter.select_order_extra_min_rate < 0.0 ||
      this->parameter.select_order_extra_min_rate > 1.0) {
    throw std::invalid_argument(this->code +
                                ": `select_order_extra_min_rate` must be in [0, 1], got " +
                                std::to_string(this->parameter.select_order_extra_min_rate));
  }

  if (this->parameter.select_order_extra_max_rate < 0.0 ||
      this->parameter.select_order_extra_max_rate > 1.0) {
    throw std::invalid_argument(this->code +
                                ": `select_order_extra_max_rate` must be in [0, 1], got " +
                                std::to_string(this->parameter.select_order_extra_max_rate));
  }

  if (this->parameter.select_order_extra_min_rate > this->parameter.select_order_extra_max_rate) {
    throw std::invalid_argument(this->code + ": `select_order_extra_min_rate` (" +
                                std::to_string(this->parameter.select_order_extra_min_rate) +
                                ") must not exceed select_order_extra_max_rate (" +
                                std::to_string(this->parameter.select_order_extra_max_rate) + ")");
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

std::string AlnsRuinRelatedLoadRemoval::format_parameters() const {
  return std::format(
      "select_load_random_seed={}, select_order_extra_min_rate={}, "
      "select_order_extra_max_rate={}, select_order_noise_exponent={}, "
      "select_order_spatial_weight={}, select_order_time_weight={}",
      this->parameter.select_load_random_seed, this->parameter.select_order_extra_min_rate,
      this->parameter.select_order_extra_max_rate, this->parameter.select_order_noise_exponent,
      this->parameter.select_order_spatial_weight, this->parameter.select_order_time_weight);
}

std::unordered_map<int, AlnsRuinLoadActivity::UPtr> AlnsRuinRelatedLoadRemoval::execute(
    Solution* sol) {
  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> select_order_res;
  const int load_count = static_cast<int>(sol->loads.size());
  if (load_count == 0) {
    return select_order_res;
  }
  // 遍历解中所有的activity, 收集每个订单的提货activity: (所属load索引, pick activity)
  std::vector<std::pair<int, Activity*>> pick_activities;
  // 与 pick_activities 同序的订单, 供相近度按局部下标取订单
  std::vector<const Order*> order_of_pick;
  // 每个 load 的提货activity在 pick_activities 中的区间 [begin, end)
  std::vector<int> load_begin(static_cast<std::size_t>(load_count), 0);
  std::vector<int> load_end(static_cast<std::size_t>(load_count), 0);
  pick_activities.reserve(sol->orders_view.size());
  order_of_pick.reserve(sol->orders_view.size());
  for (int load_ind = 0; load_ind < load_count; ++load_ind) {
    load_begin[static_cast<std::size_t>(load_ind)] = static_cast<int>(pick_activities.size());
    for (const auto& activity : sol->loads[load_ind]->get_pick_activities()) {
      pick_activities.emplace_back(load_ind, activity);
      order_of_pick.emplace_back(activity->order);
    }
    load_end[static_cast<std::size_t>(load_ind)] = static_cast<int>(pick_activities.size());
  }
  const int order_count = static_cast<int>(pick_activities.size());
  if (order_count == 0) {
    return select_order_res;
  }
  // 种子 load 只从有订单的 load 中抽取
  std::vector<int> seed_load_candidates;
  for (int load_ind = 0; load_ind < load_count; ++load_ind) {
    if (load_begin[static_cast<std::size_t>(load_ind)] <
        load_end[static_cast<std::size_t>(load_ind)]) {
      seed_load_candidates.push_back(load_ind);
    }
  }
  const int seed_load_ind = seed_load_candidates[static_cast<std::size_t>(
      this->select_random->random_int(0, static_cast<int>(seed_load_candidates.size()) - 1))];
  // 种子 load 的全部订单作为扩展的初始集合
  std::vector<int> seed_orders;
  seed_orders.reserve(
      static_cast<std::size_t>(load_end[static_cast<std::size_t>(seed_load_ind)] -
                               load_begin[static_cast<std::size_t>(seed_load_ind)]));
  for (int local_ind = load_begin[static_cast<std::size_t>(seed_load_ind)];
       local_ind < load_end[static_cast<std::size_t>(seed_load_ind)]; ++local_ind) {
    seed_orders.push_back(local_ind);
  }
  // 扩展量按已分配订单数的比例缩放
  const int extra_order_count = std::max(
      1, this->select_random->random_int(order_count, this->parameter.select_order_extra_min_rate,
                                         this->parameter.select_order_extra_max_rate));
  const int target_order_count = static_cast<int>(seed_orders.size()) + extra_order_count;
  const std::vector<int> selected_orders = select_related_removal_order_indices(
      order_count, make_shaw_order_distance_func(this->order_relationship_graph, order_of_pick),
      seed_orders, target_order_count, this->parameter.select_order_spatial_weight,
      this->parameter.select_order_time_weight, this->parameter.select_order_noise_exponent,
      *this->select_random);
  // 按所属load归集待移除的activity, 提卸成对移除
  for (const int local_ind : selected_orders) {
    const auto [load_ind, pick_activity] = pick_activities[static_cast<std::size_t>(local_ind)];
    if (load_ind == seed_load_ind) {
      // 种子 load 整条移除, 由下面的空 activities 表达
      continue;
    }
    auto& load_activities = select_order_res[load_ind];
    if (load_activities == nullptr) {
      load_activities = std::make_unique<AlnsRuinLoadActivity>(load_ind);
    }
    load_activities->activities.emplace_back(pick_activity);
    load_activities->activities.emplace_back(pick_activity->related);
  }
  // activities 为空: call() 整条移除种子 load
  select_order_res[seed_load_ind] = std::make_unique<AlnsRuinLoadActivity>(seed_load_ind);

  return select_order_res;
}
