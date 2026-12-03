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
 * @brief 车次某一侧连续 node 上的片段区间
 */
struct RuinNodeSpan {
  /**
   * @brief 片段起点在该侧连续 node 中的下标
   */
  int start;
  /**
   * @brief 片段覆盖的 node 数
   */
  int length;
};

/**
 * @brief 在长度为 `node_count` 的连续 node 序列中随机取一个片段
 * @details 起点取 `[0, node_count-1]` 均匀, 长度取 `[1, node_count-start]` 均匀
 * @param node_count 该侧连续 node 数, 调用方需保证 `>= 1`
 * @param random 随机源
 * @return 片段区间
 */
RuinNodeSpan select_ruin_node_span(int node_count, RandomUtils& random);

/**
 * @brief alns ruin算子`RuinRandomSegmentRemoval`的参数
 */
struct AlnsRuinRandomSegmentRemovalParam {
  /**
   * @brief 随机种子
   */
  int seed{RandomParameter::DEFAULT_RANDOM_SEED};
  /**
   * @brief 目标移除订单数的最小比例
   */
  double min_rate{0.1};
  /**
   * @brief 目标移除订单数的最大比例
   */
  double max_rate{0.3};
  /**
   * @brief 本次最多破坏的车次数
   */
  int max_ruin_load_count{5};
  /**
   * @brief Shaw 补选参数
   */
  AlnsRuinShawRemovalParam shaw;
};

/**
 * @brief alns ruin算子随机片段移除
 * @details 逐条随机遍历车次, 取提/卸 node 数较多的一侧, 在该侧连续 node
 * 上随机取片段并移除片段内的订单
 */
class AlnsRuinRandomSegmentRemoval : public AlnsRuinOperator {
 public:
  /**
   * @brief 结构化参数
   */
  const AlnsRuinRandomSegmentRemovalParam parameter;
  /**
   * @brief 随机数
   */
  RandomUtils::UPtr segment_random;
  explicit AlnsRuinRandomSegmentRemoval(const SolverContext* _context,
                                        const OrderRelationshipGraph* _order_relationship_graph,
                                        const AlnsRuinRandomSegmentRemovalParam& _parameter);

  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> execute(Solution* sol) override;

  [[nodiscard]] std::string format_parameters() const override;
};
