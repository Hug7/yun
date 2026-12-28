/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "algo_alns_ruin.h"
#include "pdm_activity.h"
#include "pdm_node.h"
#include "pdm_resource.h"

namespace algo_alns_ruin_test {

/**
 * @brief 用真实 Problem 层数据构造解, 每个元素是一条 load 的订单列表
 */
inline std::unique_ptr<Solution> make_solution_with_loads(
    const AlnsRepairFixture& fixture, const std::vector<std::vector<const Order*>>& load_orders) {
  auto solution = std::make_unique<Solution>();
  solution->vehicle_resource =
      ResourceFactory::create_vehicle_resource(fixture.scenario()->carrier_manager.get());
  for (const std::vector<const Order*>& orders : load_orders) {
    auto load = fixture.load_editor()->build(orders, *solution->vehicle_resource);
    if (load == nullptr) {
      throw std::runtime_error("initial load build returned nullptr");
    }
    if (load->is_infeasible()) {
      throw std::runtime_error("initial load build is infeasible");
    }
    solution->add_load(std::move(load), orders);
  }
  return solution;
}

/**
 * @brief 汇总结果中被移除的订单数(每个订单成对出现, 只数提货动作)
 */
inline int total_order_count(const std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) {
  int order_count = 0;
  for (const auto& [load_ind, ruin_activity] : result) {
    for (const Activity* activity : ruin_activity->activities) {
      if (activity->activity_type == ActivityType::kPick) {
        ++order_count;
      }
    }
  }
  return order_count;
}

/**
 * @brief 构造一条 PDP 交错链 `P0 P1 D0 P2 D2`, 其中 D0 同时包含 O0、O1
 * @details O0/O1 共用一个 drop node, 三张订单的 pick node 各不相同; 用于验证
 * RandomSegmentRemoval 不从链头连续前缀收集 pick node。
 */
inline std::unique_ptr<Solution> make_pdp_interleaved_solution(const AlnsRepairFixture& fixture) {
  const std::vector<const Order*> orders = fixture.orders();
  const std::vector<Location*>& locations = fixture.managed_locations();
  auto set_sites = [](const Order* order, const Location* pick_loc, const Location* drop_loc) {
    auto* mutable_order = const_cast<Order*>(order);
    mutable_order->pick_loc = pick_loc;
    mutable_order->drop_loc = drop_loc;
  };
  set_sites(orders[0], locations[0], locations[3]);
  set_sites(orders[1], locations[1], locations[3]);
  set_sites(orders[2], locations[2], locations[4]);

  auto load = fixture.problem()->pd_pattern->create_load(fixture.load_context());
  auto append_node = [&load](Node::UPtr node) {
    NodeOps::attach_chain_after(load->last_node->prev, std::move(node));
  };
  auto [o0_pick, o0_drop] = ActivityFactory::create_pair_activity(orders[0]);
  auto [o1_pick, o1_drop] = ActivityFactory::create_pair_activity(orders[1]);
  auto [o2_pick, o2_drop] = ActivityFactory::create_pair_activity(orders[2]);
  append_node(NodeFactory::create_pick_node(orders[0], std::move(o0_pick)));
  append_node(NodeFactory::create_pick_node(orders[1], std::move(o1_pick)));
  auto drop_node = NodeFactory::create_drop_node(orders[0], std::move(o0_drop));
  drop_node->add_back_activity(std::move(o1_drop));
  append_node(std::move(drop_node));
  append_node(NodeFactory::create_pick_node(orders[2], std::move(o2_pick)));
  append_node(NodeFactory::create_drop_node(orders[2], std::move(o2_drop)));

  load->change_vehicle(fixture.vehicles()[0]);
  fixture.problem()->eval_load(load.get());
  auto solution = std::make_unique<Solution>();
  solution->vehicle_resource =
      ResourceFactory::create_vehicle_resource(fixture.scenario()->carrier_manager.get());
  solution->orders_view.emplace(orders[0]->ind, orders[0]);
  solution->orders_view.emplace(orders[1]->ind, orders[1]);
  solution->orders_view.emplace(orders[2]->ind, orders[2]);
  solution->add_load(std::move(load));
  return solution;
}

/**
 * @brief 结果中被移除订单的 ind 集合, 升序
 */
inline std::vector<int> selected_order_inds(
    const std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) {
  std::vector<int> order_inds;
  for (const auto& [load_ind, ruin_activity] : result) {
    for (const Activity* activity : ruin_activity->activities) {
      if (activity->order != nullptr && activity->activity_type == ActivityType::kPick) {
        order_inds.push_back(activity->order->ind);
      }
    }
  }
  std::ranges::sort(order_inds);
  return order_inds;
}

/**
 * @brief 判断 `subset` 是否全部出现在 `superset` 中
 */
inline bool is_subset(const std::vector<int>& subset, const std::vector<int>& superset) {
  return std::ranges::includes(superset, subset);
}

/**
 * @brief 把 execute() 的结果整理成 (load 下标, 该 load 被移除订单的 ind) 列表
 * @details 只保留 order ind, 便于比较两次执行是否选中同一批订单
 */
inline std::vector<std::pair<int, std::vector<int>>> summarize_selection(
    const std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) {
  std::vector<std::pair<int, std::vector<int>>> summary;
  summary.reserve(result.size());
  for (const auto& [load_ind, ruin_activity] : result) {
    std::vector<int> order_inds;
    for (const Activity* activity : ruin_activity->activities) {
      // 每个订单成对出现, 只取提货动作的订单
      if (activity->order != nullptr && activity->activity_type == ActivityType::kPick) {
        order_inds.push_back(activity->order->ind);
      }
    }
    std::ranges::sort(order_inds);
    summary.emplace_back(load_ind, order_inds);
  }
  std::ranges::sort(summary,
                    [](const auto& lhs, const auto& rhs) { return lhs.first < rhs.first; });
  return summary;
}

}  // namespace algo_alns_ruin_test
