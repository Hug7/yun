/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_ls_move_adapter.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "algo_ls_fixture.h"
#include "algo_ls_pattern_fixture.h"
#include "algo_ls_search.h"
#include "pdm_graph_order.h"
#include "pdm_load.h"

namespace {

using LoadInds = std::vector<int>;

/** @brief move 涉事的车次下标(去重) */
LoadInds touched_loads(const LsMove& move) {
  LoadInds inds;
  const auto add = [&inds](const int load_ind) {
    if (std::find(inds.begin(), inds.end(), load_ind) == inds.end()) {
      inds.push_back(load_ind);
    }
  };
  std::visit(
      [&add](const auto& m) {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, LsRelocateMove>) {
          add(m.block.load_ind);
          add(m.to_load);
        } else if constexpr (std::is_same_v<T, LsExchangeMove>) {
          add(m.first.load_ind);
          add(m.second.load_ind);
        } else {
          add(m.block.load_ind);
        }
      },
      move);
  return inds;
}

/** @brief START -> 真实节点 -> END 的里程, 与适配器 preview 的口径一致 */
std::int64_t route_distance(const Load& load) {
  const DistMatrix* matrix = load.vehicle->get_dist_matrix();
  std::int64_t total = 0;
  int from = load.first_node->loc->ind;
  for (const Node* node = load.first_node->next.get(); node->hase_next(); node = node->next.get()) {
    total += matrix->get_dist(from, node->loc->ind);
    from = node->loc->ind;
  }
  return total + matrix->get_dist(from, load.last_node->loc->ind);
}

/** @brief 失败诊断用的 move 描述 */
std::string move_text(const LsMove& move) {
  return std::visit(
      [](const auto& m) {
        using T = std::decay_t<decltype(m)>;
        if constexpr (std::is_same_v<T, LsRelocateMove>) {
          return "relocate " + std::to_string(m.block.load_ind) + ":" +
                 std::to_string(m.block.first_unit) + "+" + std::to_string(m.block.unit_count) +
                 " -> " + std::to_string(m.to_load) + "@" + std::to_string(m.to_slot);
        } else if constexpr (std::is_same_v<T, LsExchangeMove>) {
          return "exchange " + std::to_string(m.first.load_ind) + ":" +
                 std::to_string(m.first.first_unit) + "+" + std::to_string(m.first.unit_count) +
                 " <-> " + std::to_string(m.second.load_ind) + ":" +
                 std::to_string(m.second.first_unit) + "+" + std::to_string(m.second.unit_count);
        } else {
          return "reverse " + std::to_string(m.block.load_ind) + ":" +
                 std::to_string(m.block.first_unit) + "+" + std::to_string(m.block.unit_count);
        }
      },
      move);
}

/** @brief 让所有订单两两互为近邻的关系图, 用于跑通 KNN 剪枝路径 */
OrderRelationshipGraph::UPtr complete_relationship_graph(const int order_count) {
  auto graph = std::make_unique<OrderRelationshipGraph>(static_cast<std::size_t>(order_count));
  for (int from = 0; from < order_count; ++from) {
    for (int to = 0; to < order_count; ++to) {
      if (from == to) {
        continue;
      }
      graph->rows[static_cast<std::size_t>(from)][to] =
          OrderRelationshipElement{.from_order_ind = from, .to_order_ind = to, .rank = to};
    }
  }
  return graph;
}

/** @brief 每种模式的初始解: 三条车次, 两侧都有多个站点 */
std::vector<LsPatternFixture::Group> groups_for(const PickDropPatternType pattern) {
  // SPMD 同车必须同提货站点, 另外三种模式没有跨订单的站点共享限制
  if (pattern == PickDropPatternType::kSpmd) {
    return {{{0}, 0}, {{1, 2}, 1}, {{3, 4}, 2}};
  }
  return {{{0, 1}, 0}, {{2, 3}, 1}, {{4}, 2}};
}

LsParameter ls_parameter() {
  LsParameter parameter;
  parameter.knn_neighbor_count = 0;
  return parameter;
}

/**
 * @brief 把车次重成交错链: 每个 pick 节点后面紧跟它自己的 drop 节点
 * @details LoadEditor::build 逐单 append, PDP 出来的链形总是 P*D*; 交错链由
 *          ruin / repair 路径产生, 这里手工摆出来, 用于覆盖其上的全部候选。
 */
void interleave_load(Load& load) {
  std::vector<Node*> picks;
  for (Node* node = load.first_node->next.get(); node != nullptr && node->hase_next();
       node = node->next.get()) {
    if (node->is_pick()) {
      picks.push_back(node);
    }
  }
  for (Node* pick : picks) {
    std::vector<Node*> drops;
    for (const Activity* activity = pick->first.get(); activity != nullptr;
         activity = activity->next.get()) {
      Node* drop_node = activity->related->owner_node;
      if (drop_node->activity_type == ActivityType::kDrop &&
          std::find(drops.begin(), drops.end(), drop_node) == drops.end()) {
        drops.push_back(drop_node);
      }
    }
    for (Node* drop : drops) {
      if (drop->prev == pick) {
        continue;
      }
      Node::UPtr detached = NodeOps::detach_range(drop->prev->next, drop);
      NodeOps::attach_chain_after(pick, std::move(detached));
    }
  }
}

/** @brief 校验一个候选: preview 的里程增量与 apply 之后的重算一致, 结构不变量成立 */
void expect_candidate_valid(const LsMoveAdapter& move_adapter, const Solution& sol,
                            const LsMove& move) {
  const std::optional<LsMovePreview> preview = move_adapter.preview(sol, move);
  ASSERT_TRUE(preview.has_value()) << move_text(move);
  std::int64_t old_total = 0;
  std::int64_t new_total = 0;
  std::vector<Load::UPtr> copies;
  for (const int load_ind : touched_loads(move)) {
    const Load& load = *sol.loads[static_cast<std::size_t>(load_ind)];
    old_total += route_distance(load);
    copies.push_back(move_adapter.copy_load(load));
  }
  const bool applied = copies.size() == 1
                           ? move_adapter.apply(copies[0].get(), copies[0].get(), move)
                           : move_adapter.apply(copies[0].get(), copies[1].get(), move);
  ASSERT_TRUE(applied) << move_text(move);
  for (auto& copy : copies) {
    move_adapter.canonicalize(copy.get());
    expect_load_chain_invariants(*copy);
    EXPECT_FALSE(copy->is_empty());
    new_total += route_distance(*copy);
  }
  EXPECT_EQ(new_total - old_total, preview->delta_dist) << move_text(move);
}

/** @brief 枚举当前解上的全部结构合法候选, 逐个校验 */
void expect_all_candidates_valid(const PickDropPatternType pattern,
                                 const LoadUnloadPolicyType policy,
                                 const std::vector<LsPatternFixture::Group>& groups) {
  const LsPatternFixture fixture(pattern, policy);
  auto sol = fixture.make_solution(groups);
  const std::unique_ptr<LsMoveAdapter> move_adapter = create_ls_move_adapter(fixture.problem());
  ASSERT_NE(move_adapter, nullptr);
  const std::vector<LsMove> moves = fixture.all_moves(*sol, *move_adapter);
  EXPECT_GT(moves.size(), 5u);
  for (const LsMove& move : moves) {
    expect_candidate_valid(*move_adapter, *sol, move);
  }
}

/** @brief 整体搜索: 目标不增、车次数与车型不变、每条车次可行且结构合法 */
void expect_search_keeps_invariants(const PickDropPatternType pattern,
                                    const LoadUnloadPolicyType policy) {
  const LsPatternFixture fixture(pattern, policy);
  auto sol = fixture.make_solution(groups_for(pattern));
  std::vector<const Vehicle*> vehicles;
  for (const auto& load : sol->loads) {
    vehicles.push_back(load->vehicle);
  }
  std::set<int> expected_orders;
  for (const Order* order : fixture.orders()) {
    expected_orders.insert(order->ind);
  }

  const LsSearch search(fixture.problem(), ls_parameter(), {});
  const LsReport report = search.run(sol.get());

  EXPECT_DOUBLE_EQ(report.final_obj, report.initial_obj + report.delta_obj);
  EXPECT_LE(report.final_obj, report.initial_obj);
  EXPECT_EQ(report.termination_reason, "no_improvement");
  expect_solution_invariants(*sol, vehicles, expected_orders);
}

class NodeMoveAdapterTest : public testing::TestWithParam<PickDropPatternType> {};

INSTANTIATE_TEST_SUITE_P(AllPatterns, NodeMoveAdapterTest,
                         testing::Values(PickDropPatternType::kSpmd, PickDropPatternType::kMpsd,
                                         PickDropPatternType::kMpmd, PickDropPatternType::kPdp));

class NodeMoveAdapterPolicyTest
    : public testing::TestWithParam<std::tuple<PickDropPatternType, LoadUnloadPolicyType>> {};

INSTANTIATE_TEST_SUITE_P(
    AllPolicies, NodeMoveAdapterPolicyTest,
    testing::Combine(testing::Values(PickDropPatternType::kSpmd, PickDropPatternType::kMpsd,
                                     PickDropPatternType::kMpmd, PickDropPatternType::kPdp),
                     testing::Values(LoadUnloadPolicyType::kNone, LoadUnloadPolicyType::kFifo,
                                     LoadUnloadPolicyType::kFilo)));

}  // namespace

TEST_P(NodeMoveAdapterTest, PreviewDeltaMatchesApply) {
  expect_all_candidates_valid(GetParam(), LoadUnloadPolicyType::kNone, groups_for(GetParam()));
}

TEST_P(NodeMoveAdapterTest, SearchKeepsInvariants) {
  expect_search_keeps_invariants(GetParam(), LoadUnloadPolicyType::kNone);
}

TEST_P(NodeMoveAdapterPolicyTest, PreviewDeltaMatchesApply) {
  const auto [pattern, policy] = GetParam();
  expect_all_candidates_valid(pattern, policy, groups_for(pattern));
}

TEST_P(NodeMoveAdapterPolicyTest, SearchKeepsInvariants) {
  const auto [pattern, policy] = GetParam();
  expect_search_keeps_invariants(pattern, policy);
}

TEST_F(NodeMoveAdapterTest, FactoryRejectsNullProblem) {
  EXPECT_EQ(create_ls_move_adapter(nullptr), nullptr);
}

// 交错链上的全部合法候选: preview 与 apply 一致、结构不变量成立
TEST(LsMoveAdapterPdpTest, InterleavedChainStaysValid) {
  const LsPatternFixture fixture(PickDropPatternType::kPdp);
  auto sol = fixture.make_solution({{{0, 2}, 0}, {{1, 3}, 1}, {{4}, 2}});
  for (auto& load : sol->loads) {
    interleave_load(*load);
    expect_load_chain_invariants(*load);
  }
  const std::unique_ptr<LsMoveAdapter> move_adapter = create_ls_move_adapter(fixture.problem());
  ASSERT_NE(move_adapter, nullptr);
  const std::vector<LsMove> moves = fixture.all_moves(*sol, *move_adapter);
  ASSERT_FALSE(moves.empty());
  for (const LsMove& move : moves) {
    expect_candidate_valid(*move_adapter, *sol, move);
  }
}

// 交错链上跑一遍含 2-opt 的全部算子: 目标不增、结构不变量保持
TEST(LsMoveAdapterPdpTest, SearchOnInterleavedChainKeepsInvariants) {
  const LsPatternFixture fixture(PickDropPatternType::kPdp);
  auto sol = fixture.make_solution({{{0, 2}, 0}, {{1, 3}, 1}, {{4}, 2}});
  for (auto& load : sol->loads) {
    interleave_load(*load);
  }
  std::vector<const Vehicle*> vehicles;
  for (const auto& load : sol->loads) {
    vehicles.push_back(load->vehicle);
  }
  std::set<int> expected_orders;
  for (const Order* order : fixture.orders()) {
    expected_orders.insert(order->ind);
  }

  const LsSearch search(fixture.problem(), ls_parameter(), LsPatternFixture::all_operator_params());
  const LsReport report = search.run(sol.get());

  EXPECT_DOUBLE_EQ(report.final_obj, report.initial_obj + report.delta_obj);
  EXPECT_LE(report.final_obj, report.initial_obj);
  expect_solution_invariants(*sol, vehicles, expected_orders);
}

// 开启 KNN 剪枝的搜索在所有模式下同样保持不变量
TEST_P(NodeMoveAdapterTest, KnnPrunedSearchKeepsInvariants) {
  const LsPatternFixture fixture(GetParam());
  auto sol = fixture.make_solution(groups_for(GetParam()));
  std::vector<const Vehicle*> vehicles;
  for (const auto& load : sol->loads) {
    vehicles.push_back(load->vehicle);
  }
  std::set<int> expected_orders;
  for (const Order* order : fixture.orders()) {
    expected_orders.insert(order->ind);
  }

  LsParameter parameter = ls_parameter();
  parameter.knn_neighbor_count = 2;
  const OrderRelationshipGraph::UPtr graph =
      complete_relationship_graph(static_cast<int>(fixture.orders().size()));
  const LsSearch search(fixture.problem(), parameter, {}, graph.get());
  const LsReport report = search.run(sol.get());

  EXPECT_LE(report.final_obj, report.initial_obj);
  EXPECT_GT(report.pruned, 0);
  expect_solution_invariants(*sol, vehicles, expected_orders);
}
