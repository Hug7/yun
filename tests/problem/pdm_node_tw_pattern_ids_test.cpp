/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "bdm_cargo_order.h"
#include "bdm_carrier.h"
#include "bdm_common.h"
#include "bdm_dimension.h"
#include "bdm_label.h"
#include "bdm_location.h"
#include "bdm_time_window.h"
#include "pdm_activity.h"
#include "pdm_cache_time_window.h"
#include "pdm_context.h"
#include "pdm_node.h"
#include "pdm_order.h"
#include "pdm_parameter.h"
#include "pdm_time_window_key.h"
#include "pdm_time_window_pattern.h"
#include "se_scenario.h"

namespace {

// 与 hc_precheck_test 同一套最小装配: 本测试只需要能构造出带时间窗模式 id 的订单
class NodeTwPatternIdsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    this->scenario = new Scenario{};
    this->dim_manager = new DimensionManager();
    this->label_manager = new LabelManager();
    this->location_manager =
        new LocationManager(this->label_manager->location_labelset, this->dim_manager);
    this->carrier_manager = new CarrierManager(this->label_manager->carrier_labelset);
    this->cargo_order_manager =
        new CargoOrderManager(this->label_manager->order_labelset, this->dim_manager);
    this->scenario->set_dim_manager(this->dim_manager);
    this->scenario->set_label_manager(this->label_manager);
    this->scenario->set_location_manager(this->location_manager);
    this->scenario->set_carrier_manager(this->carrier_manager);
    this->scenario->set_cargo_order_manager(this->cargo_order_manager);
    this->dim_manager->create_dimension("weight", "weight", 0);

    auto logger = std::make_shared<spdlog::logger>(
        "node_tw_pattern_ids_test", std::make_shared<spdlog::sinks::null_sink_mt>());
    this->parameter = new Parameter(logger);
    this->parameter->plan_datetime_range = new PlanDatetimeRange();
    this->context = new LoadContext(this->scenario, this->parameter);
    this->carrier = this->carrier_manager->create_carrier("C0", "carrier");
  }

  Location* MakeLocation(const std::string& code) {
    Location* location = this->location_manager->create_location(code, code, 0.0, 0.0);
    // 订单构造时要交叠站点可用车型集合, 站点必须已挂上车型位图
    location->set_available_vehicle(this->carrier_manager->full_available_vehicle());
    return location;
  }

  Order* MakeOrder(int ind, Location* pick_loc, Location* drop_loc, const TimeWindow& pick_tw,
                   const TimeWindow& drop_tw) {
    auto* cargo_order = this->cargo_order_manager->create_cargo_order("CO" + std::to_string(ind),
                                                                     "co", pick_loc, drop_loc);
    cargo_order->set_pick_time_window(pick_tw);
    cargo_order->set_drop_time_window(drop_tw);
    std::vector<std::int64_t> dim_vals = this->dim_manager->empty_dim_values();
    dim_vals[0] = 1;
    auto labelset_value = this->label_manager->order_labelset->empty_labelset_value();
    auto labelset_value_bitset = this->label_manager->order_labelset->empty_labelset_value_bitset();
    cargo_order->create_cargo_sub_order("SUB" + std::to_string(ind), "sub", dim_vals,
                                        labelset_value, std::move(labelset_value_bitset), 1);
    std::vector<CargoOrder*> cargo_orders = {cargo_order};
    return OrderFactory::creat_order(cargo_orders, ind, this->parameter->plan_datetime_range,
                                     this->scenario, &this->tw_pattern_registry);
  }

  static Node::UPtr MakePickNode(const std::vector<Order*>& orders) {
    auto node = std::make_unique<Node>(ActivityType::PICK, nullptr);
    for (Order* order : orders) {
      node->add_back_activity(ActivityFactory::create_pair_activity(order).first);
    }
    return node;
  }

  static Node::UPtr MakeDropNode(const Order* order) {
    auto node = std::make_unique<Node>(ActivityType::DROP, nullptr);
    node->add_back_activity(ActivityFactory::create_pair_activity(order).second);
    return node;
  }

  Scenario* scenario{nullptr};
  DimensionManager* dim_manager{nullptr};
  LabelManager* label_manager{nullptr};
  LocationManager* location_manager{nullptr};
  CarrierManager* carrier_manager{nullptr};
  CargoOrderManager* cargo_order_manager{nullptr};
  Parameter* parameter{nullptr};
  LoadContext* context{nullptr};
  Carrier* carrier{nullptr};
  TimeWindowPatternRegistry tw_pattern_registry;
};

}  // namespace

TEST_F(NodeTwPatternIdsTest, CanonicalIdsAreSortedAndDeduplicated) {
  Location* pick = this->MakeLocation("P");
  Location* drop = this->MakeLocation("D");
  // a 与 c 提货窗口内容相同, 共享同一个模式 id
  Order* a = this->MakeOrder(0, pick, drop, TimeWindow(0, 100), TimeWindow(0, 200));
  Order* b = this->MakeOrder(1, pick, drop, TimeWindow(0, 200), TimeWindow(0, 100));
  Order* c = this->MakeOrder(2, pick, drop, TimeWindow(0, 100), TimeWindow(0, 200));
  ASSERT_EQ(a->pick_tw_pattern_id, c->pick_tw_pattern_id);
  ASSERT_NE(a->pick_tw_pattern_id, b->pick_tw_pattern_id);

  const Node::UPtr node = this->MakePickNode({a, b, c});
  const TwPatternIdSet& ids = node->get_canonical_tw_pattern_ids();

  std::vector<int> expected = {a->pick_tw_pattern_id, b->pick_tw_pattern_id};
  std::ranges::sort(expected);
  EXPECT_EQ(ids.ids, expected);
  EXPECT_FALSE(ids.dirty);
}

TEST_F(NodeTwPatternIdsTest, DropNodeUsesDropPatternIds) {
  Location* pick = this->MakeLocation("P");
  Location* drop = this->MakeLocation("D");
  Order* order = this->MakeOrder(0, pick, drop, TimeWindow(0, 100), TimeWindow(0, 200));
  ASSERT_NE(order->pick_tw_pattern_id, order->drop_tw_pattern_id);

  const Node::UPtr node = this->MakeDropNode(order);
  const TwPatternIdSet& ids = node->get_canonical_tw_pattern_ids();
  EXPECT_EQ(ids.ids, std::vector<int>{order->drop_tw_pattern_id});
}

TEST_F(NodeTwPatternIdsTest, HashMatchesKeyView) {
  Location* pick = this->MakeLocation("P");
  Location* drop = this->MakeLocation("D");
  Order* a = this->MakeOrder(0, pick, drop, TimeWindow(0, 100), TimeWindow(0, 200));
  Order* b = this->MakeOrder(1, pick, drop, TimeWindow(0, 200), TimeWindow(0, 100));

  const Node::UPtr node = this->MakePickNode({a, b});
  const TwPatternIdSet& ids = node->get_canonical_tw_pattern_ids();

  EXPECT_EQ(ids.hash_code,
            tw_key_hash_code(ids.ids.data(), static_cast<int>(ids.ids.size())));
  const NodeTimeWindowKeyView view(ids.ids);
  EXPECT_EQ(view.hash_code, ids.hash_code);
}

TEST_F(NodeTwPatternIdsTest, AddAndRemoveActivityInvalidatesCache) {
  Location* pick = this->MakeLocation("P");
  Location* drop = this->MakeLocation("D");
  Order* a = this->MakeOrder(0, pick, drop, TimeWindow(0, 100), TimeWindow(0, 200));
  Order* b = this->MakeOrder(1, pick, drop, TimeWindow(0, 200), TimeWindow(0, 100));

  Node::UPtr node = this->MakePickNode({a});
  EXPECT_EQ(node->get_canonical_tw_pattern_ids().ids,
            std::vector<int>{a->pick_tw_pattern_id});
  ASSERT_FALSE(node->tw_pattern_ids_cache.dirty);

  // 新增 activity: 缓存必须失效, 取到的是新链的结论
  node->add_back_activity(ActivityFactory::create_pair_activity(b).first);
  std::vector<int> both = {a->pick_tw_pattern_id, b->pick_tw_pattern_id};
  std::ranges::sort(both);
  EXPECT_EQ(node->get_canonical_tw_pattern_ids().ids, both);

  // 摘除 activity: 同上
  ASSERT_FALSE(node->remove_activity(node->last));
  EXPECT_EQ(node->get_canonical_tw_pattern_ids().ids,
            std::vector<int>{a->pick_tw_pattern_id});
}

TEST_F(NodeTwPatternIdsTest, DeepCopyRecomputesCanonicalIds) {
  Location* pick = this->MakeLocation("P");
  Location* drop = this->MakeLocation("D");
  Order* a = this->MakeOrder(0, pick, drop, TimeWindow(0, 100), TimeWindow(0, 200));
  Order* b = this->MakeOrder(1, pick, drop, TimeWindow(0, 200), TimeWindow(0, 100));

  const Node::UPtr node = this->MakePickNode({a, b});
  const std::vector<int> expected = node->get_canonical_tw_pattern_ids().ids;

  const Node::UPtr copy = NodeOps::deep_copy_chain(node.get());
  ASSERT_NE(copy, nullptr);
  EXPECT_TRUE(copy->tw_pattern_ids_cache.dirty);
  EXPECT_EQ(copy->get_canonical_tw_pattern_ids().ids, expected);
}
