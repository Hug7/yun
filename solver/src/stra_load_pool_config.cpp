/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_load_pool_config.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

namespace {

class LoadPoolLuaField {
 public:
  static constexpr const char* MAX_SIZE = "max_size";
  static constexpr const char* PRUNE_THRESHOLD_RATIO = "prune_threshold_ratio";
  static constexpr const char* PRUNE_CHECK_PERIOD = "prune_check_period";
  static constexpr const char* PRUNE_FRACTION = "prune_fraction";
  static constexpr const char* JACCARD_THRESHOLD = "jaccard_threshold";
  static constexpr const char* VALUE_USED_BONUS = "value_used_bonus";
  static constexpr const char* VALUE_RECENT_BONUS = "value_recent_bonus";
  static constexpr const char* VALUE_RECENT_WINDOW = "value_recent_window";
};

[[nodiscard]] std::string field_path(const std::string& owner, const char* field) {
  return owner + "." + field;
}

[[nodiscard]] std::optional<std::int64_t> get_optional_int(const sol::table& cfg, const char* field,
                                                           const std::string& owner) {
  const sol::object value = cfg[field];
  if (!value.valid() || value.get_type() == sol::type::lua_nil) {
    return std::nullopt;
  }
  if (value.get_type() != sol::type::number) {
    throw std::invalid_argument(field_path(owner, field) + " must be a number");
  }
  const double number = value.as<double>();
  if (!std::isfinite(number) ||
      number < static_cast<double>(std::numeric_limits<std::int64_t>::min()) ||
      number > static_cast<double>(std::numeric_limits<std::int64_t>::max())) {
    throw std::invalid_argument(field_path(owner, field) + " must be a finite integer");
  }
  return static_cast<std::int64_t>(number);
}

[[nodiscard]] std::optional<double> get_optional_double(const sol::table& cfg, const char* field,
                                                        const std::string& owner) {
  const sol::object value = cfg[field];
  if (!value.valid() || value.get_type() == sol::type::lua_nil) {
    return std::nullopt;
  }
  if (value.get_type() != sol::type::number) {
    throw std::invalid_argument(field_path(owner, field) + " must be a number");
  }
  const double number = value.as<double>();
  if (!std::isfinite(number)) {
    throw std::invalid_argument(field_path(owner, field) + " must be finite");
  }
  return number;
}

/**
 * @brief 拒绝白名单外的字段
 * @details 拼错的参数名会让策略静默用默认值, 这里直接报错
 */
void reject_unknown_fields(const sol::table& cfg, const std::string& owner) {
  for (const auto& entry : cfg) {
    const sol::object key = entry.first;
    if (key.get_type() != sol::type::string) {
      throw std::invalid_argument(owner + ": unknown parameter (non-string key)");
    }
    const std::string name = key.as<std::string>();
    if (name != LoadPoolLuaField::MAX_SIZE && name != LoadPoolLuaField::PRUNE_THRESHOLD_RATIO &&
        name != LoadPoolLuaField::PRUNE_CHECK_PERIOD && name != LoadPoolLuaField::PRUNE_FRACTION &&
        name != LoadPoolLuaField::JACCARD_THRESHOLD && name != LoadPoolLuaField::VALUE_USED_BONUS &&
        name != LoadPoolLuaField::VALUE_RECENT_BONUS &&
        name != LoadPoolLuaField::VALUE_RECENT_WINDOW) {
      throw std::invalid_argument(owner + ": unknown parameter `" + name + "`");
    }
  }
}

}  // namespace

LoadPoolParam parse_load_pool_strategy_config(const sol::object& cfg,
                                              const std::shared_ptr<spdlog::logger>& logger) {
  LoadPoolParam param;
  const std::string owner = "load_pool";
  if (!cfg.valid() || cfg.get_type() == sol::type::lua_nil) {
    if (logger != nullptr) {
      logger->info("{}", "load_pool config: using defaults");
    }
    return param;
  }
  if (!cfg.is<sol::table>()) {
    throw std::invalid_argument(owner + ": parameter must be a table or nil");
  }
  const sol::table table = cfg.as<sol::table>();
  reject_unknown_fields(table, owner);

  if (const auto value = get_optional_int(table, LoadPoolLuaField::MAX_SIZE, owner)) {
    if (*value < 1) {
      throw std::invalid_argument(field_path(owner, LoadPoolLuaField::MAX_SIZE) +
                                  " must be positive");
    }
    param.max_size = static_cast<std::size_t>(*value);
  }
  if (const auto value = get_optional_int(table, LoadPoolLuaField::PRUNE_THRESHOLD_RATIO, owner)) {
    if (*value < 0 || *value > 100) {
      throw std::invalid_argument(field_path(owner, LoadPoolLuaField::PRUNE_THRESHOLD_RATIO) +
                                  " must be within [0, 100]");
    }
    param.prune_threshold_ratio = static_cast<int>(*value);
  }
  if (const auto value = get_optional_int(table, LoadPoolLuaField::PRUNE_CHECK_PERIOD, owner)) {
    if (*value < 0) {
      throw std::invalid_argument(field_path(owner, LoadPoolLuaField::PRUNE_CHECK_PERIOD) +
                                  " must be non-negative");
    }
    param.prune_check_period = static_cast<int>(*value);
  }
  if (const auto value = get_optional_double(table, LoadPoolLuaField::PRUNE_FRACTION, owner)) {
    if (*value <= 0.0 || *value > 1.0) {
      throw std::invalid_argument(field_path(owner, LoadPoolLuaField::PRUNE_FRACTION) +
                                  " must be within (0, 1]");
    }
    param.prune_fraction = *value;
  }
  if (const auto value = get_optional_double(table, LoadPoolLuaField::JACCARD_THRESHOLD, owner)) {
    if (*value < 0.0 || *value > 1.0) {
      throw std::invalid_argument(field_path(owner, LoadPoolLuaField::JACCARD_THRESHOLD) +
                                  " must be within [0, 1]");
    }
    param.jaccard_threshold = *value;
  }
  if (const auto value = get_optional_double(table, LoadPoolLuaField::VALUE_USED_BONUS, owner)) {
    if (*value < 0.0) {
      throw std::invalid_argument(field_path(owner, LoadPoolLuaField::VALUE_USED_BONUS) +
                                  " must be non-negative");
    }
    param.value_used_bonus = *value;
  }
  if (const auto value = get_optional_double(table, LoadPoolLuaField::VALUE_RECENT_BONUS, owner)) {
    if (*value < 0.0) {
      throw std::invalid_argument(field_path(owner, LoadPoolLuaField::VALUE_RECENT_BONUS) +
                                  " must be non-negative");
    }
    param.value_recent_bonus = *value;
  }
  if (const auto value = get_optional_int(table, LoadPoolLuaField::VALUE_RECENT_WINDOW, owner)) {
    if (*value < 0) {
      throw std::invalid_argument(field_path(owner, LoadPoolLuaField::VALUE_RECENT_WINDOW) +
                                  " must be non-negative");
    }
    param.value_recent_window = static_cast<int>(*value);
  }

  if (logger != nullptr) {
    logger->info(
        "load_pool config: max_size={}, prune_threshold_ratio={}, prune_check_period={}, "
        "prune_fraction={}, jaccard_threshold={}, value_used_bonus={}, value_recent_bonus={}, "
        "value_recent_window={}",
        param.max_size, param.prune_threshold_ratio, param.prune_check_period, param.prune_fraction,
        param.jaccard_threshold, param.value_used_bonus, param.value_recent_bonus,
        param.value_recent_window);
  }
  return param;
}
