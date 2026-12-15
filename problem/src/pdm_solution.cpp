/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_solution.h"

#include <ranges>
#include <stdexcept>
#include <utility>

#include "prob_problem.h"

// ====== free functions ======
Solution::UPtr deep_copy_solution(const Problem* problem, const Solution* input) {
  auto sol = std::make_unique<Solution>();
  sol->vehicle_resource = input->vehicle_resource->deep_copy();
  sol->loads.reserve(input->loads.size());
  for (const auto& load : input->loads) {
    sol->loads.push_back(problem->pd_pattern->deep_copy_load(load.get()));
  }
  sol->unassigned_orders = input->unassigned_orders;
  sol->orders_view = input->orders_view;
  return sol;
}

// ====== implement of Solution ======
Solution::~Solution() = default;

double Solution::total_cost() const {
  double total_cost = 0;
  for (const auto& load : this->loads) {
    total_cost += load->constr_profile->total_cost;
  }

  return total_cost;
}

double Solution::total_penalty() const {
  double total_penalty = 0;
  for (const auto& load : this->loads) {
    total_penalty += load->constr_profile->total_soft_penalty;
  }

  return total_penalty;
}

void Solution::add_load(Load::UPtr load) {
  auto orders = load->get_orders(OrderFillMode::kFast);
  this->add_load(std::move(load), orders);
}

void Solution::add_load(Load::UPtr load, const std::vector<const Order*>& orders) {
  // todo 临时校验
  if (load == nullptr) {
    throw std::invalid_argument("attempting to add an null load in the solution space");
  }
  if (load->is_infeasible()) {
    throw std::invalid_argument("attempting to add an infeasible load in the solution space");
  }
  // 添加 load
  const Vehicle* vehicle = load->vehicle;
  this->loads.push_back(std::move(load));
  // 占用车辆资源
  this->vehicle_resource->occupy(vehicle);
  // 移除 unassigned orders
  for (const auto& order : orders) {
    this->unassigned_orders.erase(order->ind);
  }
}

void Solution::update_load(const int load_ind, Load::UPtr load) {
  // 释放 load_ind 上的 load 占用的资源
  this->release_vehicle_resource(this->loads[load_ind].get());
  // 释放 load_ind 上的 load
  this->loads[load_ind].reset();
  // 占用资源
  this->occupy_vehicle_resource(load.get());
  // 更新 load_ind 上的 load
  this->loads[load_ind] = std::move(load);
}

void Solution::remove_load_by_ind(const int load_ind) {
  // order_indices为空则代表移除整个车次
  Load* cur_load = this->loads[load_ind].get();
  // 将 cur_load 放到未指派的订单池中
  this->add_unassigned_orders(cur_load->get_orders(OrderFillMode::kFast));
  // 释放 cur_load 占用的车辆资源
  this->vehicle_resource->release(cur_load->vehicle);
  // 移除 loads 在索引 load_ind 的元素
  this->loads.erase(this->loads.begin() + load_ind);
}

void Solution::add_unassigned_order(const Order* order) {
  this->unassigned_orders.emplace(order->ind, order);
}

void Solution::add_unassigned_orders(const std::vector<const Order*>& orders) {
  for (const auto& order : orders) {
    this->unassigned_orders.emplace(order->ind, order);
  }
}

void Solution::add_unassigned_orders_by_activities(const std::vector<Activity*>& activities) {
  for (const auto& activity : activities) {
    this->unassigned_orders.emplace(activity->order->ind, activity->order);
  }
}

void Solution::remove_unassigned_order(const Order* order) {
  this->unassigned_orders.erase(order->ind);
}

void Solution::remove_unassigned_order_by_segment(const Segment* segment) {
  for (const auto& order : segment->orders) {
    this->unassigned_orders.erase(order->ind);
  }
}

void Solution::remove_unassigned_order_by_key(const int order_ind) {
  this->unassigned_orders.erase(order_ind);
}

std::vector<const Order*> Solution::unassigned_orders_view() const {
  std::vector<const Order*> view;
  view.reserve(this->unassigned_orders.size());
  for (const Order* order : this->unassigned_orders | std::views::values) {
    view.push_back(order);
  }
  return view;
}

void Solution::occupy_vehicle_resource(const Load* load) const {
  this->vehicle_resource->occupy(load->vehicle);
}

void Solution::release_vehicle_resource(const Load* load) const {
  this->vehicle_resource->release(load->vehicle);
}
