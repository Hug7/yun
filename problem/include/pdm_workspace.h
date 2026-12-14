/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <memory>
#include <stack>
#include <vector>

#include "pdm_context.h"
#include "pdm_func_timing.h"
#include "pdm_graph_order.h"
#include "pdm_load.h"
#include "pdm_order.h"
#include "pdm_resource.h"
#include "pdm_solution.h"

/**
 * @brief 车次和订单缓存
 */
class LoadOrderBuffer {
 public:
  using UPtr = std::unique_ptr<LoadOrderBuffer>;
  /**
   * @brief 车次列表
   */
  std::vector<Load*> loads;
  /**
   * @brief 未指派的订单集合
   */
  std::unordered_map<int, const Order*> unassigned_orders;

  LoadOrderBuffer(std::vector<Load*> _loads,
                  std::unordered_map<int, const Order*> _unassigned_orders)
      : loads(std::move(_loads)), unassigned_orders(std::move(_unassigned_orders)) {}
};

/**
 * @brief 工作空间
 */
class Workspace {
 public:
  /**
   * @brief solver上下文
   */
  const SolverContext* context;
  /**
   * @brief 车辆资源
   */
  VehicleResource::UPtr vehicle_resource;
  /**
   * @brief 订单集合
   */
  std::vector<Order::UPtr> orders;
  /**
   * @brief 车次列表
   */
  std::vector<Load*> loads;
  /**
   * @brief 未指派的订单集合
   */
  std::unordered_map<int, const Order*> unassigned_orders;
  /**
   * @brief 订单关系图
   */
  OrderRelationshipGraph::UPtr order_relationship_graph;
  /**
   * @brief 车次和订单的存储栈
   */
  std::stack<LoadOrderBuffer::UPtr> load_order_stack;
  /**
   * @brief 函数计时列表
   */
  FuncTiming::VecUPtr func_timings;

  /**
   * @brief 构造工作空间
   * @param _context solver上下文
   */
  explicit Workspace(const SolverContext* _context);

  ~Workspace();

  /**
   * @brief 压入
   * @param _loads 车次集合
   * @param _unassigned_orders 未指派的订单集合
   */
  void push(const std::vector<Load*>& _loads,
            const std::unordered_map<int, const Order*>& _unassigned_orders);
  /**
   * @brief 弹出
   */
  void pop();
  /**
   * @brief 生成 solution
   * @return solution
   */
  [[nodiscard]] Solution::UPtr generate_sol() const;
  /**
   * @brief 深度克隆 solution
   * @param other_sol other solution
   * @return solution
   */
  [[nodiscard]] Solution::UPtr deep_copy_sol(const Solution* other_sol) const;
  /**
   * @brief solution 覆盖 workspace
   * @param sol solution
   */
  void move_solution(Solution::UPtr sol);
  /**
   * @brief 获取 workspace 所有 load 的视图
   * @return 所有 load 的视图
   */
  std::vector<Load*> loads_view();
  /**
   * @brief 获取 workspace 所有未指派 order 的视图
   * @return 所有未指派 order 的视图
   */
  std::vector<const Order*> unassigned_orders_view();
  /**
   * @brief 记录函数计时
   * @param func_timing 函数计时
   */
  void add_func_timing(FuncTiming::UPtr func_timing);
};
