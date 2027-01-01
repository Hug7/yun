/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_common.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "algo_alns_ruin_fixture.h"
#include "algo_alns_ruin_random_removal_load.h"
#include "algo_alns_ruin_random_removal_order.h"
#include "algo_alns_ruin_random_segment_removal.h"
#include "algo_alns_ruin_worst_removal_order.h"
#include "c_random_utils.h"
#include "pdm_activity.h"
#include "pdm_load.h"
#include "pdm_solution.h"

using algo_alns_ruin_test::make_solution_with_loads;

namespace {

constexpr const char* kShawFields =
    "shaw_min_rate=0, shaw_max_rate=0, shaw_noise_exponent=3, "
    "shaw_spatial_weight=0.5, shaw_time_weight=0.5";

}  // namespace

TEST(ValidateRuinRateTest, AcceptsValidRange) {
  EXPECT_NO_THROW(validate_ruin_rate("RuinTest", 0.0, 1.0));
  EXPECT_NO_THROW(validate_ruin_rate("RuinTest", 0.2, 0.2));
}

TEST(ValidateRuinRateTest, RejectsOutOfRangeRate) {
  EXPECT_THROW(validate_ruin_rate("RuinTest", -0.1, 0.5), std::invalid_argument);
  EXPECT_THROW(validate_ruin_rate("RuinTest", 0.1, 1.1), std::invalid_argument);
  EXPECT_THROW(validate_ruin_rate("RuinTest", 0.5, 0.2), std::invalid_argument);
}

TEST(FormatRuinRateTest, PrintsSeedAndRates) {
  EXPECT_EQ(format_ruin_rate(7, 0.1, 0.4), "seed=7, min_rate=0.1, max_rate=0.4");
}

TEST(SampleRuinCountTest, FollowsRateRangeAndKeepsAtLeastOne) {
  RandomUtils random(37);
  EXPECT_EQ(sample_ruin_count(10, 0.5, 0.5, random), 5);
  EXPECT_EQ(sample_ruin_count(10, 0.0, 0.0, random), 1);
  EXPECT_EQ(sample_ruin_count(10, 1.0, 1.0, random), 10);
}

TEST(SampleRuinCountTest, SameSeedProducesSameCount) {
  RandomUtils random_a(37);
  RandomUtils random_b(37);
  for (int u = 0; u < 50; ++u) {
    EXPECT_EQ(sample_ruin_count(20, 0.1, 0.4, random_a), sample_ruin_count(20, 0.1, 0.4, random_b));
  }
}

TEST(RandomRankPositionTest, SingleCandidateAlwaysReturnsZero) {
  RandomUtils random(37);
  for (int u = 0; u < 20; ++u) {
    EXPECT_EQ(random_rank_position(1, 3.0, random), 0U);
  }
}

TEST(RandomRankPositionTest, PositionStaysInRange) {
  RandomUtils random(37);
  for (const std::size_t size : {1U, 2U, 5U, 9U}) {
    for (int u = 0; u < 500; ++u) {
      EXPECT_LT(random_rank_position(size, 3.0, random), size);
    }
  }
}

TEST(RandomRankPositionTest, SameSeedProducesSamePosition) {
  RandomUtils random_a(37);
  RandomUtils random_b(37);
  for (int u = 0; u < 50; ++u) {
    EXPECT_EQ(random_rank_position(9, 3.0, random_a), random_rank_position(9, 3.0, random_b));
  }
}

// ====== 移除结果按 load 归集, 订单的提卸动作成对追加 ======
TEST(RuinCommonTest, AppendRuinOrderGroupsPickAndDropPerLoad) {
  const AlnsRepairFixture fixture;
  auto solution = make_solution_with_loads(
      fixture, {{fixture.orders()[0], fixture.orders()[1]}, {fixture.orders()[2]}});
  const std::vector<Activity*> first_load_picks = solution->loads[0]->get_pick_activities();
  const std::vector<Activity*> second_load_picks = solution->loads[1]->get_pick_activities();
  ASSERT_EQ(first_load_picks.size(), 2U);
  ASSERT_EQ(second_load_picks.size(), 1U);

  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> result;
  append_ruin_order(result, 0, first_load_picks[0]);
  append_ruin_order(result, 1, second_load_picks[0]);
  append_ruin_order(result, 0, first_load_picks[1]);

  ASSERT_EQ(result.size(), 2U);
  const auto& first_activities = result.at(0)->activities;
  ASSERT_EQ(first_activities.size(), 4U);
  EXPECT_EQ(first_activities[0], first_load_picks[0]);
  EXPECT_EQ(first_activities[1], first_load_picks[0]->related);
  EXPECT_EQ(first_activities[2], first_load_picks[1]);
  EXPECT_EQ(first_activities[3], first_load_picks[1]->related);

  const auto& second_activities = result.at(1)->activities;
  ASSERT_EQ(second_activities.size(), 2U);
  EXPECT_EQ(second_activities[0], second_load_picks[0]);
  EXPECT_EQ(second_activities[1], second_load_picks[0]->related);
}

// ====== 四个 ruin 算子的公共参数校验与格式化 ======
TEST(AlnsRuinOperatorValidationTest, RejectsOutOfRangeRate) {
  AlnsRuinRandomRemovalLoadParam load_param;
  load_param.max_rate = 1.1;
  EXPECT_THROW(AlnsRuinRandomRemovalLoad(nullptr, nullptr, load_param), std::invalid_argument);

  AlnsRuinRandomRemovalOrderParam order_param;
  order_param.min_rate = 0.5;
  order_param.max_rate = 0.2;
  EXPECT_THROW(AlnsRuinRandomRemovalOrder(nullptr, nullptr, order_param), std::invalid_argument);

  AlnsRuinWorstRemovalOrderParam worst_param;
  worst_param.min_rate = -0.1;
  EXPECT_THROW(AlnsRuinWorstRemovalOrder(nullptr, nullptr, worst_param), std::invalid_argument);

  AlnsRuinRandomSegmentRemovalParam segment_param;
  segment_param.max_rate = 1.1;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, nullptr, segment_param),
               std::invalid_argument);
}

TEST(AlnsRuinOperatorFormatTest, LoadAndOrderShareRateFields) {
  const AlnsRuinRandomRemovalLoadParam load_param{
      .seed = 7, .min_rate = 0.2, .max_rate = 0.5, .shaw = {}};
  const AlnsRuinRandomRemovalLoad load_operator(nullptr, nullptr, load_param);
  EXPECT_EQ(load_operator.format_parameters(),
            std::string("seed=7, min_rate=0.2, max_rate=0.5, ") + kShawFields);

  const AlnsRuinRandomRemovalOrderParam order_param{
      .seed = 7, .min_rate = 0.2, .max_rate = 0.5, .shaw = {}};
  const AlnsRuinRandomRemovalOrder order_operator(nullptr, nullptr, order_param);
  EXPECT_EQ(order_operator.format_parameters(),
            std::string("seed=7, min_rate=0.2, max_rate=0.5, ") + kShawFields);
}

TEST(AlnsRuinOperatorFormatTest, WorstAndSegmentAppendOwnFields) {
  const AlnsRuinWorstRemovalOrderParam worst_param{
      .seed = 7, .min_rate = 0.2, .max_rate = 0.5, .noise_exponent = 3.0, .shaw = {}};
  const AlnsRuinWorstRemovalOrder worst_operator(nullptr, nullptr, worst_param);
  EXPECT_EQ(worst_operator.format_parameters(),
            std::string("seed=7, min_rate=0.2, max_rate=0.5, noise_exponent=3, ") + kShawFields);

  const AlnsRuinRandomSegmentRemovalParam segment_param{
      .seed = 7, .min_rate = 0.2, .max_rate = 0.5, .max_ruin_load_count = 3, .shaw = {}};
  const AlnsRuinRandomSegmentRemoval segment_operator(nullptr, nullptr, segment_param);
  EXPECT_EQ(
      segment_operator.format_parameters(),
      std::string("seed=7, min_rate=0.2, max_rate=0.5, max_ruin_load_count=3, ") + kShawFields);
}
