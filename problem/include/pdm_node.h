/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <memory>
#include <unordered_set>
#include <vector>

#include "bdm_location.h"
#include "bdm_time_window.h"
#include "bdm_time_window_plan.h"
#include "c_constant.h"
#include "pdm_activity.h"
#include "pdm_order.h"
#include "pdm_predefine.h"

/**
 * @brief 节点可行服务开始时间的包络
 * @details 覆盖节点时间窗口集合内所有可行开始时间。多段窗口之间的空隙也落在包络内, 因此包络是真实
 * 可行区间的超集: 用它比较判出的不可行一定不可行。
 */
struct TimeWindowEnvelope {
  /**
   * @brief 包络下界: 窗口集合内最早的可行开始时间
   */
  std::int64_t early{0};
  /**
   * @brief 包络上界: 窗口集合内最晚的可行开始时间
   */
  std::int64_t late{0};
  /**
   * @brief 窗口集合是否非空
   * @details false 表示节点上已没有任何可行开始时间
   */
  bool feasible{false};
};

/**
 * @brief 节点上由活动链派生的缓存
 * @details 时间窗模式 id 升序去重后与其哈希一并缓存, 供时间窗缓存直接构建查找键;
 * 节点作业时间(固定时长 + 链上各订单作业时长)同为链的派生值, 共用同一个失效时机。
 * 活动链变更后由 Node::invalidate_derived_cache() 置脏, 下次取用时各自重算。
 */
struct NodeDerivedCache {
  /**
   * @brief 升序去重后的时间窗模式 id
   */
  std::vector<int> tw_pattern_ids;
  /**
   * @brief 对 tw_pattern_ids 计算的哈希, 与缓存键视图的哈希口径一致
   */
  std::uint64_t tw_pattern_hash_code{0};
  /**
   * @brief 节点作业时间, 单位: s
   */
  std::int64_t work_time{0};
  /**
   * @brief true 表示 tw_pattern_ids 与 tw_pattern_hash_code 需要重算
   */
  bool tw_pattern_ids_dirty{true};
  /**
   * @brief true 表示 work_time 需要重算
   */
  bool work_time_dirty{true};
};

/**
 * @brief node
 */
class Node {
 public:
  using UPtr = std::unique_ptr<Node>;
  using VecUPtr = std::vector<UPtr>;
  /**
   * @brief activity type
   */
  const ActivityType activity_type;
  /**
   * @brief location of the node
   */
  const Location* loc;
  /**
   * @brief plan time windows of the node
   */
  std::vector<TimeWindowPlan> ptws;
  /**
   * @brief 活动链派生值缓存, 链不变时读它代替遍历活动链
   */
  mutable NodeDerivedCache derived_cache;
  /**
   * @brief first activity in the node
   */
  Activity::UPtr first;
  /**
   * @brief last activity in the node
   */
  Activity* last;
  /**
   * @brief previous node
   */
  Node* prev;
  /**
   * @brief next node
   */
  UPtr next;
  /**
   * @brief distance for previous node to this node
   */
  std::int64_t travel_dist;
  /**
   * @brief time for previous node to this node
   */
  std::int64_t travel_time;

  Node(ActivityType activity_type, const Location* loc);

  Node(ActivityType activity_type, const Location* loc, Activity::UPtr activity);

  void set_travel_dist(std::int64_t _travel_dist);

  void set_travel_time(std::int64_t _travel_time);

  [[nodiscard]] bool hase_next() const { return this->next != nullptr; }

  [[nodiscard]] bool hase_prev() const { return this->prev != nullptr; }

  [[nodiscard]] bool is_pick() const { return this->activity_type == ActivityType::kPick; }

  [[nodiscard]] bool is_drop() const { return this->activity_type == ActivityType::kDrop; }

  void add_front_activity(Activity::UPtr activity);

  void add_back_activity(Activity::UPtr activity);

  /**
   * @brief 摘除 activity
   * @return true 表示该 node 已无 activity
   */
  bool remove_activity(Activity* activity);

  [[nodiscard]] std::vector<TimeWindow> intersection_time_windows() const;

  /**
   * @brief 收集节点上的订单
   * @param out 出参, 由调用方持有以便跨调用复用容量
   */
  void get_orders(std::vector<const Order*>& out) const;

  /**
   * @brief 收集节点上各订单的时间窗模式 id, 拼接时跳过相邻重复
   * @details 与 get_orders() 再逐个取模式 id 相比, 本方法只走一遍活动链、不落订单指针;
   * 相邻重复跳过只为少写一次缓冲, 返回的顺序仍与活动链一致, 不是规范形式,
   * 调用方需自行排序去重。
   * @param is_pick true 取提货时间窗模式, false 取卸货时间窗模式
   * @param out 出参, 由调用方持有以便跨调用复用容量
   * @throws std::logic_error 订单缺少时间窗模式 id
   */
  void get_time_window_pattern_ids(bool is_pick, std::vector<int>& out) const;

  /**
   * @brief 取活动链派生出的时间窗模式 id 集合与哈希, 结果缓存在本节点上
   * @details 首次取用或 activity 链变更后遍历一遍活动链并排序去重, 其余取用只返回缓存。
   * 提货节点取提货时间窗模式, 其余节点取卸货时间窗模式。
   * @returns 引用节点上的缓存, 只保证 tw_pattern_ids 与 tw_pattern_hash_code 已就绪
   * @throws std::logic_error 订单缺少时间窗模式 id
   */
  [[nodiscard]] const NodeDerivedCache& get_derived_cache() const;

  /**
   * @brief 使节点上的派生缓存失效
   * @details activity 链被直接改写(不经过 add_/remove_activity)后必须调用, 否则取到的是旧链的结论。
   */
  void invalidate_derived_cache() const;

  [[nodiscard]] std::int64_t get_work_time() const;

  [[nodiscard]] int get_activity_count() const;
};

namespace NodeFactory {
Node::UPtr create_pick_node(const Order* order, Activity::UPtr activity);

Node::UPtr create_drop_node(const Order* order, Activity::UPtr activity);

std::pair<Node::UPtr, Node::UPtr> create_pair_node(const Order* order);
}  // namespace NodeFactory

struct NodeOps {
  static Node* tail(const Node::UPtr& head);

  // 从链表中摘除子链 [from_ptr 指向的节点 ... to]
  // from_ptr: 即 Load::first_node 或 前驱节点->next
  // 执行后 from_ptr 指向 to 后面的节点
  // 返回: 被摘下的独立子链 (prev 已置 nullptr)
  static Node::UPtr splice_out(Node::UPtr& from_ptr, Node* to);

  // 将 chain 插入 after 后面
  // 自动修正 chain 内部所有 prev、以及 after->next 的 prev
  static void splice_in_after(Node* after, Node::UPtr chain);

  // 翻转独立链。返回新头 (原尾)。修正内部所有 prev
  static Node::UPtr reverse_chain(Node::UPtr chain);

  // 深度克隆整条链 [head ... 尾节点]
  // 克隆 node 标量属性、ptws、activity 子链, 修正 prev 与 related 指向
  // 返回: 新链的头节点 (prev 为 nullptr)
  static Node::UPtr deep_copy_chain(const Node* head);
};
