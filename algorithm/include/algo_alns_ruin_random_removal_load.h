/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "algo_alns_ruin.h"
#include "algo_alns_ruin_shaw_removal.h"
#include "c_constant.h"
#include "c_random_utils.h"

/**
 * @brief alns ruin算子`RuinRandomRemovalLoad`的参数
 */
struct AlnsRuinRandomRemovalLoadParam {
  /**
   * @brief 随机种子
   */
  int seed{RandomParameter::DEFAULT_RANDOM_SEED};
  /**
   * @brief 选择load数的最小比例
   */
  double min_rate{0.1};
  /**
   * @brief 选择load数的最大比例
   */
  double max_rate{0.4};
  /**
   * @brief Shaw 补选参数
   * @details 以被移除 load 上的订单为种子, 补选的订单只来自未被整车移除的 load
   */
  AlnsRuinShawRemovalParam shaw;
};

/**
 * @brief alns ruin算子随机移除load
 */
class AlnsRuinRandomRemovalLoad : public AlnsRuinOperator {
 public:
  /**
   * @brief 结构化参数
   */
  const AlnsRuinRandomRemovalLoadParam parameter;
  /**
   * @brief 随机数
   */
  RandomUtils::UPtr select_load_random;

  explicit AlnsRuinRandomRemovalLoad(const SolverContext* _context,
                                     const OrderRelationshipGraph* _order_relationship_graph,
                                     const AlnsRuinRandomRemovalLoadParam& _parameter);

  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> execute(Solution* sol) override;

  [[nodiscard]] std::string format_parameters() const override;
};
