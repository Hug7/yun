/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <memory>
#include <utility>
#include <vector>

#include "bdm_dist_matrix.h"
#include "bdm_location.h"
#include "pdm_node.h"
#include "prob_pattern.h"
#include "prob_pattern_append_order_test_helper.h"
#include "prob_pattern_pd_spmd.h"

namespace {

/**
 * @brief 构造一段 node 链, 便于按 [type, loc] 顺序搭出 anchor/successor
 */
class NodeChain {
 public:
  NodeChain() = default;

  Node* append(const ActivityType type, const Location* loc) {
    auto node = std::make_unique<Node>(type, loc);
    Node* cur = node.get();
    if (this->head_ == nullptr) {
      this->head_ = std::move(node);
    } else {
      cur->prev = this->tail_;
      this->tail_->next = std::move(node);
    }
    this->tail_ = cur;
    return cur;
  }

  Node* head() const { return this->head_.get(); }

 private:
  Node::UPtr head_;
  Node* tail_{nullptr};
};

/**
 * @brief 测试用站点池: 同一 ind 复用同一个 Location 对象
 * @details 生产代码用指针相等判断"同站点"(scenario 内 Location 唯一), 这里必须保持同样的身份语义
 */
class LocationPool {
 public:
  const Location* get(const int ind) {
    if (static_cast<std::size_t>(ind) >= this->locs_.size()) {
      this->locs_.resize(static_cast<std::size_t>(ind) + 1);
    }
    if (this->locs_[static_cast<std::size_t>(ind)] == nullptr) {
      this->locs_[static_cast<std::size_t>(ind)] = std::make_unique<Location>(
          "L" + std::to_string(ind), "", ind, 0, 0, nullptr, nullptr, nullptr);
    }
    return this->locs_[static_cast<std::size_t>(ind)].get();
  }

 private:
  std::vector<std::unique_ptr<Location>> locs_;
};

/**
 * @brief 测试用距离矩阵: d(i, j) = i * 10 + j, 对角为 0
 * @details 故意取非对称, 顺序写反时断言会失败
 */
std::unique_ptr<DistMatrix> BuildDistMatrix() {
  auto dist_matrix = std::make_unique<DistMatrix>(0, 10);
  for (int i = 0; i < 10; ++i) {
    for (int j = 0; j < 10; ++j) {
      dist_matrix->set_dist_time(i, j, i == j ? 0 : i * 10 + j, 0);
    }
  }
  return dist_matrix;
}

constexpr std::int64_t d(const int from, const int to) { return from == to ? 0 : from * 10 + to; }

}  // namespace

TEST(PatternSPMDTest, AppendsAfterAnchorAndBeforeSuccessor) {
  const auto dist_matrix = BuildDistMatrix();
  LocationPool locs;
  NodeChain chain;
  chain.append(ActivityType::kStart, locs.get(0));
  Node* anchor = chain.append(ActivityType::kDrop, locs.get(3));
  Node* successor = chain.append(ActivityType::kEnd, locs.get(4));

  const auto delta =
      PickDropPattern::connection_delta_dist(*dist_matrix, anchor, locs.get(5), locs.get(6));

  // 只算两端连接边: 块内部 d(5, 6) 不累计
  EXPECT_EQ(delta, d(3, 5) + d(6, 4) - d(3, 4));
  // 纯估算: 不改动链结构
  EXPECT_EQ(anchor->next.get(), successor);
  EXPECT_EQ(successor->prev, anchor);
}

TEST(PatternSPMDTest, SingleDropAtAnchorLocationCostsNothing) {
  const auto dist_matrix = BuildDistMatrix();
  LocationPool locs;
  NodeChain chain;
  chain.append(ActivityType::kStart, locs.get(0));
  Node* anchor = chain.append(ActivityType::kDrop, locs.get(2));
  chain.append(ActivityType::kEnd, locs.get(4));

  const auto delta =
      PickDropPattern::connection_delta_dist(*dist_matrix, anchor, locs.get(2), locs.get(2));

  EXPECT_EQ(delta, 0);
}

TEST(PatternSPMDTest, UsesFirstAndLastDropLocationsOnly) {
  const auto dist_matrix = BuildDistMatrix();
  LocationPool locs;
  NodeChain chain;
  chain.append(ActivityType::kStart, locs.get(0));
  Node* anchor = chain.append(ActivityType::kDrop, locs.get(2));
  chain.append(ActivityType::kDrop, locs.get(3));
  chain.append(ActivityType::kEnd, locs.get(4));

  // 首 drop(3) 恰好等于 successor, 但该启发式不模拟合并, 仍按首/尾站点计算
  const auto delta =
      PickDropPattern::connection_delta_dist(*dist_matrix, anchor, locs.get(3), locs.get(1));

  EXPECT_EQ(delta, d(2, 3) + d(1, 4) - d(2, 4));
}

TEST(PatternSPMDTest, RepeatedDropLocationsDoNotDoubleCount) {
  const auto dist_matrix = BuildDistMatrix();
  LocationPool locs;
  NodeChain chain;
  chain.append(ActivityType::kStart, locs.get(0));
  Node* anchor = chain.append(ActivityType::kDrop, locs.get(3));
  chain.append(ActivityType::kEnd, locs.get(4));

  const auto delta =
      PickDropPattern::connection_delta_dist(*dist_matrix, anchor, locs.get(5), locs.get(5));

  EXPECT_EQ(delta, d(3, 5) + d(5, 4) - d(3, 4));
}

TEST(PatternSPMDTest, InsertsBeforeExistingDropNode) {
  const auto dist_matrix = BuildDistMatrix();
  LocationPool locs;
  NodeChain chain;
  chain.append(ActivityType::kStart, locs.get(0));
  Node* anchor = chain.append(ActivityType::kDrop, locs.get(2));
  chain.append(ActivityType::kDrop, locs.get(3));
  chain.append(ActivityType::kEnd, locs.get(4));

  const auto delta =
      PickDropPattern::connection_delta_dist(*dist_matrix, anchor, locs.get(5), locs.get(5));

  EXPECT_EQ(delta, d(2, 5) + d(5, 3) - d(2, 3));
}

namespace {

using pattern_test::AppendOrderScenario;
using pattern_test::NodeExpectation;

}  // namespace

TEST(PatternSPMDTest, AppendToEmptyLoadCreatesPickThenDropNode) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                    });
}

TEST(PatternSPMDTest, AppendSamePickLocationAppendsPickAndCreatesDropNodeAtTail) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 4);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 1}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(4), {1}},
                                    });
}

TEST(PatternSPMDTest, AppendSameDropLocationAppendsToLastDropNode) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 4);
  scenario.set_sites(2, 0, 4);

  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(2)));

  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 1, 2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(4), {1, 2}},
                                    });
}

TEST(PatternSPMDTest, AppendRejectsDifferentPickLocationWithoutChangingRoute) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 4);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  const std::vector<NodeExpectation> before = scenario.snapshot(load.get());

  scenario.set_sites(2, 1, 4);
  EXPECT_FALSE(pattern.append_order_to_load(load.get(), scenario.order(2)));

  EXPECT_EQ(scenario.snapshot(load.get()), before);
  scenario.expect_invariants(load.get());
}

TEST(PatternSPMDTest, EnumerateCountsDropBoundariesFromBack) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 4);
  scenario.set_sites(2, 0, 5);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(2)));
  scenario.set_sites(3, 0, 3);
  const Segment segment({scenario.order(3)});

  EXPECT_EQ(pattern.enumerate_insert_slots(load.get(), &segment),
            (std::vector<InsertSlot>{{1, 0}, {1, 1}, {1, 2}, {1, 3}}));
}

TEST(PatternSPMDTest, EnumerateEmptySegmentReturnsNoSlots) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  const Segment segment({});

  EXPECT_TRUE(pattern.enumerate_insert_slots(load.get(), &segment).empty());
}

TEST(PatternSPMDTest, EnumerateEmptyLoadReturnsNoSlots) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  const Segment segment({scenario.order(0)});

  EXPECT_TRUE(pattern.enumerate_insert_slots(load.get(), &segment).empty());
}

TEST(PatternSPMDTest, EstimateUsesDropAnchorsAndSegmentDropEndpoints) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  load->change_vehicle(scenario.vehicle());
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 4);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 0, 3);
  scenario.set_sites(3, 0, 5);
  scenario.set_dist(scenario.loc(0), scenario.loc(3), 103);
  scenario.set_dist(scenario.loc(2), scenario.loc(3), 101);
  scenario.set_dist(scenario.loc(4), scenario.loc(3), 102);
  const Segment segment({scenario.order(2), scenario.order(3)});
  const std::vector<InsertSlot> slots{InsertSlot{1, 0}, InsertSlot{1, 1}, InsertSlot{1, 2}};

  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, slots);

  EXPECT_EQ(delta_dists, (std::vector<std::int64_t>{112, 131, 153}));
}

TEST(PatternSPMDTest, EstimateEmptySlotsReturnsEmpty) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  const Segment segment({scenario.order(1)});

  const std::vector<std::int64_t> delta_dists =
      pattern.estimate_insert_delta_dists(load.get(), &segment, {});

  EXPECT_TRUE(delta_dists.empty());
}

TEST(PatternSPMDTest, InsertsBetweenDropNodesUsingDropInd) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 4);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 0, 3);
  const Segment segment({scenario.order(2)});

  const auto inserted = pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 1});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 1, 2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(3), {2}},
                                        {ActivityType::kDrop, scenario.loc(4), {1}},
                                    });
}

TEST(PatternSPMDTest, InsertsAfterLastDropUsingZeroDropInd) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 4);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 0, 3);
  const Segment segment({scenario.order(2)});

  const auto inserted = pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 0});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 1, 2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(4), {1}},
                                        {ActivityType::kDrop, scenario.loc(3), {2}},
                                    });
}

TEST(PatternSPMDTest, InsertsBeforeFirstDropUsingDropNodeCount) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  scenario.set_sites(1, 0, 4);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));
  scenario.set_sites(2, 0, 3);
  const Segment segment({scenario.order(2)});

  const auto inserted = pattern.insert_segment_at(load.get(), &segment, InsertSlot{1, 2});

  ASSERT_EQ(inserted.size(), 2u);
  scenario.expect_route(load.get(), {
                                        {ActivityType::kPick, scenario.loc(0), {0, 1, 2}},
                                        {ActivityType::kDrop, scenario.loc(3), {2}},
                                        {ActivityType::kDrop, scenario.loc(2), {0}},
                                        {ActivityType::kDrop, scenario.loc(4), {1}},
                                    });
}

TEST(PatternSPMDTest, AppendInvalidatesRouteProfileCaches) {
  AppendOrderScenario scenario;
  PatternSPMD pattern(scenario.parameter());
  auto load = scenario.create_load(pattern);
  scenario.set_sites(0, 0, 2);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(0)));

  for (int field = 0; field < static_cast<int>(LoadRouteProfileField::kFieldsCount); ++field) {
    load->route_profile->set_dirty_mark(static_cast<LoadRouteProfileField>(field));
  }
  scenario.set_sites(1, 0, 4);
  ASSERT_TRUE(pattern.append_order_to_load(load.get(), scenario.order(1)));

  for (int field = 0; field < static_cast<int>(LoadRouteProfileField::kFieldsCount); ++field) {
    EXPECT_FALSE(load->route_profile->get_dirty_mark(static_cast<LoadRouteProfileField>(field)))
        << "field " << field;
  }
}
