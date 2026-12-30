/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_pool.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "../algorithm/algo_alns_repair_fixture.h"
#include "pdm_segment.h"
#include "prob_pattern.h"

namespace {

struct RouteNodeSnapshot {
  ActivityType type;
  const Location* loc;
  std::vector<int> order_inds;

  bool operator==(const RouteNodeSnapshot&) const = default;
};

struct RouteNodeOrderSnapshot {
  ActivityType type;
  std::vector<int> order_inds;

  bool operator==(const RouteNodeOrderSnapshot&) const = default;
};

std::vector<RouteNodeSnapshot> snapshot_route(const Load* load) {
  std::vector<RouteNodeSnapshot> nodes;
  for (const Node* node = load->first_node->next.get(); node != nullptr && node != load->last_node;
       node = node->next.get()) {
    RouteNodeSnapshot snapshot{node->activity_type, node->loc, {}};
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      snapshot.order_inds.push_back(activity->order->ind);
    }
    nodes.push_back(std::move(snapshot));
  }
  return nodes;
}

std::vector<RouteNodeOrderSnapshot> snapshot_route_orders(const LoadRouteOrders& route_orders) {
  std::vector<RouteNodeOrderSnapshot> nodes;
  nodes.reserve(route_orders.nodes.size());
  for (const LoadRouteNodeOrders& node : route_orders.nodes) {
    RouteNodeOrderSnapshot snapshot{.type = node.activity_type, .order_inds = {}};
    snapshot.order_inds.reserve(node.orders.size());
    for (const Order* order : node.orders) {
      snapshot.order_inds.push_back(order->ind);
    }
    nodes.push_back(std::move(snapshot));
  }
  return nodes;
}

std::vector<const Order*> make_order_index(const AlnsRepairFixture& fixture) {
  return fixture.orders();
}

std::unique_ptr<Solution> make_solution_with(AlnsRepairFixture& fixture,
                                             const std::vector<std::vector<const Order*>>& groups) {
  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  for (const auto& group : groups) {
    auto load = fixture.load_editor()->build(group, *sol->vehicle_resource);
    if (load == nullptr || load->is_infeasible()) {
      throw std::runtime_error("fixture load is infeasible");
    }
    sol->add_load(std::move(load), group);
  }
  return sol;
}

}  // namespace

TEST(LoadPoolTest, GetOrdersReturnsAllOrdersAfterSegmentInsert) {
  AlnsRepairFixture fixture;
  const auto o = fixture.orders();
  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  auto load = fixture.load_editor()->build({o[0]}, *sol->vehicle_resource);
  ASSERT_NE(load, nullptr);
  const Segment segment({o[1]});
  ASSERT_FALSE(fixture.problem()
                   ->pd_pattern->insert_segment_at(load.get(), &segment, InsertSlot{1, 2})
                   .empty());
  const std::vector<const Order*> orders = load->get_orders();
  ASSERT_EQ(orders.size(), 2u);
  EXPECT_NE(std::find(orders.begin(), orders.end(), o[0]), orders.end());
  EXPECT_NE(std::find(orders.begin(), orders.end(), o[1]), orders.end());
}

TEST(LoadPoolTest, AddBatchStoresOrdersVehicleAndObjective) {
  AlnsRepairFixture fixture;
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  std::unique_ptr<Solution> sol(fixture.make_solution());

  EXPECT_EQ(pool.add_batch(sol.get()), 2u);
  ASSERT_EQ(pool.size(), 2u);
  EXPECT_EQ(pool.order_index().size(), 5u);
  EXPECT_EQ(snapshot_route_orders(pool.entries()[0].route_orders),
            (std::vector<RouteNodeOrderSnapshot>{{ActivityType::kPick, {0}},
                                                 {ActivityType::kDrop, {0}}}));
  EXPECT_DOUBLE_EQ(pool.entries()[0].obj_val, 67.0);
  EXPECT_EQ(pool.entries()[0].vehicle, sol->loads[0]->vehicle);
  Load::UPtr rebuilt(pool.build_load(pool.entries()[0]));
  ASSERT_NE(rebuilt, nullptr);
  EXPECT_EQ(rebuilt->vehicle, sol->loads[0]->vehicle);
  const std::vector<const Order*> rebuilt_orders = rebuilt->get_orders();
  ASSERT_EQ(rebuilt_orders.size(), 1u);
  EXPECT_EQ(rebuilt_orders[0]->ind, 0);
  EXPECT_DOUBLE_EQ(rebuilt->get_obj_val(), pool.entries()[0].obj_val);
}

TEST(LoadPoolTest, RebuildsMpmdRouteFromPickAndDropActivityOrder) {
  AlnsRepairFixture fixture(PickDropPatternType::kMpmd, LoadUnloadPolicyType::kNone);
  const auto orders = fixture.orders();
  const auto& locations = fixture.managed_locations();
  const Location* pick_a = locations[0];
  const Location* pick_b = locations[1];
  const Location* drop_x = locations[2];
  const Location* drop_y = locations[3];
  const auto set_sites = [](const Order* order, const Location* pick_loc,
                            const Location* drop_loc) {
    auto* editable = const_cast<Order*>(order);
    editable->pick_loc = pick_loc;
    editable->drop_loc = drop_loc;
  };
  set_sites(orders[0], pick_a, drop_x);
  set_sites(orders[1], pick_b, drop_x);
  set_sites(orders[2], pick_a, drop_y);
  set_sites(orders[3], pick_b, drop_y);

  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  Load::UPtr load = fixture.load_editor()->build({orders[0]}, *sol->vehicle_resource);
  ASSERT_NE(load, nullptr);
  ASSERT_TRUE(load->is_feasible());
  const PickDropPattern* pattern = fixture.problem()->pd_pattern.get();
  const Segment seg_o2({orders[2]});
  ASSERT_FALSE(pattern->insert_segment_at(load.get(), &seg_o2, InsertSlot{1, 2}).empty());
  const Segment seg_o1({orders[1]});
  ASSERT_FALSE(pattern->insert_segment_at(load.get(), &seg_o1, InsertSlot{1, 2}).empty());
  const Segment seg_o3({orders[3]});
  ASSERT_FALSE(pattern->insert_segment_at(load.get(), &seg_o3, InsertSlot{2, 4}).empty());
  load->reset_route_profile();
  fixture.problem()->eval_load(load.get());
  ASSERT_TRUE(load->is_feasible());
  ASSERT_EQ(load->get_pick_node_count(), 2);
  ASSERT_EQ(load->get_drop_node_count(), 2);
  const std::vector<RouteNodeSnapshot> expected = snapshot_route(load.get());
  sol->add_load(std::move(load));

  LoadPool pool(fixture.problem(), make_order_index(fixture));
  ASSERT_EQ(pool.add_batch(sol.get()), 1u);
  ASSERT_EQ(pool.size(), 1u);
  const LoadPoolEntry& entry = pool.entries()[0];
  EXPECT_EQ(snapshot_route_orders(entry.route_orders),
            (std::vector<RouteNodeOrderSnapshot>{{ActivityType::kPick, {0, 2}},
                                                 {ActivityType::kPick, {1, 3}},
                                                 {ActivityType::kDrop, {0, 1}},
                                                 {ActivityType::kDrop, {2, 3}}}));

  Load::UPtr rebuilt = pool.build_load(entry);
  ASSERT_NE(rebuilt, nullptr);
  ASSERT_TRUE(rebuilt->is_feasible());
  EXPECT_EQ(snapshot_route(rebuilt.get()), expected);
  EXPECT_EQ(rebuilt->vehicle, sol->loads[0]->vehicle);
  EXPECT_DOUBLE_EQ(rebuilt->get_obj_val(), entry.obj_val);
}

TEST(LoadPoolTest, RebuildsPdpRouteWithInterleavedNodes) {
  AlnsRepairFixture fixture(PickDropPatternType::kPdp, LoadUnloadPolicyType::kNone);
  const auto orders = fixture.orders();
  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  Load::UPtr load = fixture.load_editor()->build({orders[0]}, *sol->vehicle_resource);
  ASSERT_NE(load, nullptr);
  ASSERT_TRUE(load->is_feasible());
  // 把 O1 插到 O0 的 drop 之后, 交错链为 P0 -> D0 -> P1 -> D1
  const PickDropPattern* pattern = fixture.problem()->pd_pattern.get();
  const Segment seg_o1({orders[1]});
  ASSERT_FALSE(pattern->insert_segment_at(load.get(), &seg_o1, InsertSlot{2, 2}).empty());
  load->reset_route_profile();
  fixture.problem()->eval_load(load.get());
  ASSERT_TRUE(load->is_feasible());
  const std::vector<RouteNodeSnapshot> expected = snapshot_route(load.get());
  ASSERT_EQ(expected.size(), 4u);
  ASSERT_EQ(expected[0].type, ActivityType::kPick);
  ASSERT_EQ(expected[1].type, ActivityType::kDrop);
  ASSERT_EQ(expected[2].type, ActivityType::kPick);
  ASSERT_EQ(expected[3].type, ActivityType::kDrop);
  sol->add_load(std::move(load));

  LoadPool pool(fixture.problem(), make_order_index(fixture));
  ASSERT_EQ(pool.add_batch(sol.get()), 1u);
  ASSERT_EQ(pool.size(), 1u);
  const LoadPoolEntry& entry = pool.entries()[0];
  EXPECT_EQ(snapshot_route_orders(entry.route_orders),
            (std::vector<RouteNodeOrderSnapshot>{{ActivityType::kPick, {0}},
                                                 {ActivityType::kDrop, {0}},
                                                 {ActivityType::kPick, {1}},
                                                 {ActivityType::kDrop, {1}}}));
  std::vector<const Order*> coverage = entry.route_orders.coverage_orders();
  std::ranges::sort(coverage,
                    [](const Order* lhs, const Order* rhs) { return lhs->ind < rhs->ind; });
  EXPECT_EQ(coverage, (std::vector<const Order*>{orders[0], orders[1]}));

  Load::UPtr rebuilt = pool.build_load(entry);
  ASSERT_NE(rebuilt, nullptr);
  ASSERT_TRUE(rebuilt->is_feasible());
  EXPECT_EQ(snapshot_route(rebuilt.get()), expected);
  EXPECT_EQ(rebuilt->vehicle, sol->loads[0]->vehicle);
  EXPECT_DOUBLE_EQ(rebuilt->get_obj_val(), entry.obj_val);
}

TEST(LoadPoolTest, AddBatchDeduplicatesSameCoverage) {
  AlnsRepairFixture fixture;
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  std::unique_ptr<Solution> sol(fixture.make_solution());

  EXPECT_EQ(pool.add_batch(sol.get()), 2u);
  EXPECT_EQ(pool.add_batch(sol.get()), 0u);
  EXPECT_EQ(pool.size(), 2u);
}

TEST(LoadPoolTest, MarkSelectedUpdatesUsageAndEpoch) {
  AlnsRepairFixture fixture;
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  std::unique_ptr<Solution> sol(fixture.make_solution());
  ASSERT_EQ(pool.add_batch(sol.get()), 2u);

  pool.mark_selected({0, 1});
  EXPECT_EQ(pool.entries()[0].usage_count, 1u);
  EXPECT_EQ(pool.entries()[1].usage_count, 1u);
  EXPECT_GT(pool.entries()[1].last_selected_epoch, 0u);
  EXPECT_NO_THROW(pool.mark_selected({99}));
}

TEST(LoadPoolTest, PruneKeepsCoverageAndDropsRedundantEntry) {
  AlnsRepairFixture fixture;
  LoadPoolParam param;
  param.max_size = 100;
  param.prune_threshold_ratio = 2;
  param.prune_check_period = 1;
  param.prune_fraction = 0.75;
  param.jaccard_threshold = 0.6;
  LoadPool pool(fixture.problem(), make_order_index(fixture), param);
  const auto& o = fixture.orders();

  // 第一批: A={O0,O1}(111), B={O0,O1,O2}; Jaccard=2/3>0.6, 但 B 多覆盖 O2, A 不能替代它
  std::unique_ptr<Solution> batch1 =
      make_solution_with(fixture, {{o[0], o[1]}, {o[0], o[1], o[2]}});
  EXPECT_EQ(pool.add_batch(batch1.get()), 2u);
  pool.mark_selected({0, 1});

  // 第二批: C={O3}, D={O4}
  std::unique_ptr<Solution> batch2 = make_solution_with(fixture, {{o[3]}, {o[4]}});
  EXPECT_EQ(pool.add_batch(batch2.get()), 2u);

  // A 只是 O0/O1 的第二条候选, 被淘汰; B/C/D 分别是 O2/O3/O4 的唯一覆盖, 必须留下
  ASSERT_EQ(pool.size(), 3u);
  EXPECT_EQ(pool.entries()[0].route_orders.coverage_orders().size(), 3u);
  EXPECT_EQ(pool.entries()[1].route_orders.coverage_orders()[0]->ind, 3);
  EXPECT_EQ(pool.entries()[2].route_orders.coverage_orders()[0]->ind, 4);
}

TEST(LoadPoolTest, PruneCapsSizeAtMaxSize) {
  AlnsRepairFixture fixture;
  LoadPoolParam param;
  param.max_size = 1;
  param.prune_threshold_ratio = 100;
  param.prune_check_period = 1;
  param.prune_fraction = 0.25;
  param.jaccard_threshold = 1.0;
  LoadPool pool(fixture.problem(), make_order_index(fixture), param);
  const auto& o = fixture.orders();

  // A={O0,O1} 被 B={O0,O1,O2} 完全覆盖, 淘汰后落到 max_size
  std::unique_ptr<Solution> batch = make_solution_with(fixture, {{o[0], o[1]}, {o[0], o[1], o[2]}});
  EXPECT_EQ(pool.add_batch(batch.get()), 2u);
  ASSERT_EQ(pool.size(), 1u);
  EXPECT_EQ(pool.entries()[0].route_orders.coverage_orders().size(), 3u);
}

TEST(LoadPoolTest, PruneKeepsOneLoadForEveryCoveredOrder) {
  AlnsRepairFixture fixture;
  LoadPoolParam param;
  param.max_size = 100;
  param.prune_threshold_ratio = 2;
  param.prune_check_period = 1;
  param.prune_fraction = 0.75;
  param.jaccard_threshold = 1.0;
  LoadPool pool(fixture.problem(), make_order_index(fixture), param);
  const auto& o = fixture.orders();

  // 两条车次覆盖的订单互不重叠, 每条都是各自订单的唯一候选, 淘汰只能提前停止
  std::unique_ptr<Solution> batch = make_solution_with(fixture, {{o[0], o[1]}, {o[2], o[3], o[4]}});
  EXPECT_EQ(pool.add_batch(batch.get()), 2u);

  ASSERT_EQ(pool.size(), 2u);
  std::vector<int> covered;
  for (const LoadPoolEntry& entry : pool.entries()) {
    for (const Order* order : entry.route_orders.coverage_orders()) {
      covered.push_back(order->ind);
    }
  }
  std::sort(covered.begin(), covered.end());
  EXPECT_EQ(covered, std::vector<int>({0, 1, 2, 3, 4}));
}
