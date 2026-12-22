/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <vector>

#include "prob_pattern_append_order_test_helper.h"
#include "prob_pattern_pd_mpsd.h"

namespace {

using pattern_test::AppendOrderScenario;
using pattern_test::NodeExpectation;

}  // namespace

TEST(PatternMPSDTest, AppendToEmptyLoadCreatesPickThenDropNode) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                    });
}

TEST(PatternMPSDTest, AppendSamePickAndDropLocationsAppendsToNodeTails) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 2);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 1}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 1}},
                                    });
}

TEST(PatternMPSDTest, AppendNewPickLocationAddsPickNodeAfterLastPickNode) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 2);
  scenario.set_sites(2, 1, 2);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(2)));

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 1}},
                                        {ActivityType::kPick, scenario.loc(1), {2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 1, 2}},
                                    });
}

TEST(PatternMPSDTest, AppendPickLocationOfEarlierNonLastPickCreatesNewPickNode) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 2);
  scenario.set_sites(2, 0, 2);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(2)));

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kPick, scenario.loc(0), {2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 1, 2}},
                                    });
}

TEST(PatternMPSDTest, AppendRejectsDifferentDropLocationWithoutChangingRoute) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  const std::vector<NodeExpectation> before = scenario.snapshot(load.get());

  scenario.set_sites(2, 2, 3);
  EXPECT_FALSE(pattern.append_order_to_load(load.get(), scenario.order(2)));

  EXPECT_EQ(scenario.snapshot(load.get()), before);
  scenario.expect_invariants(load.get());
}

TEST(PatternMPSDTest, EnumerateCoversEveryPickBoundaryBeforeUniqueDrop) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 2);
  scenario.set_sites(2, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(2)));
  scenario.set_sites(3, 2, 2);
  scenario.set_sites(4, 1, 2);
  const Segment segment({scenario.order(3), scenario.order(4)});

  EXPECT_EQ(pattern.enumerate_insert_slots(load.get(), &segment),
            (std::vector<InsertSlot>{{0, 0}, {1, 0}, {2, 0}, {3, 0}}));
}

TEST(PatternMPSDTest, EnumerateRejectsSegmentWithOrderAtDifferentDropLocation) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 2);
  scenario.set_sites(2, 2, 3);
  const Segment segment({scenario.order(1), scenario.order(2)});

  EXPECT_TRUE(pattern.enumerate_insert_slots(load.get(), &segment).empty());
}

TEST(PatternMPSDTest, EnumerateEmptySegmentReturnsNoSlots) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  const Segment segment({});

  EXPECT_TRUE(pattern.enumerate_insert_slots(load.get(), &segment).empty());
}

TEST(PatternMPSDTest, EnumerateEmptyLoadReturnsNoSlots) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  const Segment segment({scenario.order(0)});

  EXPECT_TRUE(pattern.enumerate_insert_slots(load.get(), &segment).empty());
}

TEST(PatternMPSDTest, EstimateUsesPickAnchorsAndSegmentPickEndpoints) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  load->change_vehicle(scenario.vehicle());
  scenario.set_sites(0, 0, 3);
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 4, 3);
  scenario.set_sites(3, 5, 3);
  scenario.set_dist(scenario.loc(0), scenario.loc(4), 100);
  scenario.set_dist(scenario.loc(1), scenario.loc(4), 300);
  const Segment segment({scenario.order(2), scenario.order(3)});
  const std::vector<InsertSlot> slots{InsertSlot{0, 0}, InsertSlot{1, 0}, InsertSlot{2, 0}};

  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, slots);

  EXPECT_EQ(delta_dists, (std::vector<std::int64_t>{161, 150, 340}));
}

TEST(PatternMPSDTest, EstimateEmptySlotsReturnsEmpty) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 3);
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  const Segment segment({scenario.order(1)});

  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, {});

  EXPECT_TRUE(delta_dists.empty());
}

TEST(PatternMPSDTest, AppendInvalidatesRouteProfileCaches) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));

  for (int field = 0; field < static_cast<int>(LoadRouteProfileField::kFieldsCount); ++field) {
    load->route_profile->set_dirty_mark(static_cast<LoadRouteProfileField>(field));
  }
  scenario.set_sites(1, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));

  for (int field = 0; field < static_cast<int>(LoadRouteProfileField::kFieldsCount); ++field) {
    EXPECT_FALSE(load->route_profile->get_dirty_mark(static_cast<LoadRouteProfileField>(field)))
        << "field " << field;
  }
}

TEST(PatternMPSDTest, InsertAtPickBoundaryMergesAdjacentPicksAndAppendsToUniqueDropNode) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 1, 2);
  scenario.set_sites(3, 0, 2);
  const Segment segment({scenario.order(2), scenario.order(3)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 0});

  ASSERT_EQ(inserted.size(), 4u);
  EXPECT_EQ(inserted[0]->order, scenario.order(2));
  EXPECT_EQ(inserted[0]->activity_type, ActivityType::kPick);
  EXPECT_EQ(inserted[1]->order, scenario.order(2));
  EXPECT_EQ(inserted[1]->activity_type, ActivityType::kDrop);
  EXPECT_EQ(inserted[2]->order, scenario.order(3));
  EXPECT_EQ(inserted[2]->activity_type, ActivityType::kPick);
  EXPECT_EQ(inserted[3]->order, scenario.order(3));
  EXPECT_EQ(inserted[3]->activity_type, ActivityType::kDrop);
  for (const Activity* activity : inserted) {
    EXPECT_NE(activity->owner_node, nullptr);
  }
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1, 2}},
                                        {ActivityType::kPick, scenario.loc(0), {3}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 1, 2, 3}},
                                    });
}

TEST(PatternMPSDTest, InsertAtPickBoundaryMergesIntoPreviousPickNode) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 0, 2);
  const Segment segment({scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 0});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 2}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 1, 2}},
                                    });
}

TEST(PatternMPSDTest, InsertAtFrontPickBoundaryCreatesPickNodeBeforeFirstPick) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 2);
  const Segment segment({scenario.order(1)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{0, 0});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 1}},
                                    });
}

TEST(PatternMPSDTest, InsertAtEndPickBoundaryCreatesPickNodeAfterLastPick) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 2, 2);
  const Segment segment({scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{2, 0});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kPick, scenario.loc(2), {2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 1, 2}},
                                    });
}

TEST(PatternMPSDTest, InsertMultipleOrdersAtEndPickBoundaryKeepsDropsInOrder) {
  AppendOrderScenario scenario;
  PatternMPSD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 2, 3);
  const Segment segment({scenario.order(1), scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 0});

  ASSERT_EQ(inserted.size(), 4u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kPick, scenario.loc(2), {2}},
                                        {ActivityType::kDrop, scenario.loc(3), {0, 1, 2}},
                                    });
}
