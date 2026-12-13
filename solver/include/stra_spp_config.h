/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <memory>

#include <sol/sol.hpp>
#include <spdlog/spdlog.h>

#include "algo_spp.h"

/**
 * @brief 解析 `spp` 步骤参数; nil 返回默认值, 非表/未知字段/类型或范围错误抛 std::invalid_argument
 */
[[nodiscard]] SppParam parse_spp_strategy_config(const sol::object& cfg,
                                                 const std::shared_ptr<spdlog::logger>& logger);
