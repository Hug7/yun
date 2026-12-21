/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <vector>

#include "hc_load_unload_policy.h"
#include "prob_pattern_append_order_test_helper.h"
#include "prob_pattern_pd_mpmd.h"

namespace {

using pattern_test::AppendOrderScenario;
using pattern_test::NodeExpectation;

std::vector<NodeExpectation> FirstPickInsertionRoute(const AppendOrderScenario& scenario) {
  return {
      {ActivityType::kPick, scenario.loc(0), {3, 4}},
      {ActivityType::kPick, scenario.loc(1), {1, 2}},
      {ActivityType::kPick, scenario.loc(0), {0}},
      {ActivityType::kDrop, scenario.loc(2), {0}},
      {ActivityType::kDrop, scenario.loc(3), {1, 2}},
      {ActivityType::kDrop, scenario.loc(4), {3, 4}},
  };
}

}  // namespace

TEST(PatternMPMDTest, AppendToEmptyLoadCreatesPickThenDropNode) {
  AppendOrderScenario scenario;
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                    });
}

TEST(PatternMPMDTest, AppendFifoUsesLastPickNodeAndLastDropNode) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 2, 3);
  scenario.set_sites(3, 2, 4);
  scenario.set_sites(4, 0, 4);

  for (int i = 0; i < 5; ++i) {
    ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(i))) << "order " << i;
  }

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kPick, scenario.loc(2), {2, 3}},
                                        {ActivityType::kPick, scenario.loc(0), {4}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(3), {1, 2}},
                                        {ActivityType::kDrop, scenario.loc(4), {3, 4}},
                                    });
  EXPECT_TRUE(satisfies_load_unload_policy(load.get(), true));
}

TEST(PatternMPMDTest, AppendFiloInsertsPickAtHeadAndAppendsDropAtTail) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFilo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 1, 3);
  scenario.set_sites(3, 0, 4);
  scenario.set_sites(4, 0, 4);

  for (int i = 0; i < 5; ++i) {
    ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(i))) << "order " << i;
  }

  scenario.expect_route(load.get(), FirstPickInsertionRoute(scenario));
  EXPECT_TRUE(satisfies_load_unload_policy(load.get(), false));
}

TEST(PatternMPMDTest, AppendNoneUsesFirstPickNodeAndLastDropNode) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kNone);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 1, 3);
  scenario.set_sites(3, 0, 4);
  scenario.set_sites(4, 0, 4);

  for (int i = 0; i < 5; ++i) {
    ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(i))) << "order " << i;
  }

  scenario.expect_route(load.get(), FirstPickInsertionRoute(scenario));
}

TEST(PatternMPMDTest, EnumerateAllPickAndDropBoundariesByIndex) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(2)));
  ASSERT_EQ(load->get_pick_node_count(), 2);
  ASSERT_EQ(load->get_drop_node_count(), 2);
  scenario.set_sites(3, 0, 4);
  const Segment segment({scenario.order(3)});

  EXPECT_EQ(pattern.enumerate_insert_slots(load.get(), &segment),
            (std::vector<InsertSlot>{{0, 0},
                                     {0, 1},
                                     {0, 2},
                                     {1, 0},
                                     {1, 1},
                                     {1, 2},
                                     {2, 0},
                                     {2, 1},
                                     {2, 2}}));
}

TEST(PatternMPMDTest, EnumerateEmptySegmentReturnsNoSlots) {
  AppendOrderScenario scenario;
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  const Segment segment({});

  EXPECT_TRUE(pattern.enumerate_insert_slots(load.get(), &segment).empty());
}

TEST(PatternMPMDTest, EnumerateEmptyLoadReturnsNoSlots) {
  AppendOrderScenario scenario;
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  const Segment segment({scenario.order(0)});

  EXPECT_TRUE(pattern.enumerate_insert_slots(load.get(), &segment).empty());
}

TEST(PatternMPMDTest, AppendInvalidatesRouteProfileCaches) {
  AppendOrderScenario scenario;
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));

  for (int field = 0; field < static_cast<int>(LoadRouteProfileField::kFieldsCount); ++field) {
    load->route_profile->set_dirty_mark(static_cast<LoadRouteProfileField>(field));
  }
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));

  for (int field = 0; field < static_cast<int>(LoadRouteProfileField::kFieldsCount); ++field) {
    EXPECT_FALSE(load->route_profile->get_dirty_mark(static_cast<LoadRouteProfileField>(field)))
        << "field " << field;
  }
}

TEST(PatternMPMDTest, InsertMergesPicksAndCreatesDropNodesAtBoundary) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  scenario.set_sites(2, 2, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(2)));
  scenario.set_sites(3, 1, 4);
  scenario.set_sites(4, 0, 2);
  const Segment segment({scenario.order(3), scenario.order(4)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 1});

  ASSERT_EQ(inserted.size(), 4u);
  EXPECT_EQ(inserted[0]->order, scenario.order(3));
  EXPECT_EQ(inserted[0]->activity_type, ActivityType::kPick);
  EXPECT_EQ(inserted[1]->order, scenario.order(3));
  EXPECT_EQ(inserted[1]->activity_type, ActivityType::kDrop);
  EXPECT_EQ(inserted[2]->order, scenario.order(4));
  EXPECT_EQ(inserted[2]->activity_type, ActivityType::kPick);
  EXPECT_EQ(inserted[3]->order, scenario.order(4));
  EXPECT_EQ(inserted[3]->activity_type, ActivityType::kDrop);
  for (const Activity* activity : inserted) {
    EXPECT_NE(activity->owner_node, nullptr);
  }
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1, 3}},
                                        {ActivityType::kPick, scenario.loc(0), {4}},
                                        {ActivityType::kPick, scenario.loc(2), {2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(4), {3}},
                                        {ActivityType::kDrop, scenario.loc(2), {4}},
                                        {ActivityType::kDrop, scenario.loc(3), {1, 2}},
                                    });
  EXPECT_EQ(load->get_pick_node_count(), 4);
  EXPECT_EQ(load->get_drop_node_count(), 4);
}

TEST(PatternMPMDTest, InsertMergesIntoPreviousPickNodeAndNextDropNode) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 0, 3);
  const Segment segment({scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 1});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 2}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(3), {1, 2}},
                                    });
}

TEST(PatternMPMDTest, InsertAtSharedBoundaryPlacesNewPickBeforeNewDrop) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 4);
  const Segment segment({scenario.order(1)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 1});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kDrop, scenario.loc(4), {1}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                    });
}

TEST(PatternMPMDTest, InsertAtEndBoundaryMergesIntoLastPickAndDropNodes) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 1, 3);
  const Segment segment({scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{2, 0});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1, 2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(3), {1, 2}},
                                    });
}

TEST(PatternMPMDTest, InsertAtFrontBoundaryCreatesPickNodeAndMergesDropNode) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 2, 2);
  const Segment segment({scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{0, 2});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(2), {2}},
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 2}},
                                        {ActivityType::kDrop, scenario.loc(3), {1}},
                                    });
}

TEST(PatternMPMDTest, InsertAtEndPickAndFrontDropBoundaryKeepsPicksBeforeDrops) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 4);
  scenario.set_sites(2, 2, 5);
  const Segment segment({scenario.order(1), scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 1});

  ASSERT_EQ(inserted.size(), 4u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kPick, scenario.loc(2), {2}},
                                        {ActivityType::kDrop, scenario.loc(4), {1}},
                                        {ActivityType::kDrop, scenario.loc(5), {2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                    });
}

TEST(PatternMPMDTest, InsertContinuesPicksBeforeMergedDropBoundary) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 2);
  scenario.set_sites(2, 2, 5);
  const Segment segment({scenario.order(1), scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 1});

  ASSERT_EQ(inserted.size(), 4u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kPick, scenario.loc(2), {2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0, 1}},
                                        {ActivityType::kDrop, scenario.loc(5), {2}},
                                    });
}

TEST(PatternMPMDTest, InsertFiloSegmentReversesPickOrder) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFilo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 4);
  scenario.set_sites(2, 2, 5);
  const Segment segment({scenario.order(1), scenario.order(2)});

  const std::vector<Activity*> inserted =
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{0, 0});

  ASSERT_EQ(inserted.size(), 4u);
  EXPECT_EQ(inserted[0]->order, scenario.order(1));
  EXPECT_EQ(inserted[1]->order, scenario.order(1));
  EXPECT_EQ(inserted[2]->order, scenario.order(2));
  EXPECT_EQ(inserted[3]->order, scenario.order(2));
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(2), {2}},
                                        {ActivityType::kPick, scenario.loc(1), {1}},
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kDrop, scenario.loc(3), {0}},
                                        {ActivityType::kDrop, scenario.loc(4), {1}},
                                        {ActivityType::kDrop, scenario.loc(5), {2}},
                                    });
  EXPECT_TRUE(satisfies_load_unload_policy(load.get(), false));
}
