/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "bdm_cargo_order.h"
#include "bdm_carrier.h"
#include "bdm_dimension.h"
#include "bdm_dist_matrix.h"
#include "bdm_label.h"
#include "bdm_location.h"
#include "bdm_time_window.h"
#include "bdm_vehicle.h"
#include "bdm_vehicle_model.h"
#include "hc_constraint.h"
#include "hc_location.h"
#include "hc_manager.h"
#include "pdm_context.h"
#include "pdm_load.h"
#include "pdm_load_pd_spmd.h"
#include "pdm_node.h"
#include "pdm_order.h"
#include "pdm_parameter.h"
#include "pdm_time_window_pattern.h"
#include "prob_pattern_pd_spmd.h"
#include "se_scenario.h"

namespace {

// HcTimeWindow::eval 的前推测试: 装配方式与 hc_time_window_slot_precheck_test 保持一致。
class HcTimeWindowEvalTest : public ::testing::Test {
 protected:
  void SetUp() override {
    this->scenario_owner = std::make_unique<Scenario>();
    this->scenario = this->scenario_owner.get();
    this->scenario->dim_manager = std::make_unique<DimensionManager>();
    this->dim_manager = this->scenario->dim_manager.get();
    this->scenario->label_manager = std::make_unique<LabelManager>();
    this->label_manager = this->scenario->label_manager.get();
    this->scenario->location_manager = std::make_unique<LocationManager>(
        this->label_manager->location_labelset.get(), this->dim_manager);
    this->location_manager = this->scenario->location_manager.get();
    this->scenario->vehicle_model_manager = std::make_unique<VehicleModelManager>(
        this->dim_manager, this->label_manager->vehicle_model_labelset.get());
    this->vehicle_model_manager = this->scenario->vehicle_model_manager.get();
    this->scenario->carrier_manager =
        std::make_unique<CarrierManager>(this->label_manager->carrier_labelset.get());
    this->carrier_manager = this->scenario->carrier_manager.get();
    this->scenario->cargo_order_manager = std::make_unique<CargoOrderManager>(
        this->label_manager->order_labelset.get(), this->dim_manager);
    this->cargo_order_manager = this->scenario->cargo_order_manager.get();
    this->dim_manager->create_dimension("weight", "weight", 0);

    auto logger = std::make_shared<spdlog::logger>("hc_time_window_eval_test",
                                                   std::make_shared<spdlog::sinks::null_sink_mt>());
    this->parameter_owner = std::make_unique<Parameter>(logger);
    this->parameter = this->parameter_owner.get();
    this->parameter->plan_datetime_range = std::make_unique<PlanDatetimeRange>();
    this->context_owner = std::make_unique<LoadContext>(this->scenario, this->parameter);
    this->context = this->context_owner.get();
    this->carrier = this->carrier_manager->create_carrier("C0", "carrier");
    this->pattern = std::make_unique<PatternSPMD>(this->parameter);
  }

  // 距离矩阵的边长需覆盖链上全部站点索引
  static constexpr int kDistMatrixLen = 64;

  VehicleModel* MakeVehicleModel(const std::string& code, int ind, DistMatrix* dist_matrix) {
    std::vector<std::int64_t> dim_vals = this->dim_manager->empty_dim_values();
    dim_vals[0] = 100;
    auto vehicle_model = std::make_unique<VehicleModel>(code, code, ind, nullptr, dist_matrix,
                                                        dim_vals, nullptr, nullptr);
    VehicleModel* vehicle_model_ptr = vehicle_model.get();
    this->vehicle_models_.push_back(std::move(vehicle_model));
    return vehicle_model_ptr;
  }

  Vehicle* MakeVehicle(VehicleModel* vehicle_model) {
    return this->carrier_manager->create_vehicle(this->carrier->code, vehicle_model, 1, nullptr,
                                                 nullptr);
  }

  // 全部站点对之间取同一耗时, 便于构造"行驶时间吃掉窗口"的用例
  DistMatrix* MakeDistMatrix(std::int64_t travel_time) {
    auto dist_matrix = std::make_unique<DistMatrix>(0, kDistMatrixLen);
    for (int orig_ind = 0; orig_ind < kDistMatrixLen; ++orig_ind) {
      for (int dest_ind = 0; dest_ind < kDistMatrixLen; ++dest_ind) {
        dist_matrix->set_dist_time(orig_ind, dest_ind, 0, travel_time);
      }
    }
    DistMatrix* dist_matrix_ptr = dist_matrix.get();
    this->dist_matrices_.push_back(std::move(dist_matrix));
    return dist_matrix_ptr;
  }

  Location* MakeLocation(const std::string& code) {
    Location* location = this->location_manager->create_location(code, code, 0.0, 0.0);
    // 站点可用车型 = 当前已创建的全部车型; 未设置时下游会解引用空指针
    location->set_available_vehicle(this->carrier_manager->full_available_vehicle());
    return location;
  }

  Order* MakeOrder(int ind, Location* pick_loc, Location* drop_loc, std::int64_t pick_early,
                   std::int64_t pick_late, std::int64_t drop_early, std::int64_t drop_late) {
    auto* cargo_order = this->cargo_order_manager->create_cargo_order("CO" + std::to_string(ind),
                                                                      "co", pick_loc, drop_loc);
    cargo_order->set_pick_time_window(TimeWindow(pick_early, pick_late));
    cargo_order->set_drop_time_window(TimeWindow(drop_early, drop_late));
    std::vector<std::int64_t> dim_vals = this->dim_manager->empty_dim_values();
    dim_vals[0] = 1;
    auto labelset_value = this->label_manager->order_labelset->empty_labelset_value();
    auto labelset_value_bitset = this->label_manager->order_labelset->empty_labelset_value_bitset();
    cargo_order->create_cargo_sub_order("SUB" + std::to_string(ind), "sub", dim_vals,
                                        std::move(labelset_value), std::move(labelset_value_bitset),
                                        1);
    std::vector<CargoOrder*> cargo_orders = {cargo_order};
    this->orders_.push_back(OrderFactory::creat_order(cargo_orders, ind,
                                                      this->parameter->plan_datetime_range.get(),
                                                      this->scenario, &this->tw_pattern_registry));
    return this->orders_.back().get();
  }

  // 订单全部提货于同一站点: SPMD 下提货侧合并为一个 node
  LoadSPMD* MakeLoad(const std::vector<Order*>& orders) {
    auto load = this->pattern->create_load(this->context);
    for (const Order* order : orders) {
      this->pattern->append_order_to_load(load.get(), order);
    }
    this->loads_.push_back(std::move(load));
    return static_cast<LoadSPMD*>(this->loads_.back().get());
  }

  // 每个节点首个时间窗计划的关键量与计划个数, 用于比较两次前推的结果
  struct PlanSnapshot {
    std::size_t plan_count;
    std::int64_t over_time;
    std::int64_t wait_time;

    bool operator==(const PlanSnapshot& other) const {
      return this->plan_count == other.plan_count && this->over_time == other.over_time &&
             this->wait_time == other.wait_time;
    }
  };

  static std::vector<PlanSnapshot> SnapshotPlans(const Load* load) {
    std::vector<PlanSnapshot> snapshot;
    for (const Node* node : load->unfold_node_linked()) {
      PlanSnapshot plan{node->ptws.size(), 0, 0};
      if (!node->ptws.empty()) {
        plan.over_time = node->ptws[0].over_time;
        plan.wait_time = node->ptws[0].wait_time;
      }
      snapshot.push_back(plan);
    }
    return snapshot;
  }

  std::unique_ptr<Scenario> scenario_owner;
  std::unique_ptr<Parameter> parameter_owner;
  std::unique_ptr<LoadContext> context_owner;
  Scenario* scenario{nullptr};
  DimensionManager* dim_manager{nullptr};
  LabelManager* label_manager{nullptr};
  LocationManager* location_manager{nullptr};
  VehicleModelManager* vehicle_model_manager{nullptr};
  CarrierManager* carrier_manager{nullptr};
  CargoOrderManager* cargo_order_manager{nullptr};
  Parameter* parameter{nullptr};
  LoadContext* context{nullptr};
  Carrier* carrier{nullptr};
  std::unique_ptr<PatternSPMD> pattern;
  TimeWindowPatternRegistry tw_pattern_registry;
  std::vector<Order::UPtr> orders_;
  Load::VecUPtr loads_;
  std::vector<std::unique_ptr<DistMatrix>> dist_matrices_;
  VehicleModel::VecUPtr vehicle_models_;
};

// 链: first_node(车场) → pick → drop1 → drop2 → drop3 → last_node(车场)
TEST_F(HcTimeWindowEvalTest, PropagatesWholeChainWhenFeasible) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 10000, 0, 10000);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 10000, 0, 10000);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 10000, 0, 10000);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, MakeDistMatrix(100)));

  HcTimeWindow time_window({});
  const HardConstrScore score = time_window.eval(load);
  EXPECT_TRUE(score.feasible);
  // 可行路径必须推完整链, 否则下游读 ptws 会拿到空计划
  for (const Node* node : load->unfold_node_linked()) {
    EXPECT_FALSE(node->ptws.empty());
  }
}

// 前段节点超时、后段节点窗口宽裕: 判定必须在第一个超时节点处成立
TEST_F(HcTimeWindowEvalTest, DetectsInfeasibleEarlyNode) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  // 站间耗时 1000: 提货到达 1000 正好压在窗口右端, drop1 到达 2000 已过最晚 500
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 0, 500);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 10000, 0, 10000);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 10000, 0, 10000);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, MakeDistMatrix(1000)));

  HcTimeWindow time_window({});
  EXPECT_FALSE(time_window.eval(load).feasible);
}

// 前段节点可行、尾段节点超时: 前推要走到最后一个节点才能判定
TEST_F(HcTimeWindowEvalTest, DetectsInfeasibleTailNode) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  // 站间耗时 1000: drop3 到达 4000 已过最晚 500
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 10000, 0, 10000);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 10000, 0, 10000);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 10000, 0, 500);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, MakeDistMatrix(1000)));

  HcTimeWindow time_window({});
  EXPECT_FALSE(time_window.eval(load).feasible);
}

// 原地复用 ptws 缓冲后, 重复前推的结果必须与首次一致
TEST_F(HcTimeWindowEvalTest, RepeatedEvalKeepsSamePlans) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 10000, 0, 10000);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 10000, 0, 10000);
  LoadSPMD* load = this->MakeLoad({o1, o2});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, MakeDistMatrix(100)));

  HcTimeWindow time_window({});
  ASSERT_TRUE(time_window.eval(load).feasible);
  const std::vector<PlanSnapshot> first = SnapshotPlans(load);
  ASSERT_TRUE(time_window.eval(load).feasible);
  EXPECT_EQ(SnapshotPlans(load), first);
}

TEST_F(HcTimeWindowEvalTest, RepeatedEvalKeepsInfeasibleVerdict) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 0, 500);
  LoadSPMD* load = this->MakeLoad({o1});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, MakeDistMatrix(1000)));

  HcTimeWindow time_window({});
  EXPECT_FALSE(time_window.eval(load).feasible);
  EXPECT_FALSE(time_window.eval(load).feasible);
}

// 前推在首个不可行节点处返回后, 反向推导仍要拿到整条链的计划
TEST_F(HcTimeWindowEvalTest, InferPlansFillsChainAfterEarlyStop) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  // drop1 在第二个节点即超时, 其后的节点没有经过前推
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 0, 500);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 10000, 0, 10000);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 10000, 0, 10000);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, MakeDistMatrix(1000)));

  HcTimeWindow time_window({});
  ASSERT_FALSE(time_window.eval(load).feasible);

  const std::vector<TimeWindowPlan> plans = load->infer_time_window_plans();
  EXPECT_EQ(plans.size(), load->unfold_node_linked().size());
  for (const Node* node : load->unfold_node_linked()) {
    EXPECT_FALSE(node->ptws.empty());
  }
}

// 完成作业口径: 到达早于 late 但完成超过 late 的路径判不可行
TEST_F(HcTimeWindowEvalTest, FinishByLateRejectsDepartAfterLate) {
  this->parameter->time_window_mode = TimeWindowMode::kFinishByLate;
  Location* pick = this->MakeLocation("L0");
  Location* drop = this->MakeLocation("L1");
  pick->work_plan->set_fixed_pick_time(100);
  drop->work_plan->set_fixed_drop_time(500);
  Order* o1 = this->MakeOrder(0, pick, drop, 0, 1000, 0, 1500);
  LoadSPMD* load = this->MakeLoad({o1});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, this->MakeDistMatrix(1000)));

  HcTimeWindow time_window({});
  // drop 到达 1100、完成 1600, 超过 late 1500
  EXPECT_FALSE(time_window.eval(load).feasible);

  // 开始作业口径下在同一车次可行: 1100 早于 late 1500, 离开超过 late 不算超时
  this->parameter->time_window_mode = TimeWindowMode::kStartByLate;
  EXPECT_TRUE(time_window.eval(load).feasible);
}

// 完成作业口径: 到达区间与离开区间都收在 late 之内
TEST_F(HcTimeWindowEvalTest, FinishByLateCapsDepartureByLate) {
  this->parameter->time_window_mode = TimeWindowMode::kFinishByLate;
  Location* pick = this->MakeLocation("L0");
  Location* drop = this->MakeLocation("L1");
  pick->work_plan->set_fixed_pick_time(100);
  drop->work_plan->set_fixed_drop_time(300);
  Order* o1 = this->MakeOrder(0, pick, drop, 0, 1000, 0, 1500);
  LoadSPMD* load = this->MakeLoad({o1});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, this->MakeDistMatrix(1000)));

  HcTimeWindow time_window({});
  ASSERT_TRUE(time_window.eval(load).feasible);
  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 4);
  // pick: 最早离开 100, 最晚离开 1000; drop 最早到达 1100, 最晚开工 1500 - 300 = 1200
  ASSERT_EQ(nodes[1]->ptws.size(), 1);
  EXPECT_EQ(nodes[1]->ptws[0].early_depart, 100);
  EXPECT_EQ(nodes[1]->ptws[0].late_depart, 1000);
  ASSERT_EQ(nodes[2]->ptws.size(), 1);
  EXPECT_EQ(nodes[2]->ptws[0].early_arr, 1100);
  EXPECT_EQ(nodes[2]->ptws[0].late_arr, 1200);
  EXPECT_EQ(nodes[2]->ptws[0].early_depart, 1400);
  EXPECT_EQ(nodes[2]->ptws[0].late_depart, 1500);
  EXPECT_EQ(nodes[2]->ptws[0].over_time, 0);
}

// 完成作业口径: 窗长小于作业时长的窗口不可用
TEST_F(HcTimeWindowEvalTest, FinishByLateExcludesWindowShorterThanWorkTime) {
  this->parameter->time_window_mode = TimeWindowMode::kFinishByLate;
  Location* pick = this->MakeLocation("L0");
  Location* drop = this->MakeLocation("L1");
  pick->work_plan->set_fixed_pick_time(100);
  drop->work_plan->set_fixed_drop_time(2000);
  Order* o1 = this->MakeOrder(0, pick, drop, 0, 1000, 0, 1500);
  LoadSPMD* load = this->MakeLoad({o1});
  load->vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, this->MakeDistMatrix(1000)));

  HcTimeWindow time_window({});
  // drop 的窗长 1500 小于固定卸货时长 2000, 整窗被剔除
  EXPECT_FALSE(time_window.eval(load).feasible);

  // 开始作业口径下该窗口仍可用: 1100 到达早于 late 1500
  this->parameter->time_window_mode = TimeWindowMode::kStartByLate;
  EXPECT_TRUE(time_window.eval(load).feasible);
}

}  // namespace
