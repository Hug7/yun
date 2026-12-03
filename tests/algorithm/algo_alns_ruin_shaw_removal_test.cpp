/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "algo_alns_ruin.h"
#include "algo_alns_ruin_fixture.h"
#include "algo_alns_ruin_random_removal_load.h"
#include "algo_alns_ruin_random_removal_order.h"
#include "algo_alns_ruin_random_segment_removal.h"
#include "algo_alns_ruin_worst_removal_order.h"
#include "pdm_activity.h"
#include "pdm_resource.h"

using algo_alns_ruin_test::is_subset;
using algo_alns_ruin_test::make_solution_with_loads;
using algo_alns_ruin_test::selected_order_inds;
using algo_alns_ruin_test::summarize_selection;
using algo_alns_ruin_test::total_order_count;

// ===== Shaw 补选: 关闭时保持原有移除数, 打开时在种子之外补足 =====
TEST(ShawRemovalTest, RandomRemovalLoadAddsShawOrders) {
  const AlnsRepairFixture fixture;
  auto solution = make_solution_with_loads(
      fixture, {{fixture.orders()[0], fixture.orders()[1], fixture.orders()[2]},
                {fixture.orders()[3], fixture.orders()[4]}});

  AlnsRuinRandomRemovalLoadParam parameter;
  parameter.seed = 7;
  parameter.min_rate = 0.5;
  parameter.max_rate = 0.5;

  AlnsRuinRandomRemovalLoad without_shaw(nullptr, nullptr, parameter);
  const auto without_result = without_shaw.execute(solution.get());
  // 2 条 load * 0.5 = 1 条整车移除
  ASSERT_EQ(without_result.size(), 1U);
  ASSERT_EQ(total_order_count(without_result), 0);

  parameter.shaw.min_rate = 0.5;
  parameter.shaw.max_rate = 0.5;
  AlnsRuinRandomRemovalLoad with_shaw(nullptr, nullptr, parameter);
  const auto with_result = with_shaw.execute(solution.get());
  // 5 单 * 0.5 = 2 单 Shaw 补选
  EXPECT_EQ(total_order_count(with_result), 2);
  // 整车移除的车次保持空 activities
  for (const auto& [load_ind, ruin_activity] : without_result) {
    ASSERT_NE(with_result.find(load_ind), with_result.end());
    EXPECT_TRUE(with_result.at(load_ind)->activities.empty());
  }
  // 补选订单只落在未被整车移除的车次上
  for (const auto& [load_ind, ruin_activity] : with_result) {
    if (!ruin_activity->activities.empty()) {
      EXPECT_EQ(without_result.count(load_ind), 0U);
    }
  }

  // 同一份参数与种子产生同一批订单
  AlnsRuinRandomRemovalLoad repeated(nullptr, nullptr, parameter);
  const auto repeated_result = repeated.execute(solution.get());
  EXPECT_EQ(summarize_selection(repeated_result), summarize_selection(with_result));
}

TEST(ShawRemovalTest, RandomRemovalOrderAddsShawOrders) {
  const AlnsRepairFixture fixture;
  auto solution = make_solution_with_loads(
      fixture, {{fixture.orders()[2], fixture.orders()[3], fixture.orders()[4]},
                {fixture.orders()[0], fixture.orders()[1]}});

  AlnsRuinRandomRemovalOrderParam parameter;
  parameter.seed = 7;
  parameter.min_rate = 0.5;
  parameter.max_rate = 0.5;

  AlnsRuinRandomRemovalOrder without_shaw(nullptr, nullptr, parameter);
  const auto without_result = without_shaw.execute(solution.get());
  ASSERT_EQ(total_order_count(without_result), 2);

  parameter.shaw.min_rate = 0.5;
  parameter.shaw.max_rate = 0.5;
  AlnsRuinRandomRemovalOrder with_shaw(nullptr, nullptr, parameter);
  const auto with_result = with_shaw.execute(solution.get());
  // 5 单 * 0.5 = 2 单种子 + Shaw 补选 2 单
  EXPECT_EQ(total_order_count(with_result), 4);
  EXPECT_TRUE(is_subset(selected_order_inds(without_result), selected_order_inds(with_result)));

  // 同一份参数与种子重新构造算子, 产生同一批订单
  AlnsRuinRandomRemovalOrder repeated(nullptr, nullptr, parameter);
  const auto repeated_result = repeated.execute(solution.get());
  EXPECT_EQ(selected_order_inds(repeated_result), selected_order_inds(with_result));
}

TEST(ShawRemovalTest, WorstRemovalOrderAddsShawOrders) {
  const AlnsRepairFixture fixture;
  auto solution = make_solution_with_loads(
      fixture, {{fixture.orders()[0]}, {fixture.orders()[1]}, {fixture.orders()[2]}});

  AlnsRuinWorstRemovalOrderParam parameter;
  parameter.seed = 7;
  parameter.min_rate = 0.5;
  parameter.max_rate = 0.5;

  AlnsRuinWorstRemovalOrder without_shaw(nullptr, nullptr, parameter);
  const auto without_result = without_shaw.execute(solution.get());
  ASSERT_EQ(total_order_count(without_result), 1);

  parameter.shaw.min_rate = 0.5;
  parameter.shaw.max_rate = 0.5;
  AlnsRuinWorstRemovalOrder with_shaw(nullptr, nullptr, parameter);
  const auto with_result = with_shaw.execute(solution.get());
  // 3 单 * 0.5 = 1 单种子 + Shaw 补选 1 单
  EXPECT_EQ(total_order_count(with_result), 2);
  EXPECT_TRUE(is_subset(selected_order_inds(without_result), selected_order_inds(with_result)));
}

TEST(ShawRemovalTest, RandomSegmentRemovalAddsShawOrders) {
  const AlnsRepairFixture fixture;
  auto solution = make_solution_with_loads(
      fixture, {{fixture.orders()[0], fixture.orders()[1], fixture.orders()[2]},
                {fixture.orders()[3], fixture.orders()[4]}});

  AlnsRuinRandomSegmentRemovalParam parameter;
  parameter.seed = 7;
  parameter.min_rate = 0.5;
  parameter.max_rate = 0.5;

  AlnsRuinRandomSegmentRemoval without_shaw(nullptr, nullptr, parameter);
  const auto without_result = without_shaw.execute(solution.get());
  const int segment_order_count = total_order_count(without_result);
  ASSERT_GE(segment_order_count, 2);

  parameter.shaw.min_rate = 0.5;
  parameter.shaw.max_rate = 0.5;
  AlnsRuinRandomSegmentRemoval with_shaw(nullptr, nullptr, parameter);
  const auto with_result = with_shaw.execute(solution.get());
  // 5 单 * 0.5 = 2 单 Shaw 补选; 剩余未选订单足够时全部补足
  EXPECT_EQ(total_order_count(with_result), segment_order_count + 2);
  EXPECT_TRUE(is_subset(selected_order_inds(without_result), selected_order_inds(with_result)));
}

TEST(ShawRemovalTest, ShawParametersAreValidated) {
  AlnsRuinRandomRemovalLoadParam load_parameter;
  load_parameter.shaw.max_rate = 0.2;
  load_parameter.shaw.spatial_weight = -1.0;
  EXPECT_THROW(AlnsRuinRandomRemovalLoad(nullptr, nullptr, load_parameter), std::invalid_argument);

  AlnsRuinRandomRemovalOrderParam random_parameter;
  random_parameter.shaw.min_rate = 0.5;
  random_parameter.shaw.max_rate = 0.4;
  EXPECT_THROW(AlnsRuinRandomRemovalOrder(nullptr, nullptr, random_parameter),
               std::invalid_argument);

  AlnsRuinWorstRemovalOrderParam worst_parameter;
  worst_parameter.shaw.max_rate = 0.2;
  worst_parameter.shaw.spatial_weight = 0.0;
  worst_parameter.shaw.time_weight = 0.0;
  EXPECT_THROW(AlnsRuinWorstRemovalOrder(nullptr, nullptr, worst_parameter), std::invalid_argument);

  AlnsRuinRandomSegmentRemovalParam segment_parameter;
  segment_parameter.shaw.max_rate = 0.2;
  segment_parameter.shaw.noise_exponent = 0.5;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, nullptr, segment_parameter),
               std::invalid_argument);

  // Shaw 补选关闭时允许两个权重同时为 0
  AlnsRuinRandomSegmentRemovalParam disabled_parameter;
  disabled_parameter.shaw.spatial_weight = 0.0;
  disabled_parameter.shaw.time_weight = 0.0;
  EXPECT_NO_THROW(AlnsRuinRandomSegmentRemoval(nullptr, nullptr, disabled_parameter));
}
