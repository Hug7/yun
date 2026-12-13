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

// lhs 的覆盖集合是否包含 rhs 的全部订单
bool covers_all(const std::vector<const Order*>& lhs, const std::vector<const Order*>& rhs) {
  const std::vector<int> a = coverage_indices(lhs);
  const std::vector<int> b = coverage_indices(rhs);
  return std::ranges::includes(a, b);
}

}  // namespace

double load_pool_detail::coverage_jaccard(const std::vector<const Order*>& lhs,
                                          const std::vector<const Order*>& rhs) {
  const std::vector<int> a = coverage_indices(lhs);
  const std::vector<int> b = coverage_indices(rhs);
  std::size_t intersection = 0;
  std::size_t i = 0;
  std::size_t j = 0;
  while (i < a.size() && j < b.size()) {
    if (a[i] < b[j]) {
      ++i;
    } else if (b[j] < a[i]) {
      ++j;
    } else {
      ++intersection;
      ++i;
      ++j;
    }
  }
  const std::size_t union_size = a.size() + b.size() - intersection;
  return union_size == 0 ? 0.0
                         : static_cast<double>(intersection) / static_cast<double>(union_size);
}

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
  // 1. 按价值降序排序
  std::vector<std::size_t> order(this->entries_.size());
  std::iota(order.begin(), order.end(), 0);
  std::ranges::stable_sort(order, [this](std::size_t lhs, std::size_t rhs) {
    return this->value_score(this->entries_[lhs]) > this->value_score(this->entries_[rhs]);
  });
  // 2. 顺序近似去重: Jaccard 超过阈值且一条覆盖完全包含另一条时才合并, 否则两条都留下
  std::vector<std::size_t> kept;
  kept.reserve(order.size());
  for (const std::size_t index : order) {
    bool merged = false;
    for (std::size_t& slot : kept) {
      if (load_pool_detail::coverage_jaccard(this->entries_[slot].orders,
                                             this->entries_[index].orders) <=
          this->param_.jaccard_threshold) {
        continue;
      }
      const bool index_covers =
          covers_all(this->entries_[index].orders, this->entries_[slot].orders);
      const bool slot_covers =
          covers_all(this->entries_[slot].orders, this->entries_[index].orders);
      const bool index_cheaper =
          this->entries_[index].obj_val < this->entries_[slot].obj_val - this->param_.eps;
      if (index_covers && (index_cheaper || !slot_covers)) {
        slot = index;
        merged = true;
        break;
      }
      if (slot_covers && !index_cheaper) {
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
    for (const Order* _order : this->entries_[index].orders) {
      ++cover_count[this->order_pos_.at(_order)];
    }
  }
  while (kept.size() > target) {
    std::size_t worst = kept.size();
    for (std::size_t pos = 0; pos < kept.size(); ++pos) {
      const LoadPoolEntry& entry = this->entries_[kept[pos]];
      const bool essential =
          std::ranges::any_of(entry.orders, [this, &cover_count](const Order* _order) {
            return cover_count[this->order_pos_.at(_order)] <= 1;
          });
      if (essential) {
        continue;
      }
      if (worst == kept.size() ||
          this->value_score(entry) < this->value_score(this->entries_[kept[worst]])) {
        worst = pos;
      }
    }
    if (worst == kept.size()) {
      break;
    }
    for (const Order* _order : this->entries_[kept[worst]].orders) {
      --cover_count[this->order_pos_.at(_order)];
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
