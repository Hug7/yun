/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_pool.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <vector>

#include "../algorithm/algo_alns_repair_fixture.h"
#include "pdm_segment.h"
#include "prob_pattern.h"

namespace {

std::vector<const Order*> make_order_index(const AlnsRepairFixture& fixture) {
  return fixture.orders();
}

std::unique_ptr<Solution> make_solution_with(AlnsRepairFixture& fixture,
                                             const std::vector<std::vector<const Order*>>& groups) {
  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  for (const auto& group : groups) {
    Load* load = fixture.load_editor()->build(group, *sol->vehicle_resource);
    if (load == nullptr || load->is_infeasible()) {
      delete load;
      throw std::runtime_error("fixture load is infeasible");
    }
    sol->add_load(load, group);
  }
  return sol;
}

}  // namespace

TEST(LoadPoolTest, StandardOrdersFollowDropVisitOrderAfterSegmentInsert) {
  AlnsRepairFixture fixture;
  const auto o = fixture.orders();
  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  Load* load = fixture.load_editor()->build({o[0]}, *sol->vehicle_resource);
  ASSERT_NE(load, nullptr);
  const Segment segment({o[1]});
  ASSERT_FALSE(
      fixture.problem()
          ->pd_pattern->insert_segment_at(load, &segment, InsertSlot(ActivityType::DROP, 0))
          .empty());
  const std::vector<const Order*> standard = load->get_orders();
  EXPECT_EQ(standard, (std::vector<const Order*>{o[0], o[1]}));
  EXPECT_EQ(load->get_orders(OrderFillMode::kFast), (std::vector<const Order*>{o[1], o[0]}));

  std::unique_ptr<Load> rebuilt(fixture.load_editor()->build(standard, *sol->vehicle_resource));
  ASSERT_NE(rebuilt, nullptr);
  EXPECT_FALSE(rebuilt->is_infeasible());
  EXPECT_EQ(rebuilt->get_orders(), standard);
  delete load;
}

TEST(LoadPoolTest, AddBatchStoresOrdersVehicleAndObjective) {
  AlnsRepairFixture fixture;
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  std::unique_ptr<Solution> sol(fixture.make_solution());

  EXPECT_EQ(pool.add_batch(sol.get()), 2u);
  ASSERT_EQ(pool.size(), 2u);
  EXPECT_EQ(pool.order_index().size(), 5u);
  EXPECT_EQ(pool.entries()[0].orders.size(), 1u);
  EXPECT_EQ(pool.entries()[0].orders[0]->ind, 0);
  EXPECT_DOUBLE_EQ(pool.entries()[0].obj_val, 67.0);
  EXPECT_EQ(pool.entries()[0].vehicle, sol->loads[0]->vehicle);
  std::unique_ptr<Load> rebuilt(pool.build_load(pool.entries()[0]));
  ASSERT_NE(rebuilt, nullptr);
  EXPECT_EQ(rebuilt->vehicle, sol->loads[0]->vehicle);
  EXPECT_EQ(rebuilt->get_orders(), sol->loads[0]->get_orders());
  EXPECT_DOUBLE_EQ(rebuilt->get_obj_val(), pool.entries()[0].obj_val);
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
  EXPECT_EQ(pool.entries()[0].orders.size(), 3u);
  EXPECT_EQ(pool.entries()[1].orders[0]->ind, 3);
  EXPECT_EQ(pool.entries()[2].orders[0]->ind, 4);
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
  EXPECT_EQ(pool.entries()[0].orders.size(), 3u);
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
    for (const Order* order : entry.orders) {
      covered.push_back(order->ind);
    }
  }
  std::sort(covered.begin(), covered.end());
  EXPECT_EQ(covered, std::vector<int>({0, 1, 2, 3, 4}));
}
