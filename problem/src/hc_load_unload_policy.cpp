/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "hc_load_unload_policy.h"

#include <algorithm>
#include <unordered_map>

namespace {

bool satisfies_load_unload_policy(Load* load, bool fifo) {
  if (load->get_pick_node_count() == 1 || load->get_drop_node_count() == 1) {
    return true;
  }
  std::unordered_map<int, int> order_pick_indices;
  int pick_index = -1;
  bool has_prev_drop = false;
  int prev_min = 0;
  int prev_max = 0;
  for (Node* node = load->first_node->next.get(); node->hase_next(); node = node->next.get()) {
    if (node->activity_type == ActivityType::kPick) {
      ++pick_index;
      for (Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
        order_pick_indices.emplace(activity->order->ind, pick_index);
      }
    }
    if (node->activity_type == ActivityType::kDrop) {
      bool has_order = false;
      int cur_min = 0;
      int cur_max = 0;
      for (Activity* activity = node->last; activity != nullptr; activity = activity->prev) {
        const auto it = order_pick_indices.find(activity->order->ind);
        if (it == order_pick_indices.end()) {
          continue;
        }
        if (!has_order) {
          cur_min = it->second;
          cur_max = it->second;
          has_order = true;
        } else {
          cur_min = std::min(cur_min, it->second);
          cur_max = std::max(cur_max, it->second);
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
