/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_segment_builder.h"

#include <algorithm>
#include <ranges>
#include <vector>

#include "pdm_order.h"

std::vector<Segment> SegmentBuilder::call(const Solution* sol) {
  // 按订单 ind 降序构造 segment, 使 segment 下标不受 unordered_map 迭代顺序影响
  std::vector<const Order*> orders;
  orders.reserve(sol->unassigned_orders.size());
  for (const auto& order : sol->unassigned_orders | std::views::values) {
    orders.push_back(order);
  }
  std::ranges::sort(orders, [](const Order* lhs, const Order* rhs) { return lhs->ind > rhs->ind; });

  std::vector<Segment> segments;
  segments.reserve(orders.size());
  for (const Order* order : orders) {
    segments.emplace_back(std::vector<const Order*>{order});
  }

  return segments;
}
