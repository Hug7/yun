/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../algorithm/algo_alns_repair_fixture.h"
#include "bdm_dist_matrix.h"
#include "bdm_location.h"
#include "pdm_activity.h"
#include "pdm_load_pd_pdp.h"
#include "pdm_node.h"
#include "prob_pattern_append_order_test_helper.h"
#include "prob_pattern_pd_pdp.h"

namespace {

using pattern_test::AppendOrderScenario;
using pattern_test::NodeExpectation;

void append_node(Load* load, Node::UPtr node) {
  NodeOps::attach_chain_after(load->last_node->prev, std::move(node));
}

void append_pair_nodes(Load* load, const Order* order) {
  auto [pick_activity, drop_activity] = ActivityFactory::create_pair_activity(order);
  append_node(load, NodeFactory::create_pick_node(order, std::move(pick_activity)));
  append_node(load, NodeFactory::create_drop_node(order, std::move(drop_activity)));
}

void append_grouped_nodes(Load* load, const Order* first, const Order* second) {
  auto [first_pick, first_drop] = ActivityFactory::create_pair_activity(first);
  auto [second_pick, second_drop] = ActivityFactory::create_pair_activity(second);
  append_node(load, NodeFactory::create_pick_node(first, std::move(first_pick)));
  append_node(load, NodeFactory::create_pick_node(second, std::move(second_pick)));
  append_node(load, NodeFactory::create_drop_node(first, std::move(first_drop)));
  append_node(load, NodeFactory::create_drop_node(second, std::move(second_drop)));
}

}  // namespace

TEST(PatternPDPTest, FactoryCreatesPatternPdpAndLoadPdp) {
  AlnsRepairFixture fixture(PickDropPatternType::kPdp);

  PatternPDP* pattern = dynamic_cast<PatternPDP*>(fixture.problem()->pd_pattern.get());
  ASSERT_NE(pattern, nullptr);
  auto load = pattern->create_load(fixture.load_context());
  EXPECT_NE(dynamic_cast<LoadPDP*>(load.get()), nullptr);
}

TEST(PatternPDPTest, AppendToEmptyLoadCreatesPickThenDropNode) {
  AppendOrderScenario scenario;
  PatternPDP pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));

  scenario.expect_route(load.get(),
                        {
                            {ActivityType::kPick, scenario.loc(0), {0}},
                            {ActivityType::kDrop, scenario.loc(2), {0}},
                        },
                        true);
}

TEST(PatternPDPTest, AppendUsesPolicyForPickLocation) {
  {
    AppendOrderScenario scenario;
    scenario.set_policy(LoadUnloadPolicyType::kFifo);
    PatternPDP pattern(scenario.parameter());
    auto load = scenario.create_load(pattern);
    scenario.set_sites(0, 0, 2);
    scenario.set_sites(1, 1, 3);
    scenario.set_sites(2, 2, 3);
    scenario.set_sites(3, 2, 4);
    scenario.set_sites(4, 0, 4);

    for (int i = 0; i < 5; ++i) {
      ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(i))) << "order " << i;
    }

    scenario.expect_route(load.get(),
                          {
                              {ActivityType::kPick, scenario.loc(0), {0}},
                              {ActivityType::kPick, scenario.loc(1), {1}},
                              {ActivityType::kPick, scenario.loc(2), {2, 3}},
                              {ActivityType::kPick, scenario.loc(0), {4}},
                              {ActivityType::kDrop, scenario.loc(2), {0}},
                              {ActivityType::kDrop, scenario.loc(3), {1, 2}},
                              {ActivityType::kDrop, scenario.loc(4), {3, 4}},
                          },
                          true);
  }
  for (const LoadUnloadPolicyType policy :
       {LoadUnloadPolicyType::kFilo, LoadUnloadPolicyType::kNone}) {
    SCOPED_TRACE(static_cast<int>(policy));
    AppendOrderScenario scenario;
    scenario.set_policy(policy);
    PatternPDP pattern(scenario.parameter());
    auto load = scenario.create_load(pattern);
    scenario.set_sites(0, 0, 2);
    scenario.set_sites(1, 1, 3);
    scenario.set_sites(2, 1, 3);
    scenario.set_sites(3, 0, 4);
    scenario.set_sites(4, 0, 4);

    for (int i = 0; i < 5; ++i) {
      ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(i))) << "order " << i;
    }

    scenario.expect_route(load.get(),
                          {
                              {ActivityType::kPick, scenario.loc(0), {3, 4}},
                              {ActivityType::kPick, scenario.loc(1), {1, 2}},
                              {ActivityType::kPick, scenario.loc(0), {0}},
                              {ActivityType::kDrop, scenario.loc(2), {0}},
                              {ActivityType::kDrop, scenario.loc(3), {1, 2}},
                              {ActivityType::kDrop, scenario.loc(4), {3, 4}},
                          },
                          true);
  }
}

TEST(PatternPDPTest, FindLastPickNodeScansInterleavedChain) {
  AppendOrderScenario scenario;
  PatternPDP pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  append_pair_nodes(load.get(), scenario.order(0));
  append_pair_nodes(load.get(), scenario.order(1));
  const std::vector<const Node*> nodes = AppendOrderScenario::active_nodes(load.get());
  ASSERT_EQ(nodes.size(), 4u);

  EXPECT_EQ(pattern.find_load_last_pick_node(load.get()), nodes[2]);
}

TEST(PatternPDPTest, EnumerateReturnsAllChainGapPairsInOrder) {
  AppendOrderScenario scenario;
  PatternPDP pattern(scenario.parameter());
  auto two_node_load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(two_node_load.get(), scenario.order(0)));
  const Segment segment({scenario.order(1)});

  EXPECT_EQ(pattern.enumerate_insert_slots(two_node_load.get(), &segment),
            (std::vector<InsertSlot>{{0, 2}, {0, 1}, {0, 0}, {1, 2}, {1, 1}, {2, 2}}));

  auto interleaved_load = scenario.create_load(pattern);
  scenario.set_sites(1, 1, 3);
  append_pair_nodes(interleaved_load.get(), scenario.order(0));
  append_pair_nodes(interleaved_load.get(), scenario.order(1));
  EXPECT_EQ(pattern.enumerate_insert_slots(interleaved_load.get(), &segment),
            (std::vector<InsertSlot>{{0, 4},
                                     {0, 3},
                                     {0, 2},
                                     {0, 1},
                                     {0, 0},
                                     {1, 4},
                                     {1, 3},
                                     {1, 2},
                                     {1, 1},
                                     {2, 4},
                                     {2, 3},
                                     {2, 2},
                                     {3, 4},
                                     {3, 3},
                                     {4, 4}}));
}

TEST(PatternPDPTest, InsertEveryEnumeratedSlotReturnsPairedActivitiesAndRollsBack) {
  AppendOrderScenario scenario;
  PatternPDP pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 4, 5);
  append_pair_nodes(load.get(), scenario.order(0));
  append_pair_nodes(load.get(), scenario.order(1));
  const Segment segment({scenario.order(2)});
  const std::vector<NodeExpectation> before = scenario.snapshot(load.get());
  const std::vector<InsertSlot> slots = pattern.enumerate_insert_slots(load.get(), &segment);
  ASSERT_EQ(slots.size(), 15u);

  for (const InsertSlot& slot : slots) {
    SCOPED_TRACE(slot.pick_gap);
    SCOPED_TRACE(slot.drop_gap);
    Load::UPtr copy = pattern.deep_copy_load(load.get());
    const std::vector<Activity*> inserted = pattern.insert_segment_at(copy.get(), &segment, slot);
    ASSERT_EQ(inserted.size(), 2u);
    EXPECT_EQ(inserted[0]->order, scenario.order(2));
    EXPECT_EQ(inserted[0]->activity_type, ActivityType::kPick);
    EXPECT_EQ(inserted[1]->order, scenario.order(2));
    EXPECT_EQ(inserted[1]->activity_type, ActivityType::kDrop);
    for (const Activity* activity : inserted) {
      EXPECT_NE(activity->owner_node, nullptr);
    }
    scenario.expect_invariants(copy.get(), true);
    copy->remove_activities(inserted);
    EXPECT_EQ(scenario.snapshot(copy.get()), before);
  }
}

TEST(PatternPDPTest, InsertAtSharedGapFollowsMergedSuccessorPickNode) {
  AppendOrderScenario scenario;
  PatternPDP pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 1, 4);
  append_pair_nodes(load.get(), scenario.order(0));
  append_pair_nodes(load.get(), scenario.order(1));
  const Segment segment({scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{2, 2});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(),
                        {
                            {ActivityType::kPick, scenario.loc(0), {0}},
                            {ActivityType::kDrop, scenario.loc(2), {0}},
                            {ActivityType::kPick, scenario.loc(1), {1, 2}},
                            {ActivityType::kDrop, scenario.loc(4), {2}},
                            {ActivityType::kDrop, scenario.loc(3), {1}},
                        },
                        true);
}

TEST(PatternPDPTest, InsertMultiOrderSegmentUsesPolicyPickOrder) {
  for (const LoadUnloadPolicyType policy :
       {LoadUnloadPolicyType::kFifo, LoadUnloadPolicyType::kFilo, LoadUnloadPolicyType::kNone}) {
    SCOPED_TRACE(static_cast<int>(policy));
    AppendOrderScenario scenario;
    scenario.set_policy(policy);
    PatternPDP pattern(scenario.parameter());
    auto load = scenario.create_load(pattern);
    scenario.set_sites(0, 0, 2);
    scenario.set_sites(1, 1, 3);
    scenario.set_sites(2, 4, 5);
    ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
    const Segment segment({scenario.order(1), scenario.order(2)});

    const std::vector<Activity*> inserted =
        pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 1});

    ASSERT_EQ(inserted.size(), 4u);
    const bool fifo = policy == LoadUnloadPolicyType::kFifo;
    const std::vector<NodeExpectation> expected = {
        {ActivityType::kPick, scenario.loc(0), {0}},
        {ActivityType::kPick, fifo ? scenario.loc(1) : scenario.loc(4),
         fifo ? std::vector<int>{1} : std::vector<int>{2}},
        {ActivityType::kPick, fifo ? scenario.loc(4) : scenario.loc(1),
         fifo ? std::vector<int>{2} : std::vector<int>{1}},
        {ActivityType::kDrop, scenario.loc(3), {1}},
        {ActivityType::kDrop, scenario.loc(5), {2}},
        {ActivityType::kDrop, scenario.loc(2), {0}},
    };
    scenario.expect_route(load.get(), expected, true);
  }
}

TEST(PatternPDPTest, InsertMultiOrderSegmentKeepsPicksBeforeDropsAtDistinctGap) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternPDP pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 0, 4);
  scenario.set_sites(3, 1, 5);
  append_grouped_nodes(load.get(), scenario.order(0), scenario.order(1));
  const Segment segment({scenario.order(2), scenario.order(3)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{0, 1});

  ASSERT_EQ(inserted.size(), 4u);
  scenario.expect_route(load.get(),
                        {
                            {ActivityType::kPick, scenario.loc(0), {0, 2}},
                            {ActivityType::kPick, scenario.loc(1), {1, 3}},
                            {ActivityType::kDrop, scenario.loc(4), {2}},
                            {ActivityType::kDrop, scenario.loc(5), {3}},
                            {ActivityType::kDrop, scenario.loc(2), {0}},
                            {ActivityType::kDrop, scenario.loc(3), {1}},
                        },
                        true);
}

TEST(PatternPDPTest, InsertInvalidSlotReturnsEmptyWithoutChangingRoute) {
  AppendOrderScenario scenario;
  PatternPDP pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 4, 5);
  append_pair_nodes(load.get(), scenario.order(0));
  append_pair_nodes(load.get(), scenario.order(1));
  const Segment segment({scenario.order(2)});
  const std::vector<NodeExpectation> before = scenario.snapshot(load.get());

  for (const InsertSlot& slot : {InsertSlot{-1, 0}, InsertSlot{0, 5}, InsertSlot{2, 1}}) {
    SCOPED_TRACE(slot.pick_gap);
    SCOPED_TRACE(slot.drop_gap);
    EXPECT_TRUE(pattern.insert_segment_at(load.get(), &segment, slot).empty());
    EXPECT_EQ(scenario.snapshot(load.get()), before);
  }
}

TEST(PatternPDPTest, InsertThrowsOnEmptyLoadOrEmptySegment) {
  AppendOrderScenario scenario;
  PatternPDP pattern(scenario.parameter());
  const Segment segment({scenario.order(0)});
  auto empty_load = scenario.create_load(pattern);

  try {
    (void)pattern.insert_segment_at(empty_load.get(), &segment, InsertSlot{0, 0});
    FAIL() << "expected std::runtime_error for empty load";
  } catch (const std::runtime_error& error) {
    EXPECT_EQ(std::string(error.what()), "insert_segment_at: load must not be empty");
  }

  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  const std::vector<const Order*> no_orders;
  const Segment empty_segment(no_orders);
  try {
    (void)pattern.insert_segment_at(load.get(), &empty_segment, InsertSlot{0, 2});
    FAIL() << "expected std::runtime_error for empty segment";
  } catch (const std::runtime_error& error) {
    EXPECT_EQ(std::string(error.what()), "insert_segment_at: segment must not be empty");
  }
}

TEST(PatternPDPTest, EstimateUsesChainAnchorsAndSharedGapBridge) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternPDP pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  load->change_vehicle(scenario.vehicle());
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  append_pair_nodes(load.get(), scenario.order(0));
  append_pair_nodes(load.get(), scenario.order(1));
  scenario.set_sites(2, 4, 1);
  scenario.set_sites(3, 5, 3);
  const Segment segment({scenario.order(2), scenario.order(3)});
  const std::vector<const Node*> nodes = AppendOrderScenario::active_nodes(load.get());
  ASSERT_EQ(nodes.size(), 4u);
  const DistMatrix& dist_matrix = *load->vehicle->get_dist_matrix();
  const auto d = [&dist_matrix](const Location* from, const Location* to) {
    return dist_matrix.get_dist(from->ind, to->ind);
  };
  const std::int64_t shared_expected =
      d(nodes[1]->loc, scenario.loc(4)) + d(scenario.loc(3), nodes[2]->loc) -
      d(nodes[1]->loc, nodes[2]->loc) + d(scenario.loc(5), scenario.loc(1));
  const std::int64_t distinct_expected =
      d(nodes[0]->loc, scenario.loc(4)) + d(scenario.loc(5), nodes[1]->loc) -
      d(nodes[0]->loc, nodes[1]->loc) + d(nodes[2]->loc, scenario.loc(1)) +
      d(scenario.loc(3), nodes[3]->loc) - d(nodes[2]->loc, nodes[3]->loc);
  const std::vector<InsertSlot> slots{InsertSlot{2, 2}, InsertSlot{1, 3}};
  const std::vector<NodeExpectation> before = scenario.snapshot(load.get());

  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, slots);

  ASSERT_EQ(delta_dists.size(), slots.size());
  EXPECT_EQ(delta_dists[0], shared_expected);
  EXPECT_EQ(delta_dists[1], distinct_expected);
  EXPECT_EQ(scenario.snapshot(load.get()), before);
}

TEST(PatternPDPTest, EstimateEmptySlotsReturnsEmpty) {
  AppendOrderScenario scenario;
  PatternPDP pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  const Segment segment({scenario.order(1)});

  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, {});

  EXPECT_TRUE(delta_dists.empty());
}
