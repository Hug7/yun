/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <magic_enum/magic_enum.hpp>

/**
 * @brief 软约束编码
 */
enum class SoftConstrCode {
  kDistance,
};

namespace magic_enum::customize {
template <>
constexpr customize_t enum_name<SoftConstrCode>(SoftConstrCode value) noexcept {
  switch (value) {
    case SoftConstrCode::kDistance:
      return "Distance";
  }
  return invalid_tag;
}
}  // namespace magic_enum::customize
