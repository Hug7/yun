/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_spp.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Highs.h"
#include "pdm_load.h"
#include "pdm_load_pool.h"
#include "pdm_order.h"
#include "pdm_resource.h"
#include "pdm_solution.h"
#include "prob_problem.h"

namespace {

constexpr double kSppEps = 1e-9;
constexpr std::int64_t kSppMinTimeLimitMs = 1;

using Clock = std::chrono::steady_clock;

[[nodiscard]] std::int64_t elapsed_ms(const Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

/** @brief 一列车次在 MIP 中的列: 覆盖的订单行、占用车辆与固定目标值 */
struct SppColumn {
  /** @brief 池列: 用其两侧订单活动顺序与车辆复现 Load; 当前解列为 nullptr */
  const LoadPoolEntry* entry = nullptr;
  /** @brief 当前解列: 借用; 池列为 nullptr */
  const Load* load = nullptr;
  /** @brief 该列占用的车辆 */
  const Vehicle* vehicle = nullptr;
  std::vector<HighsInt> rows;
  double obj = 0.0;
};

/**
 * @brief 集合划分的输入: 行(订单)与候选列。
 *
 * columns 前 pool_columns 列来自车次池, 其余为输入解的车次列。输入解没有未指派
 * 订单时 has_unassigned 为 false, 此时只求精确覆盖, 不需要松弛列。
 */
struct SppInput {
  std::vector<const Order*> orders;
  std::vector<SppColumn> columns;
  std::size_t pool_columns = 0;
  bool has_unassigned = false;
  /** @brief 候选解可用的车辆数量, 下标同 VehicleResource::vehicle_usages */
  std::vector<int> vehicle_available;
};

/**
 * @brief 列模式的集合划分线性模型。
 *
 * 每行等式 1; 输入解存在未指派订单时, 每个订单追加一列松弛变量(取 1 表示该订单
 * 保持未指派), 并追加松弛计数行。每辆被列引用的车追加一行容量约束(选中列数不超过
 * 可用数量)。换阶段时只改列成本与松弛数行的上下界, 不重建模型。
 */
struct SppModel {
  HighsInt num_struct = 0;
  HighsInt num_orders = 0;
  HighsInt num_vars = 0;
  HighsInt num_rows = 0;
  HighsInt slack_row = 0;
  bool has_unassigned = false;
  std::vector<HighsInt> starts;
  std::vector<HighsInt> indices;
  std::vector<double> values;
  std::vector<double> row_lower;
  std::vector<double> row_upper;
  HighsSolution seed;
  Highs highs;

  /** @brief 设置列成本与松弛数行的上下界, 在给定时间内求解; 失败时写 error */
  [[nodiscard]] bool solve(const std::vector<double>& cost, double slack_lower, double slack_upper,
                           double time_limit, std::string& error);
};

/** @brief 一次阶段求解的结果: 选中的列下标与状态 */
struct SppSolveOutcome {
  std::vector<std::size_t> selected;
  bool solved = false;
  /** @brief 最后一次 run 的模型状态, 如 Optimal、Time limit reached */
  std::string status;
  /** @brief 最后一次 run 的 MIP 相对 gap; 无可行解时为 inf */
  double mip_gap = 0.0;
  std::string message;
};

[[nodiscard]] bool SppModel::solve(const std::vector<double>& cost, const double slack_lower,
                                   const double slack_upper, const double time_limit,
                                   std::string& error) {
  HighsLp lp;
  lp.num_col_ = this->num_vars;
  lp.num_row_ = this->num_rows;
  lp.col_cost_ = cost;
  lp.col_lower_.assign(this->num_vars, 0.0);
  lp.col_upper_.assign(this->num_vars, 1.0);
  lp.row_lower_ = this->row_lower;
  lp.row_upper_ = this->row_upper;
  if (this->has_unassigned) {
    lp.row_lower_[this->slack_row] = slack_lower;
    lp.row_upper_[this->slack_row] = slack_upper;
  }
  lp.a_matrix_.format_ = MatrixFormat::kColwise;
  lp.a_matrix_.start_ = this->starts;
  lp.a_matrix_.index_ = this->indices;
  lp.a_matrix_.value_ = this->values;
  lp.integrality_.assign(this->num_vars, HighsVarType::kInteger);

  if (this->highs.passModel(lp) != HighsStatus::kOk) {
    error = "highs passModel failed";
    return false;
  }
  if (this->highs.setSolution(this->seed) != HighsStatus::kOk) {
    error = "highs rejected initial feasible solution";
    return false;
  }
  this->highs.setOptionValue("time_limit", time_limit);
  if (this->highs.run() == HighsStatus::kError) {
    error =
        std::format("highs run failed: status={}", static_cast<int>(this->highs.getModelStatus()));
    return false;
  }
  if (this->highs.getInfo().primal_solution_status != kSolutionStatusFeasible) {
    error = std::format("no feasible partition: status={}",
                        static_cast<int>(this->highs.getModelStatus()));
    return false;
  }
  return true;
}

// 候选解以当前解为模板重建: 先释放当前解的全部车次, 再按选中列占用车辆。
// 所以每辆车的可用数量 = 资源上限 - 当前占用 + 当前解车次占用的数量
[[nodiscard]] std::vector<int> available_vehicles(const Solution& current) {
  const VehicleResource& resource = *current.vehicle_resource;
  std::vector<int> available(static_cast<std::size_t>(resource.len), 0);
  for (int v = 0; v < resource.len; ++v) {
    const VehicleUsage& usage = *resource.vehicle_usages[static_cast<std::size_t>(v)];
    available[static_cast<std::size_t>(v)] = usage.max_usable - usage.cur_usage;
  }
  for (const auto& load : current.loads) {
    ++available[static_cast<std::size_t>(load->vehicle->ind)];
  }
  return available;
}

[[nodiscard]] bool build_input(const LoadPool& pool, const Solution& current, SppInput& input,
                               std::string& error) {
  // 行 = 输入解订单视图中的订单, 按 ind 排序保证行号稳定
  input.orders.reserve(current.orders_view.size());
  for (const auto& [ind, order] : current.orders_view) {
    (void)ind;
    input.orders.push_back(order);
  }
  std::ranges::sort(input.orders,
                    [](const Order* lhs, const Order* rhs) { return lhs->ind < rhs->ind; });
  if (input.orders.empty()) {
    error = "no orders";
    return false;
  }

  std::unordered_map<int, HighsInt> row_of;
  row_of.reserve(input.orders.size());
  for (std::size_t row = 0; row < input.orders.size(); ++row) {
    row_of.emplace(input.orders[row]->ind, static_cast<HighsInt>(row));
  }

  // 一列只有在订单全部落在规划范围内时才可用, 越界的池列直接丢弃
  const auto rows_of = [&](const std::vector<const Order*>& orders, std::vector<HighsInt>& rows) {
    rows.clear();
    rows.reserve(orders.size());
    for (const Order* order : orders) {
      const auto it = row_of.find(order->ind);
      if (it == row_of.end()) {
        return false;
      }
      rows.push_back(it->second);
    }
    return true;
  };
  for (const auto& entry : pool.entries()) {
    std::vector<HighsInt> rows;
    if (!rows_of(entry.route_orders.coverage_orders(), rows)) {
      continue;
    }
    input.columns.push_back(SppColumn{.entry = &entry,
                                      .load = nullptr,
                                      .vehicle = entry.vehicle,
                                      .rows = std::move(rows),
                                      .obj = entry.obj_val});
  }
  input.pool_columns = input.columns.size();
  // 当前解车次排在池列之后: 模型至少能复现当前解, 池列也能与之互相替换
  for (const auto& load : current.loads) {
    std::vector<HighsInt> rows;
    if (!rows_of(load->get_orders(), rows)) {
      continue;
    }
    input.columns.push_back(SppColumn{.entry = nullptr,
                                      .load = load.get(),
                                      .vehicle = load->vehicle,
                                      .rows = std::move(rows),
                                      .obj = load->get_obj_val()});
  }
  input.has_unassigned = !current.unassigned_orders.empty();
  input.vehicle_available = available_vehicles(current);
  return true;
}

// 把 HiGHS 的单条日志按其类型转写进 logger; HiGHS 一条消息可能含多行, 逐行记录
void forward_highs_log(spdlog::logger& logger, const int type, const std::string& message) {
  const spdlog::level::level_enum level =
      type == static_cast<int>(HighsLogType::kError)     ? spdlog::level::err
      : type == static_cast<int>(HighsLogType::kWarning) ? spdlog::level::warn
                                                         : spdlog::level::info;
  std::string_view rest(message);
  while (!rest.empty()) {
    const std::size_t newline = rest.find('\n');
    std::string_view line = rest.substr(0, newline);
    rest = newline == std::string_view::npos ? std::string_view{} : rest.substr(newline + 1);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (!line.empty()) {
      logger.log(level, "{}", line);
    }
  }
}

/** @brief 车辆容量约束行: 车辆下标到行号的映射与行数 */
struct SppVehicleRows {
  /** @brief 车辆在 VehicleResource::vehicle_usages 中的下标 -> 行号; 未被任何列引用的车为 -1 */
  std::vector<HighsInt> row_of;
  /** @brief 被列引用的车辆数, 即容量约束行数 */
  HighsInt count = 0;
};

// 每辆被列引用的车分配一行容量约束, 行号从 first_row 起按列出现顺序递增
[[nodiscard]] SppVehicleRows assign_vehicle_rows(const SppInput& input, const HighsInt first_row) {
  SppVehicleRows rows{.row_of = std::vector<HighsInt>(input.vehicle_available.size(), -1)};
  HighsInt next_row = first_row;
  for (const SppColumn& column : input.columns) {
    HighsInt& row = rows.row_of[static_cast<std::size_t>(column.vehicle->ind)];
    if (row < 0) {
      row = next_row++;
      ++rows.count;
    }
  }
  return rows;
}

void build_model(const SppInput& input, const SppParam& param, SppModel& model,
                 const std::shared_ptr<spdlog::logger>& logger) {
  model.num_struct = static_cast<HighsInt>(input.columns.size());
  model.num_orders = static_cast<HighsInt>(input.orders.size());
  model.has_unassigned = input.has_unassigned;
  // 有未指派订单时每个订单追加一列松弛变量, 取 1 表示该订单保持未指派
  const HighsInt num_slack = model.has_unassigned ? model.num_orders : 0;
  model.num_vars = model.num_struct + num_slack;
  model.slack_row = model.num_orders;

  // 行: 每个订单一行(等式 1), 可选一行松弛计数行, 每辆被列引用的车一行容量约束
  const HighsInt order_rows = model.num_orders + (model.has_unassigned ? 1 : 0);
  const SppVehicleRows vehicle_rows = assign_vehicle_rows(input, order_rows);
  model.num_rows = order_rows + vehicle_rows.count;
  model.row_lower.assign(static_cast<std::size_t>(model.num_rows), 1.0);
  model.row_upper.assign(static_cast<std::size_t>(model.num_rows), 1.0);
  for (std::size_t vehicle_ind = 0; vehicle_ind < vehicle_rows.row_of.size(); ++vehicle_ind) {
    const HighsInt row = vehicle_rows.row_of[vehicle_ind];
    if (row < 0) {
      continue;
    }
    model.row_lower[static_cast<std::size_t>(row)] = 0.0;
    // 可用数量为负按 0 处理: 该车在候选解里不可再占用
    model.row_upper[static_cast<std::size_t>(row)] =
        std::max(0, input.vehicle_available[vehicle_ind]);
  }

  model.starts.assign(static_cast<std::size_t>(model.num_vars) + 1, 0);
  model.indices.clear();
  model.values.clear();
  for (std::size_t col = 0; col < input.columns.size(); ++col) {
    const SppColumn& column = input.columns[col];
    // 列覆盖的订单行 + 该列占用车辆一单位
    model.starts[col + 1] = model.starts[col] + static_cast<HighsInt>(column.rows.size()) + 1;
    for (const HighsInt row : column.rows) {
      model.indices.push_back(row);
      model.values.push_back(1.0);
    }
    model.indices.push_back(vehicle_rows.row_of[static_cast<std::size_t>(column.vehicle->ind)]);
    model.values.push_back(1.0);
  }
  if (model.has_unassigned) {
    for (HighsInt row = 0; row < model.num_orders; ++row) {
      const auto var = model.num_struct + row;
      model.starts[var + 1] = model.starts[var] + 2;
      model.indices.push_back(row);
      model.values.push_back(1.0);
      model.indices.push_back(model.slack_row);
      model.values.push_back(1.0);
    }
  }

  // 当前解车次列覆盖其订单, 缺口由松弛列补齐, 作为 MIP 的初始可行解
  std::vector<char> covered(static_cast<std::size_t>(model.num_orders), 0);
  model.seed.col_value.assign(static_cast<std::size_t>(model.num_vars), 0.0);
  model.seed.row_value.assign(static_cast<std::size_t>(model.num_rows), 0.0);
  for (std::size_t col = input.pool_columns; col < input.columns.size(); ++col) {
    model.seed.col_value[col] = 1.0;
    for (const HighsInt row : input.columns[col].rows) {
      covered[static_cast<std::size_t>(row)] = 1;
    }
    const HighsInt vehicle_row =
        vehicle_rows.row_of[static_cast<std::size_t>(input.columns[col].vehicle->ind)];
    model.seed.row_value[static_cast<std::size_t>(vehicle_row)] += 1.0;
  }
  for (HighsInt row = 0; row < model.num_orders; ++row) {
    model.seed.row_value[static_cast<std::size_t>(row)] = 1.0;
    if (covered[static_cast<std::size_t>(row)] == 0 && model.has_unassigned) {
      model.seed.col_value[model.num_struct + row] = 1.0;
      ++model.seed.row_value[static_cast<std::size_t>(model.slack_row)];
    }
  }

  model.highs.setOptionValue("output_flag", param.log);
  model.highs.setOptionValue("presolve", param.presolve ? "on" : "off");
  model.highs.setOptionValue("mip_rel_gap", param.mip_rel_gap);
  // 有 logger 时把 HiGHS 输出改走回调, 由 logger 决定落盘与格式
  if (param.log && logger != nullptr) {
    model.highs.setOptionValue("log_to_console", false);
    model.highs.setCallback([logger](int type, const std::string& message,
                                     const HighsCallbackOutput*, HighsCallbackInput*,
                                     void*) { forward_highs_log(*logger, type, message); });
    (void)model.highs.startCallback(kCallbackLogging);
  }
}

[[nodiscard]] SppSolveOutcome solve_partition(const SppInput& input, SppModel& model,
                                              const Clock::time_point deadline,
                                              spdlog::logger* logger) {
  SppSolveOutcome outcome;
  const auto snapshot = [&] {
    outcome.selected.clear();
    const auto& values = model.highs.getSolution().col_value;
    for (std::size_t col = 0; col < input.columns.size(); ++col) {
      if (values[col] > 0.5) {
        outcome.selected.push_back(col);
      }
    }
  };
  const auto time_limit = [&] {
    const std::int64_t left =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
    return static_cast<double>(std::max(left, kSppMinTimeLimitMs)) / 1000.0;
  };
  // 无论 run 成败都记录最后一次的状态, 关闭 HiGHS 日志时也能判断是否最优、time limit 的 gap
  const auto record_run_status = [&] {
    outcome.status = model.highs.modelStatusToString(model.highs.getModelStatus());
    outcome.mip_gap = model.highs.getInfo().mip_gap;
  };

  std::vector<double> cost(static_cast<std::size_t>(model.num_vars), 0.0);
  HighsInt min_unassigned = 0;
  if (model.has_unassigned) {
    for (HighsInt row = 0; row < model.num_orders; ++row) {
      cost[model.num_struct + row] = 1.0;
    }
    if (!model.solve(cost, 0.0, model.num_orders, time_limit(), outcome.message)) {
      record_run_status();
      return outcome;
    }
    outcome.solved = true;
    snapshot();
    for (HighsInt row = 0; row < model.num_orders; ++row) {
      min_unassigned += static_cast<HighsInt>(
          std::llround(model.highs.getSolution().col_value[model.num_struct + row]));
    }
    std::ranges::fill(cost, 0.0);
  }
  for (std::size_t col = 0; col < input.columns.size(); ++col) {
    cost[col] = input.columns[col].obj;
  }
  std::string error;
  if (!model.solve(cost, min_unassigned, min_unassigned, time_limit(), error)) {
    record_run_status();
    // 第一阶段已有可行划分时保留它, 只标注目标值阶段未能完成
    if (!model.has_unassigned) {
      outcome.message = std::move(error);
      return outcome;
    }
    outcome.message = std::format("refinement stopped: {}", error);
    return outcome;
  }
  outcome.solved = true;
  record_run_status();
  snapshot();
  // 目标值阶段即使未证最优也可能带回可行解, 输出该次 run 的 incumbent、gap 与对偶界
  if (logger != nullptr) {
    const auto& info = model.highs.getInfo();
    logger->info("spp: status={}, best_solution={:.2f}, gap={:.4f}%, bound={:.2f}", outcome.status,
                 info.objective_function_value, info.mip_gap * 100.0, info.mip_dual_bound);
  }
  return outcome;
}

// 按选中列构造候选解; 构造失败时返回 nullptr 并写 error
[[nodiscard]] Solution::UPtr build_candidate(const Problem* problem, const LoadPool& pool,
                                             const Solution& current, const SppInput& input,
                                             const std::vector<std::size_t>& selected,
                                             std::string& error) {
  // 以当前解为模板, 保留其车辆资源与订单视图; 先释放全部车次, 再按选中列重建
  Solution::UPtr candidate = deep_copy_solution(problem, &current);
  for (int i = static_cast<int>(candidate->loads.size()) - 1; i >= 0; --i) {
    candidate->remove_load_by_ind(i);
  }
  for (const std::size_t col : selected) {
    const SppColumn& column = input.columns[col];
    // 模型已按车辆容量选列; 写回前逐列占用车辆并复核可用数量, 不可行就不写回不可行解
    if (!candidate->vehicle_resource->has_available(column.vehicle)) {
      error = "selected columns exceed vehicle availability";
      return nullptr;
    }
    Load::UPtr copy = column.entry != nullptr ? pool.build_load(*column.entry)
                                              : problem->pd_pattern->deep_copy_load(column.load);
    if (copy != nullptr) {
      problem->eval_load(copy.get());
    }
    if (copy == nullptr || copy->is_infeasible()) {
      error = "selected column became infeasible";
      return nullptr;
    }
    candidate->add_load(std::move(copy));
  }
  return candidate;
}

}  // namespace

std::string SppReport::format() const {
  const std::string solver =
      this->status.empty()
          ? std::string()
          : std::format("status={}, gap={:.4f}%, ", this->status, this->mip_gap * 100.0);
  return std::format(
      "spp: rows={}, columns={}, selected={}, obj={:.2f}, solved={}, {}improved={}, elapsed={}ms{}",
      this->rows, this->columns, this->selected_columns, this->objective, this->solved, solver,
      this->improved, this->elapsed_ms,
      this->message.empty() ? std::string() : std::format(", message={}", this->message));
}

Solution::UPtr run_spp(const Problem* problem, LoadPool& pool, const Solution& current,
                       const SppParam& param, SppReport* report,
                       const std::shared_ptr<spdlog::logger>& logger) {
  const Clock::time_point start = Clock::now();
  const auto deadline = start + std::chrono::milliseconds(static_cast<std::int64_t>(
                                    std::max(param.time_limit, 0.001) * 1000.0));
  SppReport result;
  const auto finish = [&](Solution::UPtr sol) {
    if (report != nullptr) {
      result.elapsed_ms = elapsed_ms(start);
      *report = std::move(result);
    }
    return sol;
  };

  if (pool.size() == 0) {
    result.message = "empty pool";
    return finish(nullptr);
  }

  SppInput input;
  {
    std::string error;
    if (!build_input(pool, current, input, error)) {
      result.message = std::move(error);
      return finish(nullptr);
    }
  }
  result.rows = input.orders.size();
  result.columns = static_cast<int>(input.pool_columns);

  SppModel model;
  build_model(input, param, model, logger);
  SppSolveOutcome outcome = solve_partition(input, model, deadline, logger.get());
  result.solved = outcome.solved;
  result.status = std::move(outcome.status);
  result.mip_gap = outcome.mip_gap;
  result.message = std::move(outcome.message);
  if (!outcome.solved) {
    return finish(nullptr);
  }

  result.selected_columns = static_cast<int>(outcome.selected.size());
  std::vector<std::size_t> pool_selected;
  for (const std::size_t col : outcome.selected) {
    result.objective += input.columns[col].obj;
    // 只有池列计入价值评估, 当前解车次是临时借用列
    if (col < input.pool_columns) {
      pool_selected.push_back(col);
    }
  }
  pool.mark_selected(pool_selected);

  std::string error;
  auto candidate = build_candidate(problem, pool, current, input, outcome.selected, error);
  if (candidate == nullptr) {
    result.message = std::move(error);
    return finish(nullptr);
  }
  // 只按目标值判断: 严格更小才写回
  if (problem->total_obj_val(*candidate) >= problem->total_obj_val(current) - kSppEps) {
    return finish(nullptr);
  }

  result.improved = true;
  return finish(std::move(candidate));
}
