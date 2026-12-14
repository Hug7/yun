/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <functional>
#include <vector>

#include "pdm_context.h"
#include "pdm_order.h"
#include "pdm_parameter.h"

/**
 * @brief 构造problem层订单
 * @details 根据cargo order构造订单，使用合并手段减少问题规模。合并规则：
 * 1. cargo order的提货站点和卸货站点必须相同，不同站点的cargo order不会进入同一个order；
 * 2. 同一个提卸站点桶内，`label value`索引集合相同的cargo order先按顺序合并成基础分组，合并后必须
 * 能被某辆车配送；没有标签值的cargo order同样按顺序合并；
 * 3.
 * 基础分组依次流过`label_value_group`的每个标签分组：命中该标签分组（索引集合是其子集）的基础分组
 * 在桶内按顺序拼装，拼出至少两个基础分组时合并成一个order；只拼成自己的基础分组留在池子里流向下一轮；
 * 4.
 * 全部标签分组处理完后，剩下的基础分组不再做标签过滤，再拼装一轮，仍然单着的基础分组各自成order。
 * @param context solver上下文
 * @return 订单集合，所有权交给调用方（如 Workspace），由调用方负责释放
 */
[[nodiscard]] std::vector<Order::UPtr> build_orders(const SolverContext* context);

/**
 * @brief 按`label value`对同一个提卸站点桶内的cargo order分组
 * @details 分组分三步：先按`label value`索引集合分桶并在桶内按顺序贪心合并出可配送的基础分组；
 * 再按`label_value_group`的列表顺序逐轮拼装命中的基础分组；最后一轮不再做标签过滤，把剩下的
 * 基础分组再拼一遍。每轮拼装只产出并入了至少两个基础分组的order，只拼成自己的基础分组留在池子里
 * 流向下一轮。结果顺序固定：各轮拼出的order按轮次和起点顺序、最后剩余的单组按池中顺序。
 * @param cargo_orders 同一个提卸站点桶内的cargo order
 * @param rule 分组规则；`rule->label`为空表示不按`label value`分组，整个桶按顺序贪心合并
 * @param is_deliverable 判定一组cargo order能否被某辆车配送
 * @return 分组结果，每组对应一个order；组数由贪心拼装得到，不保证最少
 */
[[nodiscard]] std::vector<std::vector<CargoOrder*>> group_cargo_orders_by_label(
    const std::vector<CargoOrder*>& cargo_orders, const CargoOrderGroupRule* rule,
    const std::function<bool(const std::vector<CargoOrder*>&)>& is_deliverable);

/**
 * @brief 把一组cargo order按顺序装填成若干组可配送的cargo order
 * @details 逐单加入当前组，加入后不可配送就回退该单、封存当前组、另起一组；单条cargo order自身
 * 不可配送时无法再分，保留为单独一组。组数由贪心得到，不保证最少。
 * @param cargo_orders 待装填的cargo order
 * @param is_deliverable 判定一组cargo order能否被某辆车配送
 * @return 装填结果，保持输入顺序，每个非单条分组都满足`is_deliverable`
 */
[[nodiscard]] std::vector<std::vector<CargoOrder*>> pack_cargo_orders_into_deliverable_groups(
    const std::vector<CargoOrder*>& cargo_orders,
    const std::function<bool(const std::vector<CargoOrder*>&)>& is_deliverable);

/**
 * @brief 判断一组cargo order能否被任意一辆可用车辆配送
 * @details 用临时order承载这组cargo order，遍历未标记不可用的车辆建模求值，任一车辆可行即可配送。
 * 临时order在本函数内释放，其时间窗缓存落在函数局部的丢弃式写缓冲里。
 * @param cargo_orders 待判定的cargo order
 * @param context solver上下文
 */
[[nodiscard]] bool can_any_vehicle_deliver(const std::vector<CargoOrder*>& cargo_orders,
                                           const SolverContext* context);
