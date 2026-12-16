/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_policy.h"

#include <format>
#include <magic_enum/magic_enum.hpp>
#include <memory>
#include <stdexcept>

// ====== implement of PolicyFILO ======

// ====== implement of PolicyFIFO ======

// ====== implement of PolicyNone ======

// ====== implement of LoadUnloadPolicyFactory ======
std::unique_ptr<LoadUnloadPolicy> LoadUnloadPolicyFactory::create_policy(
    LoadUnloadPolicyType policy_type) {
  switch (policy_type) {
    case LoadUnloadPolicyType::kFifo:
      return std::make_unique<PolicyFIFO>();
    case LoadUnloadPolicyType::kFilo:
      return std::make_unique<PolicyFILO>();
    case LoadUnloadPolicyType::kNone:
      return std::make_unique<PolicyNone>();
    default:
      throw std::invalid_argument(
          std::format("unknown policy type {}", magic_enum::enum_name(policy_type)));
  }
}
