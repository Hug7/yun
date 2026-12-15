/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "pdm_load.h"
#include "pdm_order.h"
#include "pdm_resource.h"
#include "pdm_segment.h"

class Problem;

class Solution {
 public:
  using UPtr = std::unique_ptr<Solution>;
  /**
   * @brief 车辆资源
   */
  VehicleResource::UPtr vehicle_resource;
  /**
   * @brief 订单视图集合
   */
  std::unordered_map<int, const Order*> orders_view;
  /**
   * @brief 未指派的订单集合
   */
  std::unordered_map<int, const Order*> unassigned_orders;
  /**
   * @brief 车次集合
   */
  Load::VecUPtr loads;

  Solution() = default;

  ~Solution();

  [[nodiscard]] double total_cost() const;

  [[nodiscard]] double total_penalty() const;

  void add_load(Load::UPtr load);

  void add_load(Load::UPtr load, const std::vector<const Order*>& orders);

  void update_load(int load_ind, Load::UPtr load);

  void remove_load_by_ind(int load_ind);

  void add_unassigned_order(const Order* order);

  void add_unassigned_orders(const std::vector<const Order*>& orders);

  void add_unassigned_orders_by_activities(const std::vector<Activity*>& activities);

  void remove_unassigned_order(const Order* order);

  void remove_unassigned_order_by_segment(const Segment* segment);

  void remove_unassigned_order_by_key(int order_ind);

  /**
   * @brief 未指派订单的指针视图
   * @remark 顺序由 `unassigned_orders` 的哈希序决定, 不保证稳定
   */
  [[nodiscard]] std::vector<const Order*> unassigned_orders_view() const;

  void occupy_vehicle_resource(const Load* load) const;

  void release_vehicle_resource(const Load* load) const;
};

/**
 * @brief 深拷贝解
 * @details 车次经 problem 的 pattern 深拷贝, 车辆资源、未指派表与订单视图各自独立;
 *          返回解的 Order* 仍指向 problem 的订单集合
 */
[[nodiscard]] Solution::UPtr deep_copy_solution(const Problem* problem, const Solution* input);
