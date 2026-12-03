/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_vehicle_assign.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <vector>

#include "pdm_load.h"
#include "pdm_resource.h"
#include "pdm_solution.h"
#include "prob_problem.h"

// clang-format off
// lapjv_lap.h 会定义 always_inline/restrict 宏, 必须在其它库头文件之后包含
#include "lapjv_lap.h"
// clang-format on

namespace {

// 不可行的 load-车型 组合在代价矩阵里的取值
constexpr double kInfeasibleCost = 1.0e11;

// Solution 里每个 load 当前所在的车型、当前成本, 以及各车型上的 load 数
struct CurrentAssignment {
  std::vector<int> vehicle_ind;
  std::vector<double> cost;
  std::vector<int> load_count_on_vehicle;
};

CurrentAssignment collect_current_assignment(const std::vector<Load*>& loads,
                                             const int vehicle_count) {
  CurrentAssignment current;
  current.vehicle_ind.resize(loads.size());
  current.cost.resize(loads.size());
  current.load_count_on_vehicle.assign(static_cast<std::size_t>(vehicle_count), 0);
  for (std::size_t l = 0; l < loads.size(); ++l) {
    const int vehicle_ind = loads[l]->vehicle->ind;
    current.vehicle_ind[l] = vehicle_ind;
    current.cost[l] = loads[l]->get_obj_val();
    ++current.load_count_on_vehicle[static_cast<std::size_t>(vehicle_ind)];
  }
  return current;
}

// 释放本 Solution 在这些车型上的占用后, 各车型可用的车辆数
std::vector<int> compute_usable(const VehicleResource& resource,
                                const std::vector<int>& load_count_on_vehicle) {
  std::vector<int> usable(static_cast<std::size_t>(resource.len), 0);
  for (int v = 0; v < resource.len; ++v) {
    const VehicleUsage& usage = *resource.vehicle_usages[static_cast<std::size_t>(v)];
    usable[static_cast<std::size_t>(v)] =
        usage.max_usable - usage.cur_usage + load_count_on_vehicle[static_cast<std::size_t>(v)];
  }
  return usable;
}

// 快照: 每行一个 load, 每列一个车型; 返回时所有 load 已恢复到原车型
std::vector<double> snapshot_cost_matrix(const Problem* problem, const VehicleResource& resource,
                                         const std::vector<Load*>& loads,
                                         const CurrentAssignment& current,
                                         const std::vector<int>& usable) {
  const std::size_t col_count = static_cast<std::size_t>(resource.len);
  std::vector<double> cost(loads.size() * col_count, kInfeasibleCost);
  for (std::size_t l = 0; l < loads.size(); ++l) {
    for (int v = 0; v < resource.len; ++v) {
      if (usable[static_cast<std::size_t>(v)] <= 0) {
        continue;
      }
      if (v == current.vehicle_ind[l]) {
        cost[l * col_count + static_cast<std::size_t>(v)] = current.cost[l];
        continue;
      }
      Load* load = loads[l];
      load->change_vehicle(resource.vehicle_usages[static_cast<std::size_t>(v)]->vehicle);
      problem->eval_load(load);
      if (load->is_feasible()) {
        cost[l * col_count + static_cast<std::size_t>(v)] = load->get_obj_val();
      }
    }
  }
  for (std::size_t l = 0; l < loads.size(); ++l) {
    Load* load = loads[l];
    if (load->vehicle->ind != current.vehicle_ind[l]) {
      load->change_vehicle(
          resource.vehicle_usages[static_cast<std::size_t>(current.vehicle_ind[l])]->vehicle);
      problem->eval_load(load);
    }
  }
  return cost;
}

// 锁定结果: target_vehicle 为 -1 的 load 需要解指派问题
struct LockedGroups {
  std::vector<int> target_vehicle;
  std::vector<int> locked_on;
  std::vector<std::size_t> remaining;
  double locked_cost = 0.0;
};

// 最优车型容量足够的组直接锁定; 其余 load 进入指派问题
LockedGroups lock_best_groups(const std::vector<double>& cost, std::size_t load_count,
                              int vehicle_count, const std::vector<int>& usable) {
  std::vector<std::vector<std::size_t>> groups(static_cast<std::size_t>(vehicle_count));
  for (std::size_t l = 0; l < load_count; ++l) {
    int best_vehicle = 0;
    double best_cost = std::numeric_limits<double>::max();
    for (int v = 0; v < vehicle_count; ++v) {
      const double tmp_cost =
          cost[l * static_cast<std::size_t>(vehicle_count) + static_cast<std::size_t>(v)];
      if (tmp_cost < best_cost) {
        best_cost = tmp_cost;
        best_vehicle = v;
      }
    }
    groups[static_cast<std::size_t>(best_vehicle)].push_back(l);
  }

  LockedGroups locked;
  locked.target_vehicle.assign(load_count, -1);
  locked.locked_on.assign(static_cast<std::size_t>(vehicle_count), 0);
  for (int v = 0; v < vehicle_count; ++v) {
    const auto& group = groups[static_cast<std::size_t>(v)];
    if (static_cast<int>(group.size()) <= usable[static_cast<std::size_t>(v)]) {
      for (const std::size_t l : group) {
        locked.target_vehicle[l] = v;
        locked.locked_cost +=
            cost[l * static_cast<std::size_t>(vehicle_count) + static_cast<std::size_t>(v)];
      }
      locked.locked_on[static_cast<std::size_t>(v)] = static_cast<int>(group.size());
    } else {
      locked.remaining.insert(locked.remaining.end(), group.begin(), group.end());
    }
  }
  return locked;
}

// 剩余 load 与车型槽位解指派问题, 返回指派成本并填写 target_vehicle
double assign_remaining(const std::vector<double>& cost, const int vehicle_count,
                        const std::vector<int>& usable, LockedGroups& locked) {
  if (locked.remaining.empty()) {
    return 0.0;
  }

  // 车型容量展开成槽位列; 每车型的槽位数不超过剩余 load 数
  std::vector<int> slot_vehicle;
  for (int v = 0; v < vehicle_count; ++v) {
    const int free_count = std::min(
        usable[static_cast<std::size_t>(v)] - locked.locked_on[static_cast<std::size_t>(v)],
        static_cast<int>(locked.remaining.size()));
    for (int k = 0; k < free_count; ++k) {
      slot_vehicle.push_back(v);
    }
  }

  // 补零行成方阵后解指派问题
  const std::size_t dim = slot_vehicle.size();
  std::vector<double> matrix(dim * dim, 0.0);
  for (std::size_t r = 0; r < locked.remaining.size(); ++r) {
    const std::size_t load_ind = locked.remaining[r];
    for (std::size_t c = 0; c < dim; ++c) {
      matrix[r * dim + c] = cost[load_ind * static_cast<std::size_t>(vehicle_count) +
                                 static_cast<std::size_t>(slot_vehicle[c])];
    }
  }

  std::vector<int> rowsol(dim, -1);
  std::vector<int> colsol(dim, -1);
  std::vector<double> u(dim, 0.0);
  std::vector<double> v(dim, 0.0);
  lap<false, false, int, double>(static_cast<int>(dim), matrix.data(), rowsol.data(), colsol.data(),
                                 u.data(), v.data());

  double lap_cost = 0.0;
  for (std::size_t r = 0; r < locked.remaining.size(); ++r) {
    const std::size_t c = static_cast<std::size_t>(rowsol[r]);
    lap_cost += matrix[r * dim + c];
    locked.target_vehicle[locked.remaining[r]] = slot_vehicle[c];
  }
  return lap_cost;
}

// 先释放所有要换车的 load, 再换车并重新占用, 避免容量瞬时超限
void apply_targets(const Problem* problem, Solution* sol, const VehicleResource& resource,
                   const std::vector<int>& current_vehicle_ind,
                   const std::vector<int>& target_vehicle) {
  const std::vector<Load*>& loads = sol->loads;
  for (std::size_t i = 0; i < loads.size(); ++i) {
    if (target_vehicle[i] != current_vehicle_ind[i]) {
      sol->release_vehicle_resource(loads[i]);
    }
  }
  for (std::size_t i = 0; i < loads.size(); ++i) {
    if (target_vehicle[i] != current_vehicle_ind[i]) {
      Load* load = loads[i];
      load->change_vehicle(
          resource.vehicle_usages[static_cast<std::size_t>(target_vehicle[i])]->vehicle);
      problem->eval_load(load);
      sol->occupy_vehicle_resource(load);
    }
  }
}

}  // namespace

VehicleAssigner::VehicleAssigner(const Problem* problem) : problem(problem) {}

double VehicleAssigner::call(Solution* sol) const {
  const std::vector<Load*>& loads = sol->loads;
  const VehicleResource& resource = *sol->vehicle_resource;
  // 判断是否需要重新匹配车辆
  if (resource.len <= 1) {
    return 0.0;
  }
  // 收集当前的 load 和 vehicle 的关系
  const CurrentAssignment current = collect_current_assignment(loads, resource.len);
  // 统计各车型可用的车辆数
  const std::vector<int> usable = compute_usable(resource, current.load_count_on_vehicle);
  // 判断可用的候选车辆种类数是否存在可更换的空间
  int candidate_vehicle_type_count = 0;
  for (const int& u : usable) {
    if (u > 0) {
      ++candidate_vehicle_type_count;
    }
  }
  if (candidate_vehicle_type_count <= 1) {
    return 0.0;
  }
  // 统计 [load, vehicle] 的成本矩阵
  const std::vector<double> cost = snapshot_cost_matrix(problem, resource, loads, current, usable);
  // 最优车型容量足够的组直接锁定; 其余 load 进入指派问题
  LockedGroups locked = lock_best_groups(cost, loads.size(), resource.len, usable);
  const double candidate_total =
      locked.locked_cost + assign_remaining(cost, resource.len, usable, locked);

  double current_total = 0.0;
  for (const double tmp_cost : current.cost) {
    current_total += tmp_cost;
  }
  if (candidate_total + 1e-9 >= current_total) {
    return 0.0;
  }
  // 执行分配
  apply_targets(problem, sol, resource, current.vehicle_ind, locked.target_vehicle);
  return current_total - candidate_total;
}
