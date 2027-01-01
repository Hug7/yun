/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <magic_enum/magic_enum.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace EnumUtil {

/**
 * @brief 按枚举规范名解析枚举值，只忽略 ASCII 大小写
 * @param name 配置中的枚举文本，不做去空格或别名匹配
 * @return 没有匹配的枚举名时返回空
 */
template <typename E>
[[nodiscard]] std::optional<E> parse_ignore_case(const std::string_view name) {
  return magic_enum::enum_cast<E>(name, magic_enum::case_insensitive);
}

/**
 * @brief 枚举全部合法取值的规范名，以 `, ` 连接
 */
template <typename E>
[[nodiscard]] std::string valid_names() {
  std::string result;
  for (const std::string_view name : magic_enum::enum_names<E>()) {
    if (!result.empty()) {
      result += ", ";
    }
    result += name;
  }
  return result;
}

}  // namespace EnumUtil
