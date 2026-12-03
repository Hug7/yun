/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

class Problem;
class Solution;

/**
 * @brief repair 之后的全局车型重分配
 * @details 先按每个 Load 的最优车型分组直接锁定, 剩余 Load 与车辆槽位解指派问题;
 *          只改 Load 的车型, 不改订单与节点内容。
 * @pre 每个 Load 至少有一个可行车型, 且 Solution 当前占用未超过车辆容量。
 */
class VehicleAssigner {
 public:
  explicit VehicleAssigner(const Problem* _problem);

  /**
   * @brief 就地重分配车型
   * @return 目标值下降量; 未改善返回 0, Solution 不变
   */
  double call(Solution* sol) const;

 private:
  const Problem* problem;
};
