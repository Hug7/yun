/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern_pd_mpsd.h"

#include <cstdint>
#include <memory>
#include <vector>

#include "pdm_load_pd_mpsd.h"

// ====== implement of PatternMPSD ======
Node* PatternMPSD::find_load_last_pick_node(Load* load) const {
  Node* node = load->last_node->prev;
  while (node != nullptr) {
    if (node->is_pick()) {
      return node;
    }
    node = node->prev;
  }
  return nullptr;
}

Node* PatternMPSD::find_load_first_drop_node(Load* load) const {
  if (Node* node = load->last_node->prev; node->is_drop()) {
    return node;
  }
  return nullptr;
}

Load::UPtr PatternMPSD::create_load(LoadContext* context) const {
  return std::make_unique<LoadMPSD>(context);
}

Load::UPtr PatternMPSD::deep_copy_load(const Load* other) const {
  return std::make_unique<LoadMPSD>(other);
}

bool PatternMPSD::insert_last_delivery(Load* load, const Order* order) const {
  throw std::logic_error("not implemented");
}

std::vector<InsertSlot> PatternMPSD::enumerate_insert_slots(Load* load,
                                                            const Segment* segment) const {
  throw std::logic_error("not implemented");
}

std::vector<Activity*> PatternMPSD::insert_segment_at(Load* load, const Segment* segment,
                                                      const InsertSlot& slot) const {
  throw std::logic_error("not implemented");
}

std::vector<std::int64_t> PatternMPSD::estimate_insert_delta_dists(
    Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const {
  throw std::logic_error("not implemented");
}
