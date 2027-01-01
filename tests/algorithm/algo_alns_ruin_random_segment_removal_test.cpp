/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_random_segment_removal.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "algo_alns_ruin_fixture.h"
#include "pdm_activity.h"
#include "pdm_node.h"
#include "pdm_solution.h"

namespace {

/**
 * @brief 记录每个起点出现过的最大片段长度
 */
std::vector<int> sample_max_length_by_start(const int node_count, const int sample_count,
                                            const unsigned int seed) {
  RandomUtils random(seed);
  std::vector<int> max_length(node_count, 0);
  for (int u = 0; u < sample_count; ++u) {
    const RuinNodeSpan span = select_ruin_node_span(node_count, random);
    max_length[span.start] = std::max(max_length[span.start], span.length);
  }
  return max_length;
}

using RuinResult = std::unordered_map<int, AlnsRuinLoadActivity::UPtr>;

void expect_complete_order_pairs(const Solution& sol, const RuinResult& result) {
  std::vector<const Node*> valid_nodes;
  std::vector<const Activity*> valid_activities;
  for (const auto& load : sol.loads) {
    for (const Node* node = load->first_node->next.get(); node != load->last_node;
         node = node->next.get()) {
      valid_nodes.push_back(node);
      for (const Activity* activity = node->first.get(); activity != nullptr;
           activity = activity->next.get()) {
        valid_activities.push_back(activity);
      }
    }
  }

  for (const auto& [load_ind, ruin_activity] : result) {
    ASSERT_NE(ruin_activity, nullptr);
    ASSERT_GE(load_ind, 0);
    ASSERT_LT(load_ind, static_cast<int>(sol.loads.size()));
    const std::vector<Activity*>& activities = ruin_activity->activities;
    ASSERT_EQ(activities.size() % 2, 0u);
    std::unordered_map<int, std::pair<int, int>> order_counts;
    for (const Activity* activity : activities) {
      ASSERT_NE(activity, nullptr);
      ASSERT_NE(activity->order, nullptr);
      ASSERT_NE(activity->related, nullptr);
      EXPECT_EQ(activity->related->order, activity->order);
      EXPECT_EQ(activity->related->related, activity);
      EXPECT_NE(activity->related->activity_type, activity->activity_type);
      EXPECT_NE(std::find(valid_nodes.begin(), valid_nodes.end(), activity->owner_node),
                valid_nodes.end());
      EXPECT_NE(std::find(valid_activities.begin(), valid_activities.end(), activity),
                valid_activities.end());
      EXPECT_NE(std::find(valid_activities.begin(), valid_activities.end(), activity->related),
                valid_activities.end());
      auto& counts = order_counts[activity->order->ind];
      if (activity->activity_type == ActivityType::kPick) {
        ++counts.first;
      } else if (activity->activity_type == ActivityType::kDrop) {
        ++counts.second;
      } else {
        ADD_FAILURE() << "unexpected activity type " << static_cast<int>(activity->activity_type);
      }
    }
    for (const auto& [order_ind, counts] : order_counts) {
      EXPECT_EQ(counts.first, 1) << "order " << order_ind;
      EXPECT_EQ(counts.second, 1) << "order " << order_ind;
    }
  }
}

}  // namespace

TEST(SelectRuinNodeSpanTest, SingleNodeSideIsAlwaysTheWholeSide) {
  RandomUtils random(37);
  for (int u = 0; u < 20; ++u) {
    const RuinNodeSpan span = select_ruin_node_span(1, random);
    EXPECT_EQ(span.start, 0);
    EXPECT_EQ(span.length, 1);
  }
}

TEST(SelectRuinNodeSpanTest, SameSeedProducesSameResult) {
  RandomUtils random_a(37);
  RandomUtils random_b(37);
  for (int u = 0; u < 50; ++u) {
    const RuinNodeSpan span_a = select_ruin_node_span(9, random_a);
    const RuinNodeSpan span_b = select_ruin_node_span(9, random_b);
    EXPECT_EQ(span_a.start, span_b.start);
    EXPECT_EQ(span_a.length, span_b.length);
  }
}

TEST(SelectRuinNodeSpanTest, SpanStaysWithinNodeRange) {
  RandomUtils random(37);
  for (const int node_count : {1, 2, 5, 9}) {
    for (int u = 0; u < 500; ++u) {
      const RuinNodeSpan span = select_ruin_node_span(node_count, random);
      EXPECT_GE(span.start, 0);
      EXPECT_LT(span.start, node_count);
      EXPECT_GE(span.length, 1);
      EXPECT_LE(span.length, node_count - span.start);
    }
  }
}

TEST(SelectRuinNodeSpanTest, EveryStartAndMaxLengthIsReachable) {
  constexpr int node_count = 5;
  const std::vector<int> max_length = sample_max_length_by_start(node_count, 2000, 37);

  // 起点覆盖 [0, node_count-1], 每个起点的长度上界都能取到 node_count-start
  for (int start = 0; start < node_count; ++start) {
    EXPECT_EQ(max_length[start], node_count - start) << "start=" << start;
  }
}

TEST(AlnsRuinRandomSegmentRemovalTest, ConstructorRejectsInvalidParameters) {
  AlnsRuinRandomSegmentRemovalParam parameter;
  parameter.min_rate = -0.1;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, nullptr, parameter), std::invalid_argument);

  parameter = AlnsRuinRandomSegmentRemovalParam{};
  parameter.max_rate = 1.1;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, nullptr, parameter), std::invalid_argument);

  parameter = AlnsRuinRandomSegmentRemovalParam{};
  parameter.min_rate = 0.5;
  parameter.max_rate = 0.2;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, nullptr, parameter), std::invalid_argument);

  parameter = AlnsRuinRandomSegmentRemovalParam{};
  parameter.max_ruin_load_count = 0;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, nullptr, parameter), std::invalid_argument);
}

TEST(AlnsRuinRandomSegmentRemovalTest, FormatParametersContainsAllFields) {
  const AlnsRuinRandomSegmentRemovalParam parameter{
      .seed = 7, .min_rate = 0.2, .max_rate = 0.4, .max_ruin_load_count = 3, .shaw = {}};
  const AlnsRuinRandomSegmentRemoval operator_instance(nullptr, nullptr, parameter);

  EXPECT_EQ(operator_instance.format_parameters(),
            "seed=7, min_rate=0.2, max_rate=0.4, "
            "max_ruin_load_count=3, shaw_min_rate=0, "
            "shaw_max_rate=0, shaw_noise_exponent=3, "
            "shaw_spatial_weight=0.5, "
            "shaw_time_weight=0.5");
}

TEST(AlnsRuinRandomSegmentRemovalTest, PdpRandomSegmentRemovalCanSelectNonPrefixPickNode) {
  AlnsRepairFixture fixture(PickDropPatternType::kPdp, LoadUnloadPolicyType::kNone);
  std::unique_ptr<Solution> sol = algo_alns_ruin_test::make_pdp_interleaved_solution(fixture);
  AlnsRuinRandomSegmentRemovalParam parameter;
  parameter.min_rate = 1.0;
  parameter.max_rate = 1.0;
  parameter.max_ruin_load_count = 1;

  bool selected_o2 = false;
  for (int seed = 0; seed < 100; ++seed) {
    SCOPED_TRACE(seed);
    parameter.seed = seed;
    AlnsRuinRandomSegmentRemoval op(nullptr, nullptr, parameter);
    const auto result = op.execute(sol.get());
    expect_complete_order_pairs(*sol, result);
    EXPECT_GT(algo_alns_ruin_test::total_order_count(result), 0);
    const std::vector<int> selected = algo_alns_ruin_test::selected_order_inds(result);
    selected_o2 |= std::find(selected.begin(), selected.end(), 2) != selected.end();
  }
  EXPECT_TRUE(selected_o2);
}

TEST(AlnsRuinRandomSegmentRemovalTest, PdpRandomSegmentRemovalRemovesCompleteOrderPairs) {
  AlnsRepairFixture fixture(PickDropPatternType::kPdp, LoadUnloadPolicyType::kNone);
  std::unique_ptr<Solution> sol = algo_alns_ruin_test::make_pdp_interleaved_solution(fixture);
  AlnsRuinRandomSegmentRemovalParam parameter;
  parameter.min_rate = 0.5;
  parameter.max_rate = 0.5;
  parameter.max_ruin_load_count = 1;

  for (int seed = 0; seed < 20; ++seed) {
    SCOPED_TRACE(seed);
    parameter.seed = seed;
    AlnsRuinRandomSegmentRemoval op(nullptr, nullptr, parameter);
    const auto result = op.execute(sol.get());
    EXPECT_FALSE(result.empty());
    expect_complete_order_pairs(*sol, result);
  }
}
