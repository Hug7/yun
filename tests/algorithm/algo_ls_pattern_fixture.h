/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>
#include <yaml-cpp/yaml.h>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "algo_ls.h"
#include "algo_ls_move_adapter.h"
#include "algo_ls_operator.h"
#include "bdm_available_vehicle.h"
#include "bdm_cargo_order.h"
#include "bdm_carrier.h"
#include "bdm_dimension.h"
#include "bdm_dist_matrix.h"
#include "bdm_label.h"
#include "bdm_location.h"
#include "bdm_vehicle.h"
#include "bdm_vehicle_model.h"
#include "c_yaml_utils.h"
#include "pdm_load.h"
#include "pdm_order.h"
#include "pdm_parameter.h"
#include "pdm_resource.h"
#include "pdm_solution.h"
#include "prob_load_editor.h"
#include "prob_problem.h"
#include "sc_constraint_code.h"
#include "se_scenario.h"

/**
 * @brief 四种 pick/drop 模式共用的 local search 内存夹具
 * @details 场景与 AlnsRepairFixture 相同(站点 L1..L6、距离 dist(i,j)=i*10+j、3 辆车、
 *          距离软约束), 但订单的提货与卸货站点各不相同, 让 MPMD / PDP 两侧都有多个节点:
 *          O0: L1->L4  O1: L2->L4  O2: L2->L5  O3: L3->L5  O4: L3->L6
 *          SPMD 用 {O0,O1,O2} 时提货站点不同, 需按站点分组; MPSD 同理按卸货站点分组。
 */
class LsPatternFixture {
 public:
  struct Group {
    std::vector<int> orders;
    int vehicle_ind;
  };

  static constexpr int kMatrixLen = 7;

  explicit LsPatternFixture(PickDropPatternType pattern,
                            LoadUnloadPolicyType policy = LoadUnloadPolicyType::kNone);

  [[nodiscard]] Problem* problem() const { return this->problem_; }

  [[nodiscard]] const std::vector<const Order*>& orders() const { return this->orders_; }

  [[nodiscard]] std::unique_ptr<Solution> make_solution(const std::vector<Group>& groups) const;

  /** @brief 当前解上全部结构合法的候选 move(relocate / exchange / reverse 三类算子) */
  [[nodiscard]] std::vector<LsMove> all_moves(const Solution& sol,
                                              const LsMoveAdapter& move_adapter) const;

  /** @brief 结构测试用算子集: relocate / or-opt / exchange / 2-opt / 2-opt* 各一档 */
  [[nodiscard]] static std::vector<LsOperatorParam> all_operator_params();

 private:
  void init_scenario();
  void init_locations_and_matrix();
  void init_vehicles();
  void init_parameter(PickDropPatternType pattern, LoadUnloadPolicyType policy);
  void init_orders();
  [[nodiscard]] Order::UPtr make_order(int order_ind, Location* pick_loc, Location* drop_loc);

  Scenario* scenario_{nullptr};
  DimensionManager* dim_manager_{nullptr};
  LabelManager* label_manager_{nullptr};
  LocationManager* location_manager_{nullptr};
  CarrierManager* carrier_manager_{nullptr};
  CargoOrderManager* cargo_order_manager_{nullptr};
  DistMatrixManager* dist_matrix_manager_{nullptr};
  VehicleModelManager* vehicle_model_manager_{nullptr};
  Problem* problem_{nullptr};

  std::unique_ptr<Scenario> scenario_owner_;
  std::unique_ptr<Parameter> parameter_owner_;
  std::unique_ptr<Problem> problem_owner_;
  std::unique_ptr<LoadEditor> load_editor_owner_;
  std::unique_ptr<AvailableVehicle> available_vehicle_;
  std::vector<Location*> locations_;
  std::vector<Vehicle*> vehicles_;
  std::vector<const Order*> orders_;
  std::vector<Order::UPtr> orders_owner_;
};

inline LsPatternFixture::LsPatternFixture(const PickDropPatternType pattern,
                                          const LoadUnloadPolicyType policy) {
  this->init_scenario();
  this->init_locations_and_matrix();
  this->init_vehicles();
  this->init_parameter(pattern, policy);
  this->init_orders();
}

inline void LsPatternFixture::init_scenario() {
  this->scenario_owner_ = std::make_unique<Scenario>();
  this->scenario_ = this->scenario_owner_.get();
  this->scenario_->dim_manager = std::make_unique<DimensionManager>();
  this->dim_manager_ = this->scenario_->dim_manager.get();
  this->scenario_->label_manager = std::make_unique<LabelManager>();
  this->label_manager_ = this->scenario_->label_manager.get();
  this->scenario_->location_manager = std::make_unique<LocationManager>(
      this->label_manager_->location_labelset.get(), this->dim_manager_);
  this->location_manager_ = this->scenario_->location_manager.get();
  this->scenario_->carrier_manager =
      std::make_unique<CarrierManager>(this->label_manager_->carrier_labelset.get());
  this->carrier_manager_ = this->scenario_->carrier_manager.get();
  this->scenario_->cargo_order_manager = std::make_unique<CargoOrderManager>(
      this->label_manager_->order_labelset.get(), this->dim_manager_);
  this->cargo_order_manager_ = this->scenario_->cargo_order_manager.get();
  this->scenario_->dist_matrix_manager = std::make_unique<DistMatrixManager>(kMatrixLen);
  this->dist_matrix_manager_ = this->scenario_->dist_matrix_manager.get();
  this->scenario_->vehicle_model_manager = std::make_unique<VehicleModelManager>(
      this->dim_manager_, this->label_manager_->vehicle_model_labelset.get());
  this->vehicle_model_manager_ = this->scenario_->vehicle_model_manager.get();
  this->dim_manager_->create_dimension("weight", "weight", 0);
}

inline void LsPatternFixture::init_locations_and_matrix() {
  for (int i = 0; i < 6; ++i) {
    const std::string code = "L" + std::to_string(i + 1);
    this->locations_.push_back(this->location_manager_->create_location(code, code, 0.0, 0.0));
  }
  this->dist_matrix_manager_->create_dist_matrix_code("DM", "DM");
  for (int from = 0; from < kMatrixLen; ++from) {
    for (int to = 0; to < kMatrixLen; ++to) {
      this->dist_matrix_manager_->set_dist_time("DM", from, to, from == to ? 0 : from * 10 + to,
                                                from == to ? 0 : from + 2 * to);
    }
  }
}

inline void LsPatternFixture::init_vehicles() {
  DistMatrixCode* dist_matrix_code = this->dist_matrix_manager_->get_dist_matrix_code("DM");
  DistMatrix* dist_matrix = this->dist_matrix_manager_->get_dist_matrix(dist_matrix_code);
  Carrier* carrier = this->carrier_manager_->create_carrier("C0", "carrier");
  for (int i = 0; i < 3; ++i) {
    VehicleModel* vehicle_model = this->vehicle_model_manager_->create_vehicle_model(
        "VM" + std::to_string(i), "VM", dist_matrix_code, dist_matrix);
    vehicle_model->dim_vals[0] = 100;
    this->vehicles_.push_back(this->carrier_manager_->create_vehicle(
        carrier->code, vehicle_model, 1, this->locations_[2 * i], this->locations_[2 * i + 1]));
  }
  this->available_vehicle_ = this->carrier_manager_->full_available_vehicle();
  for (const auto& location : this->location_manager_->locations) {
    location->set_available_vehicle(std::make_unique<AvailableVehicle>(*this->available_vehicle_));
  }
}

inline void LsPatternFixture::init_parameter(const PickDropPatternType pattern,
                                             const LoadUnloadPolicyType policy) {
  const auto logger = std::make_shared<spdlog::logger>(
      "ls_pattern_fixture", std::make_shared<spdlog::sinks::null_sink_mt>());
  this->parameter_owner_ = std::make_unique<Parameter>(logger);
  Parameter* parameter = this->parameter_owner_.get();
  parameter->plan_datetime_range = std::make_unique<PlanDatetimeRange>();
  parameter->pick_drop_pattern = pattern;
  parameter->load_unload_policy = policy;
  parameter->soft_constr_items.emplace_back(SoftConstrCode::kDistance,
                                            YamlNode(YAML::Load("dist_factor: 1.0")));
  this->problem_owner_ = std::make_unique<Problem>(this->scenario_, parameter);
  this->problem_ = this->problem_owner_.get();
  this->load_editor_owner_ = std::make_unique<LoadEditor>(this->problem_);
}

inline void LsPatternFixture::init_orders() {
  // O0: L1->L4  O1: L2->L4  O2: L2->L5  O3: L3->L5  O4: L3->L6
  const int pick_of[5] = {0, 1, 1, 2, 2};
  const int drop_of[5] = {3, 3, 4, 4, 5};
  for (int i = 0; i < 5; ++i) {
    this->orders_owner_.push_back(
        this->make_order(i, this->locations_[static_cast<std::size_t>(pick_of[i])],
                         this->locations_[static_cast<std::size_t>(drop_of[i])]));
    this->orders_.push_back(this->orders_owner_.back().get());
  }
}

inline Order::UPtr LsPatternFixture::make_order(const int order_ind, Location* pick_loc,
                                                Location* drop_loc) {
  const std::string suffix = std::to_string(order_ind);
  CargoOrder* cargo_order = this->cargo_order_manager_->create_cargo_order(
      "CO" + suffix, "co" + suffix, pick_loc, drop_loc);
  const TimeWindow time_window =
      this->parameter_owner_->plan_datetime_range->create_default_time_window();
  cargo_order->set_pick_time_window(time_window);
  cargo_order->set_drop_time_window(time_window);
  std::vector<std::int64_t> dim_vals = this->dim_manager_->empty_dim_values();
  dim_vals[0] = 10;
  auto labelset_value = this->label_manager_->order_labelset->empty_labelset_value();
  LabelsetValueBitset::UPtr labelset_value_bitset =
      this->label_manager_->order_labelset->empty_labelset_value_bitset();
  cargo_order->create_cargo_sub_order("SUB" + suffix, "sub" + suffix, dim_vals,
                                      std::move(labelset_value), std::move(labelset_value_bitset),
                                      1);
  std::vector<CargoOrder*> cargo_orders{cargo_order};
  return OrderFactory::creat_order(cargo_orders, order_ind,
                                   this->parameter_owner_->plan_datetime_range.get(),
                                   this->scenario_, &this->problem_->tw_pattern_registry);
}

inline std::unique_ptr<Solution> LsPatternFixture::make_solution(
    const std::vector<Group>& groups) const {
  auto solution = std::make_unique<Solution>();
  solution->vehicle_resource = ResourceFactory::create_vehicle_resource(this->carrier_manager_);
  for (const Group& group : groups) {
    std::vector<const Order*> orders;
    for (const int order_ind : group.orders) {
      orders.push_back(this->orders_[static_cast<std::size_t>(order_ind)]);
    }
    auto load = this->load_editor_owner_->build(
        orders, this->vehicles_[static_cast<std::size_t>(group.vehicle_ind)]);
    if (load == nullptr || load->is_infeasible()) {
      throw std::runtime_error("LsPatternFixture: initial load build failed");
    }
    solution->add_load(std::move(load), orders);
  }
  return solution;
}

inline std::vector<LsOperatorParam> LsPatternFixture::all_operator_params() {
  return {
      LsSegmentRelocateParam{
          .min_chain_len = 1, .max_chain_len = 2, .route_scope = LsRouteScope::kIntra},
      LsSegmentRelocateParam{
          .min_chain_len = 1, .max_chain_len = 2, .route_scope = LsRouteScope::kInter},
      LsExchangeParam{.route_scope = LsRouteScope::kIntra},
      LsExchangeParam{.route_scope = LsRouteScope::kInter},
      LsTwoOptParam{},
      LsTwoOptStarParam{},
  };
}

inline std::vector<LsMove> LsPatternFixture::all_moves(const Solution& sol,
                                                       const LsMoveAdapter& move_adapter) const {
  const std::vector<LsOperatorParam> params = LsPatternFixture::all_operator_params();
  std::vector<LsMove> moves;
  const LsOperatorContext context{.solution = &sol, .move_adapter = &move_adapter};
  for (const auto& operator_param : params) {
    LsOperator::VecUPtr operators = create_ls_operators({operator_param});
    for (const auto& op : operators) {
      op->enumerate(context, moves);
    }
  }
  std::vector<LsMove> legal;
  for (const LsMove& move : moves) {
    if (move_adapter.is_legal(sol, move)) {
      legal.push_back(move);
    }
  }
  return legal;
}
