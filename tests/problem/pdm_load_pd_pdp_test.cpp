/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_pd_pdp.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "../algorithm/algo_alns_repair_fixture.h"
#include "bdm_label.h"
#include "bdm_location.h"
#include "pdm_activity.h"
#include "pdm_node.h"
#include "pdm_order.h"

namespace {

class PdpLoadTest : public ::testing::Test {
 protected:
  PdpLoadTest() : fixture_(PickDropPatternType::kMpmd, LoadUnloadPolicyType::kNone) {}

  Order* order(const int order_ind) const {
    return const_cast<Order*>(this->fixture_.orders().at(order_ind));
  }

  Location* loc(const int loc_ind) const { return this->fixture_.managed_locations().at(loc_ind); }

  Load::UPtr create_load() const {
    return std::make_unique<LoadPDP>(this->fixture_.load_context());
  }

  static void append_node(Load* load, Node::UPtr node) {
    NodeOps::attach_chain_after(load->last_node->prev, std::move(node));
  }

  static void append_pair_nodes(Load* load, const Order* order) {
    auto [pick_activity, drop_activity] = ActivityFactory::create_pair_activity(order);
    append_node(load, NodeFactory::create_pick_node(order, std::move(pick_activity)));
    append_node(load, NodeFactory::create_drop_node(order, std::move(drop_activity)));
  }

  void set_sites(const int order_ind, const int pick_loc_ind, const int drop_loc_ind) const {
    Order* current_order = this->order(order_ind);
    current_order->pick_loc = this->loc(pick_loc_ind);
    current_order->drop_loc = this->loc(drop_loc_ind);
  }

  Load::UPtr make_interleaved_load(const std::int64_t first_weight = 10,
                                   const std::int64_t second_weight = 30) const {
    this->set_sites(0, 0, 1);
    this->set_sites(1, 2, 3);
    this->order(0)->dim_vals[0] = first_weight;
    this->order(1)->dim_vals[0] = second_weight;
    auto load = this->create_load();
    append_pair_nodes(load.get(), this->order(0));
    append_pair_nodes(load.get(), this->order(1));
    return load;
  }

  Load::UPtr make_grouped_load(const std::int64_t first_weight = 10,
                               const std::int64_t second_weight = 30) const {
    this->set_sites(0, 0, 1);
    this->set_sites(1, 2, 3);
    this->order(0)->dim_vals[0] = first_weight;
    this->order(1)->dim_vals[0] = second_weight;
    auto load = this->create_load();
    auto [first_pick, first_drop] = ActivityFactory::create_pair_activity(this->order(0));
    auto [second_pick, second_drop] = ActivityFactory::create_pair_activity(this->order(1));
    append_node(load.get(), NodeFactory::create_pick_node(this->order(0), std::move(first_pick)));
    append_node(load.get(), NodeFactory::create_pick_node(this->order(1), std::move(second_pick)));
    append_node(load.get(), NodeFactory::create_drop_node(this->order(0), std::move(first_drop)));
    append_node(load.get(), NodeFactory::create_drop_node(this->order(1), std::move(second_drop)));
    return load;
  }

  Load::UPtr make_two_picks_one_drop_load() const {
    this->set_sites(0, 0, 1);
    this->set_sites(1, 2, 1);
    auto load = this->create_load();
    auto [first_pick, first_drop] = ActivityFactory::create_pair_activity(this->order(0));
    auto [second_pick, second_drop] = ActivityFactory::create_pair_activity(this->order(1));
    append_node(load.get(), NodeFactory::create_pick_node(this->order(0), std::move(first_pick)));
    append_node(load.get(), NodeFactory::create_pick_node(this->order(1), std::move(second_pick)));
    auto drop_node = NodeFactory::create_drop_node(this->order(0), std::move(first_drop));
    drop_node->add_back_activity(std::move(second_drop));
    append_node(load.get(), std::move(drop_node));
    return load;
  }

  AlnsRepairFixture fixture_;
};

TEST_F(PdpLoadTest, InterleavedChainCountsAndOrderQueriesScanWholeChain) {
  auto load = this->make_interleaved_load();

  EXPECT_EQ(load->get_pick_node_count(), 2);
  EXPECT_EQ(load->get_drop_node_count(), 2);
  EXPECT_FALSE(load->more_pick_nodes());
  EXPECT_TRUE(load->more_drop_nodes());

  std::vector<const Order*> orders;
  load->fill_orders(orders);
  ASSERT_EQ(orders.size(), 2u);
  EXPECT_NE(std::find(orders.begin(), orders.end(), this->order(0)), orders.end());
  EXPECT_NE(std::find(orders.begin(), orders.end(), this->order(1)), orders.end());

  const std::vector<Activity*> pick_activities = load->get_pick_activities();
  ASSERT_EQ(pick_activities.size(), 2u);
  EXPECT_EQ(pick_activities[0]->order, this->order(0));
  EXPECT_EQ(pick_activities[1]->order, this->order(1));
  for (const Activity* activity : pick_activities) {
    EXPECT_EQ(activity->activity_type, ActivityType::kPick);
    ASSERT_NE(activity->owner_node, nullptr);
    EXPECT_TRUE(activity->owner_node->is_pick());
  }
  EXPECT_EQ(load->get_order_count(), 2);
  EXPECT_EQ(load->get_activity_count(), 4);
}

TEST_F(PdpLoadTest, MoreNodeFlagsUseWholeChainCountsAndTieGoesToDrop) {
  auto pick_majority = this->make_two_picks_one_drop_load();
  EXPECT_EQ(pick_majority->get_pick_node_count(), 2);
  EXPECT_EQ(pick_majority->get_drop_node_count(), 1);
  EXPECT_TRUE(pick_majority->more_pick_nodes());
  EXPECT_FALSE(pick_majority->more_drop_nodes());

  auto tie = this->make_interleaved_load();
  EXPECT_EQ(tie->get_pick_node_count(), 2);
  EXPECT_EQ(tie->get_drop_node_count(), 2);
  EXPECT_FALSE(tie->more_pick_nodes());
  EXPECT_TRUE(tie->more_drop_nodes());
}

TEST_F(PdpLoadTest, PeakLoadDimsUsesRunningMaximumAcrossInterleaving) {
  auto interleaved = this->make_interleaved_load(10, 30);
  const std::vector<std::int64_t>& interleaved_peak = interleaved->get_peak_load_dims();
  ASSERT_EQ(interleaved_peak.size(), 1u);
  EXPECT_EQ(interleaved_peak[0], 30);

  auto grouped = this->make_grouped_load(10, 30);
  const std::vector<std::int64_t>& grouped_peak = grouped->get_peak_load_dims();
  ASSERT_EQ(grouped_peak.size(), 1u);
  EXPECT_EQ(grouped_peak[0], 40);
}

TEST_F(PdpLoadTest, PeakLoadDimsRecomputeAfterResetWithoutAccumulating) {
  auto load = this->make_interleaved_load(10, 30);

  EXPECT_EQ(load->get_peak_load_dims()[0], 30);
  EXPECT_EQ(load->get_peak_load_dims()[0], 30);

  load->reset_route_profile();

  EXPECT_EQ(load->get_peak_load_dims()[0], 30);
}

TEST_F(PdpLoadTest, BitsetsScanWholeChain) {
  LabelManager* label_manager = this->fixture_.scenario()->label_manager.get();
  Label* loc_label = label_manager->create_label("loc_tag", "loc_tag");
  for (const char* value : {"l0", "l1", "l2", "l3", "l4"}) {
    loc_label->add_label_value(value);
  }
  label_manager->labelset_add_label("loc_tag", "Location");

  Label* order_label = label_manager->create_label("order_tag", "order_tag");
  for (const char* value : {"o0", "o1"}) {
    order_label->add_label_value(value);
  }
  label_manager->labelset_add_label("order_tag", "Order");

  const int loc_label_ind = label_manager->location_labelset->get_label_ind("loc_tag");
  const int order_label_ind = label_manager->order_labelset->get_label_ind("order_tag");
  const auto set_loc_value = [&](const int loc_ind, const int value_ind) {
    Location* location = this->loc(loc_ind);
    location->labelset_value_bitset =
        label_manager->location_labelset->empty_labelset_value_bitset();
    location->labelset_value_bitset->set(loc_label_ind, value_ind);
  };
  this->set_sites(0, 0, 1);
  this->set_sites(1, 2, 3);
  set_loc_value(0, 0);
  set_loc_value(1, 1);
  set_loc_value(2, 2);
  set_loc_value(3, 3);
  this->order(0)->labelset_value_bitset =
      label_manager->order_labelset->empty_labelset_value_bitset();
  this->order(0)->labelset_value_bitset->set(order_label_ind, 0);
  this->order(1)->labelset_value_bitset =
      label_manager->order_labelset->empty_labelset_value_bitset();
  this->order(1)->labelset_value_bitset->set(order_label_ind, 1);

  auto load = this->create_load();
  append_pair_nodes(load.get(), this->order(0));
  append_pair_nodes(load.get(), this->order(1));

  LabelsetValueBitset* pick_bitset = load->get_pick_loc_labelset_value_bitset();
  EXPECT_TRUE(pick_bitset->test(loc_label_ind, 0));
  EXPECT_TRUE(pick_bitset->test(loc_label_ind, 2));
  EXPECT_FALSE(pick_bitset->test(loc_label_ind, 1));
  EXPECT_FALSE(pick_bitset->test(loc_label_ind, 3));

  LabelsetValueBitset* drop_bitset = load->get_drop_loc_labelset_value_bitset();
  EXPECT_TRUE(drop_bitset->test(loc_label_ind, 1));
  EXPECT_TRUE(drop_bitset->test(loc_label_ind, 3));
  EXPECT_FALSE(drop_bitset->test(loc_label_ind, 0));
  EXPECT_FALSE(drop_bitset->test(loc_label_ind, 2));

  LabelsetValueBitset* order_bitset = load->get_order_labelset_value_bitset();
  EXPECT_TRUE(order_bitset->test(order_label_ind, 0));
  EXPECT_TRUE(order_bitset->test(order_label_ind, 1));

  Node* tail_node = load->last_node->prev;
  ASSERT_TRUE(tail_node->is_drop());
  set_loc_value(4, 4);
  tail_node->loc = this->loc(4);
  load->reset_route_profile();

  drop_bitset = load->get_drop_loc_labelset_value_bitset();
  EXPECT_TRUE(drop_bitset->test(loc_label_ind, 4));
  EXPECT_FALSE(drop_bitset->test(loc_label_ind, 3));
}

}  // namespace
