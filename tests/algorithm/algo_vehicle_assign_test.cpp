/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_vehicle_assign.h"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "pdm_load.h"
#include "pdm_resource.h"
#include "pdm_solution.h"
#include "prob_problem.h"

namespace {

/** @brief 把 load 换到 vehicle 并评估, 返回成本; 不可行返回 +inf */
double eval_cost(Problem* problem, Load* load, const Vehicle* vehicle) {
  load->change_vehicle(vehicle);
  problem->eval_load(load);
  return load->is_feasible() ? load->get_obj_val() : std::numeric_limits<double>::infinity();
}

/** @brief 按 assignment 构造解; 每个 load 固定在其车型上, 容量由调用方保证 */
std::unique_ptr<Solution> make_solution(const AlnsRepairFixture& fixture,
                                        const std::vector<int>& order_indices,
                                        const std::vector<const Vehicle*>& assignment) {
  if (order_indices.size() != assignment.size()) {
    throw std::invalid_argument("make_solution: order_inds and assignment size mismatch");
  }
  auto solution = std::make_unique<Solution>();
  solution->vehicle_resource =
      ResourceFactory::create_vehicle_resource(fixture.problem()->scenario->carrier_manager.get());
  for (std::size_t i = 0; i < assignment.size(); ++i) {
    const std::vector<const Order*> orders{
        fixture.orders()[static_cast<std::size_t>(order_indices[i])]};
    auto load = fixture.load_editor()->build(orders, assignment[i], nullptr);
    if (load == nullptr || load->is_infeasible()) {
      throw std::runtime_error("make_solution: build returned null or infeasible load");
    }
    solution->add_load(std::move(load), orders);
  }
  return solution;
}

/**
 * @brief 枚举所有可行车型分配, 返回最小总成本
 * @param best 输出: 最优分配下每个 load 的车型
 * @details 枚举结束后把所有 load 恢复到调用前的车型
 */
double brute_force_optimum(const Problem* problem, const VehicleResource& resource,
                           const Load::VecUPtr& loads, std::vector<const Vehicle*>& best) {
  Problem* mutable_problem = const_cast<Problem*>(problem);
  std::vector<const Vehicle*> originals;
  originals.reserve(loads.size());
  for (const auto& load : loads) {
    originals.push_back(load->vehicle);
  }

  std::vector<int> used(static_cast<std::size_t>(resource.len), 0);
  std::vector<const Vehicle*> pick(loads.size(), nullptr);
  best.assign(loads.size(), nullptr);
  double best_cost = std::numeric_limits<double>::infinity();

  std::function<void(std::size_t, double)> dfs = [&](const std::size_t ind, const double acc) {
    if (ind == loads.size()) {
      if (acc < best_cost) {
        best_cost = acc;
        best = pick;
      }
      return;
    }
    for (int vi = 0; vi < resource.len; ++vi) {
      const Vehicle* vehicle = resource.vehicle_usages[vi]->vehicle;
      if (used[static_cast<std::size_t>(vi)] >= resource.vehicle_usages[vi]->max_usable) {
        continue;
      }
      const double cost = eval_cost(mutable_problem, loads[ind].get(), vehicle);
      if (!std::isfinite(cost) || acc + cost >= best_cost) {
        continue;
      }
      ++used[static_cast<std::size_t>(vi)];
      pick[ind] = vehicle;
      dfs(ind + 1, acc + cost);
      --used[static_cast<std::size_t>(vi)];
      pick[ind] = nullptr;
    }
  };
  dfs(0, 0.0);

  for (std::size_t i = 0; i < loads.size(); ++i) {
    loads[i]->change_vehicle(originals[i]);
    mutable_problem->eval_load(loads[i].get());
  }
  return best_cost;
}

/** @brief 把 loads 按 assignment 落地; 未换车的 load 保持原占用, 不能重复占用 */
void apply_assignment(Solution* solution, Problem* problem,
                      const std::vector<const Vehicle*>& assignment) {
  for (std::size_t i = 0; i < solution->loads.size(); ++i) {
    if (solution->loads[i]->vehicle != assignment[i]) {
      solution->release_vehicle_resource(solution->loads[i].get());
    }
  }
  for (std::size_t i = 0; i < solution->loads.size(); ++i) {
    if (solution->loads[i]->vehicle != assignment[i]) {
      solution->loads[i]->change_vehicle(assignment[i]);
      problem->eval_load(solution->loads[i].get());
      solution->occupy_vehicle_resource(solution->loads[i].get());
    }
  }
}

/** @brief 容量不超过上限, 已占用总数等于车次数 */
void expect_resource_consistent(const Solution& solution) {
  int total = 0;
  for (const VehicleUsage::UPtr& usage : solution.vehicle_resource->vehicle_usages) {
    EXPECT_LE(usage->cur_usage, usage->max_usable);
    total += usage->cur_usage;
  }
  EXPECT_EQ(total, static_cast<int>(solution.loads.size()));
}

}  // namespace

TEST(VehicleReassign, MatchesBruteForceOptimumWithThreeLoads) {
  AlnsRepairFixture fixture;
  // 三辆车各装一个车次, 但把车次错配到非最优车型上
  auto vehicle_of = [&](const int ind) {
    return fixture.scenario()->carrier_manager->vehicles[ind].get();
  };
  std::unique_ptr<Solution> solution =
      make_solution(fixture, {0, 1, 2}, {vehicle_of(1), vehicle_of(2), vehicle_of(0)});
  Problem* problem = fixture.problem();

  std::vector<const Vehicle*> best;
  const double optimum =
      brute_force_optimum(problem, *solution->vehicle_resource, solution->loads, best);
  ASSERT_TRUE(std::isfinite(optimum));
  const double old_total = problem->total_obj_val(*solution);
  ASSERT_GT(old_total, optimum + 1.0) << "场景必须从次优解出发";

  VehicleAssigner assigner(problem);
  const double delta = assigner.call(solution.get());

  const double new_total = problem->total_obj_val(*solution);
  EXPECT_NEAR(new_total, optimum, 1e-9);
  EXPECT_NEAR(delta, old_total - new_total, 1e-9);
  EXPECT_GT(delta, 0.0);
  expect_resource_consistent(*solution);
}

TEST(VehicleReassign, MatchesBruteForceOptimumWithIdleVehicle) {
  AlnsRepairFixture fixture;
  auto vehicle_of = [&](const int ind) {
    return fixture.scenario()->carrier_manager->vehicles[ind].get();
  };
  std::unique_ptr<Solution> solution =
      make_solution(fixture, {0, 1}, {vehicle_of(1), vehicle_of(2)});
  Problem* problem = fixture.problem();

  std::vector<const Vehicle*> best;
  const double optimum =
      brute_force_optimum(problem, *solution->vehicle_resource, solution->loads, best);
  ASSERT_TRUE(std::isfinite(optimum));
  const double old_total = problem->total_obj_val(*solution);
  ASSERT_GT(old_total, optimum + 1.0) << "场景必须从次优解出发";

  VehicleAssigner assigner(problem);
  const double delta = assigner.call(solution.get());

  EXPECT_NEAR(problem->total_obj_val(*solution), optimum, 1e-9);
  EXPECT_NEAR(delta, old_total - optimum, 1e-9);
  expect_resource_consistent(*solution);
}

TEST(VehicleReassign, KeepsSolutionWhenAlreadyOptimal) {
  AlnsRepairFixture fixture;
  auto vehicle_of = [&](const int ind) {
    return fixture.scenario()->carrier_manager->vehicles[ind].get();
  };
  std::unique_ptr<Solution> solution =
      make_solution(fixture, {0, 1, 2}, {vehicle_of(1), vehicle_of(2), vehicle_of(0)});
  Problem* problem = fixture.problem();

  std::vector<const Vehicle*> best;
  const double optimum =
      brute_force_optimum(problem, *solution->vehicle_resource, solution->loads, best);
  ASSERT_TRUE(std::isfinite(optimum));
  apply_assignment(solution.get(), problem, best);
  ASSERT_NEAR(problem->total_obj_val(*solution), optimum, 1e-9);
  expect_resource_consistent(*solution);

  std::vector<const Vehicle*> vehicles_before;
  for (const auto& load : solution->loads) {
    vehicles_before.push_back(load->vehicle);
  }

  VehicleAssigner assigner(problem);
  const double delta = assigner.call(solution.get());

  EXPECT_DOUBLE_EQ(delta, 0.0);
  EXPECT_NEAR(problem->total_obj_val(*solution), optimum, 1e-9);
  for (std::size_t i = 0; i < solution->loads.size(); ++i) {
    EXPECT_EQ(solution->loads[i]->vehicle, vehicles_before[i]);
  }
  expect_resource_consistent(*solution);
}

TEST(VehicleReassign, ResolvesCapacityContentionByAssignment) {
  AlnsRepairFixture fixture;
  auto vehicle_of = [&](const int ind) {
    return fixture.scenario()->carrier_manager->vehicles[ind].get();
  };
  // O3 与 O4 的最优车型都是 V2, 但 V2 只有 1 个可用; O0 的最优车型 V0 独占
  std::unique_ptr<Solution> solution =
      make_solution(fixture, {0, 3, 4}, {vehicle_of(1), vehicle_of(0), vehicle_of(2)});
  Problem* problem = fixture.problem();

  std::vector<const Vehicle*> best;
  const double optimum =
      brute_force_optimum(problem, *solution->vehicle_resource, solution->loads, best);
  ASSERT_TRUE(std::isfinite(optimum));
  const double old_total = problem->total_obj_val(*solution);
  ASSERT_GT(old_total, optimum + 1.0) << "场景必须从次优解出发";

  VehicleAssigner assigner(problem);
  const double delta = assigner.call(solution.get());

  EXPECT_NEAR(problem->total_obj_val(*solution), optimum, 1e-9);
  EXPECT_NEAR(delta, old_total - optimum, 1e-9);
  // 无冲突的 O0 直接被锁定到最优车型
  EXPECT_EQ(solution->loads[0]->vehicle, vehicle_of(0));
  expect_resource_consistent(*solution);
}
