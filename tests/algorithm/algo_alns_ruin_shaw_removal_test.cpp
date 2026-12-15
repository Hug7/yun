/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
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
#include "algo_alns_ruin_related_order.h"
#include "algo_alns_ruin_worst_removal_order.h"
#include "c_random_utils.h"
#include "pdm_activity.h"
#include "pdm_order.h"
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

// ===== Shaw 补选: 未指派订单作锚点, 不改变移除数, 自身不会被移除 =====
TEST(ShawRemovalTest, UnassignedOrdersActAsShawAnchors) {
  const AlnsRepairFixture fixture;
  constexpr int kAssignedCount = 3;
  auto solution = make_solution_with_loads(
      fixture, {{fixture.orders()[0]}, {fixture.orders()[1]}, {fixture.orders()[2]}});

  AlnsRuinRandomRemovalOrderParam parameter;
  parameter.seed = 7;
  parameter.min_rate = 0.5;
  parameter.max_rate = 0.5;
  parameter.shaw.min_rate = 0.5;
  parameter.shaw.max_rate = 0.5;

  // 对照组: 同一份解、同一份参数, 但没有未指派订单
  AlnsRuinRandomRemovalOrder without_anchors(nullptr, nullptr, parameter);
  const auto without_result = without_anchors.execute(solution.get());
  // 3 单 * 0.5 = 1 单种子, Shaw 补选 1 单
  ASSERT_EQ(total_order_count(without_result), 2);

  solution->add_unassigned_orders({fixture.orders()[3], fixture.orders()[4]});
  AlnsRuinRandomRemovalOrder with_anchors(nullptr, nullptr, parameter);
  const auto result = with_anchors.execute(solution.get());
  // 锚点只参与相近度计算, 不额外增加移除数
  ASSERT_EQ(total_order_count(result), 2);
  // 未指派订单没有可移除的提货动作, 不会出现在移除结果里
  for (const int order_ind : selected_order_inds(result)) {
    EXPECT_LT(order_ind, kAssignedCount);
  }

  // 同一份参数与种子重新构造算子, 选中同一批订单
  AlnsRuinRandomRemovalOrder repeated(nullptr, nullptr, parameter);
  EXPECT_EQ(selected_order_inds(repeated.execute(solution.get())), selected_order_inds(result));
}

// ===== 种子为空时, 锚点单独驱动 Shaw 补选 =====
TEST(ShawRemovalTest, AnchorsAloneDriveSelectionWhenSeedsMissing) {
  const AlnsRepairFixture fixture;
  const std::vector<const Order*> candidates{fixture.orders()[0], fixture.orders()[1],
                                             fixture.orders()[2]};
  const std::vector<const Order*> anchors{fixture.orders()[3], fixture.orders()[4]};
  // 时间距离即订单 ind 之差: 候选 O2 离锚点 O3 最近
  const auto distance = [](const Order* lhs, const Order* rhs) {
    return std::pair<double, double>{0.0, static_cast<double>(std::abs(lhs->ind - rhs->ind))};
  };

  int anchor_nearest_first = 0;
  for (int trial = 0; trial < 200; ++trial) {
    RandomUtils random(static_cast<unsigned int>(trial));
    const auto selected = select_related_removal_order_indices(candidates, {}, anchors, distance, 2,
                                                               0.0, 1.0, 3.0, random);

    ASSERT_EQ(selected.size(), 2U);
    // 返回值是候选订单的下标, 锚点不会被选入
    for (const int index : selected) {
      EXPECT_GE(index, 0);
      EXPECT_LT(index, static_cast<int>(candidates.size()));
    }
    if (selected[0] == 2) {
      ++anchor_nearest_first;
    }
  }
  // 首个补选稳定偏向离锚点最近的候选, 均匀随机通不过
  EXPECT_GT(anchor_nearest_first, 100);
}

// ===== 种子下标越界是调用方违约, 调试构建由 assert 拦截 =====
#ifndef NDEBUG
TEST(ShawRemovalTest, RelatedSelectionRejectsOutOfRangeSeedIndex) {
  const AlnsRepairFixture fixture;
  const std::vector<const Order*> candidates{fixture.orders()[0], fixture.orders()[1]};
  const auto distance = [](const Order* lhs, const Order* rhs) {
    return std::pair<double, double>{0.0, static_cast<double>(std::abs(lhs->ind - rhs->ind))};
  };
  RandomUtils random(11);
  EXPECT_DEATH(select_related_removal_order_indices(candidates, std::vector<int>{2},
                                                    std::vector<const Order*>{}, distance, 2, 0.0,
                                                    1.0, 3.0, random),
               "");
}
#endif

// ===== 锚点参与最小距离初始化: 补选向锚点方向倾斜 =====
TEST(ShawRemovalTest, RelatedSelectionUsesAnchorsForDistance) {
  const AlnsRepairFixture fixture;
  const auto& orders = fixture.orders();
  // 候选: O0(种子)、O1、O3; 锚点: O4
  const std::vector<const Order*> candidates{orders[0], orders[1], orders[3]};
  // 非对称时间距离: 订单 ind 之差, 且 a 在 b 之后时额外加 0.5
  const auto distance = [](const Order* lhs, const Order* rhs) {
    const int diff = std::abs(lhs->ind - rhs->ind);
    return std::pair<double, double>{0.0,
                                     static_cast<double>(diff) + (lhs->ind > rhs->ind ? 0.5 : 0.0)};
  };

  int anchor_nearest = 0;
  int seed_nearest = 0;
  int without_anchor_seed_nearest = 0;
  int without_anchor_anchor_nearest = 0;
  for (int trial = 0; trial < 200; ++trial) {
    const auto seed = static_cast<unsigned int>(trial);
    RandomUtils anchored_random(seed);
    const auto with_anchor = select_related_removal_order_indices(
        candidates, std::vector<int>{0}, std::vector<const Order*>{orders[4]}, distance, 2, 0.0,
        1.0, 3.0, anchored_random);
    ASSERT_EQ(with_anchor.size(), 2U);
    EXPECT_EQ(with_anchor[0], 0);
    // 候选 2 是 O3, 离锚点 O4 最近
    if (with_anchor[1] == 2) {
      ++anchor_nearest;
    }
    if (with_anchor[1] == 1) {
      ++seed_nearest;
    }

    RandomUtils plain_random(seed);
    const auto without_anchor = select_related_removal_order_indices(
        candidates, std::vector<int>{0}, {}, distance, 2, 0.0, 1.0, 3.0, plain_random);
    ASSERT_EQ(without_anchor.size(), 2U);
    // 没有锚点时, 候选 1(O1) 离种子 O0 最近
    if (without_anchor[1] == 1) {
      ++without_anchor_seed_nearest;
    }
    if (without_anchor[1] == 2) {
      ++without_anchor_anchor_nearest;
    }
  }
  // 无锚点时种子方向占优; 有锚点时锚点方向占优
  EXPECT_GT(without_anchor_seed_nearest, without_anchor_anchor_nearest);
  EXPECT_GT(anchor_nearest, seed_nearest);
}
