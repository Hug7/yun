/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_random_removal_order.h"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>
#include <vector>

#include "algo_alns_ruin_shaw_removal.h"

// ====== implement of AlnsRuinRandomRemovalOrder ======
AlnsRuinRandomRemovalOrder::AlnsRuinRandomRemovalOrder(
    const SolverContext* _context, const OrderRelationshipGraph* _order_relationship_graph,
    const AlnsRuinRandomRemovalOrderParam& _parameter)
    : AlnsRuinOperator(AlnsRuinOperatorCode::RuinRandomRemovalOrder, _context,
                       _order_relationship_graph),
      parameter(_parameter) {
  this->select_order_random = std::make_unique<RandomUtils>(this->parameter.seed);

  // 校验参数
  if (this->parameter.min_rate < 0.0 || this->parameter.min_rate > 1.0) {
    throw std::invalid_argument(this->code + ": `min_rate` must be in [0, 1], got " +
                                std::to_string(this->parameter.min_rate));
  }

  if (this->parameter.max_rate < 0.0 || this->parameter.max_rate > 1.0) {
    throw std::runtime_error(this->code + ": `max_rate` must be in [0, 1], got " +
                             std::to_string(this->parameter.max_rate));
  }

  if (this->parameter.min_rate > this->parameter.max_rate) {
    throw std::runtime_error(
        this->code + ": `min_rate` (" + std::to_string(this->parameter.min_rate) +
        ") must not exceed max_rate (" + std::to_string(this->parameter.max_rate) + ")");
  }

  this->parameter.shaw.validate(this->code);
}

std::string AlnsRuinRandomRemovalOrder::format_parameters() const {
  return std::format("seed={}, min_rate={}, max_rate={}, {}", this->parameter.seed,
                     this->parameter.min_rate, this->parameter.max_rate,
                     this->parameter.shaw.format_parameters());
}

std::unordered_map<int, AlnsRuinLoadActivity::UPtr> AlnsRuinRandomRemovalOrder::execute(
    Solution* sol) {
  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> select_order_res;
  // 遍历解中所有的activity, 收集每个订单的提货activity: (所属load索引, pick activity)
  std::vector<std::pair<int, Activity*>> pick_activities;
  pick_activities.reserve(sol->orders_view.size());
  const int load_count = static_cast<int>(sol->loads.size());
  for (int load_ind = 0; load_ind < load_count; ++load_ind) {
    for (const auto& activity : sol->loads[load_ind]->get_pick_activities()) {
      pick_activities.emplace_back(load_ind, activity);
    }
  }
  // 没有要处理的订单
  const int order_count = static_cast<int>(pick_activities.size());
  if (order_count == 0) {
    return select_order_res;
  }
  // 随机确定要移除的订单数
  const int select_order_count =
      std::max(1, this->select_order_random->random_int(order_count, this->parameter.min_rate,
                                                        this->parameter.max_rate));
  // 随机打乱后取前 select_order_count 个订单, 按所属load归集待移除的activity
  this->select_order_random->shuffle(pick_activities);
  for (int u = 0; u < select_order_count; ++u) {
    const auto [load_ind, pick_activity] = pick_activities[u];
    auto& load_activities = select_order_res[load_ind];
    if (load_activities == nullptr) {
      load_activities = std::make_unique<AlnsRuinLoadActivity>(load_ind);
    }
    // 提卸成对移除
    load_activities->activities.emplace_back(pick_activity);
    load_activities->activities.emplace_back(pick_activity->related);
  }

  // Shaw 补选: 以自身选出的订单为种子, 从其余订单中补选相近订单
  if (this->parameter.shaw.enabled()) {
    std::vector<int> seed_indices;
    seed_indices.reserve(static_cast<std::size_t>(select_order_count));
    for (int u = 0; u < select_order_count; ++u) {
      seed_indices.push_back(u);
    }
    append_shaw_removal(pick_activities, seed_indices, this->parameter.shaw,
                        this->order_relationship_graph, *this->select_order_random,
                        select_order_res);
  }

  return select_order_res;
}
