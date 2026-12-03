/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "algo_alns_repair_operator.h"
#include "c_constant.h"
#include "c_random_utils.h"

/**
 * @brief alns repair算子`RepairNoiseGreedy`的参数
 */
struct AlnsRepairNoiseGreedyParam {
  /**
   * @brief 随机种子
   */
  int random_seed{RandomParameter::DEFAULT_RANDOM_SEED};
  /**
   * @brief 噪声强度, 噪声值在 [-noise_strength, noise_strength] 内均匀抽取
   */
  double noise_strength{0.1};
  /**
   * @brief 噪声幅度的绝对下限, 与代价增量同量纲
   */
  double min_noise_scale{1.0};
};

/**
 * @brief alns repair算子相对噪声贪心修复
 * @details 每轮给全部可行候选加上与自身代价成比例的随机噪声, 落实噪声成本最小者;
 * 每轮重新抽取噪声, 使不同轮次选出的插入顺序不同
 */
class AlnsRepairNoiseGreedy : public AlnsRepairOperator {
 public:
  /**
   * @brief 结构化参数
   */
  const AlnsRepairNoiseGreedyParam parameter;
  /**
   * @brief 随机数
   */
  RandomUtils::UPtr random;

  explicit AlnsRepairNoiseGreedy(const SolverContext* _context,
                                 ParallelExecutor* _parallel_executor,
                                 const AlnsRepairNoiseGreedyParam& _parameter);

  void execute(RepairMatrix* repair_matrix) override;

  [[nodiscard]] std::string format_parameters() const override;
};
