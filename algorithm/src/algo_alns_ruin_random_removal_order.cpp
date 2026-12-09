/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_random_removal_order.h"

#include <format>
#include <utility>
#include <vector>

#include "algo_alns_ruin_common.h"
#include "algo_alns_ruin_shaw_removal.h"

// ====== implement of AlnsRuinRandomRemovalOrder ======
AlnsRuinRandomRemovalOrder::AlnsRuinRandomRemovalOrder(
    const SolverContext* _context, const OrderRelationshipGraph* _order_relationship_graph,
    const AlnsRuinRandomRemovalOrderParam& _parameter)
    : AlnsRuinOperator(AlnsRuinOperatorCode::RuinRandomRemovalOrder, _context,
                       _order_relationship_graph),
      parameter(_parameter) {
  this->random = std::make_unique<RandomUtils>(this->parameter.seed);

  validate_ruin_rate(this->code, this->parameter.min_rate, this->parameter.max_rate);
  this->parameter.shaw.validate(this->code);
}

std::string AlnsRuinRandomRemovalOrder::format_parameters() const {
  return std::format(
      "{}, {}",
      format_ruin_rate(this->parameter.seed, this->parameter.min_rate, this->parameter.max_rate),
      this->parameter.shaw.format_parameters());
}

std::unordered_map<int, AlnsRuinLoadActivity::UPtr> AlnsRuinRandomRemovalOrder::execute(
    Solution* sol) {
  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> select_order_res;
  // 遍历解中所有的activity, 收集每个订单的提货activity: (所属load索引, pick activity)
  std::vector<std::pair<int, Activity*>> pick_activities = collect_pick_activities(sol);
  // 没有要处理的订单
  const int order_count = static_cast<int>(pick_activities.size());
  if (order_count == 0) {
    return select_order_res;
  }
  // 随机确定要移除的订单数
  const int select_order_count = sample_ruin_count(order_count, this->parameter.min_rate,
                                                   this->parameter.max_rate, *this->random);
  // 随机打乱后取前 select_order_count 个订单, 按所属load归集待移除的activity
  this->random->shuffle(pick_activities);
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
                        this->order_relationship_graph, *this->random, select_order_res);
  }

  return select_order_res;
}
