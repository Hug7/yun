/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_load_pool.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

#include "pdm_load.h"
#include "pdm_solution.h"
#include "prob_problem.h"

namespace {

std::vector<int> coverage_indices(const std::vector<const Order*>& orders) {
  std::vector<int> indices;
  indices.reserve(orders.size());
  for (const auto* order : orders) {
    indices.push_back(order->ind);
  }
  std::ranges::sort(indices);
  return indices;
}

std::size_t hash_indices(const std::vector<int>& indices) {
  std::size_t hash = 14695981039346656037ULL;
  for (const int ind : indices) {
    hash ^= static_cast<std::size_t>(ind);
    hash *= static_cast<std::size_t>(1099511628211ULL);
  }
  return hash;
}

bool same_indices(const std::vector<const Order*>& lhs, const std::vector<const Order*>& rhs) {
  return coverage_indices(lhs) == coverage_indices(rhs);
}

// 条目覆盖的订单在 order_index_ 中的位置, 升序
std::vector<int> order_positions(const std::vector<const Order*>& orders,
                                 const std::unordered_map<const Order*, std::size_t>& order_pos) {
  std::vector<int> positions;
  positions.reserve(orders.size());
  for (const Order* order : orders) {
    positions.push_back(static_cast<int>(order_pos.at(order)));
  }
  std::ranges::sort(positions);
  return positions;
}

}  // namespace

LoadPool::LoadPool(const Problem* problem, std::vector<const Order*> order_index,
                   const LoadPoolParam& param)
    : problem_(problem), order_index_(std::move(order_index)), param_(param) {
  for (std::size_t pos = 0; pos < order_index_.size(); ++pos) {
    order_pos_.emplace(order_index_[pos], pos);
  }
}

LoadPool::~LoadPool() {
  for (const auto& entry : entries_) {
    delete entry.load;
  }
}

std::size_t LoadPool::size() const { return this->entries_.size(); }

const std::vector<LoadPoolEntry>& LoadPool::entries() const { return this->entries_; }

const std::vector<const Order*>& LoadPool::order_index() const { return this->order_index_; }

std::size_t LoadPool::add_batch(const Solution* sol) {
  ++this->epoch_;
  std::size_t added = 0;
  for (Load* load : sol->loads) {
    if (load == nullptr || load->is_empty() || load->is_infeasible()) {
      continue;
    }
    if (this->add_entry(load)) {
      ++added;
    }
  }
  ++this->batch_count_;
  const auto threshold = static_cast<std::size_t>(this->param_.max_size) *
                         static_cast<std::size_t>(this->param_.prune_threshold_ratio) / 100;
  const auto period = static_cast<std::size_t>(this->param_.prune_check_period);
  if (period > 0 && this->batch_count_ % period == 0 && this->entries_.size() >= threshold) {
    this->prune();
  }
  return added;
}

bool LoadPool::add_entry(Load* load) {
  const std::vector<const Order*> orders = load->get_orders();
  if (orders.empty()) {
    return false;
  }
  for (const auto* order : orders) {
    if (!this->order_pos_.contains(order)) {
      return false;
    }
  }
  const std::size_t hash = hash_indices(coverage_indices(orders));
  auto& bucket = this->hash_index_[hash];
  for (const std::size_t index : bucket) {
    if (!same_indices(this->entries_[index].orders, orders)) {
      continue;
    }
    // 同覆盖: 只保留 obj_val 更低的一条
    Load* copy = this->problem_->pd_pattern->deep_copy_load(load);
    this->problem_->eval_load(copy);
    if (copy->get_obj_val() < this->entries_[index].obj_val - this->param_.eps) {
      delete this->entries_[index].load;
      this->entries_[index].load = copy;
      this->entries_[index].obj_val = copy->get_obj_val();
      this->entries_[index].orders = orders;
    } else {
      delete copy;
    }
    return false;
  }
  Load* copy = this->problem_->pd_pattern->deep_copy_load(load);
  this->problem_->eval_load(copy);
  if (copy->is_infeasible()) {
    delete copy;
    return false;
  }
  this->entries_.push_back(LoadPoolEntry{copy, orders, copy->get_obj_val(), 0, this->epoch_, 0});
  bucket.push_back(this->entries_.size() - 1);
  return true;
}

void LoadPool::mark_selected(const std::vector<std::size_t>& entry_indices) {
  for (const std::size_t index : entry_indices) {
    if (index >= this->entries_.size()) {
      continue;
    }
    ++this->entries_[index].usage_count;
    this->entries_[index].last_selected_epoch = this->epoch_;
  }
}

double LoadPool::value_score(const LoadPoolEntry& entry) const {
  const double used =
      this->param_.value_used_bonus * std::log1p(static_cast<double>(entry.usage_count));
  const bool recent = entry.last_selected_epoch > 0 &&
                      this->epoch_ - entry.last_selected_epoch <=
                          static_cast<std::uint64_t>(this->param_.value_recent_window);
  const double recent_bonus = recent ? this->param_.value_recent_bonus : 0.0;
  return entry.obj_val * (1.0 + used + recent_bonus);
}

void LoadPool::prune() {
  if (this->entries_.empty()) {
    return;
  }
  // 覆盖集合与价值只算一次: 去重与淘汰都按升序位置下标查询
  std::vector<std::vector<int>> coverage(this->entries_.size());
  std::vector<double> score(this->entries_.size(), 0.0);
  // 位置布隆位: 子集关系必然满足位的子集关系, 用来在排序/包含判断前排除大部分对
  std::vector<std::uint64_t> coverage_bits(this->entries_.size(), 0);
  for (std::size_t index = 0; index < this->entries_.size(); ++index) {
    coverage[index] = order_positions(this->entries_[index].orders, this->order_pos_);
    score[index] = this->value_score(this->entries_[index]);
    for (const int order_pos : coverage[index]) {
      coverage_bits[index] |= std::uint64_t{1} << (order_pos % 64);
    }
  }
  // 1. 按价值降序排序
  std::vector<std::size_t> order(this->entries_.size());
  std::iota(order.begin(), order.end(), 0);
  std::ranges::stable_sort(
      order, [&score](std::size_t lhs, std::size_t rhs) { return score[lhs] > score[rhs]; });
  // 2. 顺序近似去重: 一条覆盖完全包含另一条、且包含比例超过阈值时才合并
  std::vector<std::size_t> kept;
  kept.reserve(order.size());
  for (const std::size_t index : order) {
    bool merged = false;
    for (std::size_t& slot : kept) {
      const bool index_larger = coverage[index].size() > coverage[slot].size();
      const std::vector<int>& small = index_larger ? coverage[slot] : coverage[index];
      const std::vector<int>& large = index_larger ? coverage[index] : coverage[slot];
      const std::uint64_t small_bits = index_larger ? coverage_bits[slot] : coverage_bits[index];
      const std::uint64_t large_bits = index_larger ? coverage_bits[index] : coverage_bits[slot];
      if ((small_bits & ~large_bits) != 0) {
        continue;
      }
      if (static_cast<double>(small.size()) / static_cast<double>(large.size()) <=
          this->param_.jaccard_threshold) {
        continue;
      }
      if (!std::ranges::includes(large, small)) {
        continue;
      }
      const bool index_cheaper =
          this->entries_[index].obj_val < this->entries_[slot].obj_val - this->param_.eps;
      if (index_larger) {
        // index 覆盖 slot: 总是用 index 替换
        slot = index;
        merged = true;
        break;
      }
      if (small.size() == large.size()) {
        // 集合相同: 保留更便宜的一条
        if (index_cheaper) {
          slot = index;
        }
        merged = true;
        break;
      }
      if (!index_cheaper) {
        merged = true;
        break;
      }
    }
    if (!merged) {
      kept.push_back(index);
    }
  }
  // 3. 分数淘汰到目标规模; 某订单只剩一条覆盖时那条不能淘汰, 所以可能提前停止
  const std::size_t drop =
      std::max<std::size_t>(1, static_cast<std::size_t>(static_cast<double>(this->entries_.size()) *
                                                        this->param_.prune_fraction));
  std::size_t target = this->entries_.size() > drop ? this->entries_.size() - drop : 0;
  if (this->param_.max_size > 0) {
    target = std::min(target, this->param_.max_size);
  }
  std::vector<std::size_t> cover_count(this->order_pos_.size(), 0);
  for (const std::size_t index : kept) {
    for (const int order_pos : coverage[index]) {
      ++cover_count[order_pos];
    }
  }
  while (kept.size() > target) {
    std::size_t worst = kept.size();
    for (std::size_t pos = 0; pos < kept.size(); ++pos) {
      const std::size_t index = kept[pos];
      bool essential = false;
      for (const int order_pos : coverage[index]) {
        if (cover_count[order_pos] <= 1) {
          essential = true;
          break;
        }
      }
      if (essential) {
        continue;
      }
      if (worst == kept.size() || score[index] < score[kept[worst]]) {
        worst = pos;
      }
    }
    if (worst == kept.size()) {
      break;
    }
    for (const int order_pos : coverage[kept[worst]]) {
      --cover_count[order_pos];
    }
    kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(worst));
  }
  // 4. 重建条目与哈希索引, 删除被淘汰条目的 load
  std::vector<bool> keep_flag(this->entries_.size(), false);
  for (const std::size_t index : kept) {
    keep_flag[index] = true;
  }
  std::vector<LoadPoolEntry> next;
  next.reserve(kept.size());
  std::unordered_map<std::size_t, std::vector<std::size_t>> next_hash;
  for (const std::size_t index : kept) {
    next.push_back(std::move(this->entries_[index]));
    next_hash[hash_indices(coverage_indices(next.back().orders))].push_back(next.size() - 1);
  }
  for (std::size_t index = 0; index < this->entries_.size(); ++index) {
    if (!keep_flag[index]) {
      delete this->entries_[index].load;
    }
  }
  this->entries_ = std::move(next);
  this->hash_index_ = std::move(next_hash);
}
