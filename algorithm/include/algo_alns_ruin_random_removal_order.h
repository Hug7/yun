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
 * @brief alns ruin算子`RuinRandomRemovalOrder`的参数
 */
struct AlnsRuinRandomRemovalOrderParam {
  /**
   * @brief 随机种子
   */
  int seed{RandomParameter::DEFAULT_RANDOM_SEED};
  /**
   * @brief 选择order数的最小比例
   */
  double min_rate{0.1};
  /**
   * @brief 选择order数的最大比例
   */
  double max_rate{0.4};
  /**
   * @brief Shaw 补选参数
   */
  AlnsRuinShawRemovalParam shaw;
};

/**
 * @brief alns ruin算子随机移除order
 */
class AlnsRuinRandomRemovalOrder : public AlnsRuinOperator {
 public:
  /**
   * @brief 结构化参数
   */
  const AlnsRuinRandomRemovalOrderParam parameter;
  /**
   * @brief 随机数
   */
  RandomUtils::UPtr select_order_random;
  explicit AlnsRuinRandomRemovalOrder(const SolverContext* _context,
                                      const OrderRelationshipGraph* _order_relationship_graph,
                                      const AlnsRuinRandomRemovalOrderParam& _parameter);

  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> execute(Solution* sol) override;

  [[nodiscard]] std::string format_parameters() const override;
};
