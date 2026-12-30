/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <gtest/gtest.h>

#include <memory>
#include <set>
#include <stdexcept>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "pdm_load.h"
#include "pdm_solution.h"

/**
 * @brief local search 的内存夹具
 * @details 复用 AlnsRepairFixture 的场景(站点 L1..L6、3 辆车、5 个订单、距离软约束),
 *          按给定分组用 LoadEditor 构造初始车次。
 */
class LsFixture {
 public:
  /** @brief 一个初始车次: 订单下标列表(构造顺序即初始顺序)与指定车辆下标 */
  struct Group {
    std::vector<int> orders;
    int vehicle_ind;
  };

  explicit LsFixture(PickDropPatternType pattern = PickDropPatternType::kSpmd,
                     LoadUnloadPolicyType policy = LoadUnloadPolicyType::kNone)
      : fixture_(pattern, policy) {}

  [[nodiscard]] Problem* problem() const { return this->fixture_.problem(); }

  [[nodiscard]] const std::vector<const Order*>& orders() const { return this->orders_; }

  /** @brief 按 groups 逐车构造, 每组一个车次, 车辆固定 */
  [[nodiscard]] std::unique_ptr<Solution> make_solution(const std::vector<Group>& groups) const {
    auto solution = std::make_unique<Solution>();
    solution->vehicle_resource =
        ResourceFactory::create_vehicle_resource(this->fixture_.carrier_manager());
    for (const Group& group : groups) {
      std::vector<const Order*> orders;
      for (const int order_ind : group.orders) {
        orders.push_back(this->orders_[static_cast<std::size_t>(order_ind)]);
      }
      auto load = this->fixture_.load_editor()->build(
          orders, this->fixture_.vehicles()[static_cast<std::size_t>(group.vehicle_ind)]);
      if (load == nullptr || load->is_infeasible()) {
        throw std::runtime_error("LsFixture: initial load build failed");
      }
      solution->add_load(std::move(load), orders);
    }
    return solution;
  }

 private:
  AlnsRepairFixture fixture_;
  std::vector<const Order*> orders_ = this->fixture_.orders();
};

/** @brief 校验节点与 activity 的互指关系, 并收集 pick 侧每个订单所在的节点 */
void expect_activity_links_valid(const Load& load,
                                 std::vector<std::pair<const Node*, int>>* pick_orders,
                                 std::set<int>* seen_pick, std::set<int>* seen_drop) {
  for (const Node* node = load.first_node->next.get(); node->hase_next(); node = node->next.get()) {
    ASSERT_NE(node->first, nullptr);
    ASSERT_TRUE(node->is_pick() || node->is_drop());
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      EXPECT_EQ(activity->activity_type, node->activity_type);
      EXPECT_EQ(activity->owner_node, node);
      ASSERT_NE(activity->related, nullptr);
      EXPECT_EQ(activity->related->related, activity);
      EXPECT_EQ(activity->order, activity->related->order);
      if (node->is_pick()) {
        EXPECT_TRUE(seen_pick->insert(activity->order->ind).second);
        pick_orders->emplace_back(node, activity->order->ind);
      } else {
        EXPECT_TRUE(seen_drop->insert(activity->order->ind).second);
      }
    }
  }
}

/** @brief 校验每个订单的 pick 节点排在它的 drop 节点之前 */
void expect_pick_precedes_drop(const std::vector<std::pair<const Node*, int>>& pick_orders) {
  for (const auto& [pick_node, order_ind] : pick_orders) {
    const Activity* drop = pick_node->first.get();
    while (drop != nullptr && drop->order->ind != order_ind) {
      drop = drop->next.get();
    }
    ASSERT_NE(drop, nullptr);
    const Node* drop_node = drop->related->owner_node;
    const Node* node = pick_node;
    while (node->hase_next() && node != drop_node) {
      node = node->next.get();
    }
    EXPECT_EQ(node, drop_node) << "pick of order " << order_ind << " must precede its drop";
  }
}

/**
 * @brief 校验一条车次链的结构不变量
 * @details 真实节点非空且 activity 类型与节点一致; 每个订单恰好一个 pick、一个 drop,
 *          related 互指且 owner_node 一致; pick 节点在同订单 drop 节点之前。
 */
void expect_load_chain_invariants(Load& load) {
  std::set<int> seen_pick;
  std::set<int> seen_drop;
  std::vector<std::pair<const Node*, int>> pick_orders;
  expect_activity_links_valid(load, &pick_orders, &seen_pick, &seen_drop);
  EXPECT_EQ(seen_pick, seen_drop);
  expect_pick_precedes_drop(pick_orders);
}

/** @brief 校验整解: 车次数、车型、订单集合不变, 每条车次可行非空且结构合法 */
void expect_solution_invariants(Solution& sol, const std::vector<const Vehicle*>& vehicles,
                                const std::set<int>& expected_orders) {
  ASSERT_EQ(sol.loads.size(), vehicles.size());
  std::set<int> all_orders;
  for (std::size_t u = 0; u < sol.loads.size(); ++u) {
    Load& load = *sol.loads[u];
    EXPECT_EQ(load.vehicle, vehicles[u]);
    EXPECT_FALSE(load.is_empty());
    EXPECT_FALSE(load.is_infeasible());
    std::vector<const Order*> orders;
    load.fill_orders(orders);
    for (const Order* order : orders) {
      all_orders.insert(order->ind);
    }
    expect_load_chain_invariants(load);
  }
  EXPECT_EQ(all_orders, expected_orders);
}
