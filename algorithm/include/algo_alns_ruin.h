/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <magic_enum/magic_enum.hpp>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "algo_alns_ruin_shaw_removal.h"
#include "c_constant.h"
#include "c_random_utils.h"
#include "pdm_context.h"
#include "pdm_solution.h"

class Activity;
class OrderRelationshipGraph;

/**
 * @brief alns ruin算子编码
 */
enum class AlnsRuinOperatorCode {
  kRuinRandomRemovalLoad,
  kRuinRandomRemovalOrder,
  kRuinWorstRemovalOrder,
  kRuinRandomSegmentRemoval,
};

namespace magic_enum::customize {
template <>
constexpr customize_t enum_name<AlnsRuinOperatorCode>(AlnsRuinOperatorCode value) noexcept {
  switch (value) {
    case AlnsRuinOperatorCode::kRuinRandomRemovalLoad:
      return "RuinRandomRemovalLoad";
    case AlnsRuinOperatorCode::kRuinRandomRemovalOrder:
      return "RuinRandomRemovalOrder";
    case AlnsRuinOperatorCode::kRuinWorstRemovalOrder:
      return "RuinWorstRemovalOrder";
    case AlnsRuinOperatorCode::kRuinRandomSegmentRemoval:
      return "RuinRandomSegmentRemoval";
  }
  return invalid_tag;
}
}  // namespace magic_enum::customize

class AlnsRuinLoadActivity {
 public:
  using UPtr = std::unique_ptr<AlnsRuinLoadActivity>;
  /**
   * @brief load索引
   */
  const int load_ind;
  /**
   * @brief activity 列表
   * @details activity数量是偶数，因为是 order 的提卸动作
   */
  std::vector<Activity*> activities;

  explicit AlnsRuinLoadActivity(const int load_ind) : load_ind(load_ind), activities() {};
};

/**
 * @brief alns ruin算子父类
 */
class AlnsRuinOperator {
 public:
  using UPtr = std::unique_ptr<AlnsRuinOperator>;
  using VecUPtr = std::vector<UPtr>;
  /**
   * @brief ruin算子编码
   */
  const std::string code;
  /**
   * @brief solver上下文
   */
  const SolverContext* context;

  explicit AlnsRuinOperator(AlnsRuinOperatorCode operator_code, const SolverContext* _context,
                            const AlnsRuinShawRemovalParam& _shaw,
                            const OrderRelationshipGraph* _order_relationship_graph = nullptr,
                            int random_seed = RandomParameter::kDefaultRandomSeed);

  virtual ~AlnsRuinOperator() = default;

  virtual std::unordered_map<int, AlnsRuinLoadActivity::UPtr> execute(Solution* sol) = 0;

  /**
   * @brief 格式化算子参数, 用于求解前打印
   * @return 形如 `a=1, b=2` 的参数文本; 无参数时返回空串
   */
  [[nodiscard]] virtual std::string format_parameters() const = 0;

  void call(Solution* sol);

 protected:
  /**
   * @brief 订单关系图, 可为空
   * @details 为空时 Shaw 补选的空间项按 0 处理
   */
  const OrderRelationshipGraph* order_relationship_graph;
  /**
   * @brief Shaw removal 参数
   */
  const AlnsRuinShawRemovalParam shaw;
  /**
   * @brief 随机数
   */
  RandomUtils::UPtr random;

  /**
   * @brief 以种子订单为起点, 用 Shaw 相近度补选订单并归并进移除结果
   * @details `result` 中已有种子订单的移除动作, 本函数只追加补选出的非种子订单;
   * 未启用 Shaw 补选时直接返回
   * @param pick_activities 解中全部已分配订单的 (load 下标, 提货 activity)
   * @param seed_picks 充当种子的提货 activity, 必须都出现在 `pick_activities` 中
   * @param anchor_orders 未指派订单, 只参与相近度计算, 不会被移除
   * @param result 移除结果, 按 load 归并
   */
  void append_shaw_removal(const std::vector<std::pair<int, Activity*>>& pick_activities,
                           const std::vector<Activity*>& seed_picks,
                           const std::vector<const Order*>& anchor_orders,
                           std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) const;

  /**
   * @brief 同 `append_shaw_removal`, 自行从解中收集 `pick_activities` 与未指派订单
   * @details 未启用 Shaw 补选时不收集
   * @param sol 当前解, 不能为空
   * @param seed_picks 充当种子的提货 activity
   * @param result 移除结果, 按 load 归并
   */
  void append_shaw_removal(const Solution* sol, const std::vector<Activity*>& seed_picks,
                           std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result) const;
};
