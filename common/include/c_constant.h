/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <magic_enum/magic_enum.hpp>
#include <string>
#include <unordered_map>
#include <utility>

enum class CalendarType {
  kPick,
  kDrop,
  kRestrict,
};

static inline const std::unordered_map<std::string, CalendarType> kCalendarTypeMap = {
    {"PICK", CalendarType::kPick},
    {"DROP", CalendarType::kDrop},
    {"RESTRICT", CalendarType::kRestrict},
};

enum class CalendarTimeRangeType {
  kDaily,
  kWeekly,
};

enum class ActivityType {
  kPick,
  kDrop,
  kStart,
  kEnd,
  kNone,  // 必须放在最后，在部分场景用于计数，如应用在WorkEffect
};

static inline const std::unordered_map<std::string, ActivityType> kActivityTypeMap = {
    {"PICK", ActivityType::kPick},
    {"DROP", ActivityType::kDrop},
};

enum class PickDropPatternType {
  // single pick location and multi drop locations
  kSpmd,
  // multi pick locations and multi drop locations
  kMpmd,
  // multi pick locations and single drop locations
  kMpsd,
  // interleaved pickup and delivery
  kPdp,
};

enum class LoadUnloadPolicyType {
  // first pick last drop
  kFilo,
  // first pick last drop
  kFifo,
  // unlimited
  kNone,
};

enum class TimeWindowMode {
  // 开始作业不晚于时间窗的 late
  kStartByLate,
  // 完成作业不晚于时间窗的 late
  kFinishByLate,
};

namespace magic_enum::customize {
template <>
constexpr customize_t enum_name<ActivityType>(ActivityType value) noexcept {
  switch (value) {
    case ActivityType::kPick:
      return "PICK";
    case ActivityType::kDrop:
      return "DROP";
    case ActivityType::kStart:
      return "START";
    case ActivityType::kEnd:
      return "END";
    case ActivityType::kNone:
      return "NONE";
  }
  return invalid_tag;
}
template <>
constexpr customize_t enum_name<PickDropPatternType>(PickDropPatternType value) noexcept {
  switch (value) {
    case PickDropPatternType::kSpmd:
      return "SPMD";
    case PickDropPatternType::kMpmd:
      return "MPMD";
    case PickDropPatternType::kMpsd:
      return "MPSD";
    case PickDropPatternType::kPdp:
      return "PDP";
  }
  return invalid_tag;
}
template <>
constexpr customize_t enum_name<LoadUnloadPolicyType>(LoadUnloadPolicyType value) noexcept {
  switch (value) {
    case LoadUnloadPolicyType::kFilo:
      return "FILO";
    case LoadUnloadPolicyType::kFifo:
      return "FIFO";
    case LoadUnloadPolicyType::kNone:
      return "NONE";
  }
  return invalid_tag;
}
template <>
constexpr customize_t enum_name<TimeWindowMode>(TimeWindowMode value) noexcept {
  switch (value) {
    case TimeWindowMode::kStartByLate:
      return "START_BY_LATE";
    case TimeWindowMode::kFinishByLate:
      return "FINISH_BY_LATE";
  }
  return invalid_tag;
}
}  // namespace magic_enum::customize

namespace Delimiter {
/**
 * @brief delimiter of calendar time range
 */
inline const std::string kCalendarTimeRange = ";";
/**
 * @brief delimiter of time window
 */
inline const std::string kTimeWindow = ";";
}  // namespace Delimiter

namespace RandomParameter {
/**
 * @brief 默认随机种子
 * @details 各模块未显式配置种子时统一使用该值
 */
constexpr int kDefaultRandomSeed = 37;
}  // namespace RandomParameter

namespace DistMatrixParameter {
/**
 * @brief maximum driving distance, unit: m
 * @details representative 60000 km
 */
constexpr std::int64_t kMaxDistance = 60000000;
/**
 * @brief maximum driving time, unit: s
 * @details representative 1000 h
 */
constexpr std::int64_t kMaxTime = 3600000;
}  // namespace DistMatrixParameter

namespace LocationParameter {
/**
 * @brief default location code
 */
inline const std::string kDefaultLocationCode = "default";
}  // namespace LocationParameter

namespace WorkPlanParameter {
/**
 * @brief default calendar time range, eq. [00:00, 23:59]
 */
constexpr std::pair<int, int> kDefaultCalendarTimeRange = std::make_pair(0, 86340);
/**
 * @brief default work effect quantity
 */
constexpr double kDefaultWorkEffectQuantity = 0.0;
/**
 * @brief precision of work effect quantity
 */
constexpr int kWorkEffectQuantityPrecision = 4;
}  // namespace WorkPlanParameter

namespace TimeWindowParameter {
/**
 * @brief default plan datetime range (start), unit: s
 * @details representative 1970-01-01 00:00
 */
constexpr std::int64_t kDefaultPlanDatetimeRangeStart = -28800;
/**
 * @brief default paln datetime range (end), unit: s
 * @details representative 2096-11-16 02:00
 */
constexpr std::int64_t kDefaultPlanDatetimeRangeEnd = 4003840810;
/**
 * @brief default early time, unit: s
 * @details representative 1970-01-01 00:00
 */
constexpr std::int64_t kDefaultEarlyTime = -28800;
/**
 * @brief default early time, unit: s
 * @details representative 2096-11-16 02:00
 */
constexpr std::int64_t kDefaultLateTime = 4003840810;
/**
 * @brief max interval of continuous time bucket, unit: s
 */
constexpr int kIntervalSecsContinuousTimeBucket = 600;
}  // namespace TimeWindowParameter

namespace HardConstraintParameter {
/**
 * @brief default hard constraint: max number of pick nodes in load
 */
constexpr int kDefaultMaxPickNodeCount = 0;
/**
 * @brief default hard constraint: max number of drop nodes in load
 */
constexpr int kDefaultMaxDropNodeCount = 0;

}  // namespace HardConstraintParameter

namespace SoftConstraintParameter {
/**
 * @brief cost constraint "sc_dist" default distance factor
 * @details enable constraint if greater than 0
 */
constexpr int kScDistDefaultDistFactor = 0;

}  // namespace SoftConstraintParameter

namespace CostConstraintParameter {
/**
 * @brief cost constraint "cc_dist" default distance factor
 * @details enable constraint if greater than 0
 */
constexpr int kCcDistDefaultDistFactor = 0;

}  // namespace CostConstraintParameter

namespace LoadParameter {
/**
 * @brief default load object value
 */
constexpr double kInitLoadObjVal = 1000000000.0;
}  // namespace LoadParameter

namespace CacheParameter {
/**
 * @brief 构造时预分配的桶位数, 与容量上限无关(上限见 PICK_DROP_MAX_ENTRY_COUNT)
 */
static constexpr int kPickDropReservedEntryCount = 50000;
/**
 * @brief 时间窗冻结表 pick/drop 的条目上限, 达到后按水位回收
 * @details 键已收窄为时间窗模式 id 集合, 条目数只与时间窗内容组合相关; 该上限仅兜底
 * 退化输入, 保证任何算例下内存都有硬边界。回收只会让后续查询重新计算, 不影响结果。
 */
static constexpr int kPickDropMaxEntryCount = 50000;
/**
 * @brief 达到上限后回收到的目标条目数(上限的 3/4)
 * @details 每次只淘汰约 1/4, 而不是整表清空: 热点条目大概率保留, 重算被摊薄到多轮回收,
 * 避免清空瞬间集中重算造成的耗时毛刺。目标值必须小于上限。
 */
static constexpr int kPickDropRecycleTargetCount = 37500;
}  // namespace CacheParameter
