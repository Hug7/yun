/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_random_segment_removal.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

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
  parameter.select_order_min_rate = -0.1;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, parameter), std::invalid_argument);

  parameter = AlnsRuinRandomSegmentRemovalParam{};
  parameter.select_order_max_rate = 1.1;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, parameter), std::invalid_argument);

  parameter = AlnsRuinRandomSegmentRemovalParam{};
  parameter.select_order_min_rate = 0.5;
  parameter.select_order_max_rate = 0.2;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, parameter), std::invalid_argument);

  parameter = AlnsRuinRandomSegmentRemovalParam{};
  parameter.max_ruin_load_count = 0;
  EXPECT_THROW(AlnsRuinRandomSegmentRemoval(nullptr, parameter), std::invalid_argument);
}

TEST(AlnsRuinRandomSegmentRemovalTest, FormatParametersContainsAllFields) {
  const AlnsRuinRandomSegmentRemovalParam parameter{.segment_random_seed = 7,
                                                    .select_order_min_rate = 0.2,
                                                    .select_order_max_rate = 0.4,
                                                    .max_ruin_load_count = 3};
  const AlnsRuinRandomSegmentRemoval operator_instance(nullptr, parameter);

  EXPECT_EQ(operator_instance.format_parameters(),
            "segment_random_seed=7, select_order_min_rate=0.2, select_order_max_rate=0.4, "
            "max_ruin_load_count=3");
}
