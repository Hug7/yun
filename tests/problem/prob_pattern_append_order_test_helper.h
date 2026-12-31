/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <ostream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../algorithm/algo_alns_repair_fixture.h"
#include "bdm_location.h"
#include "pdm_activity.h"
#include "pdm_load.h"
#include "pdm_node.h"
#include "pdm_order.h"
#include "pdm_parameter.h"
#include "prob_pattern.h"

namespace pattern_test {

/**
 * @brief 一条车次 node 链的期望值: node 类型、站点、活动链上的订单序号
 */
struct NodeExpectation {
  ActivityType type;
  const Location* loc;
  std::vector<int> order_inds;

  bool operator==(const NodeExpectation& other) const = default;
};

inline const char* ActivityTypeName(const ActivityType type) {
  switch (type) {
    case ActivityType::kPick:
      return "PICK";
    case ActivityType::kDrop:
      return "DROP";
    case ActivityType::kStart:
      return "START";
    case ActivityType::kEnd:
      return "END";
    case ActivityType::kNone:
      return "NONE";
  }
  return "UNKNOWN";
}

inline void PrintTo(const NodeExpectation& expected, std::ostream* os) {
  *os << "{type=" << ActivityTypeName(expected.type)
      << ", loc=" << (expected.loc == nullptr ? std::string("null") : expected.loc->code)
      << ", orders=[";
  for (std::size_t i = 0; i < expected.order_inds.size(); ++i) {
    if (i != 0) {
      *os << ", ";
    }
    *os << expected.order_inds[i];
  }
  *os << "]}";
}

/**
 * @brief append_order_to_load 测试场景
 * @details 五张订单的 pick/drop 站点由各测试显式指定; 场景内所有订单共享同一批
 *          Location 对象, 指针相等即同站点。
 */
class AppendOrderScenario {
 public:
  Parameter* parameter() const { return this->fixture_.parameter(); }

  LoadContext* load_context() const { return this->fixture_.load_context(); }

  Order* order(const int order_ind) const {
    return const_cast<Order*>(this->fixture_.orders().at(static_cast<std::size_t>(order_ind)));
  }

  const Location* loc(const int loc_ind) const {
    return this->fixture_.managed_locations().at(static_cast<std::size_t>(loc_ind));
  }

  const Vehicle* vehicle(const int vehicle_ind = 0) const {
    return this->fixture_.vehicles().at(static_cast<std::size_t>(vehicle_ind));
  }

  /**
   * @brief 覆写两站点之间的距离; 参数是 Location 对象
   */
  void set_dist(const Location* from, const Location* to, const std::int64_t dist) const {
    // 夹具独占距离矩阵；覆写距离让不同锚点产生可区分的估算值。
    auto* dist_matrix = const_cast<DistMatrix*>(this->vehicle()->get_dist_matrix());
    dist_matrix->set_dist_time(from->ind, to->ind, dist, dist_matrix->get_time(from->ind, to->ind));
  }

  void set_policy(const LoadUnloadPolicyType policy) const {
    this->fixture_.parameter()->load_unload_policy = policy;
  }

  /**
   * @brief 设置订单的 pick/drop 站点, 参数是受管站点 L1..L6 的 0 基下标
   */
  void set_sites(const int order_ind, const int pick_loc_ind, const int drop_loc_ind) const {
    Order* current_order = this->order(order_ind);
    current_order->pick_loc = this->loc(pick_loc_ind);
    current_order->drop_loc = this->loc(drop_loc_ind);
  }

  template <typename Pattern>
  Load::UPtr create_load(const Pattern& pattern) const {
    return pattern.create_load(this->fixture_.load_context());
  }

  static std::vector<const Node*> active_nodes(const Load* load) {
    std::vector<const Node*> nodes;
    for (const Node* node = load->first_node->next.get();
         node != nullptr && node != load->last_node; node = node->next.get()) {
      nodes.push_back(node);
    }
    return nodes;
  }

  static std::vector<int> node_order_inds(const Node* node) {
    std::vector<int> order_inds;
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      order_inds.push_back(activity->order->ind);
    }
    return order_inds;
  }

  std::vector<NodeExpectation> snapshot(const Load* load) const {
    std::vector<NodeExpectation> result;
    for (const Node* node : active_nodes(load)) {
      result.push_back({node->activity_type, node->loc, node_order_inds(node)});
    }
    return result;
  }

  /**
   * @brief 检查 node/activity 链的双向链接与 pickup/drop 配对关系
   */
  void expect_invariants(const Load* load, const bool allow_interleaving = false) const {
    ASSERT_NE(load, nullptr);
    ASSERT_NE(load->first_node, nullptr);
    ASSERT_NE(load->last_node, nullptr);

    std::vector<const Node*> nodes;
    const Node* node = load->first_node->next.get();
    while (node != nullptr && node != load->last_node) {
      nodes.push_back(node);
      node = node->next.get();
    }
    ASSERT_EQ(node, load->last_node) << "node 链未终止于 last_node";
    EXPECT_EQ(load->last_node->next.get(), nullptr);

    const Node* previous_node = load->first_node.get();
    bool seen_drop = false;
    std::unordered_map<const Order*, std::size_t> pick_node_indices;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
      const Node* current_node = nodes[i];
      EXPECT_EQ(current_node->prev, previous_node);
      previous_node = current_node;

      EXPECT_EQ(current_node->is_pick(), current_node->activity_type == ActivityType::kPick);
      EXPECT_EQ(current_node->is_drop(), current_node->activity_type == ActivityType::kDrop);
      if (i != 0 && nodes[i - 1]->activity_type == current_node->activity_type &&
          nodes[i - 1]->loc == current_node->loc) {
        ADD_FAILURE() << "相邻同类型同站点 node 应合并: "
                      << ActivityTypeName(current_node->activity_type) << " @ "
                      << current_node->loc->code;
      }
      if (current_node->activity_type == ActivityType::kPick) {
        if (!allow_interleaving) {
          EXPECT_FALSE(seen_drop) << "pick node 出现在 drop node 之后";
        }
      } else {
        seen_drop = true;
      }
    }
    EXPECT_EQ(load->last_node->prev, previous_node);
    if (!nodes.empty()) {
      EXPECT_EQ(nodes.front()->activity_type, ActivityType::kPick);
      EXPECT_EQ(nodes.back()->activity_type, ActivityType::kDrop);
    }

    std::unordered_map<const Order*, std::pair<int, int>> order_activity_counts;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
      const Node* current_node = nodes[i];
      EXPECT_NE(current_node->first, nullptr);
      EXPECT_NE(current_node->last, nullptr);
      const Activity* previous_activity = nullptr;
      int activity_count = 0;
      for (const Activity* activity = current_node->first.get(); activity != nullptr;
           activity = activity->next.get()) {
        ++activity_count;
        EXPECT_EQ(activity->prev, previous_activity);
        EXPECT_EQ(activity->owner_node, current_node);
        EXPECT_EQ(activity->activity_type, current_node->activity_type);

        ASSERT_NE(activity->order, nullptr);
        ASSERT_NE(activity->related, nullptr);
        EXPECT_EQ(activity->related->order, activity->order);
        EXPECT_EQ(activity->related->related, activity);
        EXPECT_NE(activity->related->activity_type, activity->activity_type);
        EXPECT_EQ(activity->related->activity_type == ActivityType::kPick,
                  activity->activity_type == ActivityType::kDrop);
        EXPECT_NE(std::find(nodes.begin(), nodes.end(), activity->related->owner_node),
                  nodes.end());
        EXPECT_NE(activity->related->owner_node, current_node);

        auto& counts = order_activity_counts[activity->order];
        if (activity->activity_type == ActivityType::kPick) {
          pick_node_indices[activity->order] = i;
          ++counts.first;
        } else {
          const auto pick_it = pick_node_indices.find(activity->order);
          EXPECT_NE(pick_it, pick_node_indices.end())
              << "order " << activity->order->ind << " 的 drop node 出现在 pick node 之前";
          if (pick_it != pick_node_indices.end()) {
            EXPECT_LT(pick_it->second, i);
          }
          ++counts.second;
        }
        previous_activity = activity;
      }
      EXPECT_EQ(current_node->last, previous_activity);
      EXPECT_EQ(current_node->get_activity_count(), activity_count);
    }
    for (const auto& [order, counts] : order_activity_counts) {
      EXPECT_EQ(counts.first, 1) << "order " << order->ind << " 的 pick activity 数量";
      EXPECT_EQ(counts.second, 1) << "order " << order->ind << " 的 drop activity 数量";
    }
  }

  /**
   * @brief 同时比较整条 node 链快照并检查链上的通用不变量
   */
  void expect_route(const Load* load, const std::vector<NodeExpectation>& expected,
                    const bool allow_interleaving = false) const {
    EXPECT_EQ(this->snapshot(load), expected);
    this->expect_invariants(load, allow_interleaving);
  }

 private:
  AlnsRepairFixture fixture_;
};

}  // namespace pattern_test
