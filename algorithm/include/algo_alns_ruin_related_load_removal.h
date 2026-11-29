/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <string>
#include <unordered_map>

#include "algo_alns_ruin.h"
#include "algo_alns_ruin_related_order.h"
#include "c_constant.h"
#include "c_random_utils.h"

class OrderRelationshipGraph;

/**
 * @brief alns ruin算子`RuinRelatedLoadRemoval`的参数
 */
struct AlnsRuinRelatedLoadRemovalParam {
  /**
   * @brief 随机种子
   */
  int select_load_random_seed{RandomParameter::DEFAULT_RANDOM_SEED};
  /**
   * @brief 扩展订单数的最小比例
   */
  double select_order_extra_min_rate{0.05};
  /**
   * @brief 扩展订单数的最大比例
   */
  double select_order_extra_max_rate{0.15};
  /**
   * @brief 贪心指数 p
   * @details 1 表示在候选池上均匀随机, 越大越集中在最相近的订单上
   */
  double select_order_noise_exponent{3.0};
  /**
   * @brief 空间相近度权重
   */
  double select_order_spatial_weight{0.5};
  /**
   * @brief 时间相近度权重
   */
  double select_order_time_weight{0.5};
};

/**
 * @brief alns ruin算子 种子 load 相关移除
 * @details 随机选一条种子 load 整条移除, 再把种子 load 的全部订单作为初始集合, 按 Shaw 相近度从其它
 * load 扩展移除订单; 一次移除同时跨 load 与订单两个层次
 */
class AlnsRuinRelatedLoadRemoval : public AlnsRuinOperator {
 public:
  /**
   * @brief 结构化参数
   */
  const AlnsRuinRelatedLoadRemovalParam parameter;
  /**
   * @brief 订单关系图, 可为空; 为空时空间项按 0 处理(等价于只用时间项)
   */
  const OrderRelationshipGraph* order_relationship_graph;
  /**
   * @brief 随机数: 抽种子 load、扩展订单数与扩展订单共用
   */
  RandomUtils::UPtr select_random;

  explicit AlnsRuinRelatedLoadRemoval(const SolverContext* _context,
                                      const OrderRelationshipGraph* _order_relationship_graph,
                                      const AlnsRuinRelatedLoadRemovalParam& _parameter);

  [[nodiscard]] std::string format_parameters() const override;

  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> execute(Solution* sol) override;
};
