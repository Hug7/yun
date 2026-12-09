/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "algo_alns_ruin.h"

class Activity;
class RandomUtils;
class Solution;

/**
 * @brief 校验 ruin 算子的移除比例参数
 * @param operator_code 算子 code, 用于异常消息前缀
 * @param min_rate 移除数量比例的下限
 * @param max_rate 移除数量比例的上限
 * @throws std::invalid_argument 任一分量越界, 或 `min_rate > max_rate`
 */
void validate_ruin_rate(const std::string& operator_code, double min_rate, double max_rate);

/**
 * @brief 格式化 ruin 算子的随机种子与移除比例字段
 * @return 形如 `seed=7, min_rate=0.1, max_rate=0.4`
 */
[[nodiscard]] std::string format_ruin_rate(int seed, double min_rate, double max_rate);

/**
 * @brief 按比例区间抽取本次要移除的订单数或 load 数
 * @param count 可移除的订单总数或 load 总数, 调用方需保证 `>= 1`
 * @param min_rate 移除数量比例的下限
 * @param max_rate 移除数量比例的上限
 * @param random 随机源
 * @return 抽取结果, 至少为 1
 */
int sample_ruin_count(int count, double min_rate, double max_rate, RandomUtils& random);

/**
 * @brief 在 `[0, size)` 上按 `y^p` 抽取一个位置
 * @details `y` 取自 `U(0, 1)`; `p` 越大越偏向下标 0，y^p 越接近 0 越偏向收益最高者:
 * p 越大越贪心, p = 1 时等价均匀随机
 * @param size 候选池大小, 调用方需保证 `>= 1`
 * @param noise_exponent 贪心指数 p >= 1
 * @param random 随机源
 */
std::size_t random_rank_position(std::size_t size, double noise_exponent, RandomUtils& random);

/**
 * @brief 收集解中全部已分配订单的 (load 下标, 提货 activity)
 * @param sol 当前解
 */
[[nodiscard]] std::vector<std::pair<int, Activity*>> collect_pick_activities(const Solution* sol);

/**
 * @brief 取或创建某个 load 的移除容器
 * @param result 移除结果, 按 load 归并
 * @param load_ind load 索引
 * @return 该 load 的移除容器, 不存在时先创建再返回
 */
AlnsRuinLoadActivity& ensure_ruin_load_activities(
    std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result, int load_ind);

/**
 * @brief 把订单的提货与卸货动作一起追加到移除结果
 * @param result 移除结果, 按 load 归并
 * @param load_ind 订单所属 load 索引
 * @param pick 订单的提货 activity
 */
void append_ruin_order(std::unordered_map<int, AlnsRuinLoadActivity::UPtr>& result, int load_ind,
                       Activity* pick);
