/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <mutex>
#include <vector>

#include "bdm_dist_matrix.h"
#include "hc_constraint.h"

/**
 * @brief 硬约束-最大提货节点数
 */
class HcMaxPickNodeCount : public HardConstraint {
 public:
  /**
   * @brief 最大提货节点数
   */
  const int max_pick_node_count;

  explicit HcMaxPickNodeCount(const int max_pick_node_count)
      : HardConstraint(HardConstrCode::kMaxPickNodeCount, 0, false, false),
        max_pick_node_count(max_pick_node_count) {};

  HardConstrScore eval(Load* load) override;

  [[nodiscard]] HcPrecheckVerdict precheck(const HcPrecheckInput& input) const override;
};

/**
 * @brief 硬约束-最大卸货节点数
 */
class HcMaxDropNodeCount : public HardConstraint {
 public:
  /**
   * @brief 最大卸货节点数
   */
  const int max_drop_node_count;

  explicit HcMaxDropNodeCount(const int max_drop_node_count)
      : HardConstraint(HardConstrCode::kMaxDropNodeCount, 0, false, false),
        max_drop_node_count(max_drop_node_count) {};

  HardConstrScore eval(Load* load) override;

  [[nodiscard]] HcPrecheckVerdict precheck(const HcPrecheckInput& input) const override;
};

/**
 * @brief 硬约束-可用车型
 */
class HcAvailableVehicle : public HardConstraint {
 public:
  HcAvailableVehicle() : HardConstraint(HardConstrCode::kAvailableVehicle, 0, false, true) {};

  HardConstrScore eval(Load* load) override;

  [[nodiscard]] HcPrecheckVerdict precheck(const HcPrecheckInput& input) const override;
};

/**
 * @brief 硬约束-时间窗
 */
class HcTimeWindow : public HardConstraint {
 public:
  explicit HcTimeWindow(const std::vector<const DistMatrix*>& dist_matrices)
      : HardConstraint(HardConstrCode::kTimeWindow, 0, true, true),
        dist_matrices(dist_matrices),
        matrix_len(dist_matrices.empty() ? 0 : dist_matrices.front()->matrix_len) {};

  HardConstrScore eval(Load* load) override;

  [[nodiscard]] HcPrecheckVerdict precheck_slot(const HcSlotPrecheckInput& input) const override;

 private:
  /**
   * @brief 全部车型的距离矩阵
   * @details 站间行驶时间取这些矩阵上的最小值, 与车辆占用状态无关; 为空时只比较窗口
   */
  const std::vector<const DistMatrix*> dist_matrices;
  /**
   * @brief 矩阵的边长
   */
  const std::size_t matrix_len;
  /**
   * @brief 两个位置之间的最短行驶时间
   * @details 取全部车型矩阵上的最小值; 首次调用时构建整张最小值表, 之后每次查表
   * @return -1 表示没有可用的距离矩阵
   */
  [[nodiscard]] std::int64_t min_travel_time(int orig_ind, int dest_ind) const;

  /**
   * @brief 最短行驶时间表的构建开关
   */
  mutable std::once_flag min_travel_time_once;
  /**
   * @brief 按矩阵边长展开的最短行驶时间表
   */
  mutable std::vector<std::int64_t> min_travel_time_matrix;
};
