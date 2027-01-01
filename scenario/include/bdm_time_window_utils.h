/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "bdm_time_window.h"
#include "bdm_time_window_plan.h"

namespace TimeWindowInfer {
/**
 * @brief 节点最晚到达(开始作业)时刻
 * @details 开始作业口径取窗口的 late; 完成作业口径取 late - work_time
 */
[[nodiscard]] inline std::int64_t latest_arrival(const TimeWindow& ori_tw, std::int64_t work_time,
                                                 TimeWindowMode mode) {
  return mode == TimeWindowMode::kFinishByLate ? ori_tw.late - work_time : ori_tw.late;
}

/**
 * @brief 窗口内能否放下本次作业
 * @details 开始作业口径下窗口总是可用; 完成作业口径要求 work_time <= late - early
 */
[[nodiscard]] inline bool is_window_usable(const TimeWindow& ori_tw, std::int64_t work_time,
                                           TimeWindowMode mode) {
  return mode != TimeWindowMode::kFinishByLate || work_time <= ori_tw.late - ori_tw.early;
}

/**
 * @brief 单窗口前推
 * @pre mode 为 kFinishByLate 时 work_time <= ori_tw.late - ori_tw.early, 即窗口可用
 */
TimeWindowPlan forward_s_s(const TimeWindowPlan& pre_node_plan_tw, std::int64_t cost_time,
                           std::int64_t work_time, const TimeWindow& ori_tw,
                           TimeWindowMode mode = TimeWindowMode::kStartByLate);

/**
 * @brief 多窗口前推
 * @details 完成作业口径下先剔除不可用的窗口, 只对可用窗口生成计划
 */
void forward_s_m(const TimeWindowPlan& pre_node_plan_tw, std::int64_t cost_time,
                 std::int64_t work_time, const std::vector<TimeWindow>& ori_tws,
                 std::vector<TimeWindowPlan>& plan_node_tws,
                 TimeWindowMode mode = TimeWindowMode::kStartByLate);

std::vector<TimeWindowPlan> forward(const std::vector<TimeWindowPlan>& pre_node_plan_tws,
                                    std::int64_t cost_time, std::int64_t work_time,
                                    const std::vector<TimeWindow>& ori_tws,
                                    TimeWindowMode mode = TimeWindowMode::kStartByLate);

/**
 * @brief 前推时间窗并写入 out
 * @details 复用 out 已分配的容量; 返回后 out 只含有本次前推的计划。
 * out 不能与 pre_node_plan_tws 指向同一对象。
 */
void forward_into(const std::vector<TimeWindowPlan>& pre_node_plan_tws, std::int64_t cost_time,
                  std::int64_t work_time, const std::vector<TimeWindow>& ori_tws,
                  std::vector<TimeWindowPlan>& out,
                  TimeWindowMode mode = TimeWindowMode::kStartByLate);
}  // namespace TimeWindowInfer

namespace TimeWindowUntils {
/**
 * @brief get intersection of two time windows
 * @details if tw_a and tw_b are not intersected, return std::nullopt
 */
[[nodiscard]] std::optional<TimeWindow> intersection(const TimeWindow& tw_a,
                                                     const TimeWindow& tw_b);

/**
 * @brief 对多段时间窗求交集
 * @details 如果没有交集, 返回空数组. 已知 std::vector<TimeWindow> 是时间连续的
 */
[[nodiscard]] std::vector<TimeWindow> intersection_tws_arr(
    const std::vector<const std::vector<TimeWindow>*>& tws_arr);

/**
 * @brief merge continuous time windows
 * @details 入参按值接收(调用方用 std::move 传入), 结果按时间有序
 */
[[nodiscard]] std::vector<TimeWindow> merge_time_windows(const std::vector<TimeWindow>& tws);

/**
 * @brief 把 [early, late] 并入有序结果集, 与前一段间隔不超过阈值时合并
 */
void append_merged(std::vector<TimeWindow>& res, std::int64_t early, std::int64_t late);

/**
 * @brief 两个有序时间窗集合之间的最近间隙
 * @details 两个集合中距离最近的一对区间之间的间隙; 区间重叠(含端点相接)时记 0。
 * 任一集合为空时视为该侧没有时间约束, 返回 0。
 */
[[nodiscard]] std::int64_t gap(const std::vector<TimeWindow>& tws_a,
                               const std::vector<TimeWindow>& tws_b);
}  // namespace TimeWindowUntils
