/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <magic_enum/magic_enum.hpp>
#include <string>
#include <unordered_map>

#include "pdm_context.h"
#include "pdm_solution.h"

class OrderRelationshipGraph;

/**
 * @brief alns ruin算子编码
 */
enum class AlnsRuinOperatorCode {
  RuinRandomRemovalLoad,
  RuinRandomRemovalOrder,
  RuinWorstRemovalOrder,
  RuinRandomSegmentRemoval,
};

class AlnsRuinLoadActivity {
 public:
  using UPtr = std::unique_ptr<AlnsRuinLoadActivity>;
  /**
   * @brief load索引
   */
  const int load_ind;
  /**
   * @brief activity 列表
   * @details activity数量是偶数，因为是 order 的提卸动作
   */
  std::vector<Activity*> activities;

  explicit AlnsRuinLoadActivity(const int load_ind) : load_ind(load_ind), activities() {};
};

/**
 * @brief alns ruin算子父类
 */
class AlnsRuinOperator {
 public:
  /**
   * @brief ruin算子编码
   */
  const std::string code;
  /**
   * @brief solver上下文
   */
  const SolverContext* context;

  explicit AlnsRuinOperator(const AlnsRuinOperatorCode operator_code, const SolverContext* _context,
                            const OrderRelationshipGraph* _order_relationship_graph = nullptr)
      : code(std::string(magic_enum::enum_name(operator_code))),
        context(_context),
        order_relationship_graph(_order_relationship_graph) {}

  virtual ~AlnsRuinOperator() = default;

  virtual std::unordered_map<int, AlnsRuinLoadActivity::UPtr> execute(Solution* sol) = 0;

  /**
   * @brief 格式化算子参数, 用于求解前打印
   * @return 形如 `a=1, b=2` 的参数文本; 无参数时返回空串
   */
  [[nodiscard]] virtual std::string format_parameters() const = 0;

  void call(Solution* sol);

 protected:
  /**
   * @brief 订单关系图, 可为空
   * @details 为空时 Shaw 补选的空间项按 0 处理
   */
  const OrderRelationshipGraph* order_relationship_graph;
};