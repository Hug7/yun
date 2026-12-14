/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_cache.h"

// ====== implement of Cache ======
Cache::Cache(const Parameter* parameter)
    : node_time_window(
          std::make_unique<NodeTimeWindowCache>(parameter->plan_datetime_range.get())) {}

void Cache::archive(const CacheStoreBuffer* cache_store_buffer) const {
  this->node_time_window->archive(cache_store_buffer->node_time_window.get());
}