/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "bdm_vehicle.h"
#include "pdm_cache.h"
#include "pdm_cache_time_window.h"
#include "pdm_load_profile.h"
#include "pdm_node.h"
#include "pdm_parameter.h"
#include "se_scenario.h"

/**
 * @brief load context
 */
class LoadContext {
 public:
  /**
   * @brief scenario
   */
  const Scenario* scenario;

  /**
   * @brief 规划时间段
   */
  const PlanDatetimeRange* plan_datetime_range;

  /**
   * @brief problem 参数
   */
  const Parameter* parameter;

  /**
   * @brief 缓存
   * @details 同一请求的所有工作线程共享这一份: 并行阶段只读, 新增条目先落在任务私有的
   * StoreBuffer 上, 屏障之后由单线程归档进本表。
   */
  std::unique_ptr<Cache> cache;

  LoadContext(const Scenario* scenario, const Parameter* parameter);
};

/**
 * @brief 车次节点链上一个节点的订单活动顺序
 */
struct LoadRouteNodeOrders {
  ActivityType activity_type{ActivityType::kNone};
  std::vector<const Order*> orders;
};

/**
 * @brief 车次节点链上的订单活动顺序
 * @details nodes 按节点链顺序记录每个 pick / drop 节点, 节点内订单按 activity 链首到尾展开;
 *          链上每个订单在 pick 与 drop 各出现一次, 节点的先后关系即车次的实际行驶顺序。
 */
struct LoadRouteOrders {
  std::vector<LoadRouteNodeOrders> nodes;

  /** @brief 车次覆盖的订单, 按节点链上 drop 侧顺序, 每个订单出现一次 */
  [[nodiscard]] std::vector<const Order*> coverage_orders() const;
};

/**
 * @brief load
 * @details a complete delivery plan for orders
 */
class Load {
 public:
  using UPtr = std::unique_ptr<Load>;
  using VecUPtr = std::vector<UPtr>;
  /**
   * @brief load context
   */
  LoadContext* context;
  /**
   * @brief dist matrix code
   */
  const DistMatrixCode* dist_matrix_code;
  /**
   * @brief vehicle
   */
  const Vehicle* vehicle;
  /**
   * @brief first node of the load
   */
  Node::UPtr first_node;
  /**
   * @brief last node of the load
   */
  Node* last_node;
  /**
   * @brief route profile of the load
   */
  LoadRouteProfile::UPtr route_profile;
  /**
   * @brief constraint profile of the load
   */
  LoadConstrProfile::UPtr constr_profile;

  /**
   * @brief 任务私有的缓存写缓冲, 未挂载时为 nullptr(串行阶段直接读写冻结表)
   * @details 并行任务体创建 load 副本后挂载自己的写缓冲: 副本内部的重算结果落在这里,
   * 不触碰共享的冻结表。副本进入 solution 之前必须归档并清空。
   * 本字段不被深拷贝继承: 新副本的写缓冲由当前任务显式挂载。
   */
  CacheStoreBuffer* store_buffer{nullptr};

  explicit Load(LoadContext* context);

  explicit Load(const Load* other);

  virtual ~Load();

  void reset_route_profile() const;

  void change_vehicle(const Vehicle* _vehicle);

  [[nodiscard]] std::int64_t get_total_travel_dist() const;

  [[nodiscard]] std::int64_t get_total_travel_time() const;

  [[nodiscard]] double get_obj_val() const;

  [[nodiscard]] Bitset& get_available_vehicle_bitset() const;

  [[nodiscard]] bool is_infeasible() const;

  [[nodiscard]] bool is_feasible() const;

  [[nodiscard]] bool is_empty() const;

  [[nodiscard]] NodeTimeWindowStoreBuffer* get_node_tw_store_buffer() const;

  void update_node_dist_time() const;

  void update_start_node_dist_time() const;

  void update_end_node_dist_time() const;

  /**
   * @brief 沿节点链前推时间窗
   * @details 逐节点前推, 任一节点的窗口集合为空或首个计划已超时即返回 false;
   * 此时该节点之后的节点保留上一次推导写入的 ptws。
   * @return false 表示时间窗已不可行
   */
  [[nodiscard]] bool update_time_window() const;

  /**
   * @brief 节点的时间窗口包络
   * @details 包络是节点可行开始作业时间的上、下界, 与车型、距离矩阵无关。
   * - 开始作业口径(kStartByLate): 每段窗口都可用。下界取首段窗口的 early, 上界取末段窗口的 late。
   * - 完成作业口径(kFinishByLate): 只有窗长放得下本次作业(work_time <= late - early)的窗口可用,
   *   可用窗口内的可行开始区间为 [early, late - work_time]。下界取最早的可用窗口的 early,
   *   上界取最晚的可用窗口的 late - work_time。
   * @param node 链上的节点
   * @return feasible=false 表示没有可用窗口: 窗口集合为空, 或完成作业口径下全部窗口都不可用
   */
  [[nodiscard]] TimeWindowEnvelope node_time_window_envelope(const Node* node) const;

  /**
   * @brief 从 load 中摘除 activities
   * @details activities 需按 order 成对给出(提+卸); 摘除后若 node 已无 activity,
   * 则同步摘除该 node(首尾哨兵除外)
   */
  void remove_activities(const std::vector<Activity*>& activities) const;

  [[nodiscard]] std::vector<Node*> unfold_node_linked() const;

  [[nodiscard]] std::vector<TimeWindowPlan> infer_time_window_plans() const;

  void fill_locations(std::vector<const Location*>& locations) const;

  /**
   * @brief 收集车次节点链上的订单活动顺序
   * @details 节点按链顺序, 节点内按 activity 链首到尾展开; 空车次 nodes 为空。
   */
  void fill_route_orders(LoadRouteOrders& route_orders) const;

  [[nodiscard]] virtual const std::vector<std::int64_t>& get_peak_load_dims() const = 0;

  [[nodiscard]] virtual const std::vector<std::int64_t>& get_total_load_dims() const = 0;

  virtual int get_pick_node_count() = 0;

  virtual int get_drop_node_count() = 0;

  virtual LabelsetValueBitset* get_pick_loc_labelset_value_bitset() = 0;

  virtual LabelsetValueBitset* get_drop_loc_labelset_value_bitset() = 0;

  virtual LabelsetValueBitset* get_order_labelset_value_bitset() = 0;

  /**
   * @brief 收集车次上的全部订单
   * @details 顺序不保证; 只保证全部订单各出现一次.
   */
  virtual std::vector<const Order*> get_orders();

  virtual void fill_orders(std::vector<const Order*>& orders) = 0;

  virtual std::vector<Activity*> get_pick_activities() = 0;

  [[nodiscard]] virtual int get_order_count() const = 0;

  [[nodiscard]] virtual int get_activity_count() const = 0;

  [[nodiscard]] virtual bool more_pick_nodes() const = 0;

  [[nodiscard]] virtual bool more_drop_nodes() const = 0;

 protected:
  [[nodiscard]] const std::vector<std::int64_t>& get_peak_load_dims_sp() const;

  [[nodiscard]] const std::vector<std::int64_t>& get_peak_load_dims_sd() const;

  [[nodiscard]] const std::vector<std::int64_t>& get_peak_load_dims_mp() const;

  [[nodiscard]] int get_pick_node_count_sp() const;

  [[nodiscard]] int get_pick_node_count_mp() const;

  [[nodiscard]] int get_drop_node_count_sd() const;

  [[nodiscard]] int get_drop_node_count_md() const;

  [[nodiscard]] LabelsetValueBitset* get_pick_loc_labelset_value_bitset_sp() const;

  [[nodiscard]] LabelsetValueBitset* get_pick_loc_labelset_value_bitset_mp() const;

  [[nodiscard]] LabelsetValueBitset* get_drop_loc_labelset_value_bitset_sd() const;

  [[nodiscard]] LabelsetValueBitset* get_drop_loc_labelset_value_bitset_md() const;

  [[nodiscard]] LabelsetValueBitset* get_order_labelset_value_bitset_sp() const;

  [[nodiscard]] LabelsetValueBitset* get_order_labelset_value_bitset_sd() const;

  [[nodiscard]] LabelsetValueBitset* get_order_labelset_value_bitset_mp() const;

  /**
   * @brief 沿节点链前推时间窗
   * @param stop_on_infeasible 为 true 时在首个不可行节点处返回, 其后节点的 ptws 保持原值
   * @return 链上全部节点都可行时返回 true
   */
  [[nodiscard]] bool propagate_time_window(bool stop_on_infeasible) const;
};
