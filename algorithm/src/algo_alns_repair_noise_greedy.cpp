/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_repair_noise_greedy.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace {
/**
 * @brief 给代价增量加上相对噪声: delta + noise_value * max(|delta|, min_noise_scale)
 */
[[nodiscard]] double noisy_cost(const double delta, const double noise_value,
                                const double min_noise_scale) {
  return delta + noise_value * std::max(std::abs(delta), min_noise_scale);
}
}  // namespace

// ====== implement of AlnsRepairNoiseGreedy ======
AlnsRepairNoiseGreedy::AlnsRepairNoiseGreedy(const SolverContext* _context,
                                             ParallelExecutor* _parallel_executor,
                                             const AlnsRepairNoiseGreedyParam& _parameter)
    : AlnsRepairOperator(AlnsRepairOperatorCode::kRepairNoiseGreedy, _context, _parallel_executor),
      parameter(_parameter) {
  this->random = std::make_unique<RandomUtils>(this->parameter.random_seed);

  if (!(this->parameter.noise_strength > 0.0 && this->parameter.noise_strength <= 1.0)) {
    throw std::invalid_argument(this->code + ": `noise_strength` must be in (0, 1].");
  }
  if (!(this->parameter.min_noise_scale >= 0.0)) {
    throw std::invalid_argument(this->code + ": `min_noise_scale` must be >= 0.");
  }
}

std::string AlnsRepairNoiseGreedy::format_parameters() const {
  return std::format("random_seed={}, noise_strength={}, min_noise_scale={}",
                     this->parameter.random_seed, this->parameter.noise_strength,
                     this->parameter.min_noise_scale);
}

void AlnsRepairNoiseGreedy::execute(RepairMatrix* repair_matrix) {
  const size_t raw_idle_segment_count = repair_matrix->idle_segment_indices.size();
  for (size_t r = 0; r < raw_idle_segment_count; ++r) {
    // 每轮取全部可行格; 噪声只在本轮内有效, 下一轮重新抽取
    const std::vector<RepairCellView> candidates = repair_matrix->unfold_matrix_all();
    if (candidates.empty()) {
      // 将未指派的 segment 生成新的车次
      const bool suc_flag = repair_matrix->idle_segment_create_load();
      if (!suc_flag) {
        break;
      }
      continue;
    }

    const RepairCellView* best_view = nullptr;
    double best_noisy_cost = 0.0;
    for (const RepairCellView& view : candidates) {
      const double noise_value = this->random->random_double(-this->parameter.noise_strength,
                                                             this->parameter.noise_strength);
      const double cell_noisy_cost =
          noisy_cost(view.delta, noise_value, this->parameter.min_noise_scale);
      // 噪声成本相等时按 (segment_ind, load_ind) 升序保留先出现者
      const bool tie_before = best_view != nullptr && cell_noisy_cost == best_noisy_cost &&
                              std::tie(view.segment_ind, view.load_ind) <
                                  std::tie(best_view->segment_ind, best_view->load_ind);
      if (best_view == nullptr || cell_noisy_cost < best_noisy_cost || tie_before) {
        best_view = &view;
        best_noisy_cost = cell_noisy_cost;
      }
    }
    // 应用
    repair_matrix->commit(*best_view);
  }
}
