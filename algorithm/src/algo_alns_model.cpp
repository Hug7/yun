/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "algo_alns_model.h"

#include <stdexcept>
#include <utility>

#include "algo_vehicle_assign.h"
#include "c_chrono_util.h"
#include "pdm_load_pool.h"
#include "prob_problem.h"

// ====== implement of AlnsModel ======
AlnsModel::AlnsModel(Workspace* _workspace, const AlnsParameter* _parameter,
                     AlnsOperatorManager* operator_manager, std::optional<LsSearchConfig> ls_config,
                     LoadPool* _load_pool)
    : workspace(_workspace),
      parameter(_parameter),
      operator_manager(operator_manager),
      sol_manager(std::make_unique<AlnsSolutionManager>(workspace, _parameter)),
      segment_builder(std::make_unique<SegmentBuilder>()),
      load_pool(_load_pool) {
  if (ls_config.has_value()) {
    try {
      this->ls_search.emplace(this->workspace->context->problem.get(), ls_config->parameter,
                              ls_config->operators,
                              this->workspace->order_relationship_graph.get());
    } catch (const std::invalid_argument& e) {
      this->workspace->context->logger->warn("local search disabled: {}", e.what());
    }
  }
}

AlnsModel::~AlnsModel() = default;

Solution::UPtr AlnsModel::solve() const {
  const auto logger = this->workspace->context->logger;
  // 求解前打印实际使用的算子及其参数
  logger->info("{}", this->operator_manager->format_operators());
  int pre_update_best_sol_iter = 0;                                     // 上一次更新最优的迭代次数
  int stagnate_iter = 0;                                                // 最优解停滞的迭代次数
  int last_iter = 0;                                                    // 最后一次迭代次数
  const auto start_ts = chrono_util::to_timestamp(chrono_util::now());  // 开始时间戳
  const Problem* problem = this->workspace->context->problem.get();
  const VehicleAssigner assigner(problem);
  for (int iter = 1; iter <= this->parameter->max_iter; ++iter) {
    last_iter = iter;
    // 转动轮盘 max_sub_iter 次
    auto operator_combinations =
        this->operator_manager->roulette_wheel_operator(this->parameter->max_sub_iter);
    for (int sub_iter = 0; sub_iter < this->parameter->max_sub_iter; ++sub_iter) {
      // 执行 ruin 算子
      this->operator_manager->ruin_operator(operator_combinations[sub_iter])
          ->call(this->sol_manager->tmp_sol.get());
      // 执行 repair 算子
      this->operator_manager->repair_operator(operator_combinations[sub_iter])
          ->call(this->sol_manager->tmp_sol.get(), this->segment_builder.get());
      // repair 之后按全局最优重新分配车型
      assigner.call(this->sol_manager->tmp_sol.get());
      // 可选: 在 repair 之后、SA 判定之前对 tmp_sol 做邻域搜索
      const bool opt_suc = problem->total_obj_val(*this->sol_manager->tmp_sol) <
                           problem->total_obj_val(*this->sol_manager->best_sol);
      if (this->ls_search.has_value() && opt_suc) {
        try {
          const LsReport report = this->ls_search->run(this->sol_manager->tmp_sol.get());
          logger->debug("{}", report.format());
        } catch (const std::invalid_argument& e) {
          // 前置条件不满足 / pattern 不支持: 禁用内嵌 local search, 只告警一次
          logger->warn("local search disabled: {}", e.what());
          this->ls_search.reset();
        }
      }
      // 归档本轮候选解: 必须在 update_sol() 之前, 否则 SA 拒绝分支会用 cur_sol 覆盖 tmp_sol
      if (this->load_pool != nullptr) {
        (void)this->load_pool->add_batch(this->sol_manager->tmp_sol.get());
      }
      // 更新 solution, 使用 sa 判断 tmp_sol 是否被接受
      auto status_code = this->sol_manager->update_sol();
      // 计算算子的分数
      operator_combinations[sub_iter]->cal_operator_score(status_code);
      // 更新-上一次更新最优的迭代次数
      if (status_code == AlnsSaAcceptStatusCode::kDominateBestSolution) {
        pre_update_best_sol_iter = iter;
        stagnate_iter = iter;
      }
    }
    // 重置 current solution，停滞迭代次数超过`max_stagnate_iter`次
    if (iter - stagnate_iter > parameter->max_stagnate_iter) {
      stagnate_iter = iter;
      this->sol_manager->reset_cur_sol();
      this->sol_manager->reset_tmp_sol();
    }
    // 判断是否超时
    auto cur_ts = chrono_util::to_timestamp(chrono_util::now());  // 当前时间戳
    if (cur_ts - start_ts > this->parameter->max_running_time_sec) {
      logger->info(
          "Early termination, out of maximum running time second={}, current iterations={}",
          this->parameter->max_running_time_sec, iter);
      break;
    }
    // 更新 sa 的温度
    this->sol_manager->sa->update_temperature();
    // 更新算子权重
    this->operator_manager->update_operator_weights(operator_combinations);
    // 打印日志
    if (iter % this->parameter->print_log_interval_iter == 0) {
      logger->info(std::format("iter={}, best_obj={:.2f}, cur_obj={:.2f}, tmp_obj={:.2f}", iter,
                               problem->total_obj_val(*this->sol_manager->best_sol),
                               problem->total_obj_val(*this->sol_manager->cur_sol),
                               problem->total_obj_val(*this->sol_manager->tmp_sol)));
    }
    if (this->parameter->max_unimproved_iter > 0 &&
        iter - pre_update_best_sol_iter > this->parameter->max_unimproved_iter) {
      logger->info(
          "Early termination, out of maximum unimproved iterations={}, current iterations={}",
          this->parameter->max_unimproved_iter, iter);
      break;
    }
  }
  // 运行时间
  auto running_time_sec = chrono_util::to_timestamp(chrono_util::now()) - start_ts;
  logger->info("The alns calculation has been completed.");
  logger->info(std::format("execute iterations={}, running time={}s", last_iter, running_time_sec));
  logger->info(std::format("obj={:.2f}, cost={:.2f}, penalty={:.2f}, load count={}",
                           problem->total_obj_val(*this->sol_manager->best_sol),
                           this->sol_manager->best_sol->total_cost(),
                           this->sol_manager->best_sol->total_penalty(),
                           this->sol_manager->best_sol->loads.size()));
  // 输出算子统计
  if (this->parameter->print_operator_statistics) {
    logger->info("{}", this->operator_manager->format_statistics());
  }

  // 克隆 best solution 作为输出解, 保证 sol_manager 可以正常回收
  return this->workspace->deep_copy_sol(this->sol_manager->best_sol.get());
}
