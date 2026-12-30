/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_ls_two_opt_star.h"

#include <format>
#include <stdexcept>
#include <string>
#include <vector>

#include "algo_ls_move_adapter.h"
#include "pdm_solution.h"

namespace {
/**
 * @brief 该车次在参数约束下可用的最长尾部段长
 */
[[nodiscard]] int max_tail_len_of(const int unit_count, const int configured_max) {
  return configured_max == 0 || configured_max > unit_count ? unit_count : configured_max;
}

/** @brief 两条车次各自取一段尾部互换的所有长度组合 */
void enumerate_tail_pairs(const int first_load, const int first_unit_count, const int second_load,
                          const int second_unit_count, const LsTwoOptStarParam& parameter,
                          std::vector<LsMove>& out) {
  const int first_max_tail = max_tail_len_of(first_unit_count, parameter.max_tail_len);
  const int second_max_tail = max_tail_len_of(second_unit_count, parameter.max_tail_len);
  for (int first_tail_len = parameter.min_tail_len; first_tail_len <= first_max_tail;
       ++first_tail_len) {
    const LsBlock first{.load_ind = first_load,
                        .first_unit = first_unit_count - first_tail_len,
                        .unit_count = first_tail_len};
    for (int second_tail_len = parameter.min_tail_len; second_tail_len <= second_max_tail;
         ++second_tail_len) {
      const LsBlock second{.load_ind = second_load,
                           .first_unit = second_unit_count - second_tail_len,
                           .unit_count = second_tail_len};
      out.emplace_back(LsExchangeMove{first, second});
    }
  }
}

/** @brief 固定源车次, 枚举它与所有合法目标车次的尾部长度组合 */
void enumerate_first_load(const Solution& sol, const LsMoveAdapter& move_adapter,
                          const int first_load, const LsTwoOptStarParam& parameter,
                          std::vector<LsMove>& out) {
  const int first_unit_count = move_adapter.movable_unit_count(sol, first_load);
  if (max_tail_len_of(first_unit_count, parameter.max_tail_len) < parameter.min_tail_len) {
    return;
  }
  // 目标车次只取决于源车次的 PICK 站点，与具体尾部段无关：取长度 1 的尾部探针即可
  const LsBlock probe{.load_ind = first_load, .first_unit = first_unit_count - 1, .unit_count = 1};
  for (const int second_load : move_adapter.candidate_target_loads(sol, probe)) {
    // 只枚举 second_load > first_load 的无序车次对
    if (second_load <= first_load) {
      continue;
    }
    const int second_unit_count = move_adapter.movable_unit_count(sol, second_load);
    if (max_tail_len_of(second_unit_count, parameter.max_tail_len) < parameter.min_tail_len) {
      continue;
    }
    enumerate_tail_pairs(first_load, first_unit_count, second_load, second_unit_count, parameter,
                         out);
  }
}

}  // namespace

// ====== implement of LsTwoOptStarOperator ======
LsTwoOptStarOperator::LsTwoOptStarOperator(const LsTwoOptStarParam& _parameter)
    : LsOperator(LsOperatorCode::kLsTwoOptStar), parameter(_parameter) {
  if (this->parameter.min_tail_len < 1) {
    throw std::invalid_argument(this->code + ": `min_tail_len` must be >= 1, got " +
                                std::to_string(this->parameter.min_tail_len));
  }
  if (this->parameter.max_tail_len != 0 &&
      this->parameter.max_tail_len < this->parameter.min_tail_len) {
    throw std::invalid_argument(this->code + ": `max_tail_len` (" +
                                std::to_string(this->parameter.max_tail_len) +
                                ") must be 0 (unbounded) or >= `min_tail_len` (" +
                                std::to_string(this->parameter.min_tail_len) + ")");
  }
}

void LsTwoOptStarOperator::enumerate(const LsOperatorContext& context,
                                     std::vector<LsMove>& out) const {
  const Solution* sol = context.solution;
  const LsMoveAdapter* move_adapter = context.move_adapter;
  if (sol == nullptr || move_adapter == nullptr) {
    return;
  }
  const int load_count = static_cast<int>(sol->loads.size());
  for (int first_load = 0; first_load < load_count; ++first_load) {
    enumerate_first_load(*sol, *move_adapter, first_load, this->parameter, out);
  }
}

std::string LsTwoOptStarOperator::format_parameters() const {
  return std::format("min_tail_len={}, max_tail_len={}", this->parameter.min_tail_len,
                     this->parameter.max_tail_len);
}
