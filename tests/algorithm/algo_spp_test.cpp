/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_spp.h"

#include <gtest/gtest.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "pdm_load_pool.h"
#include "pdm_solution.h"

namespace {

struct RouteNodeSnapshot {
  ActivityType type;
  std::vector<int> order_inds;

  bool operator==(const RouteNodeSnapshot&) const = default;
};

std::vector<RouteNodeSnapshot> snapshot_route(const Load* load) {
  std::vector<RouteNodeSnapshot> nodes;
  for (const Node* node = load->first_node->next.get(); node != nullptr && node != load->last_node;
       node = node->next.get()) {
    RouteNodeSnapshot snapshot{node->activity_type, {}};
    for (const Activity* activity = node->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      snapshot.order_inds.push_back(activity->order->ind);
    }
    nodes.push_back(std::move(snapshot));
  }
  return nodes;
}

std::vector<const Order*> make_order_index(const AlnsRepairFixture& fixture) {
  return fixture.orders();
}

void fill_order_view(Solution& sol) {
  for (const auto& load : sol.loads) {
    for (const Order* order : load->get_orders()) {
      sol.orders_view.emplace(order->ind, order);
    }
  }
  for (const auto& [ind, order] : sol.unassigned_orders) {
    sol.orders_view.emplace(ind, order);
  }
}

Load::UPtr build_load_on(AlnsRepairFixture& fixture, const Vehicle* vehicle,
                         const std::vector<const Order*>& orders) {
  auto load = fixture.load_editor()->build(orders, vehicle);
  if (load == nullptr || load->is_infeasible()) {
    throw std::runtime_error("fixture load is infeasible");
  }
  return load;
}

std::unique_ptr<Solution> make_solution_on(AlnsRepairFixture& fixture, const Vehicle* vehicle,
                                           const std::vector<const Order*>& orders) {
  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  sol->add_load(build_load_on(fixture, vehicle, orders), orders);
  fill_order_view(*sol);
  return sol;
}

std::unique_ptr<Solution> make_three_load_solution(AlnsRepairFixture& fixture) {
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  sol->add_load(build_load_on(fixture, v[0], {o[0], o[1]}), {o[0], o[1]});
  sol->add_load(build_load_on(fixture, v[1], {o[2], o[3]}), {o[2], o[3]});
  sol->add_load(build_load_on(fixture, v[2], {o[4]}), {o[4]});
  fill_order_view(*sol);
  return sol;
}

}  // namespace

TEST(SppTest, ReplacesUnassignedOrdersWithPoolColumns) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  // 列: {O0,O1}(V0,111), {O2,O3}(V1), {O4}(V2) —— 唯一精确覆盖
  std::unique_ptr<Solution> c1 = make_solution_on(fixture, v[0], {o[0], o[1]});
  std::unique_ptr<Solution> c2 = make_solution_on(fixture, v[1], {o[2], o[3]});
  std::unique_ptr<Solution> c3 = make_solution_on(fixture, v[2], {o[4]});
  ASSERT_EQ(pool.add_batch(c1.get()), 1u);
  ASSERT_EQ(pool.add_batch(c2.get()), 1u);
  ASSERT_EQ(pool.add_batch(c3.get()), 1u);

  std::unique_ptr<Solution> current(fixture.make_solution());
  fill_order_view(*current);
  ASSERT_EQ(current->unassigned_orders.size(), 3u);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(report.rows, 5u);
  EXPECT_EQ(report.columns, 3u);
  EXPECT_EQ(report.selected_columns, 3);
  EXPECT_EQ(report.status, "Optimal");
  EXPECT_EQ(result->loads.size(), 3u);
  EXPECT_EQ(result->unassigned_orders.size(), 0u);
  // 候选解基于当前解构造, 订单视图随之保留
  EXPECT_EQ(result->orders_view.size(), current->orders_view.size());
  // 每个订单恰好被覆盖一次
  std::vector<int> covered;
  for (const auto& load : result->loads) {
    for (const Order* order : load->get_orders()) {
      covered.push_back(order->ind);
    }
  }
  std::sort(covered.begin(), covered.end());
  EXPECT_EQ(covered, (std::vector<int>{0, 1, 2, 3, 4}));
}

TEST(SppTest, KeepsCurrentVehicleResourceWhenRebuildingCandidate) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  std::unique_ptr<Solution> only = make_solution_on(fixture, v[2], {o[4]});
  ASSERT_EQ(pool.add_batch(only.get()), 1u);

  std::unique_ptr<Solution> current(fixture.make_solution());
  fill_order_view(*current);
  // 当前解之外仍占用 V2: 候选解必须继承当前解的车辆资源, 不能从空资源重建,
  // 因此 V2 没有可用车辆, 池列 {O4} 不在模型的候选组合内
  current->vehicle_resource->occupy(v[2]);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  EXPECT_EQ(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_FALSE(report.improved);
  EXPECT_TRUE(report.message.empty());
  EXPECT_EQ(report.selected_columns, 2);
}

TEST(SppTest, CapsColumnsSharingOneVehicle) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  // 两条池列都占用 V2(V2 只有 1 辆): 不能同时选中, 只能取覆盖更多订单的 {O2,O3}
  std::unique_ptr<Solution> pair = make_solution_on(fixture, v[2], {o[2], o[3]});
  ASSERT_EQ(pool.add_batch(pair.get()), 1u);
  std::unique_ptr<Solution> single = make_solution_on(fixture, v[2], {o[4]});
  ASSERT_EQ(pool.add_batch(single.get()), 1u);

  std::unique_ptr<Solution> current(fixture.make_solution());
  fill_order_view(*current);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(report.selected_columns, 3);
  EXPECT_EQ(result->loads.size(), 3u);
  EXPECT_EQ(result->unassigned_orders.size(), 1u);
  EXPECT_EQ(result->unassigned_orders.count(o[4]->ind), 1u);
  int v2_loads = 0;
  for (const auto& load : result->loads) {
    if (load->vehicle == v[2]) {
      ++v2_loads;
    }
  }
  EXPECT_EQ(v2_loads, 1);
}

TEST(SppTest, PicksFeasibleColumnsWhenPreferredVehicleIsBlocked) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  // 池列 {O2,O3,O4} 占用 V2, 但 V2 已无可用车辆; 只能改选 {O2,O3}(V1) 与 {O4}(V0)
  std::unique_ptr<Solution> blocked = make_solution_on(fixture, v[2], {o[2], o[3], o[4]});
  ASSERT_EQ(pool.add_batch(blocked.get()), 1u);
  std::unique_ptr<Solution> on_v1 = make_solution_on(fixture, v[1], {o[2], o[3]});
  ASSERT_EQ(pool.add_batch(on_v1.get()), 1u);
  std::unique_ptr<Solution> on_v0 = make_solution_on(fixture, v[0], {o[4]});
  ASSERT_EQ(pool.add_batch(on_v0.get()), 1u);

  std::unique_ptr<Solution> current(fixture.make_solution());
  fill_order_view(*current);
  current->vehicle_resource->occupy(v[2]);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(report.selected_columns, 2);
  EXPECT_EQ(result->loads.size(), 2u);
  EXPECT_EQ(result->unassigned_orders.size(), 2u);
  for (const auto& load : result->loads) {
    EXPECT_NE(load->vehicle, v[2]);
  }
}

TEST(SppTest, CurrentLoadSharesVehicleCapacityWithPoolColumn) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  // 池列 {O2,O3,O4} 占用 V0, 与当前解车次 V0:{O0} 争用同一辆车(V0 只有 1 辆)
  std::unique_ptr<Solution> on_v0 = make_solution_on(fixture, v[0], {o[2], o[3], o[4]});
  ASSERT_EQ(pool.add_batch(on_v0.get()), 1u);

  std::unique_ptr<Solution> current(fixture.make_solution());
  fill_order_view(*current);
  ASSERT_EQ(current->loads.size(), 2u);
  ASSERT_EQ(current->unassigned_orders.size(), 3u);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(result->loads.size(), 2u);
  EXPECT_EQ(result->unassigned_orders.size(), 1u);
  EXPECT_EQ(result->unassigned_orders.count(o[0]->ind), 1u);
}

TEST(SppTest, EqualObjectiveReturnsNull) {
  AlnsRepairFixture fixture;
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  std::unique_ptr<Solution> current = make_three_load_solution(fixture);
  // 池里恰好是当前解的三条车次
  for (const auto& load : current->loads) {
    std::unique_ptr<Solution> single = std::make_unique<Solution>();
    single->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
    single->add_load(fixture.problem()->pd_pattern->deep_copy_load(load.get()));
    ASSERT_EQ(pool.add_batch(single.get()), 1u);
  }

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  EXPECT_EQ(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_FALSE(report.improved);
  EXPECT_EQ(report.status, "Optimal");
  EXPECT_DOUBLE_EQ(report.mip_gap, 0.0);
}

TEST(SppTest, PartialCoverKeepsUncoveredOrdersUnassigned) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  // 池只覆盖 O0、O1: 其余订单保持未指派, 仍可用一条车次替换当前两条单单车次
  std::unique_ptr<Solution> only = make_solution_on(fixture, v[0], {o[0], o[1]});
  ASSERT_EQ(pool.add_batch(only.get()), 1u);

  std::unique_ptr<Solution> current(fixture.make_solution());
  fill_order_view(*current);
  ASSERT_EQ(current->unassigned_orders.size(), 3u);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(report.selected_columns, 1);
  EXPECT_EQ(result->loads.size(), 1u);
  EXPECT_EQ(result->unassigned_orders.size(), 3u);
}

TEST(SppTest, CoversUnassignedOrdersWithCurrentLoadsAsColumns) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  // 池只覆盖 O2: 当前解的两条车次也作为列, SPP 用它们加池列覆盖 O0、O1、O2,
  // 未指派订单从 3 个降到 2 个; 每个未指派订单按默认系数计惩罚, total_obj_val 严格下降
  std::unique_ptr<Solution> only = make_solution_on(fixture, v[2], {o[2]});
  ASSERT_EQ(pool.add_batch(only.get()), 1u);

  std::unique_ptr<Solution> current(fixture.make_solution());
  fill_order_view(*current);
  ASSERT_EQ(current->unassigned_orders.size(), 3u);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(report.selected_columns, 3);
  EXPECT_EQ(result->loads.size(), 3u);
  EXPECT_EQ(result->unassigned_orders.size(), 2u);
}

TEST(SppTest, SinglePhaseWhenInputHasNoUnassignedOrders) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  // 池列 {O0,O1} 的目标值低于当前两条单单车次之和
  std::unique_ptr<Solution> merged = make_solution_on(fixture, v[0], {o[0], o[1]});
  ASSERT_EQ(pool.add_batch(merged.get()), 1u);

  std::unique_ptr<Solution> current = std::make_unique<Solution>();
  current->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  current->add_load(build_load_on(fixture, v[0], {o[0]}), {o[0]});
  current->add_load(build_load_on(fixture, v[1], {o[1]}), {o[1]});
  fill_order_view(*current);
  ASSERT_TRUE(current->unassigned_orders.empty());

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(report.rows, 2u);
  EXPECT_EQ(report.selected_columns, 1);
  EXPECT_EQ(result->loads.size(), 1u);
}

TEST(SppTest, ForwardsHighsLogToLogger) {
  AlnsRepairFixture fixture;
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  std::unique_ptr<Solution> current = make_three_load_solution(fixture);
  for (const auto& load : current->loads) {
    std::unique_ptr<Solution> single = std::make_unique<Solution>();
    single->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
    single->add_load(fixture.problem()->pd_pattern->deep_copy_load(load.get()));
    ASSERT_EQ(pool.add_batch(single.get()), 1u);
  }

  std::ostringstream captured;
  const auto logger = std::make_shared<spdlog::logger>(
      "spp_test", std::make_shared<spdlog::sinks::ostream_sink_mt>(captured));
  SppParam param;
  param.log = true;
  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, param, &report, logger);

  EXPECT_EQ(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_NE(captured.str().find("Presolving model"), std::string::npos);
}

TEST(SppTest, IgnoresPoolColumnsOutsideOrderView) {
  AlnsRepairFixture fixture;
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));
  // 池列只含 O2, 不在输入解的 orders_view 内, 不能作为规划列
  std::unique_ptr<Solution> outside = make_solution_on(fixture, v[2], {o[2]});
  ASSERT_EQ(pool.add_batch(outside.get()), 1u);

  std::unique_ptr<Solution> current = std::make_unique<Solution>();
  current->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  current->add_load(build_load_on(fixture, v[0], {o[0]}), {o[0]});
  fill_order_view(*current);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  EXPECT_EQ(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_EQ(report.rows, 1u);
  EXPECT_EQ(report.columns, 0u);
}

TEST(SppTest, RebuildsPdpPoolColumnWithInterleavedChain) {
  AlnsRepairFixture fixture(PickDropPatternType::kPdp, LoadUnloadPolicyType::kNone);
  const auto& o = fixture.orders();
  const auto& v = fixture.vehicles();
  LoadPool pool(fixture.problem(), make_order_index(fixture));

  // 池列: 覆盖 O0、O1 的交错车次 P0 -> D0 -> P1 -> D1, 占用 V2
  auto pool_sol = std::make_unique<Solution>();
  pool_sol->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  Load::UPtr interleaved = build_load_on(fixture, v[2], {o[0]});
  const Segment seg_o1({o[1]});
  ASSERT_FALSE(fixture.problem()
                   ->pd_pattern->insert_segment_at(interleaved.get(), &seg_o1, InsertSlot{2, 2})
                   .empty());
  interleaved->reset_route_profile();
  fixture.problem()->eval_load(interleaved.get());
  ASSERT_TRUE(interleaved->is_feasible());
  const std::vector<RouteNodeSnapshot> expected = snapshot_route(interleaved.get());
  ASSERT_EQ(expected, (std::vector<RouteNodeSnapshot>{{ActivityType::kPick, {0}},
                                                      {ActivityType::kDrop, {0}},
                                                      {ActivityType::kPick, {1}},
                                                      {ActivityType::kDrop, {1}}}));
  pool_sol->add_load(std::move(interleaved), {o[0], o[1]});
  ASSERT_EQ(pool.add_batch(pool_sol.get()), 1u);

  // 当前解: O2、O3 各一条车次, O0、O1、O4 未指派
  std::unique_ptr<Solution> current = std::make_unique<Solution>();
  current->vehicle_resource = ResourceFactory::create_vehicle_resource(fixture.carrier_manager());
  current->add_load(build_load_on(fixture, v[0], {o[2]}), {o[2]});
  current->add_load(build_load_on(fixture, v[1], {o[3]}), {o[3]});
  current->add_unassigned_orders({o[0], o[1], o[4]});
  fill_order_view(*current);

  SppReport report;
  Solution::UPtr result = run_spp(fixture.problem(), pool, *current, SppParam{}, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.solved);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(result->loads.size(), 3u);
  EXPECT_EQ(result->unassigned_orders.size(), 1u);
  const Load* rebuilt = nullptr;
  for (const auto& load : result->loads) {
    for (const Order* order : load->get_orders()) {
      if (order->ind == 0) {
        rebuilt = load.get();
      }
    }
  }
  ASSERT_NE(rebuilt, nullptr);
  EXPECT_EQ(snapshot_route(rebuilt), expected);
  EXPECT_DOUBLE_EQ(rebuilt->get_obj_val(), pool.entries()[0].obj_val);
}
