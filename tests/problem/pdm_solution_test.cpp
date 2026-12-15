/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_solution.h"

#include <gtest/gtest.h>

#include <memory>

#include "../algorithm/algo_alns_repair_fixture.h"

TEST(SolutionTotalObjValTest, UsesUnassignedOrderPenalty) {
  AlnsRepairFixture fixture;
  std::unique_ptr<Solution> solution(fixture.make_solution());
  ASSERT_EQ(solution->unassigned_orders.size(), 3U);
  double load_obj_val = 0.0;
  for (const auto& load : solution->loads) {
    load_obj_val += load->get_obj_val();
  }

  // 默认系数 10000, 每个订单 1 个 cargo order
  EXPECT_DOUBLE_EQ(fixture.problem()->total_obj_val(*solution), load_obj_val + 3 * 10000.0);

  SolutionConstraints overridden;
  overridden.unassigned_order_penalty = 500.0;
  EXPECT_DOUBLE_EQ(Problem::total_obj_val(*solution, overridden), load_obj_val + 3 * 500.0);

  fixture.parameter()->solution_constraints.unassigned_order_penalty = 500.0;
  EXPECT_DOUBLE_EQ(fixture.problem()->total_obj_val(*solution), load_obj_val + 3 * 500.0);
}
