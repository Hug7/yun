/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_related_load_removal.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "algo_alns_ruin_related_order.h"
#include "pdm_activity.h"
#include "pdm_resource.h"

namespace {

/**
 * @brief 用对称距离矩阵构造 order_distance
 * @details 矩阵按局部下标索引, 需覆盖 `[0, order_count)` 的任意两两组合; 按值捕获以持有矩阵生命周期
 */
ShawOrderDistanceFunc make_distance_func(std::vector<std::vector<double>> spatial_dists,
                                         std::vector<std::vector<double>> time_dists) {
  return [spatial_dists = std::move(spatial_dists), time_dists = std::move(time_dists)](
             const int lhs, const int rhs) {
    return std::pair<double, double>{
        spatial_dists[static_cast<std::size_t>(lhs)][static_cast<std::size_t>(rhs)],
        time_dists[static_cast<std::size_t>(lhs)][static_cast<std::size_t>(rhs)]};
  };
}

/**
 * @brief 构造 N×N 矩阵
 */
std::vector<std::vector<double>> make_matrix(const int n, const double value) {
  return std::vector<std::vector<double>>(static_cast<std::size_t>(n),
                                          std::vector<double>(static_cast<std::size_t>(n), value));
}

/**
 * @brief 按「到已选集合的最小距离」贪心选下一个, 同距离取最小下标
 * @details 贪心指数极大时选择退化为该确定性贪心
 */
std::vector<int> greedy_nearest_sequence(const int order_count,
                                         const std::vector<std::vector<double>>& dists,
                                         const std::vector<int>& seed_indices, const int count) {
  std::vector<int> sequence{seed_indices};
  std::vector<bool> removed(static_cast<std::size_t>(order_count), false);
  for (const int seed_order : seed_indices) {
    removed[static_cast<std::size_t>(seed_order)] = true;
  }
  while (static_cast<int>(sequence.size()) < count &&
         static_cast<int>(sequence.size()) < order_count) {
    int best_order = -1;
    double best_dist = std::numeric_limits<double>::infinity();
    for (int order = 0; order < order_count; ++order) {
      if (removed[static_cast<std::size_t>(order)]) {
        continue;
      }
      double cur_dist = std::numeric_limits<double>::infinity();
      for (const int selected_order : sequence) {
        cur_dist = std::min(
            cur_dist,
            dists[static_cast<std::size_t>(order)][static_cast<std::size_t>(selected_order)]);
      }
      if (cur_dist < best_dist) {
        best_dist = cur_dist;
        best_order = order;
      }
    }
    sequence.push_back(best_order);
    removed[static_cast<std::size_t>(best_order)] = true;
  }
  return sequence;
}

/**
 * @brief 按下标差构造空间距离矩阵, 时间距离全部相等
 */
std::vector<std::vector<double>> make_index_distance_matrix(const int n) {
  std::vector<std::vector<double>> dists = make_matrix(n, 0.0);
  for (int lhs = 0; lhs < n; ++lhs) {
    for (int rhs = 0; rhs < n; ++rhs) {
      dists[static_cast<std::size_t>(lhs)][static_cast<std::size_t>(rhs)] = std::abs(lhs - rhs);
    }
  }
  return dists;
}

/**
 * @brief 用真实 Problem 层数据构造解, 每个元素是一条 load 的订单列表
 */
std::unique_ptr<Solution> make_solution_with_loads(
    const AlnsRepairFixture& fixture, const std::vector<std::vector<const Order*>>& load_orders) {
  auto solution = std::make_unique<Solution>();
  solution->vehicle_resource =
      ResourceFactory::create_vehicle_resource(fixture.scenario()->carrier_manager);
  for (const std::vector<const Order*>& orders : load_orders) {
    Load* load = fixture.load_editor()->build(orders, *solution->vehicle_resource);
    if (load == nullptr) {
      throw std::runtime_error("initial load build returned nullptr");
    }
    if (load->is_infeasible()) {
      delete load;
      throw std::runtime_error("initial load build is infeasible");
    }
    solution->add_load(load, orders);
  }
  return solution;
}

/**
 * @brief 把 execute() 的结果整理成 (load 下标, 该 load 被移除订单的 ind) 列表
 * @details 只保留 order ind, 便于比较两次执行是否选中同一批订单
 */
std::vector<std::pair<int, std::vector<int>>> summarize_selection(
    const std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) {
  std::vector<std::pair<int, std::vector<int>>> summary;
  summary.reserve(result.size());
  for (const auto& [load_ind, ruin_activity] : result) {
    std::vector<int> order_inds;
    for (const Activity* activity : ruin_activity->activities) {
      // 每个订单成对出现, 只取提货动作的订单
      if (activity->order != nullptr && activity->activity_type == ActivityType::PICK) {
        order_inds.push_back(activity->order->ind);
      }
    }
    std::ranges::sort(order_inds);
    summary.emplace_back(load_ind, order_inds);
  }
  std::ranges::sort(summary,
                    [](const auto& lhs, const auto& rhs) { return lhs.first < rhs.first; });
  return summary;
}

}  // namespace

// ===== min_max_normalize =====
TEST(RelatedLoadMinMaxNormalizeTest, MapsMinAndMaxToUnitInterval) {
  const std::vector<double> values{0.0, 5.0, 10.0};

  const std::vector<double> result = min_max_normalize(values);
  ASSERT_EQ(result.size(), 3U);
  EXPECT_DOUBLE_EQ(result[0], 0.0);
  EXPECT_DOUBLE_EQ(result[1], 0.5);
  EXPECT_DOUBLE_EQ(result[2], 1.0);
}

TEST(RelatedLoadMinMaxNormalizeTest, InfiniteValuesMapToOne) {
  const std::vector<double> values{1.0, std::numeric_limits<double>::infinity(), 3.0};

  const std::vector<double> result = min_max_normalize(values);
  ASSERT_EQ(result.size(), 3U);
  EXPECT_DOUBLE_EQ(result[0], 0.0);
  EXPECT_DOUBLE_EQ(result[1], 1.0);
  EXPECT_DOUBLE_EQ(result[2], 1.0);
}

TEST(RelatedLoadMinMaxNormalizeTest, AllInfiniteValuesReturnOne) {
  const std::vector<double> values{std::numeric_limits<double>::infinity(),
                                   std::numeric_limits<double>::infinity()};

  const std::vector<double> result = min_max_normalize(values);
  ASSERT_EQ(result.size(), 2U);
  EXPECT_DOUBLE_EQ(result[0], 1.0);
  EXPECT_DOUBLE_EQ(result[1], 1.0);
}

TEST(RelatedLoadMinMaxNormalizeTest, AllEqualFiniteValuesReturnZero) {
  const std::vector<double> values{2.0, 2.0, 2.0};

  const std::vector<double> result = min_max_normalize(values);
  ASSERT_EQ(result.size(), 3U);
  EXPECT_DOUBLE_EQ(result[0], 0.0);
  EXPECT_DOUBLE_EQ(result[1], 0.0);
  EXPECT_DOUBLE_EQ(result[2], 0.0);
}

// ===== select_related_removal_order_indices =====
TEST(SelectRelatedRemovalOrderIndicesTest, ZeroCountReturnsEmpty) {
  RandomUtils random(37);
  const ShawOrderDistanceFunc order_distance =
      make_distance_func(make_matrix(3, 1.0), make_matrix(3, 0.0));

  EXPECT_TRUE(select_related_removal_order_indices(3, order_distance, {0}, 0, 0.5, 0.5, 3.0, random)
                  .empty());
}

TEST(SelectRelatedRemovalOrderIndicesTest, ZeroOrderCountReturnsEmpty) {
  RandomUtils random(37);
  const ShawOrderDistanceFunc order_distance =
      make_distance_func(make_matrix(0, 1.0), make_matrix(0, 0.0));

  EXPECT_TRUE(select_related_removal_order_indices(0, order_distance, {}, 3, 0.5, 0.5, 3.0, random)
                  .empty());
}

TEST(SelectRelatedRemovalOrderIndicesTest, EmptySeedsReturnsEmpty) {
  RandomUtils random(37);
  const ShawOrderDistanceFunc order_distance =
      make_distance_func(make_matrix(3, 1.0), make_matrix(3, 0.0));

  EXPECT_TRUE(select_related_removal_order_indices(3, order_distance, {}, 3, 0.5, 0.5, 3.0, random)
                  .empty());
}

TEST(SelectRelatedRemovalOrderIndicesTest, LowCountKeepsAllSeedsInGivenOrder) {
  constexpr int kOrderCount = 5;
  const std::vector<int> seed_indices{3, 0};
  RandomUtils random(37);
  const ShawOrderDistanceFunc order_distance =
      make_distance_func(make_index_distance_matrix(kOrderCount), make_matrix(kOrderCount, 0.0));

  const std::vector<int> selected = select_related_removal_order_indices(
      kOrderCount, order_distance, seed_indices, 1, 0.5, 0.5, 3.0, random);

  EXPECT_EQ(selected, seed_indices);
}

TEST(SelectRelatedRemovalOrderIndicesTest, SeedsComeFirstThenExpandedOrders) {
  constexpr int kOrderCount = 6;
  constexpr int kSelectCount = 4;
  const std::vector<int> seed_indices{2, 5};
  const std::vector<std::vector<double>> spatial_dists = make_index_distance_matrix(kOrderCount);
  RandomUtils random(37);
  const ShawOrderDistanceFunc order_distance =
      make_distance_func(spatial_dists, make_matrix(kOrderCount, 0.0));

  const std::vector<int> selected = select_related_removal_order_indices(
      kOrderCount, order_distance, seed_indices, kSelectCount, 0.5, 0.5, 1.0e6, random);
  const std::vector<int> expected =
      greedy_nearest_sequence(kOrderCount, spatial_dists, seed_indices, kSelectCount);

  EXPECT_EQ(selected, expected);
  ASSERT_GE(selected.size(), seed_indices.size());
  EXPECT_EQ(std::vector<int>(selected.begin(), selected.begin() + 2), seed_indices);
}

TEST(SelectRelatedRemovalOrderIndicesTest, DistanceIsMinimumToAnySeed) {
  constexpr int kOrderCount = 5;
  // 空间距离取下标差, 时间距离相等: 订单 1、3 都离种子集合 {0, 4} 最近(距离 1)
  const std::vector<int> seed_indices{0, 4};
  const std::vector<std::vector<double>> spatial_dists = make_index_distance_matrix(kOrderCount);
  RandomUtils random(37);
  const ShawOrderDistanceFunc order_distance =
      make_distance_func(spatial_dists, make_matrix(kOrderCount, 0.0));

  const std::vector<int> selected = select_related_removal_order_indices(
      kOrderCount, order_distance, seed_indices, 4, 0.5, 0.5, 1.0e6, random);

  // 距离相同时按候选池下标升序取, 因此先 1 后 2(2 在选中 1 后距离变为 1)
  EXPECT_EQ(selected, (std::vector<int>{0, 4, 1, 2}));
}

TEST(SelectRelatedRemovalOrderIndicesTest, SameSeedProducesSameResult) {
  constexpr int kOrderCount = 5;
  const std::vector<std::vector<double>> spatial_dists = make_index_distance_matrix(kOrderCount);
  const ShawOrderDistanceFunc order_distance =
      make_distance_func(spatial_dists, make_matrix(kOrderCount, 0.0));

  RandomUtils random_a(37);
  RandomUtils random_b(37);
  EXPECT_EQ(select_related_removal_order_indices(kOrderCount, order_distance, {1, 3}, 4, 0.5, 0.5,
                                                 3.0, random_a),
            select_related_removal_order_indices(kOrderCount, order_distance, {1, 3}, 4, 0.5, 0.5,
                                                 3.0, random_b));
}

// ===== AlnsRuinRelatedLoadRemoval::execute =====
TEST(AlnsRuinRelatedLoadRemovalTest, SeedLoadWithMultipleOrdersIsRemovedEntirely) {
  AlnsRepairFixture fixture;
  // 唯一一条 load 装 3 单, 种子 load 只能是它
  const std::vector<std::vector<const Order*>> load_orders{
      {fixture.orders()[0], fixture.orders()[1], fixture.orders()[2]}};
  auto solution = make_solution_with_loads(fixture, load_orders);
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_load_random_seed = 37;
  AlnsRuinRelatedLoadRemoval op(nullptr, nullptr, parameter);

  const auto result = op.execute(solution.get());

  ASSERT_EQ(result.size(), 1U);
  ASSERT_TRUE(result.contains(0));
  EXPECT_TRUE(result.at(0)->activities.empty());
}

TEST(AlnsRuinRelatedLoadRemovalTest, SeedLoadIsWholeLoadAndOtherLoadsArePaired) {
  AlnsRepairFixture fixture;
  // load0 装 2 单, load1 装 1 单: 无论种子落到哪条 load, 扩展都只补 1 单
  const std::vector<std::vector<const Order*>> load_orders{
      {fixture.orders()[0], fixture.orders()[1]}, {fixture.orders()[2]}};
  auto solution = make_solution_with_loads(fixture, load_orders);
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_load_random_seed = 37;
  AlnsRuinRelatedLoadRemoval op(nullptr, nullptr, parameter);

  const auto result = op.execute(solution.get());

  // 种子 load 由随机源从 2 条非空 load 中抽取
  RandomUtils probe(37);
  const int seed_load_ind = probe.random_int(0, 1);
  ASSERT_EQ(result.size(), 2U);
  ASSERT_TRUE(result.contains(seed_load_ind));
  EXPECT_TRUE(result.at(seed_load_ind)->activities.empty());
  // 另一条 load 只被移除 1 单的提卸动作
  const int other_load_ind = 1 - seed_load_ind;
  ASSERT_TRUE(result.contains(other_load_ind));
  const auto& other_activities = result.at(other_load_ind)->activities;
  ASSERT_EQ(other_activities.size(), 2U);
  EXPECT_EQ(other_activities[0]->related, other_activities[1]);
  EXPECT_EQ(other_activities[1]->related, other_activities[0]);
  EXPECT_EQ(other_activities[0]->order, other_activities[1]->order);
}

TEST(AlnsRuinRelatedLoadRemovalTest, SameSeedProducesSameSelection) {
  AlnsRepairFixture fixture;
  const std::vector<std::vector<const Order*>> load_orders{
      {fixture.orders()[0], fixture.orders()[1]},
      {fixture.orders()[2], fixture.orders()[3]},
      {fixture.orders()[4]}};
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_load_random_seed = 37;
  auto solution_a = make_solution_with_loads(fixture, load_orders);
  auto solution_b = make_solution_with_loads(fixture, load_orders);
  AlnsRuinRelatedLoadRemoval op_a(nullptr, nullptr, parameter);
  AlnsRuinRelatedLoadRemoval op_b(nullptr, nullptr, parameter);

  EXPECT_EQ(summarize_selection(op_a.execute(solution_a.get())),
            summarize_selection(op_b.execute(solution_b.get())));
}

TEST(AlnsRuinRelatedLoadRemovalTest, EmptySolutionYieldsNothing) {
  AlnsRepairFixture fixture;
  auto solution = make_solution_with_loads(fixture, {});
  AlnsRuinRelatedLoadRemovalParam parameter;
  AlnsRuinRelatedLoadRemoval op(nullptr, nullptr, parameter);

  EXPECT_TRUE(op.execute(solution.get()).empty());
}

// ===== AlnsRuinRelatedLoadRemoval 参数与格式 =====
TEST(AlnsRuinRelatedLoadRemovalTest, CodeIsOperatorCodeName) {
  AlnsRuinRelatedLoadRemovalParam parameter;
  const AlnsRuinRelatedLoadRemoval op(nullptr, nullptr, parameter);

  EXPECT_EQ(op.code, "RuinRelatedLoadRemoval");
}

TEST(AlnsRuinRelatedLoadRemovalTest, FormatParametersReportsAllFields) {
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_load_random_seed = 11;
  parameter.select_order_extra_min_rate = 0.1;
  parameter.select_order_extra_max_rate = 0.2;
  parameter.select_order_noise_exponent = 2.0;
  parameter.select_order_spatial_weight = 0.4;
  parameter.select_order_time_weight = 0.6;
  const AlnsRuinRelatedLoadRemoval op(nullptr, nullptr, parameter);

  EXPECT_EQ(op.format_parameters(),
            "select_load_random_seed=11, select_order_extra_min_rate=0.1, "
            "select_order_extra_max_rate=0.2, select_order_noise_exponent=2, "
            "select_order_spatial_weight=0.4, select_order_time_weight=0.6");
}

TEST(AlnsRuinRelatedLoadRemovalTest, OutOfRangeExtraRateThrows) {
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_order_extra_min_rate = -0.1;
  EXPECT_THROW(AlnsRuinRelatedLoadRemoval(nullptr, nullptr, parameter), std::invalid_argument);

  parameter.select_order_extra_min_rate = 0.1;
  parameter.select_order_extra_max_rate = 1.1;
  EXPECT_THROW(AlnsRuinRelatedLoadRemoval(nullptr, nullptr, parameter), std::invalid_argument);
}

TEST(AlnsRuinRelatedLoadRemovalTest, MinRateExceedingMaxRateThrows) {
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_order_extra_min_rate = 0.3;
  parameter.select_order_extra_max_rate = 0.2;
  EXPECT_THROW(AlnsRuinRelatedLoadRemoval(nullptr, nullptr, parameter), std::invalid_argument);
}

TEST(AlnsRuinRelatedLoadRemovalTest, NoiseExponentBelowOneThrows) {
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_order_noise_exponent = 0.5;
  EXPECT_THROW(AlnsRuinRelatedLoadRemoval(nullptr, nullptr, parameter), std::invalid_argument);
}

TEST(AlnsRuinRelatedLoadRemovalTest, NegativeWeightsThrow) {
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_order_spatial_weight = -0.1;
  EXPECT_THROW(AlnsRuinRelatedLoadRemoval(nullptr, nullptr, parameter), std::invalid_argument);

  parameter.select_order_spatial_weight = 0.5;
  parameter.select_order_time_weight = -0.1;
  EXPECT_THROW(AlnsRuinRelatedLoadRemoval(nullptr, nullptr, parameter), std::invalid_argument);
}

TEST(AlnsRuinRelatedLoadRemovalTest, ZeroWeightsThrow) {
  AlnsRuinRelatedLoadRemovalParam parameter;
  parameter.select_order_spatial_weight = 0.0;
  parameter.select_order_time_weight = 0.0;
  EXPECT_THROW(AlnsRuinRelatedLoadRemoval(nullptr, nullptr, parameter), std::invalid_argument);
}
