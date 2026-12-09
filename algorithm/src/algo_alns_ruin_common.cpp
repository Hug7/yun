/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_common.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

#include "c_random_utils.h"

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
