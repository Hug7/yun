/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_route_elimination.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "algo_alns_repair_fixture.h"
#include "pdm_solution.h"

namespace {

class AlgoRouteEliminationTest : public ::testing::Test {
 protected:
  /** @brief 夹具只有 1 个车型 "VM"; dim 0 = weight 能力 */
  void set_vehicle_capacity(const std::int64_t capacity) const {
    this->fixture.scenario()->vehicle_model_manager->vehicle_models.front()->dim_vals[0] = capacity;
  }

  AlnsRepairFixture fixture;
};

}  // namespace

// ====== 字典序 key ======

TEST(AlgoRouteEliminationKeyTest, ComparesUnassignedBeforeLoads) {
  const SolutionKey worse{2, 1, 0.0};
  const SolutionKey better{1, 5, 1e9};
  EXPECT_TRUE(solution_key_less(better, worse, 1e-9));
  EXPECT_FALSE(solution_key_less(worse, better, 1e-9));
}

TEST(AlgoRouteEliminationKeyTest, ComparesLoadsBeforeCost) {
  const SolutionKey fewer{0, 1, 500.0};
  const SolutionKey more{0, 2, 1.0};
  EXPECT_TRUE(solution_key_less(fewer, more, 1e-9));
  EXPECT_FALSE(solution_key_less(more, fewer, 1e-9));
}

TEST(AlgoRouteEliminationKeyTest, CostOnlyMattersWhenCountsEqual) {
  const SolutionKey cheaper{0, 1, 1.0};
  const SolutionKey pricier{0, 1, 2.0};
  EXPECT_TRUE(solution_key_less(cheaper, pricier, 1e-9));
  EXPECT_FALSE(solution_key_less(pricier, cheaper, 1e-9));
}

TEST(AlgoRouteEliminationKeyTest, TreatsCostDifferenceBelowEpsAsEqual) {
  const SolutionKey lhs{0, 1, 1.0};
  const SolutionKey rhs{0, 1, 1.0 + 1e-12};
  EXPECT_FALSE(solution_key_less(lhs, rhs, 1e-9));
  EXPECT_FALSE(solution_key_less(rhs, lhs, 1e-9));
}

// ====== 内核: DeleteRoute 主循环 ======

TEST_F(AlgoRouteEliminationTest, DeletesRouteAndMergesItsOrders) {
  std::unique_ptr<Solution> input = this->fixture.make_solution();
  ASSERT_EQ(input->loads.size(), 2U);
  ASSERT_EQ(input->unassigned_orders.size(), 3U);

  const RouteEliminationParam param;
  RouteEliminationReport report;
  Solution::UPtr result = eliminate_routes(this->fixture.problem(), this->fixture.load_editor(),
                                           input.get(), param, &report);

  ASSERT_NE(result, nullptr);
  // 少一条车次, 未指派数不增
  EXPECT_LT(result->loads.size(), input->loads.size());
  EXPECT_LE(result->unassigned_orders.size(), input->unassigned_orders.size());
  EXPECT_EQ(report.initial_loads, 2U);
  EXPECT_EQ(report.final_loads, result->loads.size());
  EXPECT_GE(report.deleted_routes, 1);
  EXPECT_GE(report.rounds, 1);
  EXPECT_TRUE(report.improved);
  // 写回条件: 每条车次都通过 eval_load
  for (Load* load : result->loads) {
    EXPECT_TRUE(load->is_feasible());
  }
  // 输入解只读
  EXPECT_EQ(input->loads.size(), 2U);
  EXPECT_EQ(input->unassigned_orders.size(), 3U);
  EXPECT_EQ(result->vehicle_resource.get() == input->vehicle_resource.get(), false);
}

TEST_F(AlgoRouteEliminationTest, PlacesInputUnassignedOrdersWhenDeletingRoute) {
  // 输入自带 3 个未指派订单; 删车次时把它们一并插回, 未指派数应降为 0
  std::unique_ptr<Solution> input = this->fixture.make_solution();
  ASSERT_EQ(input->loads.size(), 2U);
  ASSERT_EQ(input->unassigned_orders.size(), 3U);
  std::size_t input_order_count = input->unassigned_orders.size();
  for (Load* load : input->loads) {
    input_order_count += load->get_orders().size();
  }

  const RouteEliminationParam param;
  RouteEliminationReport report;
  Solution::UPtr result = eliminate_routes(this->fixture.problem(), this->fixture.load_editor(),
                                           input.get(), param, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_TRUE(report.improved);
  EXPECT_EQ(result->loads.size(), 1U);
  EXPECT_EQ(report.final_loads, 1U);
  EXPECT_TRUE(result->unassigned_orders.empty());
  EXPECT_EQ(report.final_unassigned, 0U);
  for (Load* load : result->loads) {
    EXPECT_TRUE(load->is_feasible());
  }
  std::size_t result_order_count = result->unassigned_orders.size();
  for (Load* load : result->loads) {
    result_order_count += load->get_orders().size();
  }
  EXPECT_EQ(result_order_count, input_order_count);
}

TEST_F(AlgoRouteEliminationTest, KeepsInputWhenNoStrictImprovement) {
  // 只有 1 个车次: 删掉后订单无处可去, 未指派 +1, 字典序严格更差 -> 不改进
  std::unique_ptr<Solution> input = this->fixture.make_solution();
  input->remove_load_by_ind(1);
  ASSERT_EQ(input->loads.size(), 1U);
  ASSERT_EQ(input->unassigned_orders.size(), 4U);
  const double input_obj = this->fixture.problem()->total_obj_val(*input);

  const RouteEliminationParam param;
  RouteEliminationReport report;
  Solution::UPtr result = eliminate_routes(this->fixture.problem(), this->fixture.load_editor(),
                                           input.get(), param, &report);

  EXPECT_EQ(result->loads.size(), 1U);
  EXPECT_EQ(result->unassigned_orders.size(), 4U);
  EXPECT_DOUBLE_EQ(this->fixture.problem()->total_obj_val(*result), input_obj);
  EXPECT_FALSE(report.improved);
}

// ====== 有界弹出: 单弹出 ======

TEST_F(AlgoRouteEliminationTest, EjectsOneCustomerToInsert) {
  this->set_vehicle_capacity(40);
  const std::vector<Order*>& orders = this->fixture.orders();
  const Order* resident = orders[3];  // O3: weight 20, drop L3
  const Order* retained = orders[0];  // O0: weight 10, drop L2
  const Order* incoming = orders[4];  // O4: weight 30, drop L1
  // 目标车次装 O3+O0=30: 容量 40, 插入 O4(30) 后 60 > 40; 只能抽出 O3(20) -> 10+30=40 可行
  std::unique_ptr<Load> target(
      this->fixture.load_editor()->build({resident, retained}, this->fixture.vehicles().front()));
  ASSERT_NE(target, nullptr);
  ASSERT_TRUE(target->is_feasible());
  ASSERT_EQ(target->get_order_count(), 2);

  VehicleResource::UPtr vehicle_resource(
      ResourceFactory::create_vehicle_resource(this->fixture.carrier_manager()));
  vehicle_resource->occupy(target->vehicle);

  const RouteEliminationParam param;
  std::vector<const Order*> ejected;
  std::unique_ptr<Load> landed(route_elimination_detail::try_insert_with_eject(
      this->fixture.problem(), this->fixture.load_editor(), target.get(), incoming,
      *vehicle_resource, param, nullptr, &ejected));

  ASSERT_NE(landed, nullptr);
  EXPECT_TRUE(landed->is_feasible());
  ASSERT_EQ(ejected.size(), 1U);
  EXPECT_EQ(ejected.front(), resident);
  EXPECT_EQ(landed->get_order_count(), 2);
  const std::vector<const Order*> landed_orders = landed->get_orders();
  EXPECT_NE(std::find(landed_orders.begin(), landed_orders.end(), incoming), landed_orders.end());
  EXPECT_NE(std::find(landed_orders.begin(), landed_orders.end(), retained), landed_orders.end());
  EXPECT_EQ(std::find(landed_orders.begin(), landed_orders.end(), resident), landed_orders.end());
  // 目标车次未被修改
  EXPECT_TRUE(target->is_feasible());
  EXPECT_EQ(target->get_order_count(), 2);
  const std::vector<const Order*> target_orders = target->get_orders();
  EXPECT_NE(std::find(target_orders.begin(), target_orders.end(), resident), target_orders.end());
}

// ====== 有界弹出: 多弹出与束宽 ======

TEST_F(AlgoRouteEliminationTest, RequiresTwoEjectsWhenNoSingleEjectFits) {
  this->set_vehicle_capacity(40);
  const std::vector<Order*>& orders = this->fixture.orders();
  // 满载 40: O1(10) + O2(10) + O3(20); 插入 O4(30) 需抽出 30 才能降到 40:
  // 单个客户最大 20 不够, 必须抽 2 个(O3 + 任一 10)
  const std::vector<const Order*> residents{orders[1], orders[2], orders[3]};
  std::unique_ptr<Load> target(
      this->fixture.load_editor()->build(residents, this->fixture.vehicles().front()));
  ASSERT_NE(target, nullptr);
  ASSERT_TRUE(target->is_feasible());
  ASSERT_EQ(target->get_order_count(), 3);

  VehicleResource::UPtr vehicle_resource(
      ResourceFactory::create_vehicle_resource(this->fixture.carrier_manager()));
  vehicle_resource->occupy(target->vehicle);

  RouteEliminationParam narrow;
  narrow.max_eject_per_insert = 1;
  std::vector<const Order*> ejected;
  EXPECT_EQ(route_elimination_detail::try_insert_with_eject(
                this->fixture.problem(), this->fixture.load_editor(), target.get(), orders[4],
                *vehicle_resource, narrow, nullptr, &ejected),
            nullptr);

  RouteEliminationParam wide;
  wide.max_eject_per_insert = 2;
  std::unique_ptr<Load> landed(route_elimination_detail::try_insert_with_eject(
      this->fixture.problem(), this->fixture.load_editor(), target.get(), orders[4],
      *vehicle_resource, wide, nullptr, &ejected));
  ASSERT_NE(landed, nullptr);
  EXPECT_TRUE(landed->is_feasible());
  EXPECT_EQ(ejected.size(), 2U);
  EXPECT_LE(ejected.size(), static_cast<std::size_t>(wide.max_eject_per_insert));
}

TEST_F(AlgoRouteEliminationTest, BeamWidthOneStillFindsSingleEject) {
  this->set_vehicle_capacity(40);
  const std::vector<Order*>& orders = this->fixture.orders();
  // 满载 30: O3(20) + O1(10); 插入 O4(30) 需抽出 O3, 即使 beam_width=1 也要能找到
  std::unique_ptr<Load> target(
      this->fixture.load_editor()->build({orders[3], orders[1]}, this->fixture.vehicles().front()));
  ASSERT_NE(target, nullptr);
  ASSERT_EQ(target->get_order_count(), 2);
  VehicleResource::UPtr vehicle_resource(
      ResourceFactory::create_vehicle_resource(this->fixture.carrier_manager()));
  vehicle_resource->occupy(target->vehicle);

  RouteEliminationParam param;
  param.beam_width = 1;
  std::vector<const Order*> ejected;
  std::unique_ptr<Load> landed(route_elimination_detail::try_insert_with_eject(
      this->fixture.problem(), this->fixture.load_editor(), target.get(), orders[4],
      *vehicle_resource, param, nullptr, &ejected));
  ASSERT_NE(landed, nullptr);
  EXPECT_TRUE(landed->is_feasible());
  EXPECT_LE(ejected.size(), static_cast<std::size_t>(param.max_eject_per_insert));
}

TEST_F(AlgoRouteEliminationTest, GlsPenaltyChangesBeamChoice) {
  // 容量 30: 目标车次 O3(20)+O1(10) 满载; 插入 O2(10) 时抽出 O3 或 O1 都能落地,
  // 基线两个候选评分相同, 按目标值取舍; 把基线选中的客户惩罚提到 2 后应改弹另一个客户
  this->set_vehicle_capacity(30);
  const std::vector<Order*>& orders = this->fixture.orders();
  const Order* resident_a = orders[3];  // O3: weight 20
  const Order* resident_b = orders[1];  // O1: weight 10
  const Order* incoming = orders[2];    // O2: weight 10
  std::unique_ptr<Load> target(this->fixture.load_editor()->build(
      {resident_a, resident_b}, this->fixture.vehicles().front()));
  ASSERT_NE(target, nullptr);
  ASSERT_TRUE(target->is_feasible());
  ASSERT_EQ(target->get_order_count(), 2);

  VehicleResource::UPtr vehicle_resource(
      ResourceFactory::create_vehicle_resource(this->fixture.carrier_manager()));
  vehicle_resource->occupy(target->vehicle);

  const RouteEliminationParam param;
  std::vector<const Order*> baseline_ejected;
  std::unique_ptr<Load> baseline(route_elimination_detail::try_insert_with_eject(
      this->fixture.problem(), this->fixture.load_editor(), target.get(), incoming,
      *vehicle_resource, param, nullptr, &baseline_ejected));
  ASSERT_NE(baseline, nullptr);
  ASSERT_EQ(baseline_ejected.size(), 1U);
  const Order* baseline_resident = baseline_ejected.front();
  const Order* other_resident = baseline_resident == resident_a ? resident_b : resident_a;

  std::unordered_map<const Order*, int> penalty{{baseline_resident, 2}};
  std::vector<const Order*> penalized_ejected;
  std::unique_ptr<Load> penalized(route_elimination_detail::try_insert_with_eject(
      this->fixture.problem(), this->fixture.load_editor(), target.get(), incoming,
      *vehicle_resource, param, &penalty, &penalized_ejected));
  ASSERT_NE(penalized, nullptr);
  ASSERT_EQ(penalized_ejected.size(), 1U);
  EXPECT_EQ(penalized_ejected.front(), other_resident);

  // gls_beta = 0 时惩罚不参与评分, 回到基线选择
  RouteEliminationParam no_gls = param;
  no_gls.gls_beta = 0.0;
  std::vector<const Order*> unweighted_ejected;
  std::unique_ptr<Load> unweighted(route_elimination_detail::try_insert_with_eject(
      this->fixture.problem(), this->fixture.load_editor(), target.get(), incoming,
      *vehicle_resource, no_gls, &penalty, &unweighted_ejected));
  ASSERT_NE(unweighted, nullptr);
  ASSERT_EQ(unweighted_ejected.size(), 1U);
  EXPECT_EQ(unweighted_ejected.front(), baseline_resident);
}

TEST_F(AlgoRouteEliminationTest, WholeSolutionEjectionKeepsUnassignedInvariant) {
  // 整解路径: 任何被接受的候选都不增加未指派数, 且抽出客户最终都插回
  std::unique_ptr<Solution> input = this->fixture.make_solution();
  const RouteEliminationParam param;
  RouteEliminationReport report;
  Solution::UPtr result = eliminate_routes(this->fixture.problem(), this->fixture.load_editor(),
                                           input.get(), param, &report);
  EXPECT_LE(result->unassigned_orders.size(), input->unassigned_orders.size());
  EXPECT_EQ(result->unassigned_orders.size(), report.final_unassigned);
  for (Load* load : result->loads) {
    EXPECT_TRUE(load->is_feasible());
  }
  // 订单守恒: 车次上的订单 + 未指派订单不因消除而增减
  std::size_t input_order_count = input->unassigned_orders.size();
  for (Load* load : input->loads) {
    input_order_count += load->get_orders().size();
  }
  std::size_t result_order_count = result->unassigned_orders.size();
  for (Load* load : result->loads) {
    result_order_count += load->get_orders().size();
  }
  EXPECT_EQ(result_order_count, input_order_count);
  if (report.improved) {
    EXPECT_LT(result->loads.size(), input->loads.size());
  }
}

TEST_F(AlgoRouteEliminationTest, LargePoolRetryCountKeepsUnassignedInvariant) {
  // 池订单插回失败会放回池底重试; 重试次数很大时仍保持"未指派数不增 + 订单守恒 + 车次可行"
  this->set_vehicle_capacity(40);
  std::unique_ptr<Solution> input = this->fixture.make_solution();
  RouteEliminationParam param;
  param.max_pool_retries = 100;
  RouteEliminationReport report;
  Solution::UPtr result = eliminate_routes(this->fixture.problem(), this->fixture.load_editor(),
                                           input.get(), param, &report);
  EXPECT_LE(result->unassigned_orders.size(), input->unassigned_orders.size());
  EXPECT_LE(result->loads.size(), input->loads.size());
  EXPECT_EQ(result->unassigned_orders.size(), report.final_unassigned);
  for (Load* load : result->loads) {
    EXPECT_TRUE(load->is_feasible());
  }
  std::size_t input_order_count = input->unassigned_orders.size();
  for (Load* load : input->loads) {
    input_order_count += load->get_orders().size();
  }
  std::size_t result_order_count = result->unassigned_orders.size();
  for (Load* load : result->loads) {
    result_order_count += load->get_orders().size();
  }
  EXPECT_EQ(result_order_count, input_order_count);
}

TEST_F(AlgoRouteEliminationTest, SingleResidentTargetReturnsNullptr) {
  this->set_vehicle_capacity(40);
  const std::vector<Order*>& orders = this->fixture.orders();
  const Order* resident = orders[3];  // O3: weight 20, drop L3
  const Order* incoming = orders[4];  // O4: weight 30, drop L1
  // 目标车次只装 O3: 容量 40, 插入 O4(30) 后 50 > 40; 抽出 O3 会得到空车次, 不允许
  std::unique_ptr<Load> target(
      this->fixture.load_editor()->build({resident}, this->fixture.vehicles().front()));
  ASSERT_NE(target, nullptr);
  ASSERT_TRUE(target->is_feasible());

  VehicleResource::UPtr vehicle_resource(
      ResourceFactory::create_vehicle_resource(this->fixture.carrier_manager()));
  vehicle_resource->occupy(target->vehicle);

  const RouteEliminationParam param;
  std::vector<const Order*> ejected;
  std::unique_ptr<Load> landed(route_elimination_detail::try_insert_with_eject(
      this->fixture.problem(), this->fixture.load_editor(), target.get(), incoming,
      *vehicle_resource, param, nullptr, &ejected));

  EXPECT_EQ(landed, nullptr);
  EXPECT_TRUE(ejected.empty());
}

TEST_F(AlgoRouteEliminationTest, MultiStartRandomOrderKeepsInvariants) {
  // 多起点: 起点 0 走确定性单趟, 其余起点随机化车次顺序, 按解键取最优;
  // 预算截断 (budget=1) 时随机起点才会探索不同组合
  this->set_vehicle_capacity(40);
  this->fixture.parameter()->global_seed = 2026;
  std::unique_ptr<Solution> input = this->fixture.make_solution();
  RouteEliminationParam param;
  param.starts = 8;
  param.max_delete_routes = 1;
  RouteEliminationReport report;
  Solution::UPtr result = eliminate_routes(this->fixture.problem(), this->fixture.load_editor(),
                                           input.get(), param, &report);

  ASSERT_NE(result, nullptr);
  EXPECT_LE(result->loads.size(), input->loads.size());
  EXPECT_LE(result->unassigned_orders.size(), input->unassigned_orders.size());
  EXPECT_EQ(result->loads.size(), report.final_loads);
  EXPECT_EQ(result->unassigned_orders.size(), report.final_unassigned);
  for (Load* load : result->loads) {
    EXPECT_TRUE(load->is_feasible());
  }
  std::size_t input_order_count = input->unassigned_orders.size();
  for (Load* load : input->loads) {
    input_order_count += load->get_orders().size();
  }
  std::size_t result_order_count = result->unassigned_orders.size();
  for (Load* load : result->loads) {
    result_order_count += load->get_orders().size();
  }
  EXPECT_EQ(result_order_count, input_order_count);

  // 起点 0 与 starts = 1 的单趟一致 -> 多起点结果不劣于单趟
  RouteEliminationParam single_param;
  single_param.max_delete_routes = 1;
  Solution::UPtr single = eliminate_routes(this->fixture.problem(), this->fixture.load_editor(),
                                           input.get(), single_param, &report);
  ASSERT_NE(single, nullptr);
  EXPECT_FALSE(solution_key_less(make_solution_key(*result, *this->fixture.problem()),
                                 make_solution_key(*single, *this->fixture.problem()), param.eps));

  // global_seed + 起点种子固定 -> 同输入重复调用结果一致
  Solution::UPtr again = eliminate_routes(this->fixture.problem(), this->fixture.load_editor(),
                                          input.get(), param, &report);
  ASSERT_NE(again, nullptr);
  EXPECT_EQ(again->loads.size(), result->loads.size());
  EXPECT_EQ(again->unassigned_orders.size(), result->unassigned_orders.size());
  EXPECT_DOUBLE_EQ(this->fixture.problem()->total_obj_val(*again),
                   this->fixture.problem()->total_obj_val(*result));
}
