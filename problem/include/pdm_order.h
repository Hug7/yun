/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "bdm_cargo_order.h"
#include "bdm_common.h"
#include "bdm_location.h"
#include "bdm_time_window.h"
#include "pdm_parameter.h"
#include "se_scenario.h"

class TimeWindowPatternRegistry;

/**
 * @brief 订单-problem层
 */
class Order {
 public:
  using UPtr = std::unique_ptr<Order>;
  /**
   * @brief order ind
   */
  const int ind;
  /**
   * @brief cargo orders
   */
  std::vector<CargoOrder*> cargo_orders;
  /**
   * @brief pick location
   */
  const Location* pick_loc;
  /**
   * @brief drop location
   */
  const Location* drop_loc;
  /**
   * @brief pick time windows
   */
  std::vector<TimeWindow> pick_time_windows;
  /**
   * @brief drop time windows
   */
  std::vector<TimeWindow> drop_time_windows;
  /**
   * @brief 提货时间窗在登记表中的模式 id
   * @details 时间窗内容相同则 id 相同; 节点时间窗缓存用它替代订单身份构成缓存键
   */
  int pick_tw_pattern_id{-1};
  /**
   * @brief 卸货时间窗在登记表中的模式 id
   */
  int drop_tw_pattern_id{-1};
  /**
   * @brief pick work time
   */
  std::int64_t pick_work_time;
  /**
   * @brief drop work time
   */
  std::int64_t drop_work_time;
  /**
   * @brief 订单明细属性
   */
  std::vector<std::int64_t> dim_vals;
  /**
   * @brief 订单明细标签集合值
   */
  LabelsetValue::UPtr labelset_value;
  /**
   * @brief 订单明细标签集合值位图
   */
  LabelsetValueBitset::UPtr labelset_value_bitset;
  /**
   * @brief available vehicle bitset
   */
  Bitset available_vehicle_bitset;

  Order(const PlanDatetimeRange* plan_datetime_range, int ind,
        std::vector<CargoOrder*>& cargo_orders, std::vector<std::int64_t>& dim_vals,
        LabelsetValue::UPtr labelset_value, LabelsetValueBitset::UPtr labelset_value_bitset,
        Bitset available_vehicle_bitset, TimeWindowPatternRegistry* pattern_registry);

  ~Order();
};

namespace OrderFactory {
/**
 * @brief 创建order
 * @param cargo_orders cargo order列表
 * @param ind order的索引
 * @param plan_datetime_range 规划时间范围
 * @param scenario 场景
 * @param pattern_registry 时间窗模式登记表
 * @return order对象
 */
Order::UPtr creat_order(std::vector<CargoOrder*>& cargo_orders, int ind,
                        const PlanDatetimeRange* plan_datetime_range, const Scenario* scenario,
                        TimeWindowPatternRegistry* pattern_registry);
/**
 * @brief 创建临时order
 * @param cargo_orders cargo order列表
 * @param plan_datetime_range 规划时间范围
 * @param scenario 场景
 * @param pattern_registry 时间窗模式登记表
 * @return 临时order对象
 */
Order::UPtr creat_tmp_order(std::vector<CargoOrder*>& cargo_orders,
                            const PlanDatetimeRange* plan_datetime_range, const Scenario* scenario,
                            TimeWindowPatternRegistry* pattern_registry);
}  // namespace OrderFactory
