/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "bdm_charge.h"
#include "se_schema.h"

/**
 * @brief 计费表读取内部工具
 */
namespace ChargeReaderInternal {

inline std::string trim(const std::string& text) {
  const auto begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) {
    return "";
  }
  const auto end = text.find_last_not_of(" \t\r\n");
  return text.substr(begin, end - begin + 1);
}

[[noreturn]] inline void fail(const char* file_name, const size_t row, const std::string& message) {
  throw std::runtime_error(std::string(file_name) + " line " + std::to_string(row + 2) + ": " +
                           message);
}

inline std::vector<std::string> split_path_values(const std::string& text) {
  std::vector<std::string> values;
  size_t begin = 0;
  while (begin <= text.size()) {
    const size_t end = text.find('-', begin);
    const std::string token =
        trim(text.substr(begin, end == std::string::npos ? std::string::npos : end - begin));
    if (!token.empty()) {
      values.push_back(token);
    }
    if (end == std::string::npos) {
      break;
    }
    begin = end + 1;
  }
  return values;
}

inline std::int64_t parse_long(const std::string& text, const char* file_name, const size_t row,
                               const char* field) {
  try {
    size_t pos = 0;
    const std::int64_t value = std::stoll(text, &pos);
    if (pos != text.size()) {
      throw std::invalid_argument("trailing characters");
    }
    return value;
  } catch (const std::exception&) {
    fail(file_name, row, std::string("invalid ") + field + ": " + text);
  }
  return 0;
}

inline double parse_double(const std::string& text, const char* file_name, const size_t row,
                           const char* field) {
  try {
    size_t pos = 0;
    const double value = std::stod(text, &pos);
    if (pos != text.size() || !std::isfinite(value)) {
      throw std::invalid_argument("trailing characters or not finite");
    }
    return value;
  } catch (const std::exception&) {
    fail(file_name, row, std::string("invalid ") + field + ": " + text);
  }
  return 0.0;
}

inline ChargePathType parse_path_type(const std::string& text, const size_t row) {
  if (text.empty()) {
    return ChargePathType::kNone;
  }
  if (text == "OD_PAIR") {
    return ChargePathType::kOdPair;
  }
  if (text == "ORDERED_ROUTE") {
    return ChargePathType::kOrderedRoute;
  }
  fail(ChargeRuleSchema::kFileName, row, "invalid ChargePathType: " + text);
  return ChargePathType::kNone;
}

inline ChargeConditionType parse_condition_type(const std::string& text, const size_t row) {
  if (text.empty()) {
    return ChargeConditionType::kNone;
  }
  if (text == "DISTANCE") {
    return ChargeConditionType::kDistance;
  }
  if (text == "PICK_NODE_COUNT") {
    return ChargeConditionType::kPickNodeCount;
  }
  if (text == "DROP_NODE_COUNT") {
    return ChargeConditionType::kDropNodeCount;
  }
  if (text == "DIMENSION") {
    return ChargeConditionType::kDimension;
  }
  fail(ChargeRuleSchema::kFileName, row, "invalid TierConditionType: " + text);
  return ChargeConditionType::kNone;
}

inline ChargeItemType parse_item_type(const std::string& text, const size_t row) {
  if (text == "FLAT") {
    return ChargeItemType::kFlat;
  }
  if (text == "DISTANCE") {
    return ChargeItemType::kDistance;
  }
  if (text == "PICK_STOP") {
    return ChargeItemType::kPickStop;
  }
  if (text == "DROP_STOP") {
    return ChargeItemType::kDropStop;
  }
  if (text == "DIMENSION") {
    return ChargeItemType::kDimension;
  }
  if (text == "DIMENSION_DISTANCE") {
    return ChargeItemType::kDimensionDistance;
  }
  fail(ChargeItemSchema::kFileName, row, "invalid ItemType: " + text);
  return ChargeItemType::kFlat;
}

inline std::int64_t power10(const int precision) {
  std::int64_t scale = 1;
  for (int u = 0; u < precision; u++) {
    scale *= 10;
  }
  return scale;
}

inline std::int64_t parse_bound(const std::string& text, const ChargeConditionType condition_type,
                                const Dimension* dimension, const bool is_upper, const size_t row) {
  if (condition_type == ChargeConditionType::kNone || text.empty()) {
    return is_upper ? std::numeric_limits<std::int64_t>::max() : 0;
  }
  switch (condition_type) {
    case ChargeConditionType::kDistance: {
      const double km = parse_double(text, ChargeTierSchema::kFileName, row, "bound");
      if (km < 0) {
        fail(ChargeTierSchema::kFileName, row, "bound must be non-negative");
      }
      return static_cast<std::int64_t>(
          std::llround(km * static_cast<double>(ChargeParameter::kMeterPerKm)));
    }
    case ChargeConditionType::kPickNodeCount:
    case ChargeConditionType::kDropNodeCount: {
      const std::int64_t value = parse_long(text, ChargeTierSchema::kFileName, row, "bound");
      if (value < 0) {
        fail(ChargeTierSchema::kFileName, row, "bound must be non-negative");
      }
      return value;
    }
    case ChargeConditionType::kDimension: {
      if (dimension == nullptr) {
        fail(ChargeTierSchema::kFileName, row, "dimension is required for dimension bound");
      }
      const double value = parse_double(text, ChargeTierSchema::kFileName, row, "bound");
      if (value < 0) {
        fail(ChargeTierSchema::kFileName, row, "bound must be non-negative");
      }
      const std::int64_t scale = power10(dimension->precision);
      return static_cast<std::int64_t>(std::llround(value * static_cast<double>(scale)));
    }
    case ChargeConditionType::kNone:
      break;
  }
  return is_upper ? std::numeric_limits<std::int64_t>::max() : 0;
}

inline std::int64_t parse_price(const std::string& text, const size_t row) {
  const double yuan = parse_double(text, ChargeItemSchema::kFileName, row, "Price");
  if (yuan < 0) {
    fail(ChargeItemSchema::kFileName, row, "Price must be non-negative");
  }
  if (yuan > 1e9) {
    fail(ChargeItemSchema::kFileName, row, "Price is too large");
  }
  return static_cast<std::int64_t>(
      std::llround(yuan * static_cast<double>(ChargeParameter::kMoneyScale)));
}

}  // namespace ChargeReaderInternal
