/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <magic_enum/magic_enum.hpp>

/**
 * @brief 硬约束编码
 */
enum class HardConstrCode {
  kVehicleCapacity,
  kAvailableVehicle,
  kTimeWindow,
  // 需配置生效分界线
  kLoadUnloadPolicyFILO,
  kLoadUnloadPolicyFIFO,
  kMaxPickNodeCount,
  kMaxDropNodeCount,
  kLabelValueExclusive,
  kLabelValueCompatible,
  kLabelValueMaxCount,
};

namespace magic_enum::customize {
template <>
constexpr customize_t enum_name<HardConstrCode>(HardConstrCode value) noexcept {
  switch (value) {
    case HardConstrCode::kVehicleCapacity:
      return "VehicleCapacity";
    case HardConstrCode::kAvailableVehicle:
      return "AvailableVehicle";
    case HardConstrCode::kTimeWindow:
      return "TimeWindow";
    case HardConstrCode::kLoadUnloadPolicyFILO:
      return "LoadUnloadPolicyFILO";
    case HardConstrCode::kLoadUnloadPolicyFIFO:
      return "LoadUnloadPolicyFIFO";
    case HardConstrCode::kMaxPickNodeCount:
      return "MaxPickNodeCount";
    case HardConstrCode::kMaxDropNodeCount:
      return "MaxDropNodeCount";
    case HardConstrCode::kLabelValueExclusive:
      return "LabelValueExclusive";
    case HardConstrCode::kLabelValueCompatible:
      return "LabelValueCompatible";
    case HardConstrCode::kLabelValueMaxCount:
      return "LabelValueMaxCount";
  }
  return invalid_tag;
}
}  // namespace magic_enum::customize
