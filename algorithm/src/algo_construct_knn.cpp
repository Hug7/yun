/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <cstdint>
#include <limits>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>

#include "algo_construct.h"
#include "algo_graph_knn.h"
#include "c_rang_utils.h"
#include "pdm_load.h"
#include "pdm_order.h"
#include "prob_load_editor.h"
#include "prob_problem.h"

namespace {

/**
 * @brief 选取种子订单
 * @details 取货时间窗结束最早的订单优先成车；时间相同时取索引小的，保证结果可复现
 * @param unassigned_order_indices 未指派的订单索引集合
 * @param sol solution
 * @return 种子订单，集合为空时返回nullptr
 */
int select_seed_order_ind(std::unordered_set<int>& unassigned_order_indices, Solution* sol) {
  std::int64_t seed_minimum_latest_drop_time =
      std::numeric_limits<std::int64_t>::max();  // 最小的最晚卸货时间
  int seed_order_ind = -1;                       // 选中的订单索引
  for (int order_ind : unassigned_order_indices) {
    const Order* order = sol->unassigned_orders[order_ind];
    if (order->drop_time_windows.empty()) {
      continue;
    }
    const std::int64_t latest_drop_time = order->drop_time_windows.back().late;

    if (latest_drop_time < seed_minimum_latest_drop_time) {
      seed_minimum_latest_drop_time = latest_drop_time;
      seed_order_ind = order_ind;
    } else if (latest_drop_time == seed_minimum_latest_drop_time && order_ind < seed_order_ind) {
      seed_order_ind = order_ind;
    }
  }
  return seed_order_ind;
}

/**
 * @brief 选择订单构造车次添加到候选车次中
 * @param candidate_load_indices 候选 load indices
 * @param unassigned_order_indices 待指派的 order indices
 * @param sol solution
 * @param load_editor 车次编辑器
 */
void select_order_construct_load(std::unordered_set<int>& candidate_load_indices,
                                 std::unordered_set<int>& unassigned_order_indices, Solution* sol,
                                 const LoadEditor* load_editor) {
  // 选择一个order构造新的load
  const size_t unassigned_order_len = unassigned_order_indices.size();
  for (size_t u = 0; u < unassigned_order_len; ++u) {
    int seed_order_ind = select_seed_order_ind(unassigned_order_indices, sol);
    if (seed_order_ind == -1) {
      return;
    }
    // 判断seed order是否可以构造load
    const auto seed_order = sol->unassigned_orders[seed_order_ind];
    auto cur_orders = std::vector<const Order*>{seed_order};
    Load::UPtr load = load_editor->build(cur_orders, *sol->vehicle_resource);
    if (!load->is_infeasible()) {
      // 从 unassigned_order_indices 移除
      unassigned_order_indices.erase(seed_order_ind);
      sol->remove_unassigned_order_by_key(seed_order_ind);  // 移除未指派订单
      // 归档load
      candidate_load_indices.insert(static_cast<int>(sol->loads.size()));
      sol->add_load(std::move(load), cur_orders);
      return;
    }
  }
}

}  // namespace

// ====== implement of k_nearest_neighbor ======
void ConstructHeuristic::k_nearest_neighbor(Workspace* workspace, const KnnParameter& parameter) {
  if (parameter.neighbor_count <= 0) {
    throw std::runtime_error("nearest_neighbor parameter must be greater than zero");
  }

  const SolverContext* context = workspace->context;
  context->logger->info("execute knn, neighbor_count={}", parameter.neighbor_count);

  const Problem* problem = context->problem.get();
  Solution::UPtr sol = workspace->generate_sol();

  // 构造knn关系图(knn graph)
  auto knn_graph = construct_knn_graph(*workspace->order_relationship_graph, sol.get(),
                                       parameter.neighbor_count);
  // candidate load indices
  std::unordered_set<int> candidate_load_indices =
      RangeUtils::range_set(static_cast<int>(sol->loads.size()));
  // unassigned order indices
  std::unordered_set<int> unassigned_order_indices;
  unassigned_order_indices.reserve(sol->unassigned_orders.size());
  for (const auto& order_ind : sol->unassigned_orders | std::views::keys) {
    unassigned_order_indices.insert(order_ind);
  }
  // 处理待分配的订单
  const size_t unassigned_order_len = unassigned_order_indices.size();
  for (size_t u = 0; u < unassigned_order_len; ++u) {
    // 根据 knn graph 中rank尝试将unassigned_orders逐个插入loads中；
    // 如果unassigned_orders都不能插入到loads中，那么则按照min(order最晚卸货时间)选择一个订单构造新的load，此外将没有希望的loads归档到solution中；
    // 如果load出现对所有的unassigned_orders都不可插入，那么将该load归档到solution中，减少重复计算；
    if (unassigned_order_indices.empty()) {
      break;
    }

    std::vector<int> archived_load_indices;
    KnnCandidatePicker candidate_picker;
    for (const int& candidate_load_ind : candidate_load_indices) {
      const auto* cur_load = sol->loads[candidate_load_ind].get();
      bool cur_load_can_insert = false;
      for (const int& unassigned_order_ind : unassigned_order_indices) {
        const auto& cur_order = sol->unassigned_orders[unassigned_order_ind];
        if (cur_load->last_node->prev->activity_type == ActivityType::kDrop) {
          auto cur_load_last_delivery_order = cur_load->last_node->prev->last->order;
          if (knn_graph[cur_order->ind].contains(cur_load_last_delivery_order->ind)) {
            const int cur_rank = knn_graph[cur_order->ind][cur_load_last_delivery_order->ind];
            if (candidate_picker.worse_than_best(cur_rank)) {
              continue;
            }
            // 尝试能否将 cur_order 插入到 cur_load 的最后
            const auto tmp_load = problem->pd_pattern->deep_copy_load(cur_load);
            // 插入到最后-并且快速判断能否插入
            if (problem->pd_pattern->insert_last_delivery(tmp_load.get(), cur_order)) {
              problem->eval_load(tmp_load.get());
              // 找到合适的车
              context->load_editor->select_current_best_vehicle(tmp_load.get(),
                                                                *sol->vehicle_resource);
              if (tmp_load->is_feasible()) {
                cur_load_can_insert = true;
                candidate_picker.offer({.rank = cur_rank,
                                        .order_ind = cur_order->ind,
                                        .load_ind = candidate_load_ind});
              }
            }
          }
        }
      }
      if (!cur_load_can_insert) {
        archived_load_indices.push_back(candidate_load_ind);
      }
    }
    if (!candidate_picker.has_value()) {
      // 所有unassigned order不能插入，将candidate load放入solution中
      candidate_load_indices.clear();
      // 所有unassigned order不能插入，选择订单构造车次添加到候选车次中
      select_order_construct_load(candidate_load_indices, unassigned_order_indices, sol.get(),
                                  context->load_editor.get());
    } else {
      // 将选中的order插入到指定的load
      const int best_order_ind = candidate_picker.best().order_ind;
      auto cur_order = sol->unassigned_orders[best_order_ind];
      // 将选中的order从unassigned_orders中移除
      unassigned_order_indices.erase(best_order_ind);
      sol->remove_unassigned_order_by_key(best_order_ind);
      // 选择最优车辆
      Load* cur_load = sol->loads[candidate_picker.best().load_ind].get();
      problem->pd_pattern->insert_last_delivery(cur_load, cur_order);
      problem->eval_load(cur_load);
      sol->release_vehicle_resource(cur_load);
      context->load_editor->select_current_best_vehicle(cur_load, *sol->vehicle_resource);
      sol->occupy_vehicle_resource(cur_load);
      // 将所有unassigned orders不能插入的candidate load归档
      for (int archived_load_ind : archived_load_indices) {
        candidate_load_indices.erase(archived_load_ind);
      }
    }
  }
  candidate_load_indices.clear();

  // 将solution中结果覆盖workspace
  workspace->move_solution(std::move(sol));

  context->logger->info("knn is finished. load_count={}, unassigned_order_count={}",
                        workspace->loads.size(), workspace->unassigned_orders.size());
}
