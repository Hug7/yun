/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_strategy.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "algo_alns_model.h"
#include "algo_alns_operator.h"
#include "algo_construct.h"
#include "algo_ls.h"
#include "algo_route_elimination.h"
#include "pdm_func_timing.h"
#include "pdm_load_pool.h"
#include "stra_alns_config.h"
#include "stra_construct_config.h"
#include "stra_load_pool_config.h"
#include "stra_ls_config.h"
#include "stra_route_elimination_config.h"
#include "stra_spp_config.h"
#include "visual_manager.h"

namespace {
// 从配置表取车次池: 缺省返回空; 类型不对时报字段名
[[nodiscard]] std::shared_ptr<LoadPool> cfg_load_pool(const sol::table& cfg) {
  const sol::object pool_obj = cfg["load_pool"];
  if (!pool_obj.valid() || pool_obj.get_type() == sol::type::lua_nil) {
    return nullptr;
  }
  if (!pool_obj.is<std::shared_ptr<LoadPool>>()) {
    throw std::invalid_argument("pool: 必须是 load_pool({...}) 创建的车次池");
  }
  return pool_obj.as<std::shared_ptr<LoadPool>>();
}
}  // namespace

// ====== implement of StrategyManager::Private ======
void StrategyManager::register_common_func(Workspace* workspace) {
  const SolverContext* context = workspace->context;
  // 注册-日志
  this->lua.set_function(
      StrategyKey::kLog,
      sol::overload(

          [logger = context->logger](const std::string& msg) { logger->info("[lua] {}", msg); },

          [logger = context->logger](const std::string& msg, const int log_level) {
            if (log_level == 1) {
              logger->debug("[lua] {}", msg);
            } else if (log_level == 2) {
              logger->warn("[lua] {}", msg);
            } else if (log_level == 3) {
              logger->error("[lua] {}", msg);
            } else {
              logger->info("[lua] {}", msg);
            }
          }));
  // 注册-结果可视化
  this->lua.set_function(StrategyKey::kSnapshot, [workspace](const std::string& target_dir) {
    workspace->context->visual_manager->localization_plan_result(
        workspace->loads_view(), workspace->unassigned_orders_view(), workspace->func_timings,
        target_dir);
  });
  // 注册-车次池工厂: 池由脚本持有, 生命周期随 lua 变量
  this->lua.set_function(StrategyKey::kLoadPool, [workspace](const sol::object& cfg) {
    const LoadPoolParam param = parse_load_pool_strategy_config(cfg, workspace->context->logger);
    std::vector<const Order*> order_index;
    order_index.reserve(workspace->orders.size());
    for (const auto& order : workspace->orders) {
      order_index.push_back(order.get());
    }
    std::ranges::sort(order_index,
                      [](const Order* lhs, const Order* rhs) { return lhs->ind < rhs->ind; });
    return std::make_shared<LoadPool>(workspace->context->problem.get(), std::move(order_index),
                                      param);
  });
}

void StrategyManager::register_construct_heuristic_func(Workspace* workspace) {
  // 注册-knn
  // --knn参数由 lua table 一次性转换成结构化参数
  this->lua.set_function(StrategyKey::kConstructKnn, [workspace](const sol::object& knn_parameter) {
    // 统计knn函数计时
    auto knn_func_timing = std::make_unique<FuncTiming>(StrategyKey::kConstructKnn);
    ConstructHeuristic::k_nearest_neighbor(workspace, parse_construct_knn_parameter(knn_parameter));
    // 归档knn函数计时
    workspace->add_func_timing(std::move(knn_func_timing));
  });
}

void StrategyManager::register_alns_func(Workspace* workspace) {
  // 注册-alns
  /**
   * Lua 侧配置示例：
   * ruin_operator_params = {
   *   { code = "RuinRandomRemovalLoad",
   *     params = { min_rate = 0.1, max_rate = 0.3 } },
   *   { code = "RuinRandomRemovalLoad",
   *     params = { min_rate = 0.4, max_rate = 0.6 } },
   * -- 同算子不同参数 { code = "RuinRandomRemovalLoad" }  -- params
   * 可缺省，算子内部用默认值
   * }
   */
  const auto run_alns = [workspace, this](const sol::table& cfg) {
    // 统计alns函数计时
    auto alns_func_timing = std::make_unique<FuncTiming>(StrategyKey::kAlns);
    // lua 参数一次性转换成结构化参数
    const auto alns_config = parse_alns_strategy_config(cfg, workspace->context->logger,
                                                        workspace->context->parameter->global_seed);
    // 车次池: 传给 alns 时归档候选解
    const std::shared_ptr<LoadPool> load_pool = cfg_load_pool(cfg);
    // 获取执行器
    const auto parallel_executor = this->get_parallel_executor(alns_config.parameter->worker_count);
    // 创建alns算子
    const auto operator_manager =
        create_alns_operator(alns_config.ruin_operator_params, alns_config.repair_operator_params,
                             alns_config.parameter.get(), workspace->context, parallel_executor,
                             workspace->order_relationship_graph.get());
    // 构建alns model, 内嵌 local search 配置默认为空(关闭)
    const auto alns_model =
        std::make_unique<AlnsModel>(workspace, alns_config.parameter.get(), operator_manager.get(),
                                    alns_config.local_search, load_pool.get());
    // 求解
    Solution::UPtr res_sol = alns_model->solve();
    // 将结果 res_sol 替换
    workspace->move_solution(std::move(res_sol));
    // 归档alns函数计时
    workspace->add_func_timing(std::move(alns_func_timing));
  };
  this->lua.set_function(StrategyKey::kAlns, run_alns);
}

void StrategyManager::register_local_search_func(Workspace* workspace) {
  // 注册-邻域搜索: 独立策略步, 在 workspace 当前解上就地做局部搜索
  this->lua.set_function(StrategyKey::kLocalSearch, [workspace](const sol::object& cfg) {
    const auto logger = workspace->context->logger;
    // 统计local_search函数计时
    auto local_search_func_timing = std::make_unique<FuncTiming>(StrategyKey::kLocalSearch);
    // lua 参数一次性转换成结构化参数, 缺省字段使用 LsParameter 默认值
    const LsStrategyConfig config = parse_local_search_strategy_config(cfg, LsParameter{}, logger);
    // 用 workspace 当前解构造待搜索解
    Solution::UPtr sol = workspace->generate_sol();
    // 搜索成功后才回写 workspace; 抛异常时 sol 由 unique_ptr 回收
    // KNN 剪枝图由搜索器按 config.parameter.knn_neighbor_count 自行构建
    const LsReport report = run_local_search(sol.get(), config.parameter, config.operators,
                                             workspace->context->problem.get(),
                                             workspace->order_relationship_graph.get());
    workspace->move_solution(std::move(sol));
    logger->info("{}", report.format());
    // 归档local_search函数计时
    workspace->add_func_timing(std::move(local_search_func_timing));
  });
}

void StrategyManager::register_spp_func(Workspace* workspace) {
  // 注册-集合划分: 在 workspace 当前解上求精确覆盖, 严格改进时写回
  this->lua.set_function(StrategyKey::kSpp, [workspace](const sol::object& cfg) {
    const auto logger = workspace->context->logger;
    // 统计 spp 函数计时
    auto spp_func_timing = std::make_unique<FuncTiming>(StrategyKey::kSpp);
    // lua 参数一次性转换成结构化参数
    const SppParam param = parse_spp_strategy_config(cfg, logger);
    // 车次池: 从配置的 load_pool 字段读取, 缺池无法求划分
    const std::shared_ptr<LoadPool> load_pool =
        cfg.is<sol::table>() ? cfg_load_pool(cfg.as<sol::table>()) : nullptr;
    if (load_pool == nullptr) {
      throw std::invalid_argument(
          "spp: 需要车次池, 先用 load_pool({...}) 创建并写入 spp 配置的 load_pool 字段");
    }
    Solution::UPtr current = workspace->generate_sol();
    SppReport report;
    Solution::UPtr best =
        run_spp(workspace->context->problem.get(), *load_pool, *current, param, &report, logger);
    logger->info("{}", report.format());
    if (report.improved) {
      logger->info("spp: unassigned orders {} -> {}", current->unassigned_orders.size(),
                   best->unassigned_orders.size());
      logger->info("spp: loads {} -> {}", current->loads.size(), best->loads.size());
      const Problem* problem = workspace->context->problem.get();
      logger->info("spp: total object value {:.2f} -> {:.2f}", problem->total_obj_val(*current),
                   problem->total_obj_val(*best));
      workspace->move_solution(std::move(best));
    }
    // 归档 spp 函数计时
    workspace->add_func_timing(std::move(spp_func_timing));
  });
}

void StrategyManager::register_route_elimination_func(Workspace* workspace) {
  // 注册-车次消除: 独立策略步, 在 workspace 当前解上搜索, 严格改进时写回
  this->lua.set_function(StrategyKey::kRouteElimination, [workspace](const sol::object& cfg) {
    const auto logger = workspace->context->logger;
    // 统计 route_elimination 函数计时
    auto route_elimination_func_timing =
        std::make_unique<FuncTiming>(StrategyKey::kRouteElimination);
    // lua 参数一次性转换成结构化参数
    const RouteEliminationParam param = parse_route_elimination_strategy_config(cfg, logger);
    const RouteEliminationReport report = run_route_elimination(workspace, param);
    logger->info("{}", report.format());
    // 归档 route_elimination 函数计时
    workspace->add_func_timing(std::move(route_elimination_func_timing));
  });
}

void StrategyManager::load_script() {
  // safe_script_file + pass_on_error：脚本出错时不抛异常，统一在下面判断
  const sol::protected_function_result load_result =
      this->lua.safe_script_file(this->strategy_file_path, sol::script_pass_on_error);
  if (!load_result.valid()) {
    const sol::error err = load_result;
    this->logger->error("策略脚本 {} 加载失败: {}", this->strategy_file_path, err.what());
    throw std::runtime_error(err.what());
  }
}

ParallelExecutor* StrategyManager::get_parallel_executor(int _parallel_worker_count) {
  if (this->parallel_worker_count != _parallel_worker_count || this->parallel_executor == nullptr) {
    this->parallel_worker_count = _parallel_worker_count;
    this->parallel_executor = std::make_unique<ParallelExecutor>(_parallel_worker_count);
  }
  return this->parallel_executor.get();
}

// ====== implement of StrategyManager::Public ======
StrategyManager::StrategyManager(Workspace* workspace) {
  const SolverContext* context = workspace->context;
  // 日志器随请求走，脚本相关的错误也要落进本次请求的日志文件
  this->logger = context->logger;
  // 拼装策略文件路径
  this->strategy_file_path = context->root_dir + "/" + context->parameter->strategy_file_name;
  // 校验策略文件是否存在
  if (!std::filesystem::is_regular_file(this->strategy_file_path)) {
    const std::string msg = "策略文件不存在，路径为: " + this->strategy_file_path;
    this->logger->error(msg);
    throw std::runtime_error(msg);
  }
  // 为lua虚拟机提供基本库
  this->lua.open_libraries(sol::lib::base, sol::lib::string, sol::lib::table, sol::lib::math);
  // 注册车次池类型, 池的生命周期由脚本侧变量持有; 构造入口统一走 load_pool 工厂
  this->lua.new_usertype<LoadPool>("LoadPool", sol::no_constructor, "size", &LoadPool::size);
  // 注册-公共方法
  this->register_common_func(workspace);
  // 注册-构造启发式方法
  this->register_construct_heuristic_func(workspace);
  // 注册-构造alns
  this->register_alns_func(workspace);
  // 注册-邻域搜索
  this->register_local_search_func(workspace);
  // 注册-车次消除方法
  this->register_route_elimination_func(workspace);
  // 注册-集合划分
  this->register_spp_func(workspace);
  // 加载脚本
  this->load_script();
}

void StrategyManager::exec_script() {
  const sol::protected_function solve = this->lua["solve"];
  const sol::protected_function_result call_result = solve();
  if (!call_result.valid()) {
    const sol::error err = call_result;
    this->logger->error("策略脚本 {} 运行失败: {}", this->strategy_file_path, err.what());
    throw std::runtime_error(err.what());
  }
}
