/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_route_elimination.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <unordered_map>
#include <utility>

#include "pdm_solution.h"
#include "pdm_workspace.h"
#include "prob_load_editor.h"
#include "prob_problem.h"

namespace {

using Clock = std::chrono::steady_clock;

[[nodiscard]] std::int64_t elapsed_ms(const Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

/** @brief GLS 惩罚值; 未记录或 penalty 为空时按初值 1 处理 */
[[nodiscard]] int penalty_value(const std::unordered_map<const Order*, int>* penalty,
                                const Order* order) {
  if (penalty == nullptr) {
    return 1;
  }
  const auto entry = penalty->find(order);
  return entry == penalty->end() ? 1 : entry->second;
}

/** @brief 仅含一个 Order 的插入片段 */
[[nodiscard]] Segment make_segment(const Order* order) {
  return Segment(std::vector<const Order*>{order});
}

/**
 * @brief 在 sol 的每条车次上评估插入 order
 * @return 目标值最小的可行方案与目标车次下标; 无可行方案时为空
 */
[[nodiscard]] std::optional<std::pair<int, InsertPlan>> best_plain_insert(
    const LoadEditor* load_editor, const Solution& sol, const Order* order) {
  const Segment segment = make_segment(order);
  std::optional<std::pair<int, InsertPlan>> best;
  for (int ind = 0; ind < static_cast<int>(sol.loads.size()); ++ind) {
    const auto plan =
        load_editor->evaluate_insert(sol.loads[ind], &segment, *sol.vehicle_resource, nullptr);
    if (!plan.has_value()) {
      continue;
    }
    if (!best.has_value() || plan->obj_val < best->second.obj_val) {
      best = std::pair<int, InsertPlan>{ind, *plan};
    }
  }
  return best;
}

/** @brief 在 sol.loads[route_ind] 上落实插入方案, 并从未指派表摘除 order */
[[nodiscard]] bool apply_plain_insert(const LoadEditor* load_editor, Solution* sol,
                                      const InsertPlan& plan, const int route_ind,
                                      const Order* order) {
  const Segment segment = make_segment(order);
  Load* new_load = load_editor->apply_insert(sol->loads[route_ind], &segment, plan, nullptr);
  if (new_load == nullptr) {
    return false;
  }
  sol->update_load(route_ind, new_load);
  sol->remove_unassigned_order(order);
  return true;
}

/** @brief order 在 load 上的 (pick, drop) 活动对; 不在这条车次上时为空 */
[[nodiscard]] std::vector<Activity*> find_order_activities(Load* load, const Order* order) {
  for (Activity* pick : load->get_pick_activities()) {
    if (pick->order == order) {
      return {pick, pick->related};
    }
  }
  return {};
}

/**
 * @brief 抽出一个客户并刷新副本的 route/constr profile
 * @details 抽出瞬间允许车次不可行; 重建 profile 是 evaluate_insert 的前置条件, 不是拒绝依据
 */
[[nodiscard]] bool eject_order(const Problem* problem, Load* load, const Order* order) {
  const std::vector<Activity*> activities = find_order_activities(load, order);
  if (activities.empty()) {
    return false;
  }
  load->remove_activities(activities);
  load->reset_route_profile();
  problem->eval_load(load);
  return true;
}

/**
 * @brief 返回本次插入抽出的客户数; 无可行方案时返回 -1
 * @param penalty 非空时在该订单走弹出路径插入成功后把其惩罚 +1 (GLS 学习)
 */
[[nodiscard]] int place_order(const Problem* problem, const LoadEditor* load_editor, Solution* sol,
                              const Order* order, const int eject_budget,
                              const RouteEliminationParam& param, std::vector<const Order*>* pool,
                              std::unordered_map<const Order*, int>* penalty) {
  // 1) 无弹出插入优先
  if (const auto best = best_plain_insert(load_editor, *sol, order); best.has_value()) {
    if (apply_plain_insert(load_editor, sol, best->second, best->first, order)) {
      return 0;
    }
  }
  // 2) 有界弹出: 每次最多抽 min(max_eject_per_insert, 剩余预算) 个客户
  if (eject_budget <= 0) {
    return -1;
  }
  RouteEliminationParam narrowed = param;
  narrowed.max_eject_per_insert = std::min(param.max_eject_per_insert, eject_budget);
  Load* best_load = nullptr;
  int best_route = -1;
  double best_cost = 0.0;
  std::vector<const Order*> best_ejected;
  for (int ind = 0; ind < static_cast<int>(sol->loads.size()); ++ind) {
    std::vector<const Order*> ejected;
    Load* landed = route_elimination_detail::try_insert_with_eject(
        problem, load_editor, sol->loads[ind], order, *sol->vehicle_resource, narrowed, penalty,
        &ejected);
    if (landed == nullptr) {
      continue;
    }
    if (best_load == nullptr || landed->get_obj_val() < best_cost) {
      delete best_load;
      best_load = landed;
      best_route = ind;
      best_cost = landed->get_obj_val();
      best_ejected = std::move(ejected);
    } else {
      delete landed;
    }
  }
  if (best_load == nullptr) {
    return -1;
  }
  sol->update_load(best_route, best_load);
  sol->remove_unassigned_order(order);
  // 被抽出客户 LIFO 压入池顶: 最后压入者最先插回
  for (const Order* ejected_order : best_ejected) {
    pool->push_back(ejected_order);
  }
  // 走弹出路径才插入成功的客户惩罚 +1; 惩罚只影响后续束评分排序
  if (penalty != nullptr) {
    ++(*penalty)[order];
  }
  return static_cast<int>(best_ejected.size());
}

/**
 * @brief 试删一条车次, 把它的订单连同当前未指派订单尽量插回其它车次
 * @details 未指派订单按 Order::ind 升序排在被删车次订单之前, 池顶(LIFO 弹出)仍是被删车次订单;
 *          预算取池初始大小: 每个池订单最多触发一次抽出, 搜索必然终止
 * @return 终态可行(每条车次都通过 eval_load)的候选解
 */
[[nodiscard]] std::unique_ptr<Solution> attempt_delete_route(const Problem* problem,
                                                             const LoadEditor* load_editor,
                                                             const Solution& best,
                                                             const int route_ind,
                                                             const RouteEliminationParam& param) {
  std::unique_ptr<Solution> cand(deep_copy_solution(problem, &best));
  // 未指派表哈希序不稳定, 先按 ind 定序保证同样输入得到同样结果
  std::vector<const Order*> unassigned_orders;
  unassigned_orders.reserve(cand->unassigned_orders.size());
  for (const auto& entry : cand->unassigned_orders) {
    unassigned_orders.push_back(entry.second);
  }
  std::sort(unassigned_orders.begin(), unassigned_orders.end(),
            [](const Order* lhs, const Order* rhs) { return lhs->ind < rhs->ind; });
  // 车次的订单先进未指派表(remove_load_by_ind 的行为), 再移入本地弹入池(LIFO)
  const std::vector<const Order*> route_orders = cand->loads[route_ind]->get_orders();
  std::vector<const Order*> pool;
  pool.reserve(unassigned_orders.size() + route_orders.size());
  for (auto it = unassigned_orders.rbegin(); it != unassigned_orders.rend(); ++it) {
    pool.push_back(*it);
  }
  pool.insert(pool.end(), route_orders.begin(), route_orders.end());
  const int eject_budget = static_cast<int>(pool.size());
  int ejected_total = 0;
  cand->remove_load_by_ind(route_ind);
  for (const Order* order : pool) {
    cand->remove_unassigned_order(order);
  }

  // GLS 惩罚按本次删除尝试重置为初值 1; 只统计本尝试内走弹出路径插入成功的客户
  std::unordered_map<const Order*, int> penalty;
  for (const auto& load : cand->loads) {
    for (const Order* order : load->get_orders()) {
      penalty.emplace(order, 1);
    }
  }
  for (const auto& entry : cand->unassigned_orders) {
    penalty.emplace(entry.second, 1);
  }

  // 插不回的订单放回池底, 等其它订单插完/抽出后再试; 失败重试次数按订单封顶
  std::unordered_map<const Order*, int> retries_used;
  while (!pool.empty()) {
    const Order* order = pool.back();
    pool.pop_back();
    const int ejected = place_order(problem, load_editor, cand.get(), order,
                                    eject_budget - ejected_total, param, &pool, &penalty);
    if (ejected >= 0) {
      ejected_total += ejected;
      continue;
    }
    if (retries_used[order] < param.max_pool_retries) {
      ++retries_used[order];
      pool.insert(pool.begin(), order);
      continue;
    }
    // 重试用尽仍插不回 -> 退回未指派, 候选通常会因第一项变差而被拒绝
    cand->add_unassigned_order(order);
  }

  // 终态: 抽出后仍不可行的车次删掉并退回订单, 直到所有车次可行
  for (std::size_t ind = 0; ind < cand->loads.size();) {
    problem->eval_load(cand->loads[ind]);
    if (cand->loads[ind]->is_feasible()) {
      ++ind;
      continue;
    }
    cand->remove_load_by_ind(static_cast<int>(ind));
    ind = 0;
  }
  return cand;
}

}  // namespace

// ====== implement of free functions ======
SolutionKey make_solution_key(const Solution& sol, const Problem& problem) {
  return SolutionKey{sol.unassigned_orders.size(), sol.loads.size(), problem.total_obj_val(sol)};
}

bool solution_key_less(const SolutionKey& lhs, const SolutionKey& rhs, const double eps) {
  if (lhs.unassigned != rhs.unassigned) {
    return lhs.unassigned < rhs.unassigned;
  }
  if (lhs.loads != rhs.loads) {
    return lhs.loads < rhs.loads;
  }
  return lhs.cost < rhs.cost - eps;
}

std::string RouteEliminationReport::format() const {
  return std::format(
      "route_elimination: loads {} -> {}, unassigned {} -> {}, obj {:.2f} -> {:.2f}, rounds={}, "
      "deleted_routes={}, elapsed={}ms, improvement={}",
      this->initial_loads, this->final_loads, this->initial_unassigned, this->final_unassigned,
      this->initial_cost, this->final_cost, this->rounds, this->deleted_routes, this->elapsed_ms,
      this->improved);
}

Solution* eliminate_routes(const Problem* problem, const LoadEditor* load_editor,
                           const Solution* input, const RouteEliminationParam& param,
                           RouteEliminationReport* report) {
  const auto start_time = Clock::now();
  RouteEliminationReport result;
  result.initial_unassigned = input->unassigned_orders.size();
  result.initial_loads = input->loads.size();
  result.initial_cost = problem->total_obj_val(*input);
  const SolutionKey input_key = make_solution_key(*input, *problem);

  std::unique_ptr<Solution> best(deep_copy_solution(problem, input));
  SolutionKey best_key = make_solution_key(*best, *problem);
  int best_rounds = 0;
  const int starts = std::max(param.starts, 1);
  // 种子 = global_seed(配置时) + 起点下标; global_seed 未配置时退化为起点下标, 同一输入结果可复现
  const int global_seed =
      problem->parameter != nullptr ? problem->parameter->global_seed.value_or(0) : 0;

  for (int start_index = 0; start_index < starts; ++start_index) {
    std::unique_ptr<Solution> current(deep_copy_solution(problem, input));
    SolutionKey current_key = make_solution_key(*current, *problem);
    int rounds = 0;
    int delete_tries = 0;
    std::mt19937 rng(static_cast<std::mt19937::result_type>(global_seed) +
                     static_cast<std::mt19937::result_type>(start_index));

    while (true) {
      if (param.max_delete_routes > 0 && delete_tries >= param.max_delete_routes) {
        break;
      }
      std::vector<int> order(current->loads.size());
      std::iota(order.begin(), order.end(), 0);
      if (start_index > 0) {
        // 其余起点随机化车次尝试顺序, 探索与确定性启发式不同的删除组合
        std::shuffle(order.begin(), order.end(), rng);
      } else {
        // 起点 0 用确定性启发式, 与 starts = 1 的单趟完全一致; 多起点结果因此不劣于单趟
        // 订单数少、目标值高的车次更可能被消掉, 按此顺序尝试
        std::sort(order.begin(), order.end(), [&current](const int lhs, const int rhs) {
          const int lhs_count = current->loads[lhs]->get_order_count();
          const int rhs_count = current->loads[rhs]->get_order_count();
          if (lhs_count != rhs_count) {
            return lhs_count < rhs_count;
          }
          return current->loads[lhs]->get_obj_val() > current->loads[rhs]->get_obj_val();
        });
      }

      std::unique_ptr<Solution> round_best;
      SolutionKey round_key;
      for (const int route_ind : order) {
        if (param.max_delete_routes > 0 && delete_tries >= param.max_delete_routes) {
          break;
        }
        ++delete_tries;
        std::unique_ptr<Solution> cand(
            attempt_delete_route(problem, load_editor, *current, route_ind, param));
        const SolutionKey cand_key = make_solution_key(*cand, *problem);
        if (!solution_key_less(cand_key, current_key, param.eps)) {
          continue;
        }
        if (round_best == nullptr || solution_key_less(cand_key, round_key, param.eps)) {
          round_best = std::move(cand);
          round_key = cand_key;
        }
      }
      if (round_best == nullptr) {
        break;
      }
      current = std::move(round_best);
      current_key = round_key;
      ++rounds;
    }

    if (solution_key_less(current_key, best_key, param.eps)) {
      best = std::move(current);
      best_key = current_key;
      best_rounds = rounds;
    }
  }

  result.rounds = best_rounds;
  result.deleted_routes = static_cast<int>(result.initial_loads - best->loads.size());
  result.final_unassigned = best->unassigned_orders.size();
  result.final_loads = best->loads.size();
  result.final_cost = problem->total_obj_val(*best);
  result.elapsed_ms = elapsed_ms(start_time);
  result.improved = solution_key_less(best_key, input_key, param.eps);
  if (report != nullptr) {
    *report = result;
  }
  return best.release();
}

RouteEliminationReport run_route_elimination(Workspace* workspace,
                                             const RouteEliminationParam& param) {
  std::unique_ptr<Solution> input(workspace->generate_sol());
  RouteEliminationReport report;
  std::unique_ptr<Solution> best(eliminate_routes(
      workspace->context->problem, workspace->context->load_editor, input.get(), param, &report));
  if (report.improved) {
    // move_solution 接管并释放 best
    workspace->move_solution(best.release());
  }
  return report;
}

// ====== implement of route_elimination_detail ======
namespace route_elimination_detail {

Load* try_insert_with_eject(const Problem* problem, const LoadEditor* load_editor,
                            const Load* target_load, const Order* order,
                            const VehicleResource& vehicle_resource,
                            const RouteEliminationParam& param,
                            const std::unordered_map<const Order*, int>* penalty,
                            std::vector<const Order*>* ejected) {
  if (ejected != nullptr) {
    ejected->clear();
  }
  /** @brief 一层束状态: target 副本 + 已抽出客户 + 副本上 order 的插入方案 */
  struct BeamState {
    std::unique_ptr<Load> load;
    std::vector<const Order*> ejected_orders;
    std::optional<InsertPlan> plan;
    double cost{0.0};    // 有 plan 时取插入后的目标值, 否则取副本当前目标值
    int penalty_sum{0};  // 已抽出客户的 GLS 惩罚和
    double score{0.0};   // gls_alpha × 弹出数 + gls_beta × penalty_sum
  };
  const auto better = [](const BeamState& lhs, const BeamState& rhs) {
    if (lhs.score != rhs.score) {
      return lhs.score < rhs.score;
    }
    return lhs.cost < rhs.cost;
  };

  const Segment segment = make_segment(order);
  std::vector<BeamState> beam;
  {
    BeamState root;
    root.load = std::unique_ptr<Load>(problem->pd_pattern->deep_copy_load(target_load));
    // 空 load 无法插入: insert_segment_at 要求 load 非空
    if (root.load->is_empty()) {
      return nullptr;
    }
    // 兜底: 目标副本本身就能插入时直接返回, 不产生抽出
    if (const auto plan =
            load_editor->evaluate_insert(root.load.get(), &segment, vehicle_resource, nullptr);
        plan.has_value()) {
      return load_editor->apply_insert(root.load.get(), &segment, *plan, nullptr);
    }
    // 单客户目标抽空后就是空 load(见上), 无法在弹出路径上落地; 只靠无弹出插入
    if (root.load->get_order_count() <= 1) {
      return nullptr;
    }
    beam.push_back(std::move(root));
  }

  for (int depth = 1; depth <= param.max_eject_per_insert && !beam.empty(); ++depth) {
    std::vector<BeamState> next;
    std::vector<BeamState> terminals;
    for (const BeamState& parent : beam) {
      // 抽空 parent 会得到空 load, insert_segment_at 不允许空 load; 单客户状态无法再展开
      if (parent.load->get_order_count() <= 1) {
        continue;
      }
      // 只抽 parent 副本上尚未抽出的客户, 同一车次副本内不重复
      const std::vector<const Order*> residents = parent.load->get_orders();
      for (const Order* resident : residents) {
        if (std::find(parent.ejected_orders.begin(), parent.ejected_orders.end(), resident) !=
            parent.ejected_orders.end()) {
          continue;
        }
        BeamState child;
        child.load = std::unique_ptr<Load>(problem->pd_pattern->deep_copy_load(parent.load.get()));
        child.ejected_orders = parent.ejected_orders;
        child.ejected_orders.push_back(resident);
        child.penalty_sum = parent.penalty_sum + penalty_value(penalty, resident);
        child.score = param.gls_alpha * static_cast<double>(child.ejected_orders.size()) +
                      param.gls_beta * static_cast<double>(child.penalty_sum);
        if (!eject_order(problem, child.load.get(), resident)) {
          continue;
        }
        child.plan =
            load_editor->evaluate_insert(child.load.get(), &segment, vehicle_resource, nullptr);
        child.cost = child.plan.has_value() ? child.plan->obj_val : child.load->get_obj_val();
        if (child.plan.has_value()) {
          terminals.push_back(std::move(child));
        } else {
          next.push_back(std::move(child));
        }
      }
    }
    // 本层已有终止候选: 更浅的层已先检查过, 按评分落地最优者(再抽只会让评分变差)
    if (!terminals.empty()) {
      std::sort(terminals.begin(), terminals.end(), better);
      for (const BeamState& terminal : terminals) {
        Load* landed =
            load_editor->apply_insert(terminal.load.get(), &segment, *terminal.plan, nullptr);
        if (landed == nullptr) {
          continue;
        }
        if (ejected != nullptr) {
          *ejected = terminal.ejected_orders;
        }
        return landed;
      }
      return nullptr;
    }
    // 剪枝: GLS 评分升序, 再按目标值升序, 只留 beam_width 个
    std::sort(next.begin(), next.end(), better);
    if (static_cast<int>(next.size()) > param.beam_width) {
      next.resize(static_cast<std::size_t>(param.beam_width));
    }
    beam = std::move(next);
  }
  return nullptr;
}

}  // namespace route_elimination_detail
