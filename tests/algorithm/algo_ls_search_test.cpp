/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_ls_search.h"

#include <gtest/gtest.h>

#include <set>
#include <stdexcept>
#include <vector>

#include "algo_ls_fixture.h"

namespace {

std::set<int> order_set(const std::vector<const Order*>& orders) {
  std::set<int> result;
  for (const Order* order : orders) {
    result.insert(order->ind);
  }
  return result;
}

std::vector<const Vehicle*> vehicles_of(const Solution& sol) {
  std::vector<const Vehicle*> vehicles;
  for (const auto& load : sol.loads) {
    vehicles.push_back(load->vehicle);
  }
  return vehicles;
}

LsParameter parameter(const LsImprovement improvement) {
  LsParameter result;
  result.improvement = improvement;
  result.knn_neighbor_count = 0;
  return result;
}

}  // namespace

// SPMD 回归基线: load0 的 L6 搬到 load1(-88), load2 重排 drop 顺序(-44); 数值钉死用于适配器重构回归
TEST(LsSearchSpmdTest, BestImprovementKeepsInvariants) {
  const LsFixture fixture;
  auto sol = fixture.make_solution({{{0, 2}, 0}, {{4}, 2}, {{1, 3}, 1}});
  const std::vector<const Vehicle*> vehicles = vehicles_of(*sol);
  const std::set<int> expected_orders = order_set(fixture.orders());

  const LsSearch search(fixture.problem(), parameter(LsImprovement::kBest), {});
  const LsReport report = search.run(sol.get());

  EXPECT_LT(report.final_obj, report.initial_obj);
  EXPECT_GE(report.applied, 2);
  EXPECT_DOUBLE_EQ(report.initial_obj, 388.0);
  EXPECT_DOUBLE_EQ(report.final_obj, 256.0);
  EXPECT_EQ(report.applied, 2);
  EXPECT_EQ(report.passes, 3);
  EXPECT_EQ(report.termination_reason, "no_improvement");
  expect_solution_invariants(*sol, vehicles, expected_orders);
}

TEST(LsSearchSpmdTest, FirstImprovementKeepsInvariants) {
  const LsFixture fixture;
  auto sol = fixture.make_solution({{{0, 2}, 0}, {{4}, 2}, {{1, 3}, 1}});
  const std::vector<const Vehicle*> vehicles = vehicles_of(*sol);
  const std::set<int> expected_orders = order_set(fixture.orders());

  const LsSearch search(fixture.problem(), parameter(LsImprovement::kFirst), {});
  const LsReport report = search.run(sol.get());

  EXPECT_LT(report.final_obj, report.initial_obj);
  EXPECT_GE(report.applied, 2);
  EXPECT_DOUBLE_EQ(report.final_obj, 256.0);
  expect_solution_invariants(*sol, vehicles, expected_orders);
}

TEST(LsSearchSpmdTest, NullProblemThrows) {
  EXPECT_THROW(LsSearch(nullptr, parameter(LsImprovement::kBest), {}), std::invalid_argument);
}

TEST(LsSearchSpmdTest, InvalidParameterThrows) {
  const LsFixture fixture;
  LsParameter epsilon = parameter(LsImprovement::kBest);
  epsilon.epsilon = -1.0;
  EXPECT_THROW(LsSearch(fixture.problem(), epsilon, {}), std::invalid_argument);
}
