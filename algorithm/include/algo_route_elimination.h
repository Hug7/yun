/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

/**
初版设计借鉴 Lim & Zhang [1] 与 Nagata & Bräysy [2] 的 Ejection Pool + Guided Local Search（GLS）
做 VRPTW 车次最小化：
DeleteRoute 把整条车次的客户弹入一个 LIFO ejection pool，再用 insert-eject（弹出 0~3 个客户）
把客户塞回其它车次，每Iteration重置惩罚 `p[v]`，局部评分
`score = α·|S| + β·Σp[v] + γ·TWviolation`；"简化版"只弹出 1 个客户。

- [1] Lim A, Zhang X. A two-stage heuristic with ejection pools and generalized ejection chains for
  the vehicle routing problem with time windows[J]. INFORMS Journal on Computing, 2007, 19(3):
  443-457. DOI: [10.1287/ijoc.1060.0186](https://doi.org/10.1287/ijoc.1060.0186).
- [2] Nagata Y, Bräysy O. A powerful route minimization heuristic for the vehicle routing problem
  with time windows[J]. Operations Research Letters, 2009, 37(5): 333-338.
  DOI: [10.1016/j.orl.2009.04.006](https://doi.org/10.1016/j.orl.2009.04.006).
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class Load;
class LoadEditor;
class Order;
class Problem;
class Solution;
class VehicleResource;
class Workspace;

/**
 * @brief 车次消除参数
 */
struct RouteEliminationParam {
  /** @brief 单次插入尝试内最多累计抽出的客户数(1~3) */
  int max_eject_per_insert{3};
  /** @brief 束搜索每层保留的候选状态数 */
  int beam_width{12};
  /** @brief 束评分中弹出客户数的权重; 与 gls_beta 一起构成 GLS 评分 */
  double gls_alpha{1.0};
  /** @brief 束评分中被弹出客户惩罚和的权重; 0 表示关闭 GLS 惩罚项 */
  double gls_beta{1.0};
  /** @brief 最多尝试删除的车次数; 0 表示不限制 */
  int max_delete_routes{0};
  /** @brief 独立随机化搜索次数; 1 表示现有的确定性单趟行为 */
  int starts{1};
  /** @brief 池订单插回失败后放回池底重试的次数上限; 0 表示不重试 */
  int max_pool_retries{2};
  /** @brief 目标值比较的绝对阈值 */
  double eps{1e-9};
};

/**
 * @brief 车次消除报告
 */
struct RouteEliminationReport {
  bool improved{false};
  /** @brief 成功的 DeleteRoute 轮数 */
  int rounds{0};
  /** @brief 已删除的车次数(初始车次数 - 返回解车次数) */
  int deleted_routes{0};
  std::size_t initial_unassigned{0};
  std::size_t final_unassigned{0};
  std::size_t initial_loads{0};
  std::size_t final_loads{0};
  double initial_cost{0.0};
  double final_cost{0.0};
  std::int64_t elapsed_ms{0};

  [[nodiscard]] std::string format() const;
};

/**
 * @brief 解的字典序排序键
 * @details 未指派 Order 单元数 -> 车次数 -> Problem::total_obj_val
 */
struct SolutionKey {
  std::size_t unassigned{0};
  std::size_t loads{0};
  double cost{0.0};
};

[[nodiscard]] SolutionKey make_solution_key(const Solution& sol, const Problem& problem);

/**
 * @brief 严格字典序比较: lhs 仅在某一项严格更优时才算更优, 目标值差异需超过 eps
 */
[[nodiscard]] bool solution_key_less(const SolutionKey& lhs, const SolutionKey& rhs, double eps);

/**
 * @brief DSL 步骤入口: 读取 workspace 当前解, 搜索, 严格改进时 move_solution 写回
 */
RouteEliminationReport run_route_elimination(Workspace* workspace,
                                             const RouteEliminationParam& param);

/**
 * @brief 搜索内核: 不依赖 Workspace, 输入解只读, 返回深拷贝
 */
std::unique_ptr<Solution> eliminate_routes(const Problem* problem, const LoadEditor* load_editor,
                                           const Solution* input,
                                           const RouteEliminationParam& param,
                                           RouteEliminationReport* report = nullptr);

/**
 * @brief 车次消除内部原语(暴露给算法层单测, 不属于 DSL 接口)
 */
namespace route_elimination_detail {

/**
 * @brief 在 target_load 的深拷贝上累计抽出至多 param.max_eject_per_insert 个客户后插入 order
 * @note target_load 只有 1 个订单且 plain 插入不可行时不会抽空它(空 load 不能插入), 直接返回
 * nullptr
 * @param penalty 非空时参与 GLS 评分: 弹出客户数 × gls_alpha + 被弹出客户惩罚和 × gls_beta
 * @param ejected 非空时写入被抽出的客户(按抽出顺序)
 * @return 插入成功的新 load(调用方 delete); 预算内无可行方案时返回 nullptr
 */
[[nodiscard]] Load* try_insert_with_eject(const Problem* problem, const LoadEditor* load_editor,
                                          const Load* target_load, const Order* order,
                                          const VehicleResource& vehicle_resource,
                                          const RouteEliminationParam& param,
                                          const std::unordered_map<const Order*, int>* penalty,
                                          std::vector<const Order*>* ejected);

}  // namespace route_elimination_detail
