/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

class Load;
class Order;
class Problem;
class Solution;

struct LoadPoolParam {
  std::size_t max_size{3000};
  int prune_threshold_ratio{80};
  int prune_check_period{20};
  double prune_fraction{0.2};
  double jaccard_threshold{0.8};
  double value_used_bonus{1.0};
  double value_recent_bonus{0.5};
  int value_recent_window{50};
  double eps{1e-9};
};

struct LoadPoolEntry {
  Load* load{nullptr};
  std::vector<const Order*> orders;
  double obj_val{0.0};
  std::size_t usage_count{0};
  std::uint64_t born_epoch{0};
  std::uint64_t last_selected_epoch{0};
};

namespace load_pool_detail {

/**
 * @brief 两个订单覆盖集合的 Jaccard 相似度
 * @details 输入顺序任意; 两者都为空时返回 0
 */
[[nodiscard]] double coverage_jaccard(const std::vector<const Order*>& lhs,
                                      const std::vector<const Order*>& rhs);

}  // namespace load_pool_detail

class LoadPool {
 public:
  /**
   * @param problem 提供 deep_copy_load 与 eval_load
   * @param order_index 需求全集; 以 Order::ind 升序排序
   * @param param load pool参数集
   */
  LoadPool(const Problem* problem, std::vector<const Order*> order_index,
           const LoadPoolParam& param = LoadPoolParam{});
  ~LoadPool();

  LoadPool(const LoadPool&) = delete;
  LoadPool& operator=(const LoadPool&) = delete;

  /**
   * @brief 把解中的每条车次深拷贝入池, 覆盖相同的只保留更便宜的一条
   * @return 新增条目数
   */
  [[nodiscard]] std::size_t add_batch(const Solution* sol);

  /**
   * @brief 记录 SPP 选中的列; 越界下标忽略
   */
  void mark_selected(const std::vector<std::size_t>& entry_indices);

  [[nodiscard]] std::size_t size() const;
  [[nodiscard]] const std::vector<LoadPoolEntry>& entries() const;
  [[nodiscard]] const std::vector<const Order*>& order_index() const;

 private:
  [[nodiscard]] bool add_entry(Load* load);
  /**
   * @brief 去重并淘汰到目标规模
   * @details 被池覆盖过的每个订单至少保留一条覆盖它的条目; 都是唯一覆盖时提前停止,
   *          结果规模可大于目标
   */
  void prune();
  [[nodiscard]] double value_score(const LoadPoolEntry& entry) const;

  const Problem* problem_;
  std::vector<const Order*> order_index_;
  std::unordered_map<const Order*, std::size_t> order_pos_;
  LoadPoolParam param_;
  std::vector<LoadPoolEntry> entries_;
  std::unordered_map<std::size_t, std::vector<std::size_t>> hash_index_;
  std::uint64_t epoch_{0};
  std::size_t batch_count_{0};
};
