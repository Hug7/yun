/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_ls_search.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "algo_ls_knn_prune.h"
#include "algo_ls_move_adapter.h"
#include "algo_ls_operator.h"
#include "pdm_load.h"
#include "pdm_solution.h"
#include "prob_problem.h"

namespace {

/** @brief 一个 move 波及的车次下标（去重，最多 2 个） */
struct TouchedLoads {
  int count{0};
  int indices[2]{-1, -1};
};

/** @brief 收集 move 影响的 Load 下标 */
TouchedLoads touched_loads_of(const LsMove& move) {
  TouchedLoads touched;
  const auto add = [&touched](const int load_ind) {
    if (load_ind < 0) {
      return;
    }
    for (int u = 0; u < touched.count; ++u) {
      if (touched.indices[u] == load_ind) {
        return;
      }
    }
    touched.indices[touched.count] = load_ind;
    ++touched.count;
  };
  std::visit(
      [&add](const auto& typed_move) {
        using MoveType = std::decay_t<decltype(typed_move)>;
        if constexpr (std::is_same_v<MoveType, LsRelocateMove>) {
          add(typed_move.block.load_ind);
          add(typed_move.to_load);
        } else if constexpr (std::is_same_v<MoveType, LsExchangeMove>) {
          add(typed_move.first.load_ind);
          add(typed_move.second.load_ind);
        } else {
          add(typed_move.block.load_ind);
        }
      },
      move);
  return touched;
}

/** @brief 一个已评估候选: 受影响车次的副本与目标值增量 */
struct LsPlan {
  TouchedLoads touched;
  Load::UPtr copies[2];
  double delta{0};
};

/** @brief 候选在过滤层的结论 */
enum class CandidateCheck {
  kAccept,
  kIllegal,
  kDuplicate,
  kLongerRoute,
  kNotKnnEdge,
};

/** @brief 单个 pass 内的运行状态 */
struct PassState {
  std::optional<LsKnnPrune::UnitOrderTable> unit_order_table;
  // 同一 pass 内落到相同站点序列的候选只评估第一个
  std::unordered_set<std::uint64_t> seen_sequences;
  int generated{0};
  std::optional<LsPlan> best_plan;
  int best_operator_ind{-1};
  bool budget_exhausted{false};
};

}  // namespace

/**
 * @brief LsSearch 的内部实现
 * @details 持有搜索配置与 move 适配器；一次 run 的流程见 run()。
 */
struct LsSearch::Impl {
  /**
   * @brief problem
   */
  const Problem* problem;
  /**
   * @brief local search 参数
   */
  LsParameter parameter;
  /**
   * @brief 算子参数列表
   * @details 算子参数按值持有，构造后与调用方实参的生命周期解耦
   */
  std::vector<LsOperatorParam> operator_params;
  /**
   * @brief 订单关系图
   */
  const OrderRelationshipGraph* order_relationship_graph;
  /**
   * @brief local search move 的适配器
   */
  std::unique_ptr<LsMoveAdapter> move_adapter;
  /**
   * @brief KNN 剪枝图
   * @details 首次 run 时构建一次，之后的 pass 与后续 run 复用
   */
  std::optional<KnnGraph> ori_knn_graph;

  Impl(const Problem* _problem, const LsParameter& _parameter,
       const std::vector<LsOperatorParam>& _operator_params,
       const OrderRelationshipGraph* _order_relationship_graph);

  // ---- 顶层流程 ----
  [[nodiscard]] LsReport run(Solution* sol);
  [[nodiscard]] LsReport initial_report(const Solution& sol,
                                        const LsOperator::VecUPtr& operators) const;
  void finish_report(const Solution& sol, std::string termination_reason, LsReport* report,
                     std::chrono::steady_clock::time_point started_at) const;

  // ---- pass 推进 ----
  [[nodiscard]] const KnnGraph* prepare_knn_graph(const Solution& sol);
  void prepare_pass(const Solution& sol, const KnnGraph* knn_graph, PassState* pass) const;
  void run_pass(Solution* sol, const LsOperator::VecUPtr& operators, const KnnGraph* knn_graph,
                PassState* pass, LsReport* report, int* total_evaluated) const;
  /** @return true 表示继续扫下一个算子，false 表示本 pass 到此结束 */
  [[nodiscard]] bool run_operator(Solution* sol, int operator_ind, const LsOperator& op,
                                  const KnnGraph* knn_graph, PassState* pass, LsReport* report,
                                  int* total_evaluated) const;
  /** @return false 表示本 pass 到此结束(命中 first 改进或预算用尽) */
  [[nodiscard]] bool consider_candidate(Solution* sol, const LsMove& move, int operator_ind,
                                        const KnnGraph* knn_graph, PassState* pass,
                                        LsReport* report, int* total_evaluated) const;
  void commit_best(Solution* sol, PassState* pass, LsReport* report) const;

  // ---- 单个候选 ----
  [[nodiscard]] CandidateCheck check_candidate(const Solution& sol, const LsMove& move,
                                               const KnnGraph* knn_graph, PassState* pass) const;
  void record_check(CandidateCheck check, LsOperatorStat* stat, LsReport* report) const;
  [[nodiscard]] bool evaluate_candidate(Solution* sol, const LsMove& move, LsPlan* plan) const;
  void record_improvement(LsPlan plan, int operator_ind, PassState* pass) const;

  // ---- 候选评估 ----
  [[nodiscard]] bool loads_usable(const Solution& sol, const TouchedLoads& touched) const;
  [[nodiscard]] double sum_obj_val(const Solution& sol, const TouchedLoads& touched) const;
  [[nodiscard]] bool copy_touched_loads(const Solution& sol, const TouchedLoads& touched,
                                        Load::UPtr (&copies)[2]) const;
  [[nodiscard]] bool evaluate(Solution* sol, const LsMove& move, LsPlan* plan) const;
  [[nodiscard]] bool apply_move(const Load::UPtr (&copies)[2], int load_count,
                                const LsMove& move) const;
  [[nodiscard]] bool canonicalize_copies(const Load::UPtr (&copies)[2], int load_count) const;
  [[nodiscard]] std::optional<double> evaluate_copies(const Load::UPtr (&copies)[2],
                                                      int load_count) const;
};

LsSearch::Impl::Impl(const Problem* _problem, const LsParameter& _parameter,
                     const std::vector<LsOperatorParam>& _operator_params,
                     const OrderRelationshipGraph* _order_relationship_graph)
    : problem(_problem),
      parameter(_parameter),
      operator_params(_operator_params),
      order_relationship_graph(_order_relationship_graph),
      move_adapter(create_ls_move_adapter(_problem)) {
  if (this->move_adapter == nullptr) {
    throw std::invalid_argument(
        "LsSearch: unable to create move adapter (problem or pick_drop_pattern is null)");
  }
  if (!std::isfinite(this->parameter.epsilon) || this->parameter.epsilon < 0) {
    throw std::invalid_argument("LsSearch: `epsilon` must be a finite value >= 0");
  }
  if (this->parameter.max_evaluated < 0) {
    throw std::invalid_argument("LsSearch: `max_evaluated` must be >= 0");
  }
  if (this->parameter.knn_neighbor_count < 0) {
    throw std::invalid_argument("LsSearch: `knn_neighbor_count` must be >= 0");
  }
}

// ====== 顶层流程 ======
// 反复跑 pass：每个 pass 提交一个改进 move，直到某轮没有改进
LsReport LsSearch::Impl::run(Solution* sol) {
  const auto started_at = std::chrono::steady_clock::now();
  // 算子实例每次 run 现建，算子本身不持有跨 run 的状态
  const LsOperator::VecUPtr operators = create_ls_operators(this->operator_params);
  if (operators.empty()) {
    throw std::invalid_argument("LsSearch::run: no local search operators configured");
  }

  // 报告信息骨架（初始目标值、算子统计槽位），后续逐步累加
  LsReport report = this->initial_report(*sol, operators);
  // KNN 图首次 run 时按当时解构建一次并复用；knn_neighbor_count 为 0 或没有订单关系图时为 nullptr
  const KnnGraph* knn_graph = this->prepare_knn_graph(*sol);

  int total_evaluated = 0;
  std::string termination_reason = "no_candidate";
  while (true) {
    ++report.passes;
    // 每个 pass 独立一份临时状态：单元表与去重集合都对应本 pass 起点的解形态
    PassState pass;
    this->prepare_pass(*sol, knn_graph, &pass);
    // 扫一轮全部算子，把候选过滤、评估，并把本 pass 要提交的改进记在 pass.best_plan 上
    this->run_pass(sol, operators, knn_graph, &pass, &report, &total_evaluated);
    // 提交本 pass 选中的 move（first 模式遇到改进即跳出枚举，best 模式扫完再提交）
    this->commit_best(sol, &pass, &report);

    // 评估预算耗尽：本 pass 已提交的改进保留，搜索到此结束
    if (pass.budget_exhausted) {
      termination_reason = "max_evaluated";
      break;
    }
    // 本 pass 没有可提交的改进：区分「一个候选都没生成」和「生成了候选但都不改进」
    if (!pass.best_plan.has_value()) {
      termination_reason = pass.generated == 0 ? "no_candidate" : "no_improvement";
      break;
    }
  }
  // 回填最终目标值、总增量与耗时
  this->finish_report(*sol, termination_reason, &report, started_at);
  return report;
}

LsReport LsSearch::Impl::initial_report(const Solution& sol,
                                        const LsOperator::VecUPtr& operators) const {
  LsReport report;
  report.initial_obj = this->problem->total_obj_val(sol);
  report.improvement = this->parameter.improvement == LsImprovement::kFirst ? "first" : "best";
  report.operator_stats.resize(operators.size());
  for (int u = 0; u < static_cast<int>(operators.size()); ++u) {
    report.operator_stats[u].code = operators[u]->code;
    report.operator_stats[u].instance_ind = u;
  }
  return report;
}

void LsSearch::Impl::finish_report(const Solution& sol, std::string termination_reason,
                                   LsReport* report,
                                   const std::chrono::steady_clock::time_point started_at) const {
  report->final_obj = this->problem->total_obj_val(sol);
  report->delta_obj = report->final_obj - report->initial_obj;
  report->termination_reason = std::move(termination_reason);
  report->elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - started_at)
                           .count();
}

// ====== pass 推进 ======

const KnnGraph* LsSearch::Impl::prepare_knn_graph(const Solution& sol) {
  if (this->parameter.knn_neighbor_count <= 0 || this->order_relationship_graph == nullptr) {
    return nullptr;
  }
  if (!this->ori_knn_graph.has_value()) {
    this->ori_knn_graph.emplace(construct_knn_graph(*this->order_relationship_graph, &sol,
                                                    this->parameter.knn_neighbor_count));
  }
  return &*this->ori_knn_graph;
}

void LsSearch::Impl::prepare_pass(const Solution& sol, const KnnGraph* knn_graph,
                                  PassState* pass) const {
  if (knn_graph != nullptr) {
    pass->unit_order_table.emplace(
        LsKnnPrune::UnitOrderTable::from_solution(sol, *this->move_adapter));
  }
}

void LsSearch::Impl::run_pass(Solution* sol, const LsOperator::VecUPtr& operators,
                              const KnnGraph* knn_graph, PassState* pass, LsReport* report,
                              int* total_evaluated) const {
  // 起点算子按 pass 轮转：first 模式下避免总由同一算子先拿到改进
  const int operator_count = static_cast<int>(operators.size());
  const int start_operator = (report->passes - 1) % operator_count;
  for (int k = 0; k < operator_count; ++k) {
    const int operator_ind = (start_operator + k) % operator_count;
    if (!this->run_operator(sol, operator_ind, *operators[operator_ind], knn_graph, pass, report,
                            total_evaluated)) {
      return;
    }
  }
}

bool LsSearch::Impl::run_operator(Solution* sol, const int operator_ind, const LsOperator& op,
                                  const KnnGraph* knn_graph, PassState* pass, LsReport* report,
                                  int* total_evaluated) const {
  const LsOperatorContext context{.solution = sol, .move_adapter = this->move_adapter.get()};
  std::vector<LsMove> moves;
  op.enumerate(context, moves);

  LsOperatorStat& stat = report->operator_stats[operator_ind];
  stat.generated += static_cast<int>(moves.size());
  report->generated += static_cast<int>(moves.size());
  pass->generated += static_cast<int>(moves.size());

  for (const LsMove& move : moves) {
    if (!this->consider_candidate(sol, move, operator_ind, knn_graph, pass, report,
                                  total_evaluated)) {
      return false;
    }
  }
  return true;
}

bool LsSearch::Impl::consider_candidate(Solution* sol, const LsMove& move, const int operator_ind,
                                        const KnnGraph* knn_graph, PassState* pass,
                                        LsReport* report, int* total_evaluated) const {
  if (this->parameter.max_evaluated > 0 && *total_evaluated >= this->parameter.max_evaluated) {
    pass->budget_exhausted = true;
    return false;
  }
  LsOperatorStat& stat = report->operator_stats[operator_ind];
  const CandidateCheck check = this->check_candidate(*sol, move, knn_graph, pass);
  if (check != CandidateCheck::kAccept) {
    this->record_check(check, &stat, report);
    return true;
  }

  ++stat.evaluated;
  ++report->evaluated;
  ++*total_evaluated;
  LsPlan plan;
  if (!this->evaluate_candidate(sol, move, &plan)) {
    return true;
  }
  ++stat.feasible;
  ++report->feasible;
  if (plan.delta >= -this->parameter.epsilon) {
    return true;
  }
  this->record_improvement(std::move(plan), operator_ind, pass);
  // first: 找到第一个改进就提交，本 pass 立即结束
  return this->parameter.improvement != LsImprovement::kFirst;
}

void LsSearch::Impl::commit_best(Solution* sol, PassState* pass, LsReport* report) const {
  if (!pass->best_plan.has_value()) {
    return;
  }
  LsPlan& plan = *pass->best_plan;
  LsOperatorStat& stat = report->operator_stats[pass->best_operator_ind];
  stat.applied += 1;
  stat.delta_obj += plan.delta;
  report->applied += 1;
  for (int u = 0; u < plan.touched.count; ++u) {
    sol->update_load(plan.touched.indices[u], std::move(plan.copies[u]));
  }
}

// ====== 单个候选 ======

CandidateCheck LsSearch::Impl::check_candidate(const Solution& sol, const LsMove& move,
                                               const KnnGraph* knn_graph, PassState* pass) const {
  // 结构上非法的候选在深拷贝前剪掉
  if (!this->move_adapter->is_legal(sol, move)) {
    return CandidateCheck::kIllegal;
  }
  // 重复候选与会让涉事车次里程增加的候选在评估前剪掉
  const std::optional<LsMovePreview> preview = this->move_adapter->preview(sol, move);
  if (preview.has_value()) {
    if (!pass->seen_sequences.insert(preview->hash).second) {
      return CandidateCheck::kDuplicate;
    }
    if (preview->delta_dist > 0) {
      return CandidateCheck::kLongerRoute;
    }
  }
  // 新建相邻关系里没有 KNN 边的候选在评估前剪掉
  if (pass->unit_order_table.has_value() &&
      !LsKnnPrune::passes(move, *pass->unit_order_table, *knn_graph)) {
    return CandidateCheck::kNotKnnEdge;
  }
  return CandidateCheck::kAccept;
}

void LsSearch::Impl::record_check(const CandidateCheck check, LsOperatorStat* stat,
                                  LsReport* report) const {
  if (check == CandidateCheck::kLongerRoute) {
    ++stat->dist_pruned;
    ++report->dist_pruned;
    return;
  }
  ++stat->pruned;
  ++report->pruned;
}

bool LsSearch::Impl::evaluate_candidate(Solution* sol, const LsMove& move, LsPlan* plan) const {
  try {
    return this->evaluate(sol, move, plan);
  } catch (const std::logic_error&) {
    throw;
  } catch (const std::exception& e) {
    this->problem->parameter->logger->warn("local search candidate failed: {}", e.what());
    return false;
  }
}

void LsSearch::Impl::record_improvement(LsPlan plan, const int operator_ind,
                                        PassState* pass) const {
  if (!pass->best_plan.has_value() || plan.delta < pass->best_plan->delta) {
    pass->best_plan = std::move(plan);
    pass->best_operator_ind = operator_ind;
  }
}

// ====== 评估与提交 ======

bool LsSearch::Impl::loads_usable(const Solution& sol, const TouchedLoads& touched) const {
  const int load_count = static_cast<int>(sol.loads.size());
  for (int u = 0; u < touched.count; ++u) {
    const int load_ind = touched.indices[u];
    if (load_ind < 0 || load_ind >= load_count || sol.loads[load_ind] == nullptr) {
      return false;
    }
    if (sol.loads[load_ind]->get_order_count() == 0) {
      return false;
    }
  }
  return true;
}

double LsSearch::Impl::sum_obj_val(const Solution& sol, const TouchedLoads& touched) const {
  double total = 0;
  for (int u = 0; u < touched.count; ++u) {
    total += sol.loads[touched.indices[u]]->get_obj_val();
  }
  return total;
}

bool LsSearch::Impl::copy_touched_loads(const Solution& sol, const TouchedLoads& touched,
                                        Load::UPtr (&copies)[2]) const {
  for (int u = 0; u < touched.count; ++u) {
    copies[u] = this->move_adapter->copy_load(*sol.loads[touched.indices[u]]);
    if (copies[u] == nullptr) {
      return false;
    }
    copies[u]->reset_route_profile();
  }
  return true;
}

bool LsSearch::Impl::evaluate(Solution* sol, const LsMove& move, LsPlan* plan) const {
  const TouchedLoads touched = touched_loads_of(move);
  if (touched.count < 1 || touched.count > 2 || !this->loads_usable(*sol, touched)) {
    return false;
  }

  const double old_obj_val = this->sum_obj_val(*sol, touched);

  Load::UPtr copies[2];
  if (!this->copy_touched_loads(*sol, touched, copies) ||
      !this->apply_move(copies, touched.count, move) ||
      !this->canonicalize_copies(copies, touched.count)) {
    return false;
  }
  const std::optional<double> new_obj_val = this->evaluate_copies(copies, touched.count);
  if (!new_obj_val.has_value()) {
    return false;
  }

  plan->touched = touched;
  plan->delta = *new_obj_val - old_obj_val;
  for (int u = 0; u < touched.count; ++u) {
    plan->copies[u] = std::move(copies[u]);
  }
  return true;
}

bool LsSearch::Impl::canonicalize_copies(const Load::UPtr (&copies)[2],
                                         const int load_count) const {
  for (int u = 0; u < load_count; ++u) {
    this->move_adapter->canonicalize(copies[u].get());
    // 不允许把车次搬空
    if (copies[u]->get_order_count() == 0) {
      return false;
    }
  }
  return true;
}

bool LsSearch::Impl::apply_move(const Load::UPtr (&copies)[2], const int load_count,
                                const LsMove& move) const {
  if (load_count == 1) {
    return this->move_adapter->apply(copies[0].get(), copies[0].get(), move);
  }
  // 只有 relocate / exchange 会跨两辆车次
  if (std::holds_alternative<LsReverseMove>(move)) {
    return false;
  }
  return this->move_adapter->apply(copies[0].get(), copies[1].get(), move);
}

std::optional<double> LsSearch::Impl::evaluate_copies(const Load::UPtr (&copies)[2],
                                                      const int load_count) const {
  double total = 0;
  for (int u = 0; u < load_count; ++u) {
    if (copies[u]->store_buffer != nullptr) {
      throw std::logic_error("LsSearch: candidate load `store_buffer` must be nullptr");
    }
    copies[u]->reset_route_profile();
    this->problem->eval_load(copies[u].get());
    if (copies[u]->is_infeasible()) {
      return std::nullopt;
    }
    total += copies[u]->get_obj_val();
  }
  return total;
}

// ====== LsSearch ======

LsSearch::LsSearch(const Problem* problem, const LsParameter& parameter,
                   const std::vector<LsOperatorParam>& operators,
                   const OrderRelationshipGraph* order_relationship_graph)
    : impl_(std::make_unique<Impl>(problem, parameter, operators, order_relationship_graph)) {}

LsSearch::~LsSearch() = default;

LsSearch::LsSearch(LsSearch&&) noexcept = default;

LsSearch& LsSearch::operator=(LsSearch&&) noexcept = default;

LsReport LsSearch::run(Solution* sol) const {
  if (sol == nullptr) {
    throw std::invalid_argument("LsSearch::run: `sol` must not be null");
  }
  return this->impl_->run(sol);
}
