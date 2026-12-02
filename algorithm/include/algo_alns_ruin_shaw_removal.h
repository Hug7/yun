/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "algo_alns_ruin.h"

class Activity;
class OrderRelationshipGraph;
class RandomUtils;
class Solution;

/**
 * @brief ruin 算子 Shaw 补选的参数
 * @details 关闭时(`max_rate == 0`)不参与移除, 也不消耗随机数
 */
struct AlnsRuinShawRemovalParam {
  /**
   * @brief Shaw 补选订单数的最小比例
   */
  double min_rate{0.0};
  /**
   * @brief Shaw 补选订单数的最大比例
   */
  double max_rate{0.0};
  /**
   * @brief Shaw 补选的贪心指数 p
   * @details 1 表示均匀随机, 越大越集中在与已选集合最相近的订单上
   */
  double noise_exponent{3.0};
  /**
   * @brief Shaw 补选的空间项权重
   */
  double spatial_weight{0.5};
  /**
   * @brief Shaw 补选的时间项权重
   */
  double time_weight{0.5};

  /**
   * @brief 是否启用 Shaw 补选
   */
  [[nodiscard]] bool enabled() const;

  /**
   * @brief 校验参数
   * @param operator_code 算子 code, 用于异常消息前缀
   * @throws std::invalid_argument 参数越界或组合非法
   */
  void validate(const std::string& operator_code) const;

  /**
   * @brief 格式化参数
   */
  [[nodiscard]] std::string format_parameters() const;
};

/**
 * @brief 收集解中全部已分配订单的 (load 下标, 提货 activity)
 */
std::vector<std::pair<int, Activity*>> collect_pick_activities(const Solution* sol);

/**
 * @brief 在 `pick_activities` 中定位给定提货 activity 的下标
 * @details 返回值按 `pick_activities` 的顺序排列
 */
std::vector<int> find_pick_indices(const std::vector<std::pair<int, Activity*>>& pick_activities,
                                   const std::vector<Activity*>& picks);

/**
 * @brief 从种子订单出发, 用 Shaw 相近度补选订单并归并进移除结果
 * @details `result` 中已有种子订单的移除动作, 本函数只追加补选出的非种子订单;
 * 未启用 Shaw 补选时直接返回
 * @param pick_activities 解中全部已分配订单的 (load 下标, 提货 activity)
 * @param seed_indices 种子订单在 `pick_activities` 中的下标
 * @param shaw Shaw 补选参数
 * @param graph 订单关系图, 可为空
 * @param random 随机源
 * @param result 移除结果, 按 load 归并
 */
void append_shaw_removal(const std::vector<std::pair<int, Activity*>>& pick_activities,
                         const std::vector<int>& seed_indices, const AlnsRuinShawRemovalParam& shaw,
                         const OrderRelationshipGraph* graph, RandomUtils& random,
                         std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result);

/**
 * @brief 从种子订单出发, 用 Shaw 相近度补选要移除的订单
 * @details 种子订单原样保留, 其余订单按 `order_of_pick` 的空间/时间相近度补选到
 * `种子数 + shaw_order_count` 为止
 * @param pick_activities 解中全部已分配订单的 (load 下标, 提货 activity)
 * @param seed_indices 算子自身已选订单在 `pick_activities` 中的下标
 * @param shaw_order_count Shaw 需要补选的订单数, `<= 0` 时只返回种子订单
 * @param graph 订单关系图, 可为空
 * @param spatial_weight 空间项权重, 需 `>= 0`
 * @param time_weight 时间项权重, 需 `>= 0`
 * @param noise_exponent 贪心指数 p, 需 `>= 1`
 * @param random 随机源
 * @return 选中订单在 `pick_activities` 中的下标, 种子订单在前
 */
std::vector<int> select_shaw_removal_indices(
    const std::vector<std::pair<int, Activity*>>& pick_activities,
    const std::vector<int>& seed_indices, int shaw_order_count, const OrderRelationshipGraph* graph,
    double spatial_weight, double time_weight, double noise_exponent, RandomUtils& random);
