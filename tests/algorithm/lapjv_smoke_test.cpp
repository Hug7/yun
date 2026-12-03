/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <vector>

#include "lapjv_lap.h"

TEST(LapjvSmoke, SolvesKnownSquareMatrix) {
  constexpr int dim = 3;
  // 最优分配 0->1, 1->0, 2->2, 总成本 1 + 2 + 2 = 5
  const std::vector<double> cost = {
      4, 1, 3,  //
      2, 0, 5,  //
      3, 2, 2,  //
  };
  std::vector<int> rowsol(dim), colsol(dim);
  std::vector<double> u(dim), v(dim);

  const double total = lap<false, false, int, double>(dim, cost.data(), rowsol.data(),
                                                      colsol.data(), u.data(), v.data());

  EXPECT_DOUBLE_EQ(total, 5.0);
  EXPECT_EQ(rowsol, (std::vector<int>{1, 0, 2}));
  for (int i = 0; i < dim; ++i) {
    EXPECT_EQ(colsol[rowsol[i]], i);
  }
}
