/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "prob_pattern_pd_mpmd.h"

#include <cstdint>
#include <memory>
#include <vector>

#include "pdm_load_pd_mpmd.h"

// ====== implement of PatternMPMD ======
Load::UPtr PatternMPMD::create_load(LoadContext* context) const {
  return std::make_unique<LoadMPMD>(context);
}

Load::UPtr PatternMPMD::deep_copy_load(const Load* other) const {
  return std::make_unique<LoadMPMD>(other);
}

bool PatternMPMD::insert_last_delivery(Load* load, const Order* order) const {
  throw std::logic_error("not implemented");
}

std::vector<InsertSlot> PatternMPMD::enumerate_insert_slots(Load* load,
                                                            const Segment* segment) const {
  throw std::logic_error("not implemented");
}

std::vector<Activity*> PatternMPMD::insert_segment_at(Load* load, const Segment* segment,
                                                      const InsertSlot& slot) const {
  throw std::logic_error("not implemented");
}

std::vector<std::int64_t> PatternMPMD::estimate_insert_delta_dists(
    Load* load, const Segment* segment, const std::vector<InsertSlot>& slots) const {
  throw std::logic_error("not implemented");
}
