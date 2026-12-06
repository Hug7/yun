/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

/**
 * @brief 把订单时间窗模式 id 列表整理成缓存键的规范形式: 升序去重
 * @details 缓存值只取决于节点上各订单时间窗内容的集合, 与订单顺序和重复无关, 因此键必须先
 * 规范化; 持有键与非持有视图都只在规范形式上比较。
 */
inline void tw_key_canonicalize(std::vector<int>& pattern_ids) {
  std::ranges::sort(pattern_ids);
  pattern_ids.erase(std::ranges::unique(pattern_ids).begin(), pattern_ids.end());
}

/**
 * @brief 键哈希值的唯一计算入口, 持有键与非持有视图必须算出同一个值
 */
inline std::uint64_t tw_key_hash_code(const int* pattern_ids, const int pattern_len) {
  std::uint64_t hash_code = 1;
  for (int u = 0; u < pattern_len; u++) {
    hash_code = hash_code * 31 + pattern_ids[u];
  }
  return hash_code;
}
