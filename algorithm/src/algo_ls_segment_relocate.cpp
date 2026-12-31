/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_ls_segment_relocate.h"

#include <format>
#include <stdexcept>
#include <string>
#include <vector>

#include "algo_ls_move_adapter.h"
#include "pdm_solution.h"

namespace {
/**
 * @brief 由作用范围推导算子编码
 */
[[nodiscard]] LsOperatorCode to_operator_code(const LsRouteScope route_scope) {
  return route_scope == LsRouteScope::kIntra ? LsOperatorCode::kLsIntraRouteRelocate
                                             : LsOperatorCode::kLsInterRouteRelocate;
}

/** @brief 枚举同车搬块: 块在本车次的合法槽位间移动 */
void enumerate_intra(const Solution& sol, const LsMoveAdapter& move_adapter,
                     const LsSegmentRelocateParam& parameter, std::vector<LsMove>& out) {
  const int load_count = static_cast<int>(sol.loads.size());
  for (int load_ind = 0; load_ind < load_count; ++load_ind) {
    const int unit_count = move_adapter.movable_unit_count(sol, load_ind);
    for (int first_unit = 0; first_unit < unit_count; ++first_unit) {
      for (int chain_len = parameter.min_chain_len; chain_len <= parameter.max_chain_len;
           ++chain_len) {
        // 块超出行尾
        if (first_unit + chain_len > unit_count) {
          break;
        }
        const LsBlock block{
            .load_ind = load_ind, .first_unit = first_unit, .unit_count = chain_len};
        for (const int to_slot : move_adapter.target_slots(sol, block, load_ind)) {
          // 同车插回原位是 no-op
          if (to_slot == first_unit) {
            continue;
          }
          out.emplace_back(LsRelocateMove{block, load_ind, to_slot});
        }
      }
    }
  }
}

/** @brief 枚举跨车搬块: 对每个可去的目标车次枚举合法槽位 */
void enumerate_inter(const Solution& sol, const LsMoveAdapter& move_adapter,
                     const LsSegmentRelocateParam& parameter, std::vector<LsMove>& out) {
  const int load_count = static_cast<int>(sol.loads.size());
  for (int from_load = 0; from_load < load_count; ++from_load) {
    const int unit_count = move_adapter.movable_unit_count(sol, from_load);
    for (int first_unit = 0; first_unit < unit_count; ++first_unit) {
      for (int chain_len = parameter.min_chain_len; chain_len <= parameter.max_chain_len;
           ++chain_len) {
        if (first_unit + chain_len > unit_count) {
          break;
        }
        const LsBlock block{
            .load_ind = from_load, .first_unit = first_unit, .unit_count = chain_len};
        for (const int to_load : move_adapter.candidate_target_loads(sol, block)) {
          for (const int to_slot : move_adapter.target_slots(sol, block, to_load)) {
            out.emplace_back(LsRelocateMove{block, to_load, to_slot});
          }
        }
      }
    }
  }
}

}  // namespace

// ====== implement of LsSegmentRelocateOperator ======
LsSegmentRelocateOperator::LsSegmentRelocateOperator(const LsSegmentRelocateParam& _parameter)
    : LsOperator(to_operator_code(_parameter.route_scope)), parameter(_parameter) {
  if (this->parameter.min_chain_len < 1) {
    throw std::invalid_argument(this->code + ": `min_chain_len` must be >= 1, got " +
                                std::to_string(this->parameter.min_chain_len));
  }
  if (this->parameter.max_chain_len < this->parameter.min_chain_len) {
    throw std::invalid_argument(this->code + ": `max_chain_len` (" +
                                std::to_string(this->parameter.max_chain_len) +
                                ") must not be less than `min_chain_len` (" +
                                std::to_string(this->parameter.min_chain_len) + ")");
  }
}

void LsSegmentRelocateOperator::enumerate(const LsOperatorContext& context,
                                          std::vector<LsMove>& out) const {
  if (context.solution == nullptr || context.move_adapter == nullptr) {
    return;
  }
  if (this->parameter.route_scope == LsRouteScope::kIntra) {
    enumerate_intra(*context.solution, *context.move_adapter, this->parameter, out);
  } else {
    enumerate_inter(*context.solution, *context.move_adapter, this->parameter, out);
  }
}

std::string LsSegmentRelocateOperator::format_parameters() const {
  return std::format("min_chain_len={}, max_chain_len={}", this->parameter.min_chain_len,
                     this->parameter.max_chain_len);
}
