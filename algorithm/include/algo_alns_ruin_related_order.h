/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

#include "c_random_utils.h"

class Order;
class OrderRelationshipGraph;

/**
 * @brief 订单对之间的原始相近度分量
 * @details first 为空间距离(不可拼车时为无穷大), second 为时间距离; 两者都是越小越相近
 */
using ShawOrderDistanceFunc = std::function<std::pair<double, double>(const Order*, const Order*)>;

/**
 * @brief 把一组原始值做 min-max 归一化到 `[0, 1]`
 * @details 非有限值(如不可拼车的无穷大)归一化为 `1.0`; 有限值全部相等时归一化为 `0.0`; 没有有限值
 * 时全部为 `1.0`
 * @param values 原始值
 * @return 与 `values` 等长的归一化结果
 */
std::vector<double> min_max_normalize(const std::vector<double>& values);

/**
 * @brief 用订单关系图构造订单对的相近度函数
 * @details 空间距离取关系图的提货+卸货距离, 查不到记录视为无穷大; 时间距离取提货与卸货时间窗
 * 最近间隙之和。关系图为空时空间项恒为 0。
 * @param graph 订单关系图, 可为空
 * @return (a, b) -> (空间距离, 时间距离)
 */
ShawOrderDistanceFunc make_shaw_order_distance_func(const OrderRelationshipGraph* graph);

/**
 * @brief 按 Shaw 相近度从种子与锚点订单出发扩展挑选订单
 * @details 种子订单原样进入结果; 之后每轮把候选订单到「已选集合 + 锚点订单」的空间、时间最小距离
 * 分别在候选池内做 min-max 归一化, 按权重线性组合后升序排序, 再按
 * `pos = floor(|pool| * y^p)`, `y~U(0,1)` 取位; 重复直到选满 `count` 或候选耗尽。空间/时间权重为
 * 0 时对应项不参与排序。
 * @param candidate_orders 候选订单, 其下标即结果中的局部下标
 * @param seed_indices 初始已选候选订单的下标, 元素需互不相同且落在 `[0, candidate_orders.size())`
 * 内
 * @param anchor_orders 只参与最小距离初始化的订单, 不会被选入结果, 可为空; 与 `seed_indices` 均为
 * 空时不选
 * @param order_distance (a, b) -> (空间距离, 时间距离)
 * @param count 期望选中的订单总数(含种子); 超过候选数时截断, 少于种子数时仍保留全部种子
 * @param spatial_weight 空间项权重, 需 `>= 0`
 * @param time_weight 时间项权重, 需 `>= 0`, 且与空间权重不可同时为 0
 * @param noise_exponent 贪心指数 p, 需 `>= 1`; 越大越集中在最相近的订单上
 * @param random 随机源
 * @return 被选中候选订单的局部下标, 种子按入参顺序在前
 */
std::vector<int> select_related_removal_order_indices(
    const std::vector<const Order*>& candidate_orders, const std::vector<int>& seed_indices,
    const std::vector<const Order*>& anchor_orders, const ShawOrderDistanceFunc& order_distance,
    int count, double spatial_weight, double time_weight, double noise_exponent,
    RandomUtils& random);
