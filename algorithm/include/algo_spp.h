/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <spdlog/spdlog.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "pdm_load_pool.h"

class Problem;
class Solution;

struct SppParam {
  double time_limit{60.0};
  bool presolve{true};
  bool log{false};
  double mip_rel_gap{0.0};
};

struct SppReport {
  bool solved{false};
  bool improved{false};
  int selected_columns{0};
  std::size_t columns{0};
  std::size_t rows{0};
  double objective{0.0};
  std::int64_t elapsed_ms{0};
  /** @brief 最后一次 HiGHS run 的模型状态, 如 Optimal、Time limit reached */
  std::string status;
  /** @brief 最后一次 HiGHS run 的 MIP 相对 gap; 无可行解时为 inf */
  double mip_gap{0.0};
  std::string message;

  [[nodiscard]] std::string format() const;
};

/**
 * @brief 用 HiGHS 求集合划分, 从池中选车次覆盖输入解订单视图中的全部订单;
 *        输入解存在未指派订单时, 先最小化未指派数, 再最小化目标值
 * @param logger 非空且 param.log 为 true 时, HiGHS 日志按行写入该 logger, 不再直接打印到控制台
 * @return Problem::total_obj_val 严格小于 current 时返回新解(调用方拥有); 否则 nullptr
 */
[[nodiscard]] Solution* run_spp(const Problem* problem, LoadPool& pool, const Solution& current,
                                const SppParam& param, SppReport* report = nullptr,
                                const std::shared_ptr<spdlog::logger>& logger = nullptr);
