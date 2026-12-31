/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "bdm_cargo_order.h"
#include "bdm_carrier.h"
#include "bdm_dimension.h"
#include "bdm_label.h"
#include "bdm_location.h"
#include "bdm_time_window.h"
#include "hc_constraint.h"
#include "hc_load_unload_policy.h"
#include "hc_manager.h"
#include "pdm_activity.h"
#include "pdm_context.h"
#include "pdm_load.h"
#include "pdm_load_pd_spmd.h"
#include "pdm_node.h"
#include "pdm_order.h"
#include "pdm_parameter.h"
#include "pdm_time_window_pattern.h"
#include "se_scenario.h"

namespace {

class TestLoad : public LoadSPMD {
 public:
  explicit TestLoad(LoadContext* context) : LoadSPMD(context) {}

  int get_pick_node_count() override { return this->CountNodes(ActivityType::kPick); }

  int get_drop_node_count() override { return this->CountNodes(ActivityType::kDrop); }

 private:
  int CountNodes(ActivityType type) const {
    int count = 0;
    for (const Node* node = this->first_node->next.get(); node->hase_next();
         node = node->next.get()) {
      if (node->activity_type == type) {
        ++count;
      }
    }
    return count;
  }
};

class HcLoadUnloadPolicyEvalTest : public ::testing::Test {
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
    this->scenario->carrier_manager =
        std::make_unique<CarrierManager>(this->label_manager->carrier_labelset.get());
    this->carrier_manager = this->scenario->carrier_manager.get();
    this->scenario->cargo_order_manager = std::make_unique<CargoOrderManager>(
        this->label_manager->order_labelset.get(), this->dim_manager);
    this->cargo_order_manager = this->scenario->cargo_order_manager.get();
    this->dim_manager->create_dimension("weight", "weight", 0);

    auto logger = std::make_shared<spdlog::logger>("hc_load_unload_policy_eval_test",
                                                   std::make_shared<spdlog::sinks::null_sink_mt>());
    this->parameter_owner = std::make_unique<Parameter>(logger);
    this->parameter = this->parameter_owner.get();
    this->parameter->plan_datetime_range = std::make_unique<PlanDatetimeRange>();
    this->context_owner = std::make_unique<LoadContext>(this->scenario, this->parameter);
    this->context = this->context_owner.get();
    this->carrier = this->carrier_manager->create_carrier("C0", "carrier");

    this->pick_loc = this->MakeLocation("P");
    this->drop_loc = this->MakeLocation("D");
  }

  Location* MakeLocation(const std::string& code) {
    Location* location = this->location_manager->create_location(code, code, 0.0, 0.0);
    location->set_available_vehicle(this->carrier_manager->full_available_vehicle());
    return location;
  }

  Order* MakeOrder(int ind) {
    auto* cargo_order = this->cargo_order_manager->create_cargo_order(
        "CO" + std::to_string(ind), "co", this->pick_loc, this->drop_loc);
    cargo_order->set_pick_time_window(TimeWindow(0, 10000));
    cargo_order->set_drop_time_window(TimeWindow(0, 10000));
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

  Load* MakeLoad() {
    this->loads_.push_back(std::make_unique<TestLoad>(this->context));
    return this->loads_.back().get();
  }

  Node* AppendNode(Node* after, ActivityType type, const Location* loc,
                   std::initializer_list<const Order*> orders) {
    auto node = std::make_unique<Node>(type, loc);
    for (const Order* order : orders) {
      node->add_back_activity(std::make_unique<Activity>(type, order));
    }
    Node* raw_node = node.get();
    NodeOps::attach_chain_after(after, std::move(node));
    return raw_node;
  }

  Node* AppendPick(Node* after, std::initializer_list<const Order*> orders) {
    return this->AppendNode(after, ActivityType::kPick, this->pick_loc, orders);
  }

  Node* AppendDrop(Node* after, std::initializer_list<const Order*> orders) {
    return this->AppendNode(after, ActivityType::kDrop, this->drop_loc, orders);
  }

  static void ExpectPolicies(Load* load, bool fifo_feasible, bool filo_feasible) {
    HcLoadUnloadPolicyFIFO fifo;
    HcLoadUnloadPolicyFILO filo;
    const HardConstrScore fifo_score = fifo.eval(load);
    const HardConstrScore filo_score = filo.eval(load);
    EXPECT_EQ(fifo_score.is_feasible(), fifo_feasible);
    EXPECT_EQ(filo_score.is_feasible(), filo_feasible);
    if (!fifo_feasible) {
      EXPECT_EQ(fifo_score.reason, InfeasibleReasonCollection::kFifoLoadUnloadPolicy);
    }
    if (!filo_feasible) {
      EXPECT_EQ(filo_score.reason, InfeasibleReasonCollection::kFiloLoadUnloadPolicy);
    }
  }

  std::unique_ptr<Scenario> scenario_owner;
  std::unique_ptr<Parameter> parameter_owner;
  std::unique_ptr<LoadContext> context_owner;
  Scenario* scenario{nullptr};
  DimensionManager* dim_manager{nullptr};
  LabelManager* label_manager{nullptr};
  LocationManager* location_manager{nullptr};
  CarrierManager* carrier_manager{nullptr};
  CargoOrderManager* cargo_order_manager{nullptr};
  Parameter* parameter{nullptr};
  LoadContext* context{nullptr};
  Carrier* carrier{nullptr};
  Location* pick_loc{nullptr};
  Location* drop_loc{nullptr};
  TimeWindowPatternRegistry tw_pattern_registry;
  std::vector<Order::UPtr> orders_;
  Load::VecUPtr loads_;
};

TEST_F(HcLoadUnloadPolicyEvalTest, SinglePickPassesBothPoliciesWithShuffledDropActivities) {
  Order* a = this->MakeOrder(0);
  Order* b = this->MakeOrder(1);
  Order* c = this->MakeOrder(2);

  Load* single_drop = this->MakeLoad();
  Node* tail = single_drop->first_node.get();
  tail = this->AppendPick(tail, {c, b, a});
  tail = this->AppendDrop(tail, {a, c, b});
  ExpectPolicies(single_drop, true, true);

  Load* multi_drop = this->MakeLoad();
  tail = multi_drop->first_node.get();
  tail = this->AppendPick(tail, {a, b, c});
  tail = this->AppendDrop(tail, {b});
  tail = this->AppendDrop(tail, {c, a});
  ExpectPolicies(multi_drop, true, true);
}

TEST_F(HcLoadUnloadPolicyEvalTest, TwoPickNodesCompareDropNodePickIndexSets) {
  Order* a = this->MakeOrder(0);
  Order* b = this->MakeOrder(1);
  Order* c = this->MakeOrder(2);

  Load* fifo_pass = this->MakeLoad();
  Node* tail = fifo_pass->first_node.get();
  tail = this->AppendPick(tail, {a, b});
  tail = this->AppendPick(tail, {c});
  tail = this->AppendDrop(tail, {b, a});
  tail = this->AppendDrop(tail, {c});
  ExpectPolicies(fifo_pass, true, false);

  Load* fifo_fail = this->MakeLoad();
  tail = fifo_fail->first_node.get();
  tail = this->AppendPick(tail, {a, b});
  tail = this->AppendPick(tail, {c});
  tail = this->AppendDrop(tail, {a, c});
  tail = this->AppendDrop(tail, {b});
  ExpectPolicies(fifo_fail, false, true);

  Load* filo_pass = this->MakeLoad();
  tail = filo_pass->first_node.get();
  tail = this->AppendPick(tail, {a, b});
  tail = this->AppendPick(tail, {c});
  tail = this->AppendDrop(tail, {c});
  tail = this->AppendDrop(tail, {b, a});
  ExpectPolicies(filo_pass, false, true);

  Load* filo_fail = this->MakeLoad();
  tail = filo_fail->first_node.get();
  tail = this->AppendPick(tail, {a, b});
  tail = this->AppendPick(tail, {c});
  tail = this->AppendDrop(tail, {b});
  tail = this->AppendDrop(tail, {a, c});
  ExpectPolicies(filo_fail, true, false);
}

TEST_F(HcLoadUnloadPolicyEvalTest, ThreePickNodesRejectInterleavedDropsAndEnforceReverseOrder) {
  Order* a = this->MakeOrder(0);
  Order* b = this->MakeOrder(1);
  Order* c = this->MakeOrder(2);

  Load* interleaved = this->MakeLoad();
  Node* tail = interleaved->first_node.get();
  tail = this->AppendPick(tail, {a});
  tail = this->AppendPick(tail, {b});
  tail = this->AppendPick(tail, {c});
  tail = this->AppendDrop(tail, {a, c});
  tail = this->AppendDrop(tail, {b});
  ExpectPolicies(interleaved, false, false);

  Load* reversed = this->MakeLoad();
  tail = reversed->first_node.get();
  tail = this->AppendPick(tail, {a});
  tail = this->AppendPick(tail, {b});
  tail = this->AppendPick(tail, {c});
  tail = this->AppendDrop(tail, {c});
  tail = this->AppendDrop(tail, {b});
  tail = this->AppendDrop(tail, {a});
  ExpectPolicies(reversed, false, true);
}

TEST_F(HcLoadUnloadPolicyEvalTest, NonePolicyRegistersNoLoadUnloadConstraint) {
  this->parameter->load_unload_policy = LoadUnloadPolicyType::kNone;
  HardConstraintManager manager(this->scenario, this->parameter);
  bool has_load_unload_policy = false;
  for (const auto& constr : manager.constrs) {
    has_load_unload_policy |= constr->code == HardConstrCode::kLoadUnloadPolicyFIFO ||
                              constr->code == HardConstrCode::kLoadUnloadPolicyFILO;
  }
  EXPECT_FALSE(manager.constrs.empty());
  EXPECT_FALSE(has_load_unload_policy);
}

TEST_F(HcLoadUnloadPolicyEvalTest, EqualPickIndexAtDropNodeBoundaryPasses) {
  Order* a = this->MakeOrder(0);
  Order* b = this->MakeOrder(1);
  Order* c = this->MakeOrder(2);

  Load* fifo_equality = this->MakeLoad();
  Node* tail = fifo_equality->first_node.get();
  tail = this->AppendPick(tail, {a, b});
  tail = this->AppendPick(tail, {c});
  tail = this->AppendDrop(tail, {a});
  tail = this->AppendDrop(tail, {c, b});
  ExpectPolicies(fifo_equality, true, false);

  Load* filo_equality = this->MakeLoad();
  tail = filo_equality->first_node.get();
  tail = this->AppendPick(tail, {a, b});
  tail = this->AppendPick(tail, {c});
  tail = this->AppendDrop(tail, {c, b});
  tail = this->AppendDrop(tail, {a});
  ExpectPolicies(filo_equality, false, true);
}

TEST_F(HcLoadUnloadPolicyEvalTest, EmptyPickOnlyDropOnlyAndSingleDropLoadsPass) {
  Order* a = this->MakeOrder(0);
  Order* b = this->MakeOrder(1);

  ExpectPolicies(this->MakeLoad(), true, true);

  Load* pick_only = this->MakeLoad();
  Node* tail = pick_only->first_node.get();
  tail = this->AppendPick(tail, {a});
  tail = this->AppendPick(tail, {b});
  ExpectPolicies(pick_only, true, true);

  Load* drop_only = this->MakeLoad();
  tail = drop_only->first_node.get();
  tail = this->AppendDrop(tail, {a});
  tail = this->AppendDrop(tail, {b});
  ExpectPolicies(drop_only, true, true);

  Load* single_drop = this->MakeLoad();
  tail = single_drop->first_node.get();
  tail = this->AppendPick(tail, {a});
  tail = this->AppendPick(tail, {b});
  tail = this->AppendDrop(tail, {b, a});
  ExpectPolicies(single_drop, true, true);
}

TEST_F(HcLoadUnloadPolicyEvalTest, SharedPolicyHelperMatchesPoliciesAndHandlesNone) {
  Order* a = this->MakeOrder(0);
  Order* b = this->MakeOrder(1);
  Load* load = this->MakeLoad();
  Node* tail = load->first_node.get();
  tail = this->AppendPick(tail, {a});
  tail = this->AppendPick(tail, {b});
  tail = this->AppendDrop(tail, {a});
  tail = this->AppendDrop(tail, {b});
  ExpectPolicies(load, true, false);

  EXPECT_TRUE(satisfies_load_unload_policy(load, true));
  EXPECT_FALSE(satisfies_load_unload_policy(load, false));
}

TEST_F(HcLoadUnloadPolicyEvalTest, TempOrderWithNegativeIndPassesBothPolicies) {
  Order* a = this->MakeOrder(0);
  auto tmp_order =
      OrderFactory::creat_tmp_order(a->cargo_orders, this->parameter->plan_datetime_range.get(),
                                    this->scenario, &this->tw_pattern_registry);
  ASSERT_EQ(tmp_order->ind, -1);

  Load* load = this->MakeLoad();
  Node* tail = load->first_node.get();
  tail = this->AppendPick(tail, {tmp_order.get()});
  tail = this->AppendDrop(tail, {tmp_order.get()});
  ExpectPolicies(load, true, true);
}

}  // namespace
