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
using ShawOrderDistanceFunc = std::function<std::pair<double, double>(int, int)>;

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
 * @param order_of_pick 局部下标 -> 订单, 下标范围需覆盖调用方使用的所有订单; 返回值引用该容器,
 * 调用方需保证它在函数对象存活期间存在
 * @return (i, j) -> (空间距离, 时间距离), i/j 为 `order_of_pick` 的局部下标
 */
ShawOrderDistanceFunc make_shaw_order_distance_func(const OrderRelationshipGraph* graph,
                                                    const std::vector<const Order*>& order_of_pick);

/**
 * @brief 按 Shaw 相近度从一组初始订单出发扩展挑选订单
 * @details 初始订单原样进入结果; 之后每轮把候选订单到「已选集合」的空间、时间最小距离分别在候选池内
 * 做 min-max 归一化, 按权重线性组合后升序排序, 再按 `pos = floor(|pool| * y^p)`, `y~U(0,1)` 取位;
 * 重复直到选满 `count` 或候选耗尽。空间/时间权重为 0 时对应项不参与排序。
 * @param order_count 候选订单数
 * @param order_distance (i, j) -> (空间距离, 时间距离), i/j 为 `[0, order_count)` 的局部下标
 * @param seed_indices 初始已选订单的局部下标, 元素需互不相同且落在 `[0, order_count)` 内
 * @param count 期望选中的订单总数(含初始订单); 超过候选数时截断, 少于初始订单数时仍保留全部初始订单
 * @param spatial_weight 空间项权重, 需 `>= 0`
 * @param time_weight 时间项权重, 需 `>= 0`, 且与空间权重不可同时为 0
 * @param noise_exponent 贪心指数 p, 需 `>= 1`; 越大越集中在最相近的订单上
 * @param random 随机源
 * @return 被选中订单的局部下标, 初始订单按入参顺序在前
 */
std::vector<int> select_related_removal_order_indices(int order_count,
                                                      const ShawOrderDistanceFunc& order_distance,
                                                      const std::vector<int>& seed_indices,
                                                      int count, double spatial_weight,
                                                      double time_weight, double noise_exponent,
                                                      RandomUtils& random);
