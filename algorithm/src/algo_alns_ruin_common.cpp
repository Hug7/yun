/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_common.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <stdexcept>

#include "c_random_utils.h"
#include "pdm_activity.h"
#include "pdm_load.h"
#include "pdm_solution.h"

void validate_ruin_rate(const std::string& operator_code, const double min_rate,
                        const double max_rate) {
  if (min_rate < 0.0 || min_rate > 1.0) {
    throw std::invalid_argument(operator_code + ": `min_rate` must be in [0, 1], got " +
                                std::to_string(min_rate));
  }
  if (max_rate < 0.0 || max_rate > 1.0) {
    throw std::invalid_argument(operator_code + ": `max_rate` must be in [0, 1], got " +
                                std::to_string(max_rate));
  }
  if (min_rate > max_rate) {
    throw std::invalid_argument(operator_code + ": `min_rate` (" + std::to_string(min_rate) +
                                ") must not exceed `max_rate` (" + std::to_string(max_rate) + ")");
  }
}

std::string format_ruin_rate(const int seed, const double min_rate, const double max_rate) {
  return std::format("seed={}, min_rate={}, max_rate={}", seed, min_rate, max_rate);
}

int sample_ruin_count(const int count, const double min_rate, const double max_rate,
                      RandomUtils& random) {
  return std::max(1, random.random_int(count, min_rate, max_rate));
}

std::size_t random_rank_position(const std::size_t size, const double noise_exponent,
                                 RandomUtils& random) {
  const double scaled =
      std::pow(random.random_double(), noise_exponent) * static_cast<double>(size);
  return std::min(size - 1, static_cast<std::size_t>(scaled));
}

AlnsRuinLoadActivity& ensure_ruin_load_activities(
    std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result, const int load_ind) {
  auto& load_activities = result[load_ind];
  if (load_activities == nullptr) {
    load_activities = std::make_unique<AlnsRuinLoadActivity>(load_ind);
  }
  return *load_activities;
}

void append_ruin_order(std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result,
                       const int load_ind, Activity* const pick) {
  auto& load_activities = ensure_ruin_load_activities(result, load_ind);
  load_activities.activities.emplace_back(pick);
  load_activities.activities.emplace_back(pick->related);
}

std::vector<std::pair<int, Activity*>> collect_pick_activities(const Solution* sol) {
  std::vector<std::pair<int, Activity*>> pick_activities;
  pick_activities.reserve(sol->orders_view.size());
  for (int load_ind = 0; load_ind < static_cast<int>(sol->loads.size()); ++load_ind) {
    for (Activity* pick : sol->loads[static_cast<std::size_t>(load_ind)]->get_pick_activities()) {
      pick_activities.emplace_back(load_ind, pick);
    }
  }
  return pick_activities;
}
