/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_order_builder.h"

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <ranges>
#include <unordered_map>
#include <utility>

#include "bdm_cargo_order.h"
#include "bdm_vehicle.h"
#include "pdm_cache.h"

namespace {

using CargoOrderGroup = std::vector<CargoOrder*>;

/**
 * @brief 根据提货点和卸货点对cargo order集合分组
 * @param cargo_orders 订单集合
 * @param location_manager 站点
 * @return
 */
std::vector<CargoOrderGroup> cargo_orders_group_by_loc(const std::vector<CargoOrder*>& cargo_orders,
                                                       const LocationManager* location_manager) {
  const int loc_len = location_manager->len;
  std::vector<CargoOrderGroup> cargo_order_groups;
  std::unordered_map<int, int> cargo_order_group_ind_map;
  int group_ind = -1;
  for (const auto cargo_order : cargo_orders) {
    int ind_key = cargo_order->pick_loc->ind * loc_len + cargo_order->drop_loc->ind;
    auto it = cargo_order_group_ind_map.find(ind_key);
    if (it != cargo_order_group_ind_map.end()) {
      cargo_order_groups[it->second].push_back(cargo_order);
    } else {
      ++group_ind;
      cargo_order_groups.push_back(CargoOrderGroup({cargo_order}));
      cargo_order_group_ind_map[ind_key] = group_ind;
    }
  }

  return cargo_order_groups;
}

/**
 * @brief 取cargo order全部子订单在指定label上的取值索引
 * @details 返回升序且无重复的索引，空表示这些子订单在该label上没有取值
 */
std::vector<int> label_value_indices_of(const CargoOrder* cargo_order, int label_ind4labelset) {
  std::vector<int> label_value_indices;
  for (const auto& sub_order : cargo_order->sub_orders) {
    const auto& label_values = sub_order->labelset_value->label_values[label_ind4labelset];
    for (const auto& label_value_ind : label_values | std::views::keys) {
      label_value_indices.push_back(label_value_ind);
    }
  }
  std::ranges::sort(label_value_indices);
  label_value_indices.erase(std::ranges::unique(label_value_indices).begin(),
                            label_value_indices.end());
  return label_value_indices;
}

/**
 * @brief 标签值索引集合相同的一批cargo order，已按顺序合并成可配送的cargo order分组
 * @details 这批cargo order是拼装order的最小单位，其中的cargo order组按输入顺序排列
 */
struct LabelCargoOrderGroup {
  CargoOrderGroup cargo_orders;
  std::vector<int> label_value_indices;  // 升序、无重复；空表示没有标签值索引
};

/**
 * @brief 按标签值索引集合分桶，桶内按顺序贪心合并成可配送的基础分组
 * @details 桶按标签值索引集合首次出现的顺序排列；桶内逐单加入当前组，加入后不可配送就回退该单、
 * 封存当前组、另起一组
 * @param cargo_orders 同一个提卸站点桶内的cargo order
 * @param label_ind4labelset label在订单labelset中的索引
 * @param is_deliverable 判定一组cargo order能否被某辆车配送
 * @return 基础分组
 */
std::vector<LabelCargoOrderGroup> build_label_cargo_order_groups(
    const std::vector<CargoOrder*>& cargo_orders, const int label_ind4labelset,
    const std::function<bool(const CargoOrderGroup&)>& is_deliverable) {
  std::vector<std::vector<int>> label_value_indices_list;
  std::vector<CargoOrderGroup> same_label_value_cargo_orders;
  std::map<std::vector<int>, size_t> label_value_group_ind_map;
  for (const auto cargo_order : cargo_orders) {
    auto label_value_indices = label_value_indices_of(cargo_order, label_ind4labelset);
    auto it = label_value_group_ind_map.find(label_value_indices);
    if (it == label_value_group_ind_map.end()) {
      it = label_value_group_ind_map
               .emplace(label_value_indices, same_label_value_cargo_orders.size())
               .first;
      label_value_indices_list.push_back(std::move(label_value_indices));
      same_label_value_cargo_orders.emplace_back();
    }
    same_label_value_cargo_orders[it->second].push_back(cargo_order);
  }

  std::vector<LabelCargoOrderGroup> base_groups;
  for (size_t u = 0; u < same_label_value_cargo_orders.size(); ++u) {
    auto packed_groups =
        pack_cargo_orders_into_deliverable_groups(same_label_value_cargo_orders[u], is_deliverable);
    for (auto& packed_group : packed_groups) {
      base_groups.push_back({.cargo_orders = std::move(packed_group),
                             .label_value_indices = label_value_indices_list[u]});
    }
  }

  return base_groups;
}

/**
 * @brief 按顺序把基础分组拼装成order分组
 * @details 取每个还没成order的基础分组作起点，向后并入任何能让合并结果保持可配送的基础分组；
 * 并入至少一个其它基础分组时产出一个order分组并把这些基础分组移出池子，只拼成自己的基础分组
 * 留在池子里
 * @param groups 基础分组
 * @param alive 基础分组是否还在池子里，拼装成功后置false
 * @param label_value_indices 本轮可用标签值的索引，升序、无重复；nullptr表示不做标签过滤
 * @param is_deliverable 判定一组cargo order能否被某辆车配送
 * @return 本轮拼装出的order分组
 */
std::vector<CargoOrderGroup> merge_label_cargo_order_groups(
    const std::vector<LabelCargoOrderGroup>& groups, std::vector<bool>& alive,
    const std::vector<int>* label_value_indices,
    const std::function<bool(const CargoOrderGroup&)>& is_deliverable) {
  auto matches = [&label_value_indices](const LabelCargoOrderGroup& group) {
    if (label_value_indices == nullptr) {
      return true;
    }
    // 没有标签值的基础分组不参与标签分组
    if (group.label_value_indices.empty()) {
      return false;
    }
    return std::ranges::includes(*label_value_indices, group.label_value_indices);
  };

  std::vector<CargoOrderGroup> order_groups;
  for (size_t u = 0; u < groups.size(); ++u) {
    if (!alive[u] || !matches(groups[u])) {
      continue;
    }
    CargoOrderGroup candidate = groups[u].cargo_orders;
    std::vector<size_t> merged_indices;
    for (size_t v = u + 1; v < groups.size(); ++v) {
      if (!alive[v] || !matches(groups[v])) {
        continue;
      }
      CargoOrderGroup extended = candidate;
      extended.insert(extended.end(), groups[v].cargo_orders.begin(), groups[v].cargo_orders.end());
      if (!is_deliverable(extended)) {
        continue;
      }
      candidate = std::move(extended);
      merged_indices.push_back(v);
    }
    if (merged_indices.empty()) {
      continue;
    }
    alive[u] = false;
    for (const auto v : merged_indices) {
      alive[v] = false;
    }
    order_groups.push_back(std::move(candidate));
  }

  return order_groups;
}

/**
 * @brief 不再做标签过滤地拼装一轮，并把仍然单着的基础分组各自成一组
 * @param base_groups 基础分组
 * @param alive 基础分组是否还在池子里
 * @param is_deliverable 判定一组cargo order能否被某辆车配送
 * @return 拼装出的order分组，最后是没能并进任何分组的单组
 */
std::vector<CargoOrderGroup> merge_all_label_cargo_order_groups(
    std::vector<LabelCargoOrderGroup>& base_groups, std::vector<bool>& alive,
    const std::function<bool(const CargoOrderGroup&)>& is_deliverable) {
  auto order_groups = merge_label_cargo_order_groups(base_groups, alive, nullptr, is_deliverable);
  for (size_t u = 0; u < base_groups.size(); ++u) {
    if (alive[u]) {
      order_groups.push_back(std::move(base_groups[u].cargo_orders));
    }
  }
  return order_groups;
}

}  // namespace

// ====== implement of pack_cargo_orders_into_deliverable_groups ======
std::vector<std::vector<CargoOrder*>> pack_cargo_orders_into_deliverable_groups(
    const std::vector<CargoOrder*>& cargo_orders,
    const std::function<bool(const std::vector<CargoOrder*>&)>& is_deliverable) {
  std::vector<CargoOrderGroup> deliverable_groups;
  CargoOrderGroup cur_group;
  for (const auto cargo_order : cargo_orders) {
    cur_group.push_back(cargo_order);
    if (is_deliverable(cur_group)) {
      continue;
    }
    // 加入当前单后不可配送，封存当前组并另起一组
    cur_group.pop_back();
    if (cur_group.empty()) {
      // 单条cargo order自身不可配送，无法再分
      deliverable_groups.push_back({cargo_order});
      continue;
    }
    deliverable_groups.push_back(std::move(cur_group));
    cur_group.clear();
    cur_group.push_back(cargo_order);
  }
  if (!cur_group.empty()) {
    deliverable_groups.push_back(std::move(cur_group));
  }

  return deliverable_groups;
}

// ====== implement of can_any_vehicle_deliver ======
bool can_any_vehicle_deliver(const std::vector<CargoOrder*>& cargo_orders,
                             const SolverContext* context) {
  if (cargo_orders.empty()) {
    return false;
  }
  auto tmp_cargo_orders = cargo_orders;
  const auto order = OrderFactory::creat_tmp_order(
      tmp_cargo_orders, context->parameter->plan_datetime_range.get(), context->scenario.get(),
      &context->problem->tw_pattern_registry);
  const std::vector<const Order*> orders({order.get()});

  // 临时order在本函数末尾释放，其时间窗缓存只落这个丢弃式写缓冲
  CacheStoreBuffer store_buffer;

  const auto& vehicles = context->scenario->carrier_manager->vehicles;
  const size_t vehicle_bitset_len = order->available_vehicle_bitset.len();
  for (const auto& vehicle_ptr : vehicles) {
    const Vehicle* vehicle = vehicle_ptr.get();
    if (vehicle->unusable()) {
      continue;
    }
    const size_t vehicle_ind = static_cast<size_t>(vehicle->ind);
    if (vehicle_ind < vehicle_bitset_len && !order->available_vehicle_bitset.test(vehicle_ind)) {
      continue;
    }
    const std::unique_ptr<Load> cur_load(
        context->load_editor->build(orders, vehicle, &store_buffer));
    if (!cur_load->constr_profile->is_infeasible()) {
      return true;
    }
  }

  return false;
}

// ====== implement of group_cargo_orders_by_label ======
std::vector<std::vector<CargoOrder*>> group_cargo_orders_by_label(
    const std::vector<CargoOrder*>& cargo_orders, const CargoOrderGroupRule* rule,
    const std::function<bool(const std::vector<CargoOrder*>&)>& is_deliverable) {
  if (cargo_orders.empty()) {
    return {};
  }
  // 没配置label时整个桶按顺序合并
  if (rule->label == nullptr) {
    return pack_cargo_orders_into_deliverable_groups(cargo_orders, is_deliverable);
  }

  // step 1: 相同标签值的cargo order先按顺序合并成基础分组
  auto base_groups =
      build_label_cargo_order_groups(cargo_orders, rule->label_ind4labelset, is_deliverable);
  std::vector<bool> alive(base_groups.size(), true);

  // step 2: 依次遍历标签分组，每轮只拼装命中该标签分组的基础分组
  std::vector<CargoOrderGroup> order_groups;
  for (const auto& label_value_indices : rule->label_value_ind_groups) {
    if (label_value_indices.empty()) {
      continue;
    }
    auto merged_groups =
        merge_label_cargo_order_groups(base_groups, alive, &label_value_indices, is_deliverable);
    order_groups.insert(order_groups.end(), std::make_move_iterator(merged_groups.begin()),
                        std::make_move_iterator(merged_groups.end()));
  }

  // step 3: 剩下的基础分组不再做标签过滤，再拼一轮；仍然单着的基础分组各自成order
  auto rest_merged = merge_all_label_cargo_order_groups(base_groups, alive, is_deliverable);
  order_groups.insert(order_groups.end(), std::make_move_iterator(rest_merged.begin()),
                      std::make_move_iterator(rest_merged.end()));

  return order_groups;
}

// ====== implement of build_orders ======
std::vector<Order::UPtr> build_orders(const SolverContext* context) {
  std::vector<Order::UPtr> orders;

  // step 1: 按照提货和卸货站点对cargo order集合分组
  std::vector<CargoOrder*> cargo_orders;
  cargo_orders.reserve(context->scenario->cargo_order_manager->cargo_orders.size());
  for (const auto& cargo_order : context->scenario->cargo_order_manager->cargo_orders) {
    cargo_orders.push_back(cargo_order.get());
  }
  const auto loc_groups =
      cargo_orders_group_by_loc(cargo_orders, context->scenario->location_manager.get());
  const auto order_generate_index = std::make_unique<GenerateIndex>();  // 订单索引生成器

  for (const auto& loc_group : loc_groups) {
    // step 2: 按label分组并拼装出可配送的order分组
    auto label_groups =
        group_cargo_orders_by_label(loc_group, context->parameter->cargo_order_group_rule.get(),
                                    [context](const CargoOrderGroup& group) {
                                      return can_any_vehicle_deliver(group, context);
                                    });
    // step 3: 合并cargo order
    for (auto& label_group : label_groups) {
      orders.push_back(OrderFactory::creat_order(
          label_group, order_generate_index->next(), context->parameter->plan_datetime_range.get(),
          context->scenario.get(), &context->problem->tw_pattern_registry));
    }
  }

  return orders;
}
