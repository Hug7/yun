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
#include <utility>
#include <vector>

#include "bdm_available_vehicle.h"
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
#include "prob_pattern.h"
#include "prob_pattern_pd_spmd.h"
#include "se_scenario.h"

namespace {

// 槽位预检测试只需要 scenario 中与 order/load/node 相关的最小基建，
// 与 hc_precheck_test 保持同一套装配方式。
class HcTimeWindowSlotPrecheckTest : public ::testing::Test {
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

    auto logger = std::make_shared<spdlog::logger>("hc_time_window_slot_precheck_test",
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
TEST_F(HcTimeWindowSlotPrecheckTest, PrunesSlotBeforePreviousWindow) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 100, 200);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 1000, 10, 20);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 1000, 500, 600);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});

  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 6);
  // 前驱最快也要 100 才能开始, 本节点最晚 20
  const std::vector<const Node*> changed = {nodes[3]};
  const HcTimeWindow time_window({});
  const HcSlotPrecheckInput input{.load = load, .changed_nodes = changed};
  EXPECT_EQ(time_window.precheck_slot(input), HcPrecheckVerdict::kInfeasible);

  // 同一判据在可以依次服务时不给结论, 只交回 eval
  const std::vector<const Node*> compatible = {nodes[4]};
  EXPECT_EQ(time_window.precheck_slot({.load = load, .changed_nodes = compatible}),
            HcPrecheckVerdict::kUnknown);
}

TEST_F(HcTimeWindowSlotPrecheckTest, PrunesSlotAfterNextWindow) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 100, 200);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 1000, 700, 800);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 1000, 500, 600);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});

  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 6);
  // 本节点最早 700 才能开始, 后继最晚 600
  const std::vector<const Node*> changed = {nodes[3]};
  const HcTimeWindow time_window({});
  EXPECT_EQ(time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kInfeasible);
}

TEST_F(HcTimeWindowSlotPrecheckTest, PrunesMergedNodeWithEmptyIntersection) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Order* o1 = this->MakeOrder(0, pick, drop1, 100, 200, 0, 1000);
  Order* o2 = this->MakeOrder(1, pick, drop2, 300, 400, 0, 1000);
  LoadSPMD* load = this->MakeLoad({o1, o2});

  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 5);
  // 提货侧合并后窗口交集为空
  const std::vector<const Node*> changed = {nodes[1]};
  const HcTimeWindow time_window({});
  EXPECT_EQ(time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kInfeasible);
}

TEST_F(HcTimeWindowSlotPrecheckTest, ManagerGatesSlotPrecheckByFlag) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 100, 200);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 1000, 10, 20);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 1000, 500, 600);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});

  const std::vector<Node*> nodes = load->unfold_node_linked();
  const std::vector<const Node*> changed = {nodes[3]};
  HardConstraintManager manager(this->scenario, this->parameter);

  // 开关关闭时不做推断, 交回 eval
  EXPECT_EQ(manager.precheck_slot(load, changed), HcPrecheckVerdict::kUnknown);
  manager.precheck_enabled = true;
  EXPECT_EQ(manager.precheck_slot(load, changed), HcPrecheckVerdict::kInfeasible);
  // 没有受影响节点时不推断
  EXPECT_EQ(manager.precheck_slot(load, std::vector<const Node*>{}), HcPrecheckVerdict::kUnknown);
}

TEST_F(HcTimeWindowSlotPrecheckTest, PrunesSlotWhenTravelTimeEatsWindow) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 100, 200);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 1000, 300, 400);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 1000, 2000, 2100);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});
  Vehicle* vehicle = this->MakeVehicle(this->MakeVehicleModel("truck", 0, MakeDistMatrix(1000)));
  load->vehicle = vehicle;

  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 6);
  const std::vector<const Node*> changed = {nodes[3]};
  // 矩阵由约束自身持有: 与车辆占用无关, 来自场景里全部车型的距离矩阵
  const HcTimeWindow time_window({vehicle->get_dist_matrix()});
  // 只看窗口时 100 ≤ 400 ≤ 2100 可以依次服务; 加上前驱到本节点 1000 的行驶时间后赶不上
  EXPECT_EQ(time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kInfeasible);
}

TEST_F(HcTimeWindowSlotPrecheckTest, ManagerTakesMatricesFromScenarioNotFromLoadVehicle) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 100, 200);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 1000, 300, 400);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 1000, 2000, 2100);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});
  // 矩阵登记在场景的车型上, load 自身不带车型: 判据只依赖场景静态数据
  VehicleModel* vehicle_model = this->vehicle_model_manager->create_vehicle_model(
      "truck", "truck", nullptr, MakeDistMatrix(1000));
  ASSERT_NE(vehicle_model, nullptr);

  const std::vector<Node*> nodes = load->unfold_node_linked();
  const std::vector<const Node*> changed = {nodes[3]};
  HardConstraintManager manager(this->scenario, this->parameter);
  manager.precheck_enabled = true;
  EXPECT_EQ(manager.precheck_slot(load, changed), HcPrecheckVerdict::kInfeasible);

  // 换不换 load 的车型都不影响结论
  load->vehicle = this->MakeVehicle(vehicle_model);
  EXPECT_EQ(manager.precheck_slot(load, changed), HcPrecheckVerdict::kInfeasible);
}

TEST_F(HcTimeWindowSlotPrecheckTest, PrunesBySmallestTravelTimeAcrossMatrices) {
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 100, 200);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 1000, 300, 400);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 1000, 2000, 2100);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});

  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 6);
  const std::vector<const Node*> changed = {nodes[3]};

  // 只有 1000 的慢矩阵时, 前驱赶不上本节点
  const HcTimeWindow slow_time_window({MakeDistMatrix(1000)});
  EXPECT_EQ(slow_time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kInfeasible);

  // 任一车型能跑完就不该被剪: 最短行驶时间取自全部矩阵
  const HcTimeWindow mixed_time_window({MakeDistMatrix(1000), MakeDistMatrix(100)});
  EXPECT_EQ(mixed_time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kUnknown);
}

// 完成作业口径: 窗内放不下作业的节点直接判不可行
TEST_F(HcTimeWindowSlotPrecheckTest, FinishByLatePrunesNodeWhoseWindowCannotFitWorkTime) {
  this->parameter->time_window_mode = TimeWindowMode::kFinishByLate;
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  // drop2 的窗 [130, 150] 窗长 20 小于固定卸货时长 30, 窗口不可用
  drop2->work_plan->set_fixed_drop_time(30);
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 100, 200);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 1000, 130, 150);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 1000, 500, 600);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});

  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 6);
  const std::vector<const Node*> changed = {nodes[3]};
  const HcTimeWindow time_window({});
  EXPECT_EQ(time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kInfeasible);

  // 开始作业口径下窗口可用, 不给出结论
  this->parameter->time_window_mode = TimeWindowMode::kStartByLate;
  EXPECT_EQ(time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kUnknown);
}

// 完成作业口径: 节点包络上界为 late - work_time
TEST_F(HcTimeWindowSlotPrecheckTest, FinishByLateShiftsLatestStartByWorkTime) {
  this->parameter->time_window_mode = TimeWindowMode::kFinishByLate;
  Location* pick = this->MakeLocation("L0");
  Location* drop1 = this->MakeLocation("L1");
  Location* drop2 = this->MakeLocation("L2");
  Location* drop3 = this->MakeLocation("L3");
  // drop2 窗 [130, 200], 固定卸货 20: 最晚开始 180
  drop2->work_plan->set_fixed_drop_time(20);
  Order* o1 = this->MakeOrder(0, pick, drop1, 0, 1000, 190, 210);
  Order* o2 = this->MakeOrder(1, pick, drop2, 0, 1000, 130, 200);
  Order* o3 = this->MakeOrder(2, pick, drop3, 0, 1000, 500, 600);
  LoadSPMD* load = this->MakeLoad({o1, o2, o3});

  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 6);
  const std::vector<const Node*> changed = {nodes[3]};
  const HcTimeWindow time_window({});
  // 前驱 drop1 最早 190 才能开始, 晚于 drop2 的最晚开始 180
  EXPECT_EQ(time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kInfeasible);

  // 开始作业口径下最晚开始为 200, 190 不晚于它, 不给出结论
  this->parameter->time_window_mode = TimeWindowMode::kStartByLate;
  EXPECT_EQ(time_window.precheck_slot({.load = load, .changed_nodes = changed}),
            HcPrecheckVerdict::kUnknown);
}

// 完成作业口径: 包络跳过不可用窗口, 下界取最早可用窗口的 early, 上界取最晚可用窗口的 late -
// work_time
TEST_F(HcTimeWindowSlotPrecheckTest, FinishByLateEnvelopeSkipsUnusableWindows) {
  this->parameter->time_window_mode = TimeWindowMode::kFinishByLate;
  Location* pick = this->MakeLocation("L0");
  Location* drop = this->MakeLocation("L1");
  // drop 有三段日历时窗, 窗长依次为 100、300、100; 固定卸货 150 只放得下中间一段
  drop->work_plan->set_fixed_drop_time(150);
  auto calendar = std::make_unique<Calendar>(CalendarTimeRangeType::kDaily);
  std::vector<std::pair<int, int>> ranges = {{0, 100}, {1000, 1300}, {2000, 2100}};
  calendar->set_one_day_time_ranges(0, ranges);
  drop->work_plan->set_calendar(std::move(calendar), CalendarType::kDrop);
  Order* o1 = this->MakeOrder(0, pick, drop, 0, 10000, 0, 86399);
  LoadSPMD* load = this->MakeLoad({o1});

  const std::vector<Node*> nodes = load->unfold_node_linked();
  ASSERT_EQ(nodes.size(), 4);
  const std::vector<TimeWindow> windows = nodes[2]->intersection_time_windows();
  ASSERT_EQ(windows.size(), 3);
  ASSERT_EQ(windows[0].late - windows[0].early, 100);
  ASSERT_EQ(windows[1].late - windows[1].early, 300);
  ASSERT_EQ(windows[2].late - windows[2].early, 100);

  const TimeWindowEnvelope envelope = load->node_time_window_envelope(nodes[2]);
  EXPECT_TRUE(envelope.feasible);
  EXPECT_EQ(envelope.early, windows[1].early);
  EXPECT_EQ(envelope.late, windows[1].late - 150);

  // 开始作业口径下三段窗口都可用, 包络覆盖首尾两段
  this->parameter->time_window_mode = TimeWindowMode::kStartByLate;
  const TimeWindowEnvelope start_envelope = load->node_time_window_envelope(nodes[2]);
  EXPECT_TRUE(start_envelope.feasible);
  EXPECT_EQ(start_envelope.early, windows[0].early);
  EXPECT_EQ(start_envelope.late, windows[2].late);
}

}  // namespace
