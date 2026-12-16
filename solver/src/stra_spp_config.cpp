/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_spp_config.h"

#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>

namespace {

class SppLuaField {
 public:
  static constexpr const char* kTimeLimit = "time_limit";
  static constexpr const char* kPresolve = "presolve";
  static constexpr const char* kLog = "log";
  static constexpr const char* kMipRelGap = "mip_rel_gap";
  static constexpr const char* kLoadPool = "load_pool";
};

[[nodiscard]] std::string field_path(const std::string& owner, const std::string& field) {
  return owner + "." + field;
}

[[nodiscard]] std::optional<double> get_optional_double(const sol::table& cfg, const char* field,
                                                        const std::string& owner) {
  const sol::object value = cfg[field];
  if (!value.valid() || value.get_type() == sol::type::lua_nil) {
    return std::nullopt;
  }
  if (!value.is<double>()) {
    throw std::invalid_argument(field_path(owner, field) + " must be a number");
  }
  const double parsed = value.as<double>();
  if (!std::isfinite(parsed)) {
    throw std::invalid_argument(field_path(owner, field) + " must be finite");
  }
  return parsed;
}

[[nodiscard]] std::optional<bool> get_optional_bool(const sol::table& cfg, const char* field,
                                                    const std::string& owner) {
  const sol::object value = cfg[field];
  if (!value.valid() || value.get_type() == sol::type::lua_nil) {
    return std::nullopt;
  }
  if (!value.is<bool>()) {
    throw std::invalid_argument(field_path(owner, field) + " must be a boolean");
  }
  return value.as<bool>();
}

void reject_unknown_fields(const sol::table& cfg, const std::string& owner) {
  for (const auto& entry : cfg) {
    const sol::object key = entry.first;
    if (!key.is<std::string>()) {
      throw std::invalid_argument(owner + ": unknown parameter (non-string key)");
    }
    const std::string name = key.as<std::string>();
    if (name == SppLuaField::kTimeLimit || name == SppLuaField::kPresolve ||
        name == SppLuaField::kLog || name == SppLuaField::kMipRelGap ||
        name == SppLuaField::kLoadPool) {
      continue;
    }
    throw std::invalid_argument(owner + ": unknown parameter `" + name + "`");
  }
}

}  // namespace

SppParam parse_spp_strategy_config(const sol::object& cfg,
                                   const std::shared_ptr<spdlog::logger>& logger) {
  SppParam param;
  const std::string owner = "spp";
  if (!cfg.valid() || cfg.get_type() == sol::type::lua_nil) {
    if (logger != nullptr) {
      logger->info("{}", "spp config: using defaults");
    }
    return param;
  }
  if (!cfg.is<sol::table>()) {
    throw std::invalid_argument(owner + ": parameter must be a table or nil");
  }
  const sol::table table = cfg.as<sol::table>();
  reject_unknown_fields(table, owner);

  if (const auto value = get_optional_double(table, SppLuaField::kTimeLimit, owner)) {
    if (*value <= 0.0) {
      throw std::invalid_argument(field_path(owner, SppLuaField::kTimeLimit) + " must be positive");
    }
    param.time_limit = *value;
  }
  if (const auto value = get_optional_bool(table, SppLuaField::kPresolve, owner)) {
    param.presolve = *value;
  }
  if (const auto value = get_optional_bool(table, SppLuaField::kLog, owner)) {
    param.log = *value;
  }
  if (const auto value = get_optional_double(table, SppLuaField::kMipRelGap, owner)) {
    if (*value < 0.0) {
      throw std::invalid_argument(field_path(owner, SppLuaField::kMipRelGap) +
                                  " must be non-negative");
    }
    param.mip_rel_gap = *value;
  }

  if (logger != nullptr) {
    logger->info("spp config: time_limit={}, presolve={}, log={}, mip_rel_gap={}", param.time_limit,
                 param.presolve, param.log, param.mip_rel_gap);
  }
  return param;
}
