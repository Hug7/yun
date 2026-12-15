/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_shaw_removal.h"

#include <format>
#include <stdexcept>
#include <string>

// ====== implement of AlnsRuinShawRemovalParam ======
bool AlnsRuinShawRemovalParam::enabled() const { return this->max_rate > 0.0; }

void AlnsRuinShawRemovalParam::validate(const std::string& operator_code) const {
  if (this->min_rate < 0.0 || this->min_rate > 1.0) {
    throw std::invalid_argument(operator_code + ": `shaw_min_rate` must be in [0, 1], got " +
                                std::to_string(this->min_rate));
  }
  if (this->max_rate < 0.0 || this->max_rate > 1.0) {
    throw std::invalid_argument(operator_code + ": `shaw_max_rate` must be in [0, 1], got " +
                                std::to_string(this->max_rate));
  }
  if (this->min_rate > this->max_rate) {
    throw std::invalid_argument(
        operator_code + ": `shaw_min_rate` (" + std::to_string(this->min_rate) +
        ") must not exceed `shaw_max_rate` (" + std::to_string(this->max_rate) + ")");
  }
  if (this->noise_exponent < 1.0) {
    throw std::invalid_argument(operator_code + ": `shaw_noise_exponent` must be >= 1, got " +
                                std::to_string(this->noise_exponent));
  }
  if (this->spatial_weight < 0.0) {
    throw std::invalid_argument(operator_code + ": `shaw_spatial_weight` must be >= 0, got " +
                                std::to_string(this->spatial_weight));
  }
  if (this->time_weight < 0.0) {
    throw std::invalid_argument(operator_code + ": `shaw_time_weight` must be >= 0, got " +
                                std::to_string(this->time_weight));
  }
  if (this->max_rate > 0.0 && this->spatial_weight == 0.0 && this->time_weight == 0.0) {
    throw std::invalid_argument(operator_code +
                                ": `shaw_spatial_weight` and `shaw_time_weight` "
                                "must not both be 0 when `shaw_max_rate` > 0");
  }
}

std::string AlnsRuinShawRemovalParam::format_parameters() const {
  return std::format(
      "shaw_min_rate={}, shaw_max_rate={}, "
      "shaw_noise_exponent={}, shaw_spatial_weight={}, "
      "shaw_time_weight={}",
      this->min_rate, this->max_rate, this->noise_exponent, this->spatial_weight,
      this->time_weight);
}
