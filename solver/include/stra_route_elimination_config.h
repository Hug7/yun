/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <spdlog/spdlog.h>

#include <memory>
#include <sol/sol.hpp>

#include "algo_route_elimination.h"

/**
 * @brief 解析 Lua 中 route_elimination 的配置
 * @param cfg lua 传给 `route_elimination` 策略方法的配置, 允许 nil
 * @param logger 日志器
 * @return 解析后的参数; 缺省字段用 RouteEliminationParam 默认值
 * @details 只负责 Lua 语法与形状: 类型错误、取值越界与未知字段抛 `std::invalid_argument`
 */
[[nodiscard]] RouteEliminationParam parse_route_elimination_strategy_config(
    const sol::object& cfg, const std::shared_ptr<spdlog::logger>& logger);
