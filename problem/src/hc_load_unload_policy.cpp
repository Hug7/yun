/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "hc_load_unload_policy.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

/**
 * @brief 按 order->ind 直接索引的提货节点序号表, 按需扩容并跨调用复用
 */
struct PickIndexScratch {
  std::vector<std::uint32_t> stamps;
  std::vector<int> pick_indices;
  std::uint32_t generation = 0;

  void ensure(const std::size_t ind) {
    if (ind < stamps.size()) {
      return;
    }
    const std::size_t new_size = std::max(ind + 1, stamps.size() * 2);
    stamps.resize(new_size, 0);
    pick_indices.resize(new_size, 0);
  }

  void begin_eval() {
    if (generation == std::numeric_limits<std::uint32_t>::max()) {
      std::ranges::fill(stamps, 0);
      generation = 0;
    }
    ++generation;
  }
};

thread_local PickIndexScratch tl_pick_index_scratch;

}  // namespace

// ====== implement of HcLoadUnloadPolicyFILO ======
HardConstrScore HcLoadUnloadPolicyFILO::eval(Load* load) {
  if (satisfies_load_unload_policy(load, false)) {
    return HardConstrScore(code);
  }
  return HardConstrScore(this->code, false, 1, 1, this->seq_type, this->vehicle_type,
                         InfeasibleReasonCollection::kFiloLoadUnloadPolicy);
}

// ====== implement of HcLoadUnloadPolicyFIFO ======
HardConstrScore HcLoadUnloadPolicyFIFO::eval(Load* load) {
  if (satisfies_load_unload_policy(load, true)) {
    return HardConstrScore(code);
  }
  return HardConstrScore(this->code, false, 1, 1, this->seq_type, this->vehicle_type,
                         InfeasibleReasonCollection::kFifoLoadUnloadPolicy);
}

bool satisfies_load_unload_policy(const Load* load, const bool fifo) {
  PickIndexScratch& scratch = tl_pick_index_scratch;
  scratch.begin_eval();
  int pick_index = -1;
  bool has_prev_drop = false;
  int prev_min = 0;
  int prev_max = 0;
  for (const Node* node = load->first_node->next.get(); node->hase_next();
       node = node->next.get()) {
    if (node->activity_type == ActivityType::kPick) {
      ++pick_index;
      for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
        // 临时订单的 ind 为 -1, 整体 +1 后再作下标
        const size_t order_ind = activity->order->ind + 1;
        scratch.ensure(order_ind);
        scratch.stamps[order_ind] = scratch.generation;
        scratch.pick_indices[order_ind] = pick_index;
      }
    }
    if (node->activity_type == ActivityType::kDrop) {
      bool has_order = false;
      int cur_min = 0;
      int cur_max = 0;
      for (const Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
        // 临时订单的 ind 为 -1, 整体 +1 后再作下标
        const size_t order_ind = activity->order->ind + 1;
        if (order_ind >= scratch.stamps.size() ||
            scratch.stamps[order_ind] != scratch.generation) {
          continue;
        }
        const int picked_index = scratch.pick_indices[order_ind];
        if (!has_order) {
          cur_min = picked_index;
          cur_max = picked_index;
          has_order = true;
        } else {
          cur_min = std::min(cur_min, picked_index);
          cur_max = std::max(cur_max, picked_index);
        }
      }
      if (!has_order) {
        continue;
      }
      if (has_prev_drop && (fifo ? prev_max > cur_min : prev_min < cur_max)) {
        return false;
      }
      prev_min = cur_min;
      prev_max = cur_max;
      has_prev_drop = true;
    }
  }
  return true;
}
