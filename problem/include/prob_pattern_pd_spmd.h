/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "prob_pattern.h"

class PatternSPMD : public PickDropPattern {
 public:
  explicit PatternSPMD(const Parameter* _parameter) : PickDropPattern(_parameter) {}

  Node* find_load_last_pick_node(Load* load) const override;

  Node* find_load_first_drop_node(Load* load) const override;

  Load::UPtr create_load(LoadContext* context) const override;

  Load::UPtr deep_copy_load(const Load* other) const override;

  bool append_order_to_load(Load* load, const Order* order) const override;

  std::vector<InsertSlot> enumerate_insert_slots(Load* load, const Segment* segment) const override;

  std::vector<Activity*> insert_segment_at(Load* load, const Segment* segment,
                                           const InsertSlot& slot) const override;

  std::vector<std::int64_t> estimate_insert_delta_dists(
      Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const override;

  /**
   * @brief 估算把 segment 整块插入 anchor 之后, 两端连接处的距离变化
   * @details 不模拟同站点合并, 直接用 segment 首/尾 drop 站点与 anchor、successor 算两条连接边,
   * 作为槽位排序用的启发式值。全程只读, 不创建 node/activity。
   * @param dist_matrix 当前车型的距离矩阵
   * @param anchor 新片段插在 anchor 之后
   * @param first_drop_loc segment 内第一个 drop 站点
   * @param last_drop_loc segment 内最后一个 drop 站点
   */
  static std::int64_t estimate_drop_delta_dist(const DistMatrix& dist_matrix, const Node* anchor,
                                               const Location* first_drop_loc,
                                               const Location* last_drop_loc);
};
