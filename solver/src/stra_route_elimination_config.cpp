/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_route_elimination_config.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

namespace {
/**
 * @brief route_elimination 参数在 Lua 中的字段集合
 */
class RouteEliminationLuaField {
 public:
  static constexpr const char* kMaxEjectPerInsert = "max_eject_per_insert";
  static constexpr const char* kBeamWidth = "beam_width";
  static constexpr const char* kGlsAlpha = "gls_alpha";
  static constexpr const char* kGlsBeta = "gls_beta";
  static constexpr const char* kMaxDeleteRoutes = "max_delete_routes";
  static constexpr const char* kStarts = "starts";
  static constexpr const char* kMaxPoolRetries = "max_pool_retries";
  static constexpr const char* kEps = "eps";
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
    if (name != RouteEliminationLuaField::kMaxEjectPerInsert &&
        name != RouteEliminationLuaField::kBeamWidth &&
        name != RouteEliminationLuaField::kGlsAlpha && name != RouteEliminationLuaField::kGlsBeta &&
        name != RouteEliminationLuaField::kMaxDeleteRoutes &&
        name != RouteEliminationLuaField::kStarts &&
        name != RouteEliminationLuaField::kMaxPoolRetries &&
        name != RouteEliminationLuaField::kEps) {
      throw std::invalid_argument(owner + ": unknown parameter `" + name + "`");
    }
  }
}
}  // namespace

// ====== implement of parse_route_elimination_strategy_config ======
RouteEliminationParam parse_route_elimination_strategy_config(
    const sol::object& cfg, const std::shared_ptr<spdlog::logger>& logger) {
  const std::string owner = "route_elimination";
  RouteEliminationParam param;
  if (!cfg.valid() || cfg.get_type() == sol::type::lua_nil) {
    return param;
  }
  if (cfg.get_type() != sol::type::table) {
    throw std::invalid_argument(owner + ": parameter must be a table or nil");
  }
  const sol::table table = cfg.as<sol::table>();
  reject_unknown_fields(table, owner);

  if (const auto value =
          get_optional_int(table, RouteEliminationLuaField::kMaxEjectPerInsert, owner)) {
    if (*value < 1 || *value > 3) {
      throw std::invalid_argument(field_path(owner, RouteEliminationLuaField::kMaxEjectPerInsert) +
                                  " must be within [1, 3]");
    }
    param.max_eject_per_insert = static_cast<int>(*value);
  }
  if (const auto value = get_optional_int(table, RouteEliminationLuaField::kBeamWidth, owner)) {
    if (*value < 1 || *value > static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
      throw std::invalid_argument(field_path(owner, RouteEliminationLuaField::kBeamWidth) +
                                  " must be within [1, INT_MAX]");
    }
    param.beam_width = static_cast<int>(*value);
  }
  if (const auto value = get_optional_double(table, RouteEliminationLuaField::kGlsAlpha, owner)) {
    if (*value < 0.0) {
      throw std::invalid_argument(field_path(owner, RouteEliminationLuaField::kGlsAlpha) +
                                  " must be non-negative");
    }
    param.gls_alpha = *value;
  }
  if (const auto value = get_optional_double(table, RouteEliminationLuaField::kGlsBeta, owner)) {
    if (*value < 0.0) {
      throw std::invalid_argument(field_path(owner, RouteEliminationLuaField::kGlsBeta) +
                                  " must be non-negative");
    }
    param.gls_beta = *value;
  }
  if (const auto value =
          get_optional_int(table, RouteEliminationLuaField::kMaxDeleteRoutes, owner)) {
    if (*value < 0 || *value > static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
      throw std::invalid_argument(field_path(owner, RouteEliminationLuaField::kMaxDeleteRoutes) +
                                  " must be within [0, INT_MAX]");
    }
    param.max_delete_routes = static_cast<int>(*value);
  }
  if (const auto value = get_optional_int(table, RouteEliminationLuaField::kStarts, owner)) {
    if (*value < 1 || *value > static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
      throw std::invalid_argument(field_path(owner, RouteEliminationLuaField::kStarts) +
                                  " must be within [1, INT_MAX]");
    }
    param.starts = static_cast<int>(*value);
  }
  if (const auto value =
          get_optional_int(table, RouteEliminationLuaField::kMaxPoolRetries, owner)) {
    if (*value < 0 || *value > static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
      throw std::invalid_argument(field_path(owner, RouteEliminationLuaField::kMaxPoolRetries) +
                                  " must be within [0, INT_MAX]");
    }
    param.max_pool_retries = static_cast<int>(*value);
  }
  if (const auto value = get_optional_double(table, RouteEliminationLuaField::kEps, owner)) {
    if (*value <= 0.0) {
      throw std::invalid_argument(field_path(owner, RouteEliminationLuaField::kEps) +
                                  " must be positive");
    }
    param.eps = *value;
  }
  if (logger != nullptr) {
    logger->info(
        "route_elimination config: max_eject_per_insert={}, beam_width={}, gls_alpha={}, "
        "gls_beta={}, max_delete_routes={}, starts={}, max_pool_retries={}, eps={}",
        param.max_eject_per_insert, param.beam_width, param.gls_alpha, param.gls_beta,
        param.max_delete_routes, param.starts, param.max_pool_retries, param.eps);
  }
  return param;
}
