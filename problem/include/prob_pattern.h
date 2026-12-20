/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "pdm_load.h"
#include "pdm_node.h"
#include "pdm_parameter.h"
#include "pdm_segment.h"

/**
 * @brief segment 在 load 中的插入位置
 * @details pick_ind / drop_ind 是插入点前该类型 node 的数量, 取值 0..该类型 node 总数。
 * 插入点位于该区第 ind 个 node 之前: 0 为区首, 该类型 node 总数为区尾。
 */
struct InsertSlot {
  int pick_ind = 0;
  int drop_ind = 0;

  bool operator==(const InsertSlot&) const = default;
};

class PickDropPattern {
 protected:
  /**
   * @brief problem 参数
   */
  const Parameter* parameter;

 public:
  virtual ~PickDropPattern() = default;

  virtual Node* find_first_pick_node(Node::UPtr& node) const;

  virtual Node* find_last_pick_node(Node::UPtr& node) const;

  virtual Node* find_first_drop_node(Node::UPtr& node) const;

  virtual Node* find_last_drop_node(Node::UPtr& node) const;

  virtual Node* find_load_first_pick_node(Load* load) const;

  virtual Node* find_load_last_pick_node(Load* load) const;

  virtual Node* find_load_first_drop_node(Load* load) const;

  virtual Node* find_load_last_drop_node(Load* load) const;

  virtual Load::UPtr create_load(LoadContext* context) const = 0;

  virtual Load::UPtr deep_copy_load(const Load* other) const = 0;

  /**
   * @brief 向 load 追加一个 order，使其成为当前车次最后送达的 order
   * @details 写入该 order 的 pick/drop activity；pick 位置由 pattern 与 load_unload_policy 决定。
   * @return false 时 load 的 node / activity 链不变
   */
  virtual bool append_order_to_load(Load* load, const Order* order) const = 0;

  /**
   * @brief 枚举 segment 可插入 load 的位置
   * @return 空集合表示该 segment 无法插入此 load
   */
  virtual std::vector<InsertSlot> enumerate_insert_slots(Load* load,
                                                         const Segment* segment) const = 0;

  /**
   * @brief 将 segment 插入 load 的指定位置
   * @return 本次新增的 activities(提+卸), 供调用方 remove_activities 精确回滚; 空表示插入失败
   */
  virtual std::vector<Activity*> insert_segment_at(Load* load, const Segment* segment,
                                                   const InsertSlot& slot) const = 0;

  /**
   * @brief 估算 segment 插入各槽位后连接处的距离变化
   * @details 只依据插入位置与当前车型的距离矩阵估算, 不修改 load, 不检查任何约束, 也不创建
   * node/activity。不模拟同站点合并: 直接把 segment 当成夹在 anchor 与 successor 之间的整块,
   * 只取 segment 首/尾 drop 站点的两条连接边, 作为槽位排序用的启发式值。
   * @param load 要操作的车次
   * @param segment 要插入的segment
   * @param slots 由 enumerate_insert_slots 返回的槽位集合
   * @return 与 slots 一一对应的距离变化
   */
  virtual std::vector<std::int64_t> estimate_insert_delta_dists(
      Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const = 0;

  explicit PickDropPattern(const Parameter* _parameter) : parameter(_parameter) {}
};
