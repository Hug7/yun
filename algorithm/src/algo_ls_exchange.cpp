/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_ls_exchange.h"

#include <vector>

#include "algo_ls_move_adapter.h"
#include "pdm_solution.h"

namespace {
/**
 * @brief 由作用范围推导算子编码
 */
[[nodiscard]] LsOperatorCode to_operator_code(const LsRouteScope route_scope) {
  return route_scope == LsRouteScope::kIntra ? LsOperatorCode::kLsIntraRouteExchange
                                             : LsOperatorCode::kLsInterRouteExchange;
}

/** @brief 枚举同车交换: 只枚举 second_unit > first_unit 的无序对 */
void enumerate_intra(const Solution& sol, const LsMoveAdapter& move_adapter,
                     std::vector<LsMove>& out) {
  const int load_count = static_cast<int>(sol.loads.size());
  for (int load_ind = 0; load_ind < load_count; ++load_ind) {
    const int unit_count = move_adapter.movable_unit_count(sol, load_ind);
    for (int first_unit = 0; first_unit < unit_count; ++first_unit) {
      const LsBlock first{.load_ind = load_ind, .first_unit = first_unit, .unit_count = 1};
      for (int second_unit = first_unit + 1; second_unit < unit_count; ++second_unit) {
        const LsBlock second{.load_ind = load_ind, .first_unit = second_unit, .unit_count = 1};
        out.emplace_back(LsExchangeMove{first, second});
      }
    }
  }
}

/** @brief 枚举跨车交换: 只枚举 second_load > first_load 的无序车次对 */
void enumerate_inter(const Solution& sol, const LsMoveAdapter& move_adapter,
                     std::vector<LsMove>& out) {
  const int load_count = static_cast<int>(sol.loads.size());
  for (int first_load = 0; first_load < load_count; ++first_load) {
    const int first_unit_count = move_adapter.movable_unit_count(sol, first_load);
    for (int first_unit = 0; first_unit < first_unit_count; ++first_unit) {
      const LsBlock first{.load_ind = first_load, .first_unit = first_unit, .unit_count = 1};
      for (const int second_load : move_adapter.candidate_target_loads(sol, first)) {
        if (second_load <= first_load) {
          continue;
        }
        const int second_unit_count = move_adapter.movable_unit_count(sol, second_load);
        for (int second_unit = 0; second_unit < second_unit_count; ++second_unit) {
          const LsBlock second{.load_ind = second_load, .first_unit = second_unit, .unit_count = 1};
          out.emplace_back(LsExchangeMove{first, second});
        }
      }
    }
  }
}

}  // namespace

// ====== implement of LsExchangeOperator ======
LsExchangeOperator::LsExchangeOperator(const LsExchangeParam& _parameter)
    : LsOperator(to_operator_code(_parameter.route_scope)), parameter(_parameter) {}

void LsExchangeOperator::enumerate(const LsOperatorContext& context,
                                   std::vector<LsMove>& out) const {
  if (context.solution == nullptr || context.move_adapter == nullptr) {
    return;
  }
  if (this->parameter.route_scope == LsRouteScope::kIntra) {
    enumerate_intra(*context.solution, *context.move_adapter, out);
  } else {
    enumerate_inter(*context.solution, *context.move_adapter, out);
  }
}

std::string LsExchangeOperator::format_parameters() const { return ""; }
