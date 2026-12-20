/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_node.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "bdm_time_window.h"
#include "bdm_time_window_utils.h"
#include "pdm_time_window_key.h"

// ====== implement of Node ======
Node::Node(const ActivityType activity_type, const Location* loc)
    : activity_type(activity_type), loc(loc) {
  this->first = nullptr;
  this->last = nullptr;
  this->next = nullptr;
  this->prev = nullptr;
  this->travel_dist = 0;
  this->travel_time = 0;
}

Node::Node(const ActivityType activity_type, const Location* loc, Activity::UPtr activity)
    : activity_type(activity_type), loc(loc) {
  this->first = std::move(activity);
  this->last = this->first.get();
  this->first->owner_node = this;
  this->next = nullptr;
  this->prev = nullptr;
  this->travel_dist = 0;
  this->travel_time = 0;
}

void Node::set_travel_dist(const std::int64_t _travel_dist) { this->travel_dist = _travel_dist; }

void Node::set_travel_time(const std::int64_t _travel_time) { this->travel_time = _travel_time; }

void Node::add_front_activity(Activity::UPtr activity) {
  activity->owner_node = this;
  if (this->first != nullptr) {
    this->first->prev = activity.get();
    activity->next = std::move(this->first);
    this->first = std::move(activity);
  } else {
    this->first = std::move(activity);
    this->last = this->first.get();
  }
  this->invalidate_derived_cache();
}

void Node::add_back_activity(Activity::UPtr activity) {
  activity->owner_node = this;
  if (this->last != nullptr) {
    activity->prev = this->last;
    this->last->next = std::move(activity);
    this->last = this->last->next.get();
  } else {
    this->first = std::move(activity);
    this->last = this->first.get();
  }
  this->invalidate_derived_cache();
}

bool Node::remove_activity(Activity* activity) {
  Activity* prev_activity = activity->prev;
  if (prev_activity == nullptr) {
    // 摘除首 activity: 所有权从 first 转移到其后继
    this->first = std::move(activity->next);
    if (this->first != nullptr) {
      this->first->prev = nullptr;
    } else {
      this->last = nullptr;
    }
  } else {
    prev_activity->next = std::move(activity->next);
    if (prev_activity->next != nullptr) {
      prev_activity->next->prev = prev_activity;
    } else {
      this->last = prev_activity;
    }
  }
  this->invalidate_derived_cache();
  return this->first == nullptr;
}

std::vector<TimeWindow> Node::intersection_time_windows() const {
  if (this->first == nullptr) {
    return {};
  }
  int pre_tw_pattern_id = -1;
  std::vector<const std::vector<TimeWindow>*> ori_tws_arr;
  if (this->activity_type == ActivityType::kPick) {
    auto tail_activity = this->last;
    while (tail_activity) {
      if (tail_activity->order->pick_tw_pattern_id != pre_tw_pattern_id) {
        ori_tws_arr.push_back(&tail_activity->order->pick_time_windows);
        pre_tw_pattern_id = tail_activity->order->pick_tw_pattern_id;
      }
      tail_activity = tail_activity->prev;
    }
  } else if (this->activity_type == ActivityType::kDrop) {
    auto tail_activity = this->last;
    while (tail_activity) {
      if (tail_activity->order->drop_tw_pattern_id != pre_tw_pattern_id) {
        ori_tws_arr.push_back(&tail_activity->order->drop_time_windows);
        pre_tw_pattern_id = tail_activity->order->drop_tw_pattern_id;
      }
      tail_activity = tail_activity->prev;
    }
  }
  return TimeWindowUntils::intersection_tws_arr(ori_tws_arr);
}

void Node::get_orders(std::vector<const Order*>& out) const {
  out.clear();
  auto tail_activity = this->last;
  while (tail_activity) {
    out.push_back(tail_activity->order);
    tail_activity = tail_activity->prev;
  }
}

void Node::get_time_window_pattern_ids(bool is_pick, std::vector<int>& out) const {
  out.clear();
  auto tail_activity = this->last;
  if (is_pick) {
    while (tail_activity) {
      const int pattern_id = tail_activity->order->pick_tw_pattern_id;
      if (out.empty() || out.back() != pattern_id) {
        out.push_back(pattern_id);
      }
      tail_activity = tail_activity->prev;
    }
  } else {
    while (tail_activity) {
      const int pattern_id = tail_activity->order->drop_tw_pattern_id;
      if (out.empty() || out.back() != pattern_id) {
        out.push_back(pattern_id);
      }
      tail_activity = tail_activity->prev;
    }
  }
}

void Node::invalidate_derived_cache() const {
  this->derived_cache.tw_pattern_ids_dirty = true;
  this->derived_cache.work_time_dirty = true;
}

const NodeDerivedCache& Node::get_derived_cache() const {
  NodeDerivedCache& cache = this->derived_cache;
  if (!cache.tw_pattern_ids_dirty) {
    return cache;
  }
  // get_time_window_pattern_ids 会先清空缓冲, 容量在链接不变的多次取用之间复用
  this->get_time_window_pattern_ids(this->is_pick(), cache.tw_pattern_ids);
  tw_key_canonicalize(cache.tw_pattern_ids);
  cache.tw_pattern_hash_code =
      tw_key_hash_code(cache.tw_pattern_ids.data(), static_cast<int>(cache.tw_pattern_ids.size()));
  cache.tw_pattern_ids_dirty = false;
  return cache;
}

std::int64_t Node::get_work_time() const {
  NodeDerivedCache& cache = this->derived_cache;
  if (!cache.work_time_dirty) {
    return cache.work_time;
  }
  std::int64_t work_time = 0;
  if (this->activity_type == ActivityType::kDrop) {
    work_time += this->loc->work_plan->fixed_drop_time;
    auto tail_activity = this->last;
    while (tail_activity) {
      work_time += tail_activity->order->drop_work_time;
      tail_activity = tail_activity->prev;
    }
  } else if (this->activity_type == ActivityType::kPick) {
    work_time += this->loc->work_plan->fixed_pick_time;
    auto tail_activity = this->last;
    while (tail_activity) {
      work_time += tail_activity->order->pick_work_time;
      tail_activity = tail_activity->prev;
    }
  }
  cache.work_time = work_time;
  cache.work_time_dirty = false;
  return work_time;
}

int Node::get_activity_count() const {
  int res = 0;
  auto tail_activity = this->last;
  while (tail_activity) {
    ++res;
    tail_activity = tail_activity->prev;
  }
  return res;
}

// ====== implement of NodeFactory ======
Node::UPtr NodeFactory::create_pick_node(const Order* order, Activity::UPtr activity) {
  return std::make_unique<Node>(ActivityType::kPick, order->pick_loc, std::move(activity));
}

Node::UPtr NodeFactory::create_drop_node(const Order* order, Activity::UPtr activity) {
  return std::make_unique<Node>(ActivityType::kDrop, order->drop_loc, std::move(activity));
}

std::pair<Node::UPtr, Node::UPtr> NodeFactory::create_pair_node(const Order* order) {
  auto activities_it = ActivityFactory::create_pair_activity(order);
  auto pick_node = std::make_unique<Node>(ActivityType::kPick, order->pick_loc);
  auto drop_node = std::make_unique<Node>(ActivityType::kDrop, order->drop_loc);
  pick_node->add_front_activity(std::move(activities_it.first));
  drop_node->add_back_activity(std::move(activities_it.second));

  return std::make_pair(std::move(pick_node), std::move(drop_node));
}

// ====== implement of NodeFactory ======
Node* NodeOps::tail(const Node::UPtr& head) {
  if (!head) {
    return nullptr;
  }

  Node* cur = head.get();
  while (cur->next) {
    cur = cur->next.get();
  }

  return cur;
}

Node::UPtr NodeOps::detach_range(Node::UPtr& head_slot, Node* last_included) {
  auto subchain = std::move(head_slot);
  Node* pred = subchain->prev;
  // head_slot 保存的是前驱节点的 next 这个所有权槽的引用，当前驱节点存在时，它本身就是 pred->next
  head_slot = std::move(last_included->next);

  if (head_slot) {
    head_slot->prev = pred;
  }
  // 独立链无前驱
  subchain->prev = nullptr;
  return subchain;
}

void NodeOps::attach_chain_after(Node* after, Node::UPtr chain) {
  if (!chain) {
    return;
  }

  Node* t = tail(chain);

  t->next = std::move(after->next);  // chain 尾部接原后继
  if (t->next) {
    t->next->prev = t;
  }

  chain->prev = after;             // chain 头部指回 after
  after->next = std::move(chain);  // after 接 chain
}

Node::UPtr NodeOps::reverse_chain(Node::UPtr chain) {
  if (!chain || !chain->next) {
    return chain;
  }
  Node::UPtr prev_p;
  Node::UPtr curr = std::move(chain);
  while (curr) {
    auto nxt = std::move(curr->next);
    curr->next = std::move(prev_p);
    if (curr->next) {
      curr->next->prev = curr.get();  // 翻转后 prev 也跟着翻
    }
    prev_p = std::move(curr);
    curr = std::move(nxt);
  }

  if (prev_p) {
    prev_p->prev = nullptr;
  }
  return prev_p;
}

namespace {

/**
 * @brief 单个车次的 activity 数常见量级; 超出时按 vector 的增长策略扩容
 */
constexpr std::size_t kRemapInitialCapacity = 64;

/**
 * @brief 深拷贝时旧 activity 指针到克隆 activity 指针的映射
 * @details 映射项先按旧指针排序, 查询走二分查找; 拷贝过程不再为每个 activity 单独插入哈希表
 */
class ActivityRemap {
 public:
  void add(const Activity* src, Activity* dst) { this->items.emplace_back(src, dst); }

  void reserve(const std::size_t capacity) { this->items.reserve(capacity); }

  void sort() {
    std::ranges::sort(this->items, [](const Item& lhs, const Item& rhs) {
      return std::less<>()(lhs.first, rhs.first);
    });
  }

  /**
   * @brief 逐项修正克隆 activity 的 related 指针
   * @details related 指向链外 activity 时置空; 调用前必须先 sort()
   */
  void resolve_related() const {
    for (const auto& [fst, snd] : this->items) {
      if (fst->related != nullptr) {
        snd->related = this->find(fst->related);
      }
    }
  }

 private:
  using Item = std::pair<const Activity*, Activity*>;

  [[nodiscard]] Activity* find(const Activity* src) const {
    const auto it = std::lower_bound(
        this->items.begin(), this->items.end(), src,
        [](const Item& item, const Activity* key) { return std::less<>()(item.first, key); });
    return (it != this->items.end() && it->first == src) ? it->second : nullptr;
  }

  std::vector<Item> items;
};

}  // namespace

Node::UPtr NodeOps::deep_copy_chain(const Node* head) {
  if (head == nullptr) {
    return nullptr;
  }
  ActivityRemap remap;
  remap.reserve(kRemapInitialCapacity);

  // 第一遍: 逐个克隆 node 及其 activity 子链, 并记录新旧 activity 的映射
  Node::UPtr copy_head;
  Node* copy_tail = nullptr;
  for (const Node* src_node = head; src_node != nullptr; src_node = src_node->next.get()) {
    auto copy_node = std::make_unique<Node>(src_node->activity_type, src_node->loc);
    copy_node->ptws = src_node->ptws;
    for (const Activity* src_activity = src_node->first.get(); src_activity != nullptr;
         src_activity = src_activity->next.get()) {
      auto copy_activity =
          std::make_unique<Activity>(src_activity->activity_type, src_activity->order);
      remap.add(src_activity, copy_activity.get());
      copy_node->add_back_activity(std::move(copy_activity));
    }
    copy_node->travel_dist = src_node->travel_dist;
    copy_node->travel_time = src_node->travel_time;
    copy_node->prev = copy_tail;

    Node* copy_node_ptr = copy_node.get();
    if (copy_tail == nullptr) {
      copy_head = std::move(copy_node);
    } else {
      copy_tail->next = std::move(copy_node);
    }
    copy_tail = copy_node_ptr;
  }

  // 第二遍: 修正跨 node 的关联指针(取货 activity <-> 送货 activity)
  // owner_node 无需重映射: 第一遍的 add_back_activity 已指向克隆链上的 node
  remap.sort();
  remap.resolve_related();

  return copy_head;
}
