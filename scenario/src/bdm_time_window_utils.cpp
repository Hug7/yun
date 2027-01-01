/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "bdm_time_window_utils.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

#include "bdm_time_window.h"
#include "bdm_time_window_plan.h"

// ====== implement of TimeWindowInfer ======
TimeWindowPlan TimeWindowInfer::forward_s_s(const TimeWindowPlan& pre_node_plan_tw,
                                            const std::int64_t cost_time,
                                            const std::int64_t work_time, const TimeWindow& ori_tw,
                                            const TimeWindowMode mode) {
  TimeWindowPlan cur_tw;

  const std::int64_t plan_early_arr = pre_node_plan_tw.early_depart + cost_time;
  const std::int64_t plan_late_arr = pre_node_plan_tw.late_depart + cost_time;
  // 最晚到达时刻: 开始作业口径取窗口 late, 完成作业口径扣掉作业时长
  const std::int64_t latest_arr = latest_arrival(ori_tw, work_time, mode);

  if (plan_early_arr <= latest_arr) {
    if (plan_late_arr >= ori_tw.early) {
      cur_tw.early_arr = std::max(plan_early_arr, ori_tw.early);
      cur_tw.late_arr = std::min(plan_late_arr, latest_arr);
      cur_tw.early_depart = cur_tw.early_arr + work_time;
      cur_tw.late_depart = cur_tw.late_arr + work_time;
    } else {
      // wait time case
      cur_tw.early_arr = plan_late_arr;
      cur_tw.late_arr = plan_late_arr;
      cur_tw.early_depart = ori_tw.early + work_time;
      cur_tw.late_depart = ori_tw.early + work_time;
      cur_tw.wait_time = ori_tw.early - plan_late_arr;
    }
  } else {
    // over time case
    cur_tw.early_arr = plan_early_arr;
    cur_tw.late_arr = plan_early_arr;
    cur_tw.early_depart = plan_early_arr + work_time;
    cur_tw.late_depart = plan_early_arr + work_time;
    cur_tw.over_time = plan_early_arr - latest_arr;
  }

  return cur_tw;
}

void TimeWindowInfer::forward_s_m(const TimeWindowPlan& pre_node_plan_tw,
                                  const std::int64_t cost_time, const std::int64_t work_time,
                                  const std::vector<TimeWindow>& ori_tws,
                                  std::vector<TimeWindowPlan>& plan_node_tws,
                                  const TimeWindowMode mode) {
  bool non_wait_over_flag = false;
  const std::size_t plan_node_tws_len = plan_node_tws.size();
  if (plan_node_tws_len > 1 ||
      (plan_node_tws_len > 0 && plan_node_tws[0].is_zero_wait_over_time())) {
    non_wait_over_flag = true;
  }

  const std::int64_t plan_early_arr = pre_node_plan_tw.early_depart + cost_time;
  const std::int64_t plan_late_arr = pre_node_plan_tw.late_depart + cost_time;

  for (const auto& cur_ori_tw : ori_tws) {
    // 完成作业口径下窗内放不下本次作业: 该窗口不产生任何候选
    if (!is_window_usable(cur_ori_tw, work_time, mode)) {
      continue;
    }
    const std::int64_t latest_arr = latest_arrival(cur_ori_tw, work_time, mode);
    if (plan_late_arr < cur_ori_tw.early) {
      // case: wait time
      if (non_wait_over_flag) {
        break;
      }
      if (plan_node_tws_len == 0 ||
          (plan_node_tws[0].over_time > 0 ||
           (cur_ori_tw.early - plan_late_arr) < plan_node_tws[0].wait_time)) {
        plan_node_tws.clear();
        plan_node_tws.push_back(
            forward_s_s(pre_node_plan_tw, cost_time, work_time, cur_ori_tw, mode));
      }
    } else if (plan_early_arr > latest_arr) {
      // case: over time
      if (non_wait_over_flag) {
        continue;
      }
      if (plan_node_tws_len == 0 || (plan_node_tws[0].wait_time == 0 &&
                                     (plan_early_arr - latest_arr) < plan_node_tws[0].over_time)) {
        plan_node_tws.clear();
        plan_node_tws.push_back(
            forward_s_s(pre_node_plan_tw, cost_time, work_time, cur_ori_tw, mode));
      }
    } else {
      if (!non_wait_over_flag) {
        plan_node_tws.clear();
        non_wait_over_flag = true;
      }
      plan_node_tws.push_back(
          forward_s_s(pre_node_plan_tw, cost_time, work_time, cur_ori_tw, mode));
    }
  }
}

std::vector<TimeWindowPlan> TimeWindowInfer::forward(
    const std::vector<TimeWindowPlan>& pre_node_plan_tws, const std::int64_t cost_time,
    const std::int64_t work_time, const std::vector<TimeWindow>& ori_tws,
    const TimeWindowMode mode) {
  std::vector<TimeWindowPlan> plan_node_tws;
  forward_into(pre_node_plan_tws, cost_time, work_time, ori_tws, plan_node_tws, mode);
  return plan_node_tws;
}

void TimeWindowInfer::forward_into(const std::vector<TimeWindowPlan>& pre_node_plan_tws,
                                   const std::int64_t cost_time, const std::int64_t work_time,
                                   const std::vector<TimeWindow>& ori_tws,
                                   std::vector<TimeWindowPlan>& out, const TimeWindowMode mode) {
  out.clear();
  for (const auto& pre_node_plan_tw : pre_node_plan_tws) {
    forward_s_m(pre_node_plan_tw, cost_time, work_time, ori_tws, out, mode);
  }
}

std::optional<TimeWindow> TimeWindowUntils::intersection(const TimeWindow& tw_a,
                                                         const TimeWindow& tw_b) {
  const std::int64_t tmp_early = std::max(tw_a.early, tw_b.early);
  const std::int64_t tmp_late = std::min(tw_a.late, tw_b.late);
  if (tmp_early >= tmp_late) {
    return std::nullopt;
  }
  return TimeWindow(tmp_early, tmp_late);
}

std::vector<TimeWindow> TimeWindowUntils::intersection_tws_arr(
    const std::vector<const std::vector<TimeWindow>*>& tws_arr) {
  if (tws_arr.empty()) {
    return {};
  }
  // 任一分组为空（或指针为空）时交集必然为空；否则下面的取下标会越界
  for (const auto* tws : tws_arr) {
    if (tws == nullptr || tws->empty()) {
      return {};
    }
  }
  // 时间窗集合大小
  const std::size_t n = tws_arr.size();
  // 每个向量当前的读取位置
  std::vector<std::size_t> idx(n, 0);
  // 时间窗交集结果
  std::vector<TimeWindow> res;

  while (true) {
    // 获取最大最小时间窗
    std::int64_t cur_max_early = (*tws_arr[0])[idx[0]].early;
    std::int64_t cur_min_late = (*tws_arr[0])[idx[0]].late;
    std::size_t cur_min_late_ind = 0;
    for (std::size_t u = 1; u < n; ++u) {
      const TimeWindow& cand = (*tws_arr[u])[idx[u]];
      cur_max_early = std::max(cur_max_early, cand.early);
      if (cur_min_late > cand.late) {
        cur_min_late = cand.late;
        cur_min_late_ind = u;
      }
    }
    // 记录交集时间窗
    if (cur_min_late > cur_max_early) {
      res.emplace_back(cur_max_early, cur_min_late);
    }
    // 推进选中的向量
    if (++idx[cur_min_late_ind] >= (*tws_arr[cur_min_late_ind]).size()) {
      break;
    }
  }

  return res;
}

void TimeWindowUntils::append_merged(std::vector<TimeWindow>& res, const std::int64_t early,
                                     const std::int64_t late) {
  if (!res.empty() &&
      (early - res.back().late) <= TimeWindowParameter::kIntervalSecsContinuousTimeBucket) {
    res.back().late = std::max(res.back().late, late);
    return;
  }
  res.emplace_back(early, late);
}

std::int64_t TimeWindowUntils::gap(const std::vector<TimeWindow>& tws_a,
                                   const std::vector<TimeWindow>& tws_b) {
  // 任一侧为空: 视为没有时间约束, 与任何时间窗都"重叠"
  if (tws_a.empty() || tws_b.empty()) {
    return 0;
  }
  std::int64_t min_gap = std::numeric_limits<std::int64_t>::max();
  for (const auto& tw_a : tws_a) {
    for (const auto& tw_b : tws_b) {
      // 区间间隙: 重叠(含端点相接)时为 0, 否则取最近端点的差
      const std::int64_t cur_gap =
          std::max({tw_b.early - tw_a.late, tw_a.early - tw_b.late, std::int64_t{0}});
      min_gap = std::min(min_gap, cur_gap);
    }
  }
  return min_gap;
}

std::vector<TimeWindow> TimeWindowUntils::merge_time_windows(const std::vector<TimeWindow>& tws) {
  std::vector<TimeWindow> res_tws;
  res_tws.reserve(tws.size());
  for (const auto& tw : tws) {
    append_merged(res_tws, tw.early, tw.late);
  }
  return res_tws;
}
