/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "prob_pattern.h"

class PatternMPSD : public PickDropPattern {
 public:
  explicit PatternMPSD(const Parameter* _parameter) : PickDropPattern(_parameter) {}

  Node* find_load_last_pick_node(Load* load) const override;

  Node* find_load_first_drop_node(Load* load) const override;

  Load::UPtr create_load(LoadContext* context) const override;

  Load::UPtr deep_copy_load(const Load* other) const override;

  bool append_order_to_load(Load* load, const Order* order) const override;

  std::vector<InsertSlot> enumerate_insert_slots(Load* load, const Segment* segment) const override;

  std::vector<Activity*> insert_segment_at(Load* load, const Segment* segment,
                                           const InsertSlot& slot) const override;

  std::vector<std::int64_t> estimate_insert_delta_dists(
      Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const override;
};
