/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cc_manager.h"

#include <algorithm>

#include "cc_charge.h"

// ====== implement of Load CostConstraintManager ======
CostConstraintManager::CostConstraintManager(const Scenario* scenario) {
  if (scenario->charge_manager != nullptr && scenario->charge_manager->enabled) {
    this->add_constr(std::make_unique<CcCharge>(scenario->charge_manager.get()));
  }
}

void CostConstraintManager::add_constr(CostConstraint::UPtr constr) {
  this->constrs.push_back(std::move(constr));
  ++this->len;

  // sort the constraints in the order of their priority
  std::ranges::sort(this->constrs,
                    [](const CostConstraint::UPtr& a, const CostConstraint::UPtr& b) {
                      return a->priority > b->priority;
                    });
}

void CostConstraintManager::eval_constrs(Load* load,
                                         const LoadConstrProfile::UPtr& constr_profile) const {
  for (const auto& constr : this->constrs) {
    const CostConstrScore cost_score = constr->eval(load);
    constr_profile->infeasible |= cost_score.is_infeasible();
    constr_profile->total_cost += cost_score.get_score();
    constr_profile->cost_constr_scores.push_back(cost_score);
  }
}
