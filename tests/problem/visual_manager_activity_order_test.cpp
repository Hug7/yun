/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "pdm_activity.h"
#include "pdm_node.h"
#include "pdm_order.h"
#include "prob_load_editor.h"
#include "prob_pattern_append_order_test_helper.h"
#include "visual_manager.h"
#include "visual_schema.h"

namespace {

using pattern_test::AppendOrderScenario;

using OrderInds = std::vector<std::vector<int>>;

/**
 * @brief 节点规格: 节点类型与 activity 链上的订单序号(链首到链尾)
 */
struct NodeSpec {
  ActivityType type;
  std::vector<int> order_inds;
};

std::vector<Node::UPtr> build_node_chain(const AppendOrderScenario& scenario,
                                         const std::vector<NodeSpec>& specs) {
  std::vector<Node::UPtr> nodes;
  nodes.reserve(specs.size());
  for (const NodeSpec& spec : specs) {
    auto node = std::make_unique<Node>(spec.type, scenario.loc(0));
    for (const int order_ind : spec.order_inds) {
      auto [pick_activity, drop_activity] =
          ActivityFactory::create_pair_activity(scenario.order(order_ind));
      node->add_back_activity(spec.type == ActivityType::kPick ? std::move(pick_activity)
                                                               : std::move(drop_activity));
    }
    nodes.push_back(std::move(node));
  }
  return nodes;
}

OrderInds export_order_inds(const std::vector<Node::UPtr>& nodes,
                            const LoadUnloadPolicyType policy) {
  std::vector<Node*> node_ptrs;
  node_ptrs.reserve(nodes.size());
  for (const auto& node : nodes) {
    node_ptrs.push_back(node.get());
  }
  OrderInds result;
  for (const auto& activities : order_activities_for_export(node_ptrs, policy)) {
    std::vector<int> order_inds;
    order_inds.reserve(activities.size());
    for (const Activity* activity : activities) {
      order_inds.push_back(activity->order->ind);
    }
    result.push_back(std::move(order_inds));
  }
  return result;
}

/**
 * @brief 按出现顺序取出 json 文本中所有 CargoOrderCode 的值
 */
std::vector<std::string> read_cargo_order_codes(const std::filesystem::path& file_path) {
  std::ifstream file(file_path);
  const std::string content((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());
  const std::string key = "\"CargoOrderCode\": \"";
  std::vector<std::string> codes;
  for (std::size_t pos = content.find(key); pos != std::string::npos;
       pos = content.find(key, pos)) {
    pos += key.size();
    const std::size_t end = content.find('"', pos);
    codes.push_back(content.substr(pos, end - pos));
    pos = end;
  }
  return codes;
}

}  // namespace

TEST(VisualActivityOrderTest, FifoOrdersPickNodeByDropNodeRouteOrder) {
  AppendOrderScenario scenario;
  const auto nodes = build_node_chain(scenario, {
                                                    {ActivityType::kPick, {0, 1}},
                                                    {ActivityType::kDrop, {1}},
                                                    {ActivityType::kDrop, {0}},
                                                });

  EXPECT_EQ(export_order_inds(nodes, LoadUnloadPolicyType::kFifo), (OrderInds{{1, 0}, {1}, {0}}));
}

TEST(VisualActivityOrderTest, FiloOrdersPickNodeByReverseDropNodeRouteOrder) {
  AppendOrderScenario scenario;
  const auto nodes = build_node_chain(scenario, {
                                                    {ActivityType::kPick, {0, 1}},
                                                    {ActivityType::kDrop, {1}},
                                                    {ActivityType::kDrop, {0}},
                                                });

  EXPECT_EQ(export_order_inds(nodes, LoadUnloadPolicyType::kFilo), (OrderInds{{0, 1}, {1}, {0}}));
}

TEST(VisualActivityOrderTest, OrdersDropNodeByPickNodeRouteOrder) {
  AppendOrderScenario scenario;
  const auto nodes = build_node_chain(scenario, {
                                                    {ActivityType::kPick, {0}},
                                                    {ActivityType::kPick, {1}},
                                                    {ActivityType::kDrop, {1, 0}},
                                                });

  EXPECT_EQ(export_order_inds(nodes, LoadUnloadPolicyType::kFifo), (OrderInds{{0}, {1}, {0, 1}}));
  EXPECT_EQ(export_order_inds(nodes, LoadUnloadPolicyType::kFilo), (OrderInds{{0}, {1}, {1, 0}}));
}

TEST(VisualActivityOrderTest, FiloReversesTieOrderBetweenPickAndDropNodes) {
  AppendOrderScenario scenario;
  const auto nodes = build_node_chain(scenario, {
                                                    {ActivityType::kPick, {1, 0}},
                                                    {ActivityType::kDrop, {0, 1}},
                                                });

  EXPECT_EQ(export_order_inds(nodes, LoadUnloadPolicyType::kFifo), (OrderInds{{0, 1}, {0, 1}}));
  EXPECT_EQ(export_order_inds(nodes, LoadUnloadPolicyType::kFilo), (OrderInds{{0, 1}, {1, 0}}));
}

TEST(VisualActivityOrderTest, FifoAndFiloAcrossMultiplePickAndDropNodes) {
  AppendOrderScenario scenario;
  const auto fifo_nodes = build_node_chain(scenario, {
                                                         {ActivityType::kPick, {0}},
                                                         {ActivityType::kPick, {2, 1}},
                                                         {ActivityType::kDrop, {1, 0}},
                                                         {ActivityType::kDrop, {2}},
                                                     });
  EXPECT_EQ(export_order_inds(fifo_nodes, LoadUnloadPolicyType::kFifo),
            (OrderInds{{0}, {1, 2}, {0, 1}, {2}}));

  const auto filo_nodes = build_node_chain(scenario, {
                                                         {ActivityType::kPick, {1, 0}},
                                                         {ActivityType::kPick, {2}},
                                                         {ActivityType::kDrop, {2}},
                                                         {ActivityType::kDrop, {0, 1}},
                                                     });
  EXPECT_EQ(export_order_inds(filo_nodes, LoadUnloadPolicyType::kFilo),
            (OrderInds{{0, 1}, {2}, {2}, {1, 0}}));
}

TEST(VisualActivityOrderTest, NoneKeepsActivityChainOrder) {
  AppendOrderScenario scenario;
  const auto nodes = build_node_chain(scenario, {
                                                    {ActivityType::kPick, {1, 0}},
                                                    {ActivityType::kDrop, {0, 1}},
                                                });

  EXPECT_EQ(export_order_inds(nodes, LoadUnloadPolicyType::kNone), (OrderInds{{1, 0}, {0, 1}}));
}

TEST(VisualActivityOrderTest, LocalizationWritesOrderedCargoOrders) {
  AlnsRepairFixture fixture(PickDropPatternType::kMpmd, LoadUnloadPolicyType::kFifo);
  const std::vector<const Order*>& orders = fixture.orders();
  // 两个订单同 pick 站点: 链上 pick 顺序为 [1, 0], drop 顺序为 [0, 1]
  LoadRouteOrders route_orders;
  route_orders.nodes = {
      {.activity_type = ActivityType::kPick, .orders = {orders[1], orders[0]}},
      {.activity_type = ActivityType::kDrop, .orders = {orders[0]}},
      {.activity_type = ActivityType::kDrop, .orders = {orders[1]}},
  };
  auto load = fixture.load_editor()->build(route_orders, fixture.vehicles()[0], nullptr);
  ASSERT_TRUE(load->is_feasible());
  // 导出前 pick 节点内 activity 顺序为 [1, 0], 与 FIFO 相反
  const auto nodes = load->unfold_node_linked();
  const auto pick_node = std::ranges::find_if(nodes.begin(), nodes.end(),
                                              [](const Node* node) { return node->is_pick(); });
  ASSERT_NE(pick_node, nodes.end());
  ASSERT_EQ((*pick_node)->first->order->ind, 1);

  const std::filesystem::path output_dir =
      std::filesystem::temp_directory_path() / "yun_visual_activity_order_test";
  std::filesystem::remove_all(output_dir);
  const auto logger = std::make_shared<spdlog::logger>(
      "visual_activity_order_test", std::make_shared<spdlog::sinks::null_sink_mt>());
  const VisualManager manager(output_dir.string(), fixture.scenario(), logger);
  manager.localization_plan_result({load.get()}, {}, {});

  // pick 节点按 FIFO 排成 [0, 1], 其后两个 drop 节点各一个订单
  EXPECT_EQ(read_cargo_order_codes(output_dir / kLoadLocationsFileName),
            (std::vector<std::string>{"CO0", "CO1", "CO0", "CO1"}));
  std::filesystem::remove_all(output_dir);
}
