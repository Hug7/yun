/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <vector>

#include "cc_constraint.h"
#include "pdm_load.h"

/**
 * @brief cost constraint manager
 */
class CostConstraintManager {
 public:
  CostConstraint::VecUPtr constrs;

  int len{0};

  explicit CostConstraintManager(const Scenario* scenario);

  /**
   * @brief add a cost constraint to the manager
   */
  void add_constr(CostConstraint::UPtr constr);

  /**
   * @brief evaluate of all cost constraints
   */
  void eval_constrs(Load* load, const LoadConstrProfile::UPtr& constr_profile) const;
};
