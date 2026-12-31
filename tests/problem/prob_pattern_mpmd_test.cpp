/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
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

bool ContainsSlot(const std::vector<InsertSlot>& slots, const InsertSlot& slot) {
  return std::find(slots.begin(), slots.end(), slot) != slots.end();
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

TEST(PatternMPMDTest, EnumerateFifoSkipsSlotsThatViolatePolicy) {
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
            (std::vector<InsertSlot>{{0, 3}, {0, 2}, {1, 4}, {1, 3}, {1, 2}, {2, 4}, {2, 3}}));
}

TEST(PatternMPMDTest, EnumerateFiloSkipsSlotsThatViolatePolicy) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFilo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_EQ(load->get_pick_node_count(), 2);
  ASSERT_EQ(load->get_drop_node_count(), 2);
  scenario.set_sites(2, 4, 5);
  const Segment segment({scenario.order(2)});

  EXPECT_EQ(
      pattern.enumerate_insert_slots(load.get(), &segment),
      (std::vector<InsertSlot>{{0, 4}, {0, 3}, {0, 2}, {1, 4}, {1, 3}, {1, 2}, {2, 3}, {2, 2}}));
}

TEST(PatternMPMDTest, EnumerateNoneReturnsAllPickAndDropBoundaries) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kNone);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_EQ(load->get_pick_node_count(), 2);
  ASSERT_EQ(load->get_drop_node_count(), 2);
  scenario.set_sites(2, 4, 5);
  const Segment segment({scenario.order(2)});

  EXPECT_EQ(pattern.enumerate_insert_slots(load.get(), &segment),
            (std::vector<InsertSlot>{
                {0, 4}, {0, 3}, {0, 2}, {1, 4}, {1, 3}, {1, 2}, {2, 4}, {2, 3}, {2, 2}}));
}

TEST(PatternMPMDTest, EnumerateFifoKeepsSlotsWhoseFirstDropMergesWithNeighbor) {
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

  scenario.set_sites(3, 4, 3);
  const Segment left_merge_segment({scenario.order(3)});
  const std::vector<InsertSlot> left_merge_slots =
      pattern.enumerate_insert_slots(load.get(), &left_merge_segment);
  EXPECT_TRUE(ContainsSlot(left_merge_slots, InsertSlot{0, 4}));

  scenario.set_sites(3, 4, 2);
  const Segment right_merge_segment({scenario.order(3)});
  const std::vector<InsertSlot> right_merge_slots =
      pattern.enumerate_insert_slots(load.get(), &right_merge_segment);
  EXPECT_TRUE(ContainsSlot(right_merge_slots, InsertSlot{2, 2}));
}

TEST(PatternMPMDTest, EnumerateOnlyPrunesSlotsThatViolatePolicy) {
  const std::vector<std::array<int, 4>> site_cases{
      {4, 5, 5, 4},
      {0, 2, 2, 2},
      {1, 3, 0, 4},
      {0, 4, 2, 3},
  };
  int pruned_count = 0;
  for (const LoadUnloadPolicyType policy :
       {LoadUnloadPolicyType::kFifo, LoadUnloadPolicyType::kFilo}) {
    SCOPED_TRACE(static_cast<int>(policy));
    AppendOrderScenario scenario;
    scenario.set_policy(policy);
    PatternMPMD pattern(scenario.parameter());
    auto load = scenario.create_load(pattern);
    scenario.set_sites(0, 0, 2);
    scenario.set_sites(1, 1, 3);
    scenario.set_sites(2, 1, 3);
    for (int order_ind = 0; order_ind < 3; ++order_ind) {
      ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(order_ind)));
    }
    ASSERT_EQ(load->get_pick_node_count(), 2);
    ASSERT_EQ(load->get_drop_node_count(), 2);

    for (std::size_t case_ind = 0; case_ind < site_cases.size(); ++case_ind) {
      const auto& sites = site_cases[case_ind];
      SCOPED_TRACE(case_ind);
      scenario.set_sites(3, sites[0], sites[1]);
      scenario.set_sites(4, sites[2], sites[3]);
      const Segment segment({scenario.order(3), scenario.order(4)});
      const std::vector<InsertSlot> slots = pattern.enumerate_insert_slots(load.get(), &segment);
      const int node_count = load->get_pick_node_count() + load->get_drop_node_count();
      for (int pick_gap = 0; pick_gap <= load->get_pick_node_count(); ++pick_gap) {
        for (int drop_gap = node_count; drop_gap >= load->get_pick_node_count(); --drop_gap) {
          const InsertSlot slot{.pick_gap = pick_gap, .drop_gap = drop_gap};
          if (ContainsSlot(slots, slot)) {
            continue;
          }
          ++pruned_count;
          SCOPED_TRACE(pick_gap);
          SCOPED_TRACE(drop_gap);
          Load::UPtr copy = pattern.deep_copy_load(load.get());
          ASSERT_FALSE(pattern.insert_segment_at(copy.get(), &segment, slot).empty());
          EXPECT_FALSE(
              satisfies_load_unload_policy(copy.get(), policy == LoadUnloadPolicyType::kFifo))
              << "pruned a feasible slot";
        }
      }
    }
  }
  EXPECT_GT(pruned_count, 0);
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
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 4});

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
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 3});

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
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{2, 4});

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
      pattern.insert_segment_at(load.get(), &segment, InsertSlot{0, 2});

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

TEST(PatternMPMDTest, EstimateSharedAnchorAddsPickToDropBridgeOnce) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  load->change_vehicle(scenario.vehicle());
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 4, 1);
  scenario.set_sites(3, 5, 4);
  const Segment segment({scenario.order(2), scenario.order(3)});
  scenario.set_dist(scenario.loc(5), scenario.loc(1), 200);

  const std::vector<const Node*> nodes = AppendOrderScenario::active_nodes(load.get());
  ASSERT_EQ(nodes.size(), 4u);
  const Node* anchor = nodes[1];
  const Node* successor = nodes[2];
  const DistMatrix* dist_matrix = load->vehicle->get_dist_matrix();
  const auto expected = dist_matrix->get_dist(anchor->loc->ind, scenario.loc(4)->ind) +
                        dist_matrix->get_dist(scenario.loc(5)->ind, scenario.loc(1)->ind) +
                        dist_matrix->get_dist(scenario.loc(4)->ind, successor->loc->ind) -
                        dist_matrix->get_dist(anchor->loc->ind, successor->loc->ind);

  const std::vector<InsertSlot> slots{InsertSlot{2, 2}};
  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, slots);

  ASSERT_EQ(delta_dists.size(), 1u);
  EXPECT_EQ(delta_dists[0], expected);
}

TEST(PatternMPMDTest, EstimateDistinctAnchorsChainsPickAndDropConnections) {
  AppendOrderScenario scenario;
  scenario.set_policy(LoadUnloadPolicyType::kFifo);
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  load->change_vehicle(scenario.vehicle());
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 4, 5);
  scenario.set_sites(3, 5, 4);
  scenario.set_dist(scenario.loc(0), scenario.loc(4), 100);
  scenario.set_dist(scenario.loc(3), scenario.loc(5), 200);
  const Segment segment({scenario.order(2), scenario.order(3)});
  const std::vector<InsertSlot> slots{InsertSlot{1, 4}};

  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, slots);

  EXPECT_EQ(delta_dists, (std::vector<std::int64_t>{360}));
}

TEST(PatternMPMDTest, EstimateNonFifoReversesPickEndpoints) {
  for (const LoadUnloadPolicyType policy :
       {LoadUnloadPolicyType::kFilo, LoadUnloadPolicyType::kNone}) {
    SCOPED_TRACE(static_cast<int>(policy));
    AppendOrderScenario scenario;
    scenario.set_policy(policy);
    PatternMPMD pattern(scenario.parameter());
    auto load = scenario.create_load(pattern);
    load->change_vehicle(scenario.vehicle());
    scenario.set_sites(0, 0, 2);
    ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
    scenario.set_sites(1, 1, 3);
    ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
    scenario.set_sites(2, 4, 1);
    scenario.set_sites(3, 5, 4);
    const Segment segment({scenario.order(2), scenario.order(3)});
    const std::vector<InsertSlot> slots{InsertSlot{1, 4}};

    const std::vector<std::int64_t> delta_dists =
        pattern.estimate_insert_delta_dists(load.get(), &segment, slots);

    EXPECT_EQ(delta_dists, (std::vector<std::int64_t>{108}));
  }
}

TEST(PatternMPMDTest, EstimateEmptySlotsReturnsEmpty) {
  AppendOrderScenario scenario;
  PatternMPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 1, 3);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  const Segment segment({scenario.order(1)});

  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, {});

  EXPECT_TRUE(delta_dists.empty());
}
