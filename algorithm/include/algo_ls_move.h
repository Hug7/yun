/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <variant>

/**
 * @brief 邻域搜索中的一个块：某车次单元序列上的一段连续区间
 * @details 单元语义由 LsMoveAdapter 定义（单元 = 车次链上的一个停靠节点，
 *          一个节点可挂多个同站点订单的 activity）；块内单元必须同侧（全 pick 或全 drop），
 *          unit_count >= 1。
 */
struct LsBlock {
  int load_ind{-1};
  int first_unit{0};
  int unit_count{0};
};

/**
 * @brief 把块搬到同车或另一车次的某个槽位
 * @details to_slot 是「插入后前面有多少个同侧单元」的槽位下标：
 *          跨车按目标车次当前序列计，同车按移除源块后的剩余序列计。
 */
struct LsRelocateMove {
  LsBlock block;
  int to_load{-1};
  int to_slot{0};
};

/**
 * @brief 交换两个块（各自占据对方的原位置），可同车可跨车；两块必须同侧且互不重叠
 */
struct LsExchangeMove {
  LsBlock first;
  LsBlock second;
};

/**
 * @brief 原地反转一个块（2-opt），仅同车；块占据的位置不变，块内节点顺序反转
 */
struct LsReverseMove {
  LsBlock block;
};

/**
 * @brief 邻域搜索的统一 move 描述
 * @details 只含索引，不含 Load 或 Node 指针；算子只负责生成，引擎负责落到副本上。
 */
using LsMove = std::variant<LsRelocateMove, LsExchangeMove, LsReverseMove>;
