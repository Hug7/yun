/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <vector>

#include "algo_ls_move.h"
#include "c_constant.h"
#include "pdm_activity.h"
#include "pdm_node.h"

/**
 * @brief 节点块编辑原语：只操作 Node / Activity 链，不认识 pick/drop 模式
 * @details 「侧」指 pick 或 drop。块是某一侧按链序编号的 [first_unit, first_unit + unit_count)
 *          个节点；交错链上块内节点之间可能夹着另一侧的节点。
 *          槽位 s 表示插入后前面有 s 个同侧节点。锚点取剩余序列中第 s 个同侧节点的前一个
 *          节点，s 等于剩余同侧节点数时取最后一个同侧节点，剩余序列没有同侧节点时取 START 哨兵。
 *          除 place_counterparts 会新建节点外，所有函数只改链表指针与 activity 归属。
 */
namespace LsNodeBlock {

/** @brief 链上属于 side 的真实节点，按链序 */
[[nodiscard]] std::vector<Node*> collect_side_nodes(const Node::UPtr& first_node,
                                                    ActivityType side);

/** @brief 块范围是否落在 side_nodes 内且 unit_count >= 1 */
[[nodiscard]] bool valid_block(const std::vector<Node*>& side_nodes, int first_unit,
                               int unit_count);

/** @brief 块对应的节点列表，与 side_nodes 同序 */
[[nodiscard]] std::vector<Node*> block_nodes(const std::vector<Node*>& side_nodes, int first_unit,
                                             int unit_count);

/**
 * @brief 槽位锚点，exclude 中的节点视为已移除
 * @return 插入位置在返回节点之后；返回 first_node 本身表示插在 START 之后
 */
[[nodiscard]] Node* slot_anchor(const Node::UPtr& first_node, ActivityType side, int slot,
                                const std::vector<Node*>& exclude);

/** @brief 同车把块搬到 to_slot（按移除块后的序列计） */
bool relocate_intra(const Node::UPtr& first_node, ActivityType side, int first_unit, int unit_count,
                    int to_slot);

/** @brief 同车交换两个不相交块：各自插到对方原位置，中间节点保持相对顺序 */
bool exchange_intra(const Node::UPtr& first_node, ActivityType side, int first_a, int count_a,
                    int first_b, int count_b);

/** @brief 原地反转块内节点顺序，块所占位置不变 */
bool reverse_intra(const Node::UPtr& first_node, ActivityType side, int first_unit, int unit_count);

/** @brief 摘下块内全部订单的对侧 activity，所有权交给调用方，按块内 activity 顺序 */
[[nodiscard]] std::vector<Activity::UPtr> detach_counterparts(const std::vector<Node*>& block);

/** @brief 摘下块并串成一条独立链返回 */
[[nodiscard]] Node::UPtr take_block(const std::vector<Node*>& block);

/** @brief 把一条独立链接到 anchor 之后；anchor 为空时接到 START 之后 */
void attach_block(const Node::UPtr& first_node, Node* anchor, Node::UPtr chain);

/** @brief 对侧 activity 的落点：并入 merge_node，或在 anchor 之后新建节点 */
struct CounterpartPlacement {
  const Location* loc{nullptr};
  Node* merge_node{nullptr};
  Node* anchor{nullptr};
};

/**
 * @brief 把对侧 activity 放入链中
 * @details 按 activity 所属订单的对侧站点归组，每组按 placements 中同站点的条目落位；
 *          同一 anchor 后新建多个节点时按组的首现顺序依次相接。
 * @return 存在没有对应 placement 的站点时返回 false，此时链可能已被部分修改
 */
bool place_counterparts(const Node::UPtr& first_node, ActivityType side,
                        std::vector<Activity::UPtr> activities,
                        const std::vector<CounterpartPlacement>& placements);

/** @brief 合并相邻同类型同站点节点，摘除空节点 */
void canonicalize(const Node::UPtr& first_node);

/** @brief 摘除链上的空节点，不合并相邻节点 */
void remove_empty_nodes(const Node::UPtr& first_node);

}  // namespace LsNodeBlock
