/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "algo_alns_ruin.h"
#include "algo_alns_ruin_related_order.h"
#include "c_constant.h"
#include "c_random_utils.h"

class OrderRelationshipGraph;

/**
 * @brief 按 Shaw 相近度挑选要移除的订单
 * @details 先随机挑一个种子订单, 再用它的局部下标作为初始已选集合调用
 * `select_related_removal_order_indices`。
 * @param order_count 候选订单数
 * @param order_distance (i, j) -> (空间距离, 时间距离), i/j 为 `[0, order_count)` 的局部下标
 * @param count 期望移除的订单数(含种子订单), 超过候选数时截断
 * @param spatial_weight 空间项权重, 需 `>= 0`
 * @param time_weight 时间项权重, 需 `>= 0`, 且与空间权重不可同时为 0
 * @param noise_exponent 贪心指数 p, 需 `>= 1`; 越大越集中在最相近的订单上
 * @param random 随机源
 * @return 被选中订单的局部下标, 按挑选顺序(首个为种子订单)
 */
std::vector<int> select_shaw_removal_order_indices(int order_count,
                                                   const ShawOrderDistanceFunc& order_distance,
                                                   int count, double spatial_weight,
                                                   double time_weight, double noise_exponent,
                                                   RandomUtils& random);

/**
 * @brief alns ruin算子`RuinShawRemovalOrder`的参数
 */
struct AlnsRuinShawRemovalOrderParam {
  /**
   * @brief 随机种子
   */
  int select_order_random_seed{RandomParameter::DEFAULT_RANDOM_SEED};
  /**
   * @brief 选择订单数的最小比例
   */
  double select_order_min_rate{0.1};
  /**
   * @brief 选择订单数的最大比例
   */
  double select_order_max_rate{0.3};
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
 * @brief alns ruin算子 Shaw 订单移除
 * @details 以「订单对的空间距离 + 时间窗间隙」作为相近度, 从随机种子出发迭代移除与已选集合最相近的
 * 订单, 使一次移除的订单在地理区域与服务时间上彼此相近
 */
class AlnsRuinShawRemovalOrder : public AlnsRuinOperator {
 public:
  /**
   * @brief 结构化参数
   */
  const AlnsRuinShawRemovalOrderParam parameter;
  /**
   * @brief 订单关系图, 可为空; 为空时空间项按 0 处理(等价于只用时间项)
   */
  const OrderRelationshipGraph* order_relationship_graph;
  /**
   * @brief 随机数
   */
  RandomUtils::UPtr select_order_random;

  explicit AlnsRuinShawRemovalOrder(const SolverContext* _context,
                                    const OrderRelationshipGraph* _order_relationship_graph,
                                    const AlnsRuinShawRemovalOrderParam& _parameter);

  [[nodiscard]] std::string format_parameters() const override;

  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> execute(Solution* sol) override;
};
