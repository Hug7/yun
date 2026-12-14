/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "cc_manager.h"
#include "hc_manager.h"
#include "pdm_load.h"
#include "pdm_parameter.h"
#include "pdm_time_window_pattern.h"
#include "prob_pattern.h"
#include "prob_policy.h"
#include "sc_manager.h"
#include "se_scenario.h"

class Solution;

/**
 * @brief 问题定义
 * @details 场景与参数下的一套约束与偏好：对一个 Load 求值，得到它是否可行、代价多少。
 */
class Problem {
 public:
  const Scenario* scenario;

  Parameter* parameter;

  std::unique_ptr<LoadUnloadPolicy> lu_policy;

  std::unique_ptr<PickDropPattern> pd_pattern;

  /**
   * @brief 订单时间窗模式登记表
   * @details build_orders 与 precheck 等产出 Order 的时间窗落在同一个 pattern id 空间里。
   */
  TimeWindowPatternRegistry tw_pattern_registry;

  std::unique_ptr<LoadContext> load_context;

  std::unique_ptr<HardConstraintManager> hc_manager;

  std::unique_ptr<SoftConstraintManager> sc_manager;

  std::unique_ptr<CostConstraintManager> cc_manager;

  Problem(const Scenario* scenario, Parameter* parameter);

  ~Problem();

  /**
   * @brief 计算解的目标值
   * @details 车次目标值之和 + 未指派订单惩罚; 惩罚系数取自 parameter。
   */
  [[nodiscard]] double total_obj_val(const Solution& sol) const;

  /**
   * @brief 用指定系数计算解的目标值
   * @details 供不持有 Problem 实例的调用方复用同一公式。
   */
  [[nodiscard]] static double total_obj_val(const Solution& sol,
                                            const SolutionConstraints& constraints);

  /**
   * @brief 评价约束并写回 load->constr_profile
   * @details 结果落在 Load 自身上，供后续 is_feasible / obj_val 判断
   */
  void eval_load(Load* load) const;

  /**
   * @brief 评价约束并返回一份新的约束 profile，不写回 load
   * @details 用于试插、试换车型等"不落地"的评估；调用方持有返回的 profile
   */
  LoadConstrProfile::UPtr evaluate(Load* load) const;

 private:
  /**
   * @brief 评价约束流程
   * @details 分别被 eval_load 与 evaluate 使用，并且差别仅在于 profile 的归属
   */
  void eval_into(Load* load, const LoadConstrProfile::UPtr& constr_profile) const;
};
