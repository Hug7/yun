/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin.h"

#include <algorithm>
#include <magic_enum/magic_enum.hpp>
#include <memory>
#include <ranges>
#include <unordered_set>
#include <utility>
#include <vector>

#include "algo_alns_ruin_common.h"
#include "algo_alns_ruin_related_order.h"
#include "pdm_activity.h"
#include "pdm_load.h"

// ====== implement of AlnsRuinOperator ======
AlnsRuinOperator::AlnsRuinOperator(const AlnsRuinOperatorCode operator_code,
                                   const SolverContext* _context,
                                   const AlnsRuinShawRemovalParam& _shaw,
                                   const OrderRelationshipGraph* _order_relationship_graph,
                                   const int random_seed)
    : code(std::string(magic_enum::enum_name(operator_code))),
      context(_context),
      order_relationship_graph(_order_relationship_graph),
      shaw(_shaw),
      random(std::make_unique<RandomUtils>(random_seed)) {
  this->shaw.validate(this->code);
}

void AlnsRuinOperator::call(Solution* sol) {
  // 执行算子获取要移除的 load->activities 列表
  auto ruin_load_activities_map = this->execute(sol);

  // 对待移除的 load->activities 按照 load 索引倒序排序(为了方便移除整个load)
  std::vector<AlnsRuinLoadActivity::UPtr> ruin_load_activities_vec;
  ruin_load_activities_vec.reserve(ruin_load_activities_map.size());
  for (auto& load_activities : ruin_load_activities_map | std::views::values) {
    ruin_load_activities_vec.emplace_back(std::move(load_activities));
  }
  std::ranges::sort(ruin_load_activities_vec.begin(), ruin_load_activities_vec.end(),
                    [](const auto& lhs, const auto& rhs) { return lhs->load_ind > rhs->load_ind; });

  // 从 solution 中移除指定的 load->activities
  for (const auto& load_activities : ruin_load_activities_vec) {
    const int cur_activity_len = static_cast<int>(load_activities->activities.size());
    if (cur_activity_len == 0) {
      // activities 为空则认为移除整个load
      sol->remove_load_by_ind(load_activities->load_ind);
      continue;
    }
    // 部分移除: activities 非空
    Load* cur_load = sol->loads[load_activities->load_ind].get();
    // 预判断：若 activities 覆盖了该 load 的全部 activity，等价于整 load 删除
    if (cur_load->get_activity_count() == cur_activity_len) {
      sol->remove_load_by_ind(load_activities->load_ind);
      continue;
    }
    // 移除的 activities 放回 solution->unassigned_orders
    sol->add_unassigned_orders_by_activities(load_activities->activities);

    // 将 activities 从 cur_load 中移除(空 node 同步移除)
    cur_load->remove_activities(load_activities->activities);
    // 摘空后只剩首尾哨兵: 退化为整 load 删除(顺带释放车辆)
    if (cur_load->is_empty()) {
      sol->remove_load_by_ind(load_activities->load_ind);
      continue;
    }
    // 重置 cur_load 的 route 属性
    cur_load->reset_route_profile();
    // 重新评价 cur_load 的约束项
    this->context->problem->eval_load(cur_load);
    // 再次判断是否满足约束。 如果不满足约束则将 cur_load 中 activities 从后往前移除直到满足约束为止
    while (cur_load->is_infeasible()) {
      auto cur_node = cur_load->last_node->prev;
      // 将待移除 last activity 对应的 order 放入 solution 的待指派订单池
      sol->add_unassigned_order(cur_node->last->order);
      // 从 cur_load 中移除 cur_node 的 last activity 和 related of last activity
      cur_load->remove_activities({cur_node->last, cur_node->last->related});
      if (cur_load->is_empty()) {
        sol->remove_load_by_ind(load_activities->load_ind);
        break;
      }
      // 重置 cur_load 的 route 属性
      cur_load->reset_route_profile();
      // 重新评价 cur_load 的约束项
      this->context->problem->eval_load(cur_load);
    }
  }
}

// ====== implement of shaw removal helpers ======
namespace {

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

std::vector<int> select_shaw_removal_indices(
    const std::vector<std::pair<int, Activity*>>& pick_activities,
    const std::vector<int>& seed_indices, const std::vector<const Order*>& anchor_orders,
    const int shaw_order_count, const OrderRelationshipGraph* graph,
    const AlnsRuinShawRemovalParam& shaw, RandomUtils& random) {
  if (shaw_order_count <= 0) {
    return seed_indices;
  }
  // 候选订单的下标即 pick_activities 的下标
  std::vector<const Order*> candidate_orders;
  candidate_orders.reserve(pick_activities.size());
  for (const auto& activity : pick_activities | std::views::values) {
    candidate_orders.push_back(activity->order);
  }
  const int target_count = static_cast<int>(seed_indices.size()) + shaw_order_count;
  return select_related_removal_order_indices(
      candidate_orders, seed_indices, anchor_orders, make_shaw_order_distance_func(graph),
      target_count, shaw.spatial_weight, shaw.time_weight, shaw.noise_exponent, random);
}

}  // namespace

void AlnsRuinOperator::append_shaw_removal(
    const std::vector<std::pair<int, Activity*>>& pick_activities,
    const std::vector<Activity*>& seed_picks, const std::vector<const Order*>& anchor_orders,
    std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) const {
  if (!this->shaw.enabled() || pick_activities.empty()) {
    return;
  }
  // 找到种子订单的索引列表
  const std::vector<int> seed_indices = find_pick_indices(pick_activities, seed_picks);
  // 获取要关联的订单数量
  const int shaw_order_count = this->random->random_int(static_cast<int>(pick_activities.size()),
                                                        this->shaw.min_rate, this->shaw.max_rate);
  // 获取关联扩展后的订单索引
  const std::vector<int> expanded =
      select_shaw_removal_indices(pick_activities, seed_indices, anchor_orders, shaw_order_count,
                                  this->order_relationship_graph, this->shaw, *this->random);
  // 结果中的前 seed_indices.size() 个是种子, 已归集
  for (std::size_t u = seed_indices.size(); u < expanded.size(); ++u) {
    const auto& [load_ind, pick] = pick_activities[static_cast<std::size_t>(expanded[u])];
    append_ruin_order(result, load_ind, pick);
  }
}

void AlnsRuinOperator::append_shaw_removal(
    const Solution* sol, const std::vector<Activity*>& seed_picks,
    std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) const {
  if (!this->shaw.enabled()) {
    return;
  }
  this->append_shaw_removal(collect_pick_activities(sol), seed_picks, sol->unassigned_orders_view(),
                            result);
}
