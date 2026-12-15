/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <spdlog/spdlog.h>

#include <memory>
#include <sol/sol.hpp>

#include "pdm_load_pool.h"

/**
 * @brief 解析 `load_pool` 构造参数; nil 返回默认值, 非表/未知字段/类型或范围错误抛
 * std::invalid_argument
 */
[[nodiscard]] LoadPoolParam parse_load_pool_strategy_config(
    const sol::object& cfg, const std::shared_ptr<spdlog::logger>& logger);
