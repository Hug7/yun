/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_solution_manager.h"

// ====== implement of AlnsSolutionManager ======
AlnsSolutionManager::AlnsSolutionManager(const Workspace* _workspace,
                                         const AlnsParameter* _parameter) {
  this->workspace = _workspace;
  this->best_sol = this->workspace->generate_sol();
  this->cur_sol = this->workspace->deep_copy_sol(this->best_sol.get());
  this->tmp_sol = this->workspace->deep_copy_sol(this->best_sol.get());
  this->sa = std::make_unique<AlnsSimulatedAnnealing>(
      _parameter, this->best_sol.get(), _workspace->context->logger,
      _workspace->context->problem->parameter->solution_constraints);
}

AlnsSolutionManager::~AlnsSolutionManager() = default;

void AlnsSolutionManager::reset_cur_sol() {
  this->cur_sol = this->workspace->deep_copy_sol(this->best_sol.get());
}

void AlnsSolutionManager::reset_tmp_sol() {
  this->tmp_sol = this->workspace->deep_copy_sol(this->cur_sol.get());
}

AlnsSaAcceptStatusCode AlnsSolutionManager::update_sol() {
  const auto status_code =
      this->sa->cal_accept_status(this->tmp_sol.get(), this->cur_sol.get(), this->best_sol.get());

  if (status_code == AlnsSaAcceptStatusCode::DOMINATE_BEST_SOLUTION) {
    this->best_sol = this->workspace->deep_copy_sol(this->tmp_sol.get());
    this->cur_sol = this->workspace->deep_copy_sol(this->tmp_sol.get());
  } else if (status_code == AlnsSaAcceptStatusCode::DOMINATE_CURRENT_SOLUTION) {
    this->cur_sol = this->workspace->deep_copy_sol(this->tmp_sol.get());
  } else if (status_code == AlnsSaAcceptStatusCode::PROBABILITY_ACCEPT) {
    this->cur_sol = this->workspace->deep_copy_sol(this->tmp_sol.get());
  } else if (status_code == AlnsSaAcceptStatusCode::REJECT) {
    this->tmp_sol = this->workspace->deep_copy_sol(this->cur_sol.get());
  }

  return status_code;
}