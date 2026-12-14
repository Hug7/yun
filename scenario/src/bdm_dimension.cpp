/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "bdm_dimension.h"

#include <stdexcept>

// ====== implement of DimensionManager ======
Dimension* DimensionManager::create_dimension(const std::string& code, const std::string& name,
                                              const int precision) {
  if (this->dimension_map.contains(code)) {
    throw std::runtime_error("Dimension with code " + code + " already exists.");
  }
  if (precision < 0 || precision > 4) {
    throw std::runtime_error("Precision = " + std::to_string(precision) +
                             " , but must be between 0 and 4.");
  }

  auto dimension = std::make_unique<Dimension>(code, name, this->generate_index->next(), precision);
  Dimension* dimension_ptr = dimension.get();
  this->dimensions.push_back(std::move(dimension));
  this->dimension_map[code] = dimension_ptr;
  ++this->len;
  return dimension_ptr;
}

Dimension* DimensionManager::get_dimension(const std::string& code) const {
  auto iter = this->dimension_map.find(code);
  if (iter != this->dimension_map.end()) {
    return iter->second;
  } else {
    return nullptr;
  }
}

std::vector<std::int64_t> DimensionManager::empty_dim_values() const {
  return std::vector<std::int64_t>(this->len, 0);
}
