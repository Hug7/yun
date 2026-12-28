/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_problem.h"

#include <memory>
#include <ranges>
#include <stdexcept>

#include "pdm_solution.h"
#include "prob_pattern_pd_mpmd.h"
#include "prob_pattern_pd_mpsd.h"
#include "prob_pattern_pd_pdp.h"
#include "prob_pattern_pd_spmd.h"
#include "prob_policy.h"

// ====== implement of Problem ======
double Problem::total_obj_val(const Solution& sol, const SolutionConstraints& constraints) {
  double obj_val = 0.0;
  for (const auto& load : sol.loads) {
    obj_val += load->constr_profile->obj_val;
  }
  for (const auto& order : sol.unassigned_orders | std::views::values) {
    obj_val += static_cast<int>(order->cargo_orders.size()) * constraints.unassigned_order_penalty;
  }
  return obj_val;
}

double Problem::total_obj_val(const Solution& sol) const {
  return total_obj_val(sol, this->parameter->solution_constraints);
}

Problem::Problem(const Scenario* scenario, Parameter* parameter)
    : scenario(scenario), parameter(parameter) {
  this->lu_policy = LoadUnloadPolicyFactory::create_policy(parameter->load_unload_policy);
  switch (this->parameter->pick_drop_pattern) {
    case PickDropPatternType::kSpmd:
      this->pd_pattern = std::make_unique<PatternSPMD>(this->parameter);
      break;
    case PickDropPatternType::kMpsd:
      this->pd_pattern = std::make_unique<PatternMPSD>(this->parameter);
      break;
    case PickDropPatternType::kMpmd:
      this->pd_pattern = std::make_unique<PatternMPMD>(this->parameter);
      break;
    case PickDropPatternType::kPdp:
      this->pd_pattern = std::make_unique<PatternPDP>(this->parameter);
      break;
    default:
      throw std::invalid_argument("invalid pick drop pattern!");
      break;
  }

  this->load_context = std::make_unique<LoadContext>(this->scenario, this->parameter);

  this->hc_manager = std::make_unique<HardConstraintManager>(scenario, parameter);
  this->sc_manager = std::make_unique<SoftConstraintManager>(parameter);
  this->cc_manager = std::make_unique<CostConstraintManager>(scenario);
}

Problem::~Problem() = default;

void Problem::eval_load(Load* load) const {
  if (load->constr_profile == nullptr) {
    load->constr_profile = std::make_unique<LoadConstrProfile>();
  }
  this->eval_into(load, load->constr_profile);
}

LoadConstrProfile::UPtr Problem::evaluate(Load* load) const {
  auto constr_profile = std::make_unique<LoadConstrProfile>();
  this->eval_into(load, constr_profile);
  return constr_profile;
}

void Problem::eval_into(Load* load, const LoadConstrProfile::UPtr& constr_profile) const {
  constr_profile->reset();

  this->hc_manager->eval_constrs(load, constr_profile);

  this->cc_manager->eval_constrs(load, constr_profile);

  this->sc_manager->eval_constrs(load, constr_profile);

  // update obj val
  constr_profile->update_obj_val();
}
