/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <utility>

#include "../algorithm/algo_alns_repair_fixture.h"
#include "bdm_location.h"
#include "bdm_vehicle.h"
#include "bdm_vehicle_model.h"
#include "hc_load_unload_policy.h"
#include "hc_vehicle.h"
#include "pdm_activity.h"
#include "pdm_node.h"
#include "pdm_order.h"
#include "pdm_resource.h"

namespace {

class HcPdpCapacityTest : public ::testing::Test {
 protected:
  HcPdpCapacityTest() : fixture_(PickDropPatternType::kPdp, LoadUnloadPolicyType::kNone) {}

  Order* order(const int order_ind) const {
    return const_cast<Order*>(this->fixture_.orders().at(order_ind));
  }

  Location* loc(const int loc_ind) const { return this->fixture_.managed_locations().at(loc_ind); }

  const Vehicle* vehicle(const int vehicle_ind) const {
    return this->fixture_.vehicles().at(vehicle_ind);
  }

  static void set_capacity(const Vehicle* vehicle, const std::int64_t capacity) {
    const_cast<VehicleModel*>(vehicle->vehicle_model)->dim_vals[0] = capacity;
  }

  void set_sites(const int order_ind, const int pick_loc_ind, const int drop_loc_ind) const {
    Order* current_order = this->order(order_ind);
    current_order->pick_loc = this->loc(pick_loc_ind);
    current_order->drop_loc = this->loc(drop_loc_ind);
  }

  Load::UPtr create_load() const {
    return this->fixture_.problem()->pd_pattern->create_load(this->fixture_.load_context());
  }

  static void append_node(Load* load, Node::UPtr node) {
    NodeOps::attach_chain_after(load->last_node->prev, std::move(node));
  }

  static void append_pair_nodes(Load* load, const Order* order) {
    auto [pick_activity, drop_activity] = ActivityFactory::create_pair_activity(order);
    append_node(load, NodeFactory::create_pick_node(order, std::move(pick_activity)));
    append_node(load, NodeFactory::create_drop_node(order, std::move(drop_activity)));
  }

  static void append_grouped_nodes(Load* load, const Order* first, const Order* second) {
    auto [first_pick, first_drop] = ActivityFactory::create_pair_activity(first);
    auto [second_pick, second_drop] = ActivityFactory::create_pair_activity(second);
    append_node(load, NodeFactory::create_pick_node(first, std::move(first_pick)));
    append_node(load, NodeFactory::create_pick_node(second, std::move(second_pick)));
    append_node(load, NodeFactory::create_drop_node(first, std::move(first_drop)));
    append_node(load, NodeFactory::create_drop_node(second, std::move(second_drop)));
  }

  static void append_reverse_drop_nodes(Load* load, const Order* first, const Order* second) {
    auto [first_pick, first_drop] = ActivityFactory::create_pair_activity(first);
    auto [second_pick, second_drop] = ActivityFactory::create_pair_activity(second);
    append_node(load, NodeFactory::create_pick_node(first, std::move(first_pick)));
    append_node(load, NodeFactory::create_pick_node(second, std::move(second_pick)));
    append_node(load, NodeFactory::create_drop_node(second, std::move(second_drop)));
    append_node(load, NodeFactory::create_drop_node(first, std::move(first_drop)));
  }

  AlnsRepairFixture fixture_;
};

TEST_F(HcPdpCapacityTest, PrecheckReturnsUnknownForPdp) {
  this->set_sites(0, 0, 1);
  this->set_sites(1, 2, 3);
  this->order(0)->dim_vals[0] = 6;
  this->order(1)->dim_vals[0] = 6;
  for (int i = 0; i < AlnsRepairFixture::kVehicleCount; ++i) {
    this->set_capacity(this->vehicle(i), 10);
  }

  auto load = this->create_load();
  append_pair_nodes(load.get(), this->order(0));
  load->change_vehicle(this->vehicle(0));
  const Segment segment({this->order(1)});
  VehicleResource::UPtr resource =
      ResourceFactory::create_vehicle_resource(this->fixture_.carrier_manager());
  HcVehicleCapacity capacity;

  EXPECT_EQ(capacity.precheck({load.get(), &segment, resource.get()}), HcPrecheckVerdict::kUnknown);
}

TEST_F(HcPdpCapacityTest, EvalUsesInterleavedPeakLoadDims) {
  this->set_sites(0, 0, 1);
  this->set_sites(1, 2, 3);
  this->order(0)->dim_vals[0] = 10;
  this->order(1)->dim_vals[0] = 20;
  const Vehicle* vehicle = this->vehicle(0);
  this->set_capacity(vehicle, 25);

  auto interleaved = this->create_load();
  append_pair_nodes(interleaved.get(), this->order(0));
  append_pair_nodes(interleaved.get(), this->order(1));
  interleaved->change_vehicle(vehicle);
  HcVehicleCapacity capacity;

  EXPECT_EQ(interleaved->get_peak_load_dims()[0], 20);
  EXPECT_TRUE(capacity.eval(interleaved.get()).is_feasible());

  auto grouped = this->create_load();
  append_grouped_nodes(grouped.get(), this->order(0), this->order(1));
  grouped->change_vehicle(vehicle);

  EXPECT_EQ(grouped->get_peak_load_dims()[0], 30);
  EXPECT_FALSE(capacity.eval(grouped.get()).is_feasible());
}

TEST_F(HcPdpCapacityTest, FifoAndFiloEvalSatisfyPolicyOnInterleavedChains) {
  this->set_sites(0, 0, 1);
  this->set_sites(1, 2, 3);
  HcLoadUnloadPolicyFIFO fifo;
  HcLoadUnloadPolicyFILO filo;

  auto fifo_chain = this->create_load();
  append_pair_nodes(fifo_chain.get(), this->order(0));
  append_pair_nodes(fifo_chain.get(), this->order(1));
  EXPECT_TRUE(fifo.eval(fifo_chain.get()).is_feasible());
  EXPECT_FALSE(filo.eval(fifo_chain.get()).is_feasible());

  auto filo_chain = this->create_load();
  append_reverse_drop_nodes(filo_chain.get(), this->order(0), this->order(1));
  EXPECT_FALSE(fifo.eval(filo_chain.get()).is_feasible());
  EXPECT_TRUE(filo.eval(filo_chain.get()).is_feasible());
}

}  // namespace
