/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_random_removal_load.h"

#include <format>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "algo_alns_ruin_common.h"

// ====== implement of AlnsRuinRandomRemovalLoad ======
AlnsRuinRandomRemovalLoad::AlnsRuinRandomRemovalLoad(
    const SolverContext* _context, const OrderRelationshipGraph* _order_relationship_graph,
    const AlnsRuinRandomRemovalLoadParam& _parameter)
    : AlnsRuinOperator(AlnsRuinOperatorCode::RuinRandomRemovalLoad, _context,
                       _order_relationship_graph),
      parameter(_parameter) {
  this->random = std::make_unique<RandomUtils>(this->parameter.seed);

  validate_ruin_rate(this->code, this->parameter.min_rate, this->parameter.max_rate);
  this->parameter.shaw.validate(this->code);
}

std::string AlnsRuinRandomRemovalLoad::format_parameters() const {
  return std::format(
      "{}, {}",
      format_ruin_rate(this->parameter.seed, this->parameter.min_rate, this->parameter.max_rate),
      this->parameter.shaw.format_parameters());
}

std::unordered_map<int, AlnsRuinLoadActivity::UPtr> AlnsRuinRandomRemovalLoad::execute(
    Solution* sol) {
  // 当前解空间
  const int load_count = static_cast<int>(sol->loads.size());
  // ruin的load数量
  const int select_load_count = sample_ruin_count(load_count, this->parameter.min_rate,
                                                  this->parameter.max_rate, *this->random);
  // load索引的随机排序
  auto random_load_indices = this->random->shuffled_range(load_count);
  // 选中指定数量的load
  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> select_load_res;
  std::vector<Activity*> removed_picks;
  int cur_select_load_count = 0;
  for (int u = 0; u < load_count; ++u) {
    if (cur_select_load_count >= select_load_count) {
      break;
    }
    ++cur_select_load_count;
    const int load_ind = random_load_indices[u];
    select_load_res[load_ind] = std::make_unique<AlnsRuinLoadActivity>(load_ind);
    for (Activity* pick : sol->loads[static_cast<std::size_t>(load_ind)]->get_pick_activities()) {
      removed_picks.push_back(pick);
    }
  }

  if (!this->parameter.shaw.enabled() || removed_picks.empty()) {
    return select_load_res;
  }

  // 被移除 load 上的订单作为种子, 补选订单落在其余 load 上
  const auto pick_activities = collect_pick_activities(sol);
  const std::vector<int> seed_indices = find_pick_indices(pick_activities, removed_picks);
  append_shaw_removal(pick_activities, seed_indices, this->parameter.shaw,
                      this->order_relationship_graph, *this->random, select_load_res);

  return select_load_res;
}
