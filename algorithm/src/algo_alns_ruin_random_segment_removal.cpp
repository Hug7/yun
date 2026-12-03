/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_random_segment_removal.h"

#include <algorithm>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "algo_alns_ruin_shaw_removal.h"

namespace {

/**
 * @brief 收集车次某一侧的连续 node, 按车辆访问顺序
 * @details 提货侧从首个 node 起连续收集 `is_pick()` 的 node; 卸货侧从末尾 node 起连续收集
 * `is_drop()` 的 node 后翻转
 * @param load 目标车次
 * @param use_pick_side true 取提货侧, false 取卸货侧
 * @return 该侧连续 node, 首尾哨兵不计入
 */
std::vector<Node*> collect_side_nodes(const Load* load, const bool use_pick_side) {
  std::vector<Node*> side_nodes;
  if (use_pick_side) {
    for (Node* node = load->first_node->next.get(); node != nullptr && node->is_pick();
         node = node->next.get()) {
      side_nodes.push_back(node);
    }
    return side_nodes;
  }
  for (Node* node = load->last_node->prev; node != nullptr && node->is_drop(); node = node->prev) {
    side_nodes.push_back(node);
  }
  std::ranges::reverse(side_nodes);
  return side_nodes;
}

}  // namespace

// ====== implement of select_ruin_node_span ======
RuinNodeSpan select_ruin_node_span(const int node_count, RandomUtils& random) {
  const int start = random.random_int(0, node_count - 1);
  const int length = random.random_int(1, node_count - start);
  return RuinNodeSpan{.start = start, .length = length};
}

// ====== implement of AlnsRuinRandomSegmentRemoval ======
AlnsRuinRandomSegmentRemoval::AlnsRuinRandomSegmentRemoval(
    const SolverContext* _context, const OrderRelationshipGraph* _order_relationship_graph,
    const AlnsRuinRandomSegmentRemovalParam& _parameter)
    : AlnsRuinOperator(AlnsRuinOperatorCode::RuinRandomSegmentRemoval, _context,
                       _order_relationship_graph),
      parameter(_parameter) {
  this->segment_random = std::make_unique<RandomUtils>(this->parameter.seed);

  // 校验参数
  if (this->parameter.min_rate < 0.0 || this->parameter.min_rate > 1.0) {
    throw std::invalid_argument(this->code + ": `min_rate` must be in [0, 1], got " +
                                std::to_string(this->parameter.min_rate));
  }
  if (this->parameter.max_rate < 0.0 || this->parameter.max_rate > 1.0) {
    throw std::invalid_argument(this->code + ": `max_rate` must be in [0, 1], got " +
                                std::to_string(this->parameter.max_rate));
  }
  if (this->parameter.min_rate > this->parameter.max_rate) {
    throw std::invalid_argument(
        this->code + ": `min_rate` (" + std::to_string(this->parameter.min_rate) +
        ") must not exceed `max_rate` (" + std::to_string(this->parameter.max_rate) + ")");
  }
  // 少于一条车次时算子不会破坏任何车次, 无法参与搜索
  if (this->parameter.max_ruin_load_count < 1) {
    throw std::invalid_argument(this->code + ": `max_ruin_load_count` must be >= 1, got " +
                                std::to_string(this->parameter.max_ruin_load_count));
  }

  this->parameter.shaw.validate(this->code);
}

std::string AlnsRuinRandomSegmentRemoval::format_parameters() const {
  return std::format(
      "seed={}, min_rate={}, max_rate={}, "
      "max_ruin_load_count={}, {}",
      this->parameter.seed, this->parameter.min_rate, this->parameter.max_rate,
      this->parameter.max_ruin_load_count, this->parameter.shaw.format_parameters());
}

std::unordered_map<int, AlnsRuinLoadActivity::UPtr> AlnsRuinRandomSegmentRemoval::execute(
    Solution* sol) {
  std::unordered_map<int, AlnsRuinLoadActivity::UPtr> select_load_res;
  const int load_count = static_cast<int>(sol->loads.size());
  // 已分配订单数决定目标移除量
  int assigned_order_count = 0;
  for (int load_ind = 0; load_ind < load_count; ++load_ind) {
    assigned_order_count += sol->loads[load_ind]->get_order_count();
  }
  if (assigned_order_count == 0) {
    return select_load_res;
  }
  // 目标移除量按比例区间随机, 至少 1 单
  const int target_order_count =
      std::max(1, this->segment_random->random_int(assigned_order_count, this->parameter.min_rate,
                                                   this->parameter.max_rate));
  int removed_order_count = 0;
  int ruined_load_count = 0;
  // 片段内被移除的提货 activity, 作为 Shaw 补选的种子
  std::vector<Activity*> removed_picks;
  // 车次随机排序后逐条破坏, 每条车次至多破坏一次
  for (const int load_ind : this->segment_random->shuffled_range(load_count)) {
    if (removed_order_count >= target_order_count ||
        ruined_load_count >= this->parameter.max_ruin_load_count) {
      break;
    }
    Load* cur_load = sol->loads[load_ind];
    if (cur_load->get_order_count() == 0) {
      continue;
    }
    // 取 node 数多的一侧; 两侧相等时取卸货侧
    const int pick_node_count = cur_load->get_pick_node_count();
    const int drop_node_count = cur_load->get_drop_node_count();
    const bool use_pick_side = pick_node_count > drop_node_count;
    const std::vector<Node*> side_nodes = collect_side_nodes(cur_load, use_pick_side);
    if (side_nodes.empty()) {
      continue;
    }
    const RuinNodeSpan span =
        select_ruin_node_span(static_cast<int>(side_nodes.size()), *this->segment_random);
    std::vector<Activity*> segment_activities;
    int segment_order_count = 0;
    for (int node_ind = span.start; node_ind < span.start + span.length; ++node_ind) {
      for (Activity* activity = side_nodes[node_ind]->last; activity != nullptr;
           activity = activity->prev) {
        // 提卸成对移除: 只摘一侧会让 order 的另一半动作留在车次上
        segment_activities.push_back(activity);
        segment_activities.push_back(activity->related);
        removed_picks.push_back(activity->activity_type == ActivityType::PICK ? activity
                                                                              : activity->related);
        ++segment_order_count;
      }
    }
    if (segment_activities.empty()) {
      continue;
    }
    auto& load_activities = select_load_res[load_ind];
    if (load_activities == nullptr) {
      load_activities = std::make_unique<AlnsRuinLoadActivity>(load_ind);
    }
    load_activities->activities = std::move(segment_activities);
    removed_order_count += segment_order_count;
    ++ruined_load_count;
  }
  // Shaw 补选: 从片段移除的订单出发, 按相近度补足额外要移除的订单
  if (this->parameter.shaw.enabled()) {
    const std::vector<std::pair<int, Activity*>> pick_activities = collect_pick_activities(sol);
    const std::vector<int> seed_indices = find_pick_indices(pick_activities, removed_picks);
    append_shaw_removal(pick_activities, seed_indices, this->parameter.shaw,
                        this->order_relationship_graph, *this->segment_random, select_load_res);
  }

  return select_load_res;
}
