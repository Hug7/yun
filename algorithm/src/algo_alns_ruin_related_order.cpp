/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_ruin_related_order.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <vector>

#include "algo_alns_ruin_common.h"
#include "bdm_time_window_utils.h"
#include "pdm_graph_order.h"
#include "pdm_order.h"

// ====== implement of min_max_normalize ======
std::vector<double> min_max_normalize(const std::vector<double>& values) {
  std::vector<double> res(values.size(), 0.0);
  // 有限值的极值: 非有限值(无穷大/NaN)不参与, 单独映射为 1.0
  bool has_finite = false;
  double finite_min = 0.0;
  double finite_max = 0.0;
  for (const double value : values) {
    if (!std::isfinite(value)) {
      continue;
    }
    if (!has_finite) {
      finite_min = value;
      finite_max = value;
      has_finite = true;
      continue;
    }
    finite_min = std::min(finite_min, value);
    finite_max = std::max(finite_max, value);
  }
  // 全是无穷大: 无法区分, 统一按最远处理
  if (!has_finite) {
    std::ranges::fill(res, 1.0);
    return res;
  }
  const double span = finite_max - finite_min;
  for (std::size_t u = 0; u < values.size(); ++u) {
    const double value = values[u];
    if (!std::isfinite(value)) {
      res[u] = 1.0;
    } else if (span <= 0.0) {
      // 有限值全部相等: 没有区分度
      res[u] = 0.0;
    } else {
      res[u] = (value - finite_min) / span;
    }
  }
  return res;
}

// ====== implement of make_shaw_order_distance_func ======
ShawOrderDistanceFunc make_shaw_order_distance_func(const OrderRelationshipGraph* graph) {
  return [graph](const Order* order_a, const Order* order_b) {
    const std::int64_t time_dist =
        TimeWindowUntils::gap(order_a->pick_time_windows, order_b->pick_time_windows) +
        TimeWindowUntils::gap(order_a->drop_time_windows, order_b->drop_time_windows);
    // 无关系图: 空间项按 0 处理, 等价于只用时间项
    if (graph == nullptr) {
      return std::pair<double, double>{0.0, static_cast<double>(time_dist)};
    }
    // 关系图按订单 ind 建行; 先查 a→b, 再回退 b→a
    const std::size_t row_count = graph->rows.size();
    const auto find_element = [graph, row_count](
                                  const int from_ind,
                                  const int to_ind) -> const OrderRelationshipElement* {
      if (from_ind < 0 || static_cast<std::size_t>(from_ind) >= row_count) {
        return nullptr;
      }
      const auto& row = graph->rows[static_cast<std::size_t>(from_ind)];
      const auto it = row.find(to_ind);
      return it == row.end() ? nullptr : &it->second;
    };
    const OrderRelationshipElement* element = find_element(order_a->ind, order_b->ind);
    if (element == nullptr) {
      element = find_element(order_b->ind, order_a->ind);
    }
    // 查不到记录: 两个订单不可拼车, 视为最远
    if (element == nullptr) {
      return std::pair<double, double>{std::numeric_limits<double>::infinity(),
                                       static_cast<double>(time_dist)};
    }
    const std::int64_t spatial_dist = element->pick_dist + element->drop_dist;
    return std::pair<double, double>{static_cast<double>(spatial_dist),
                                     static_cast<double>(time_dist)};
  };
}

// ====== implement of select_related_removal_order_indices ======
std::vector<int> select_related_removal_order_indices(
    const std::vector<const Order*>& candidate_orders, const std::vector<int>& seed_indices,
    const std::vector<const Order*>& anchor_orders, const ShawOrderDistanceFunc& order_distance,
    const int count, const double spatial_weight, const double time_weight,
    const double noise_exponent, RandomUtils& random) {
  std::vector<int> selected;
  const int order_count = static_cast<int>(candidate_orders.size());
  if (order_count <= 0 || count <= 0 || (seed_indices.empty() && anchor_orders.empty())) {
    return selected;
  }
  selected.reserve(static_cast<std::size_t>(std::min(count, order_count)));
  std::vector<bool> is_seed(static_cast<std::size_t>(order_count), false);
  for (const int seed_order : seed_indices) {
    assert(seed_order >= 0 && seed_order < order_count);
    is_seed[static_cast<std::size_t>(seed_order)] = true;
    selected.push_back(seed_order);
  }
  // 候选池: 初始化后按局部下标升序, 同时作为同距离时的可复现次序
  std::vector<int> pool;
  pool.reserve(static_cast<std::size_t>(order_count) - seed_indices.size());
  for (int u = 0; u < order_count; ++u) {
    if (!is_seed[static_cast<std::size_t>(u)]) {
      pool.push_back(u);
    }
  }

  // 每个候选到「种子 + 锚点」的最小空间/时间距离
  std::vector<double> spatial_dists(pool.size(), std::numeric_limits<double>::infinity());
  std::vector<double> time_dists(pool.size(), std::numeric_limits<double>::infinity());
  const auto update_min_distance = [&](const std::size_t u, const Order* other) {
    const auto [spatial_dist, time_dist] =
        order_distance(candidate_orders[static_cast<std::size_t>(pool[u])], other);
    spatial_dists[u] = std::min(spatial_dists[u], spatial_dist);
    time_dists[u] = std::min(time_dists[u], time_dist);
  };
  for (std::size_t u = 0; u < pool.size(); ++u) {
    for (const int seed_order : seed_indices) {
      update_min_distance(u, candidate_orders[static_cast<std::size_t>(seed_order)]);
    }
    for (const Order* anchor_order : anchor_orders) {
      update_min_distance(u, anchor_order);
    }
  }

  while (static_cast<int>(selected.size()) < count && !pool.empty()) {
    const std::vector<double> normalized_spatial = min_max_normalize(spatial_dists);
    const std::vector<double> normalized_time = min_max_normalize(time_dists);
    std::vector<std::size_t> ranked(pool.size());
    std::iota(ranked.begin(), ranked.end(), 0);
    std::vector<double> combined(pool.size(), 0.0);
    for (std::size_t u = 0; u < pool.size(); ++u) {
      combined[u] = spatial_weight * normalized_spatial[u] + time_weight * normalized_time[u];
    }
    std::ranges::sort(ranked, [&combined, &pool](const std::size_t lhs, const std::size_t rhs) {
      if (combined[lhs] != combined[rhs]) {
        return combined[lhs] < combined[rhs];
      }
      return pool[lhs] < pool[rhs];
    });
    const std::size_t pos = random_rank_position(ranked.size(), noise_exponent, random);
    const std::size_t chosen_pos = ranked[pos];
    const int chosen_order = pool[chosen_pos];
    const Order* chosen = candidate_orders[static_cast<std::size_t>(chosen_order)];
    selected.push_back(chosen_order);

    // 从候选池移除已选订单, 并把新成员的距离并入每个候选的最小距离
    pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(chosen_pos));
    spatial_dists.erase(spatial_dists.begin() + static_cast<std::ptrdiff_t>(chosen_pos));
    time_dists.erase(time_dists.begin() + static_cast<std::ptrdiff_t>(chosen_pos));
    for (std::size_t u = 0; u < pool.size(); ++u) {
      update_min_distance(u, chosen);
    }
  }

  return selected;
}
