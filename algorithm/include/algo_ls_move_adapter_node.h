/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <optional>
#include <vector>

#include "algo_ls_move_adapter.h"
#include "algo_ls_node_block.h"
#include "c_constant.h"
#include "pdm_load.h"

class Load;
class Solution;
class PickDropPattern;

/**
 * @brief 以 node 为可移动单元的 LsMoveAdapter，四种 pick/drop 模式共用
 * @details 单元与槽位的定义见 LsMoveAdapter；本类只负责模式相关的部分：
 *          - 单元划分: SPMD 只有 drop 节点, MPSD 只有 pick 节点, MPMD / PDP 两侧都可；
 *          - 跨车落点: 块内订单的对侧 activity 一起迁到目标车,
 *            优先并入目标上同站点的对侧节点, 没有则 drop 放到链尾、pick 放到链首；
 *            SPMD / MPSD 下目标车次只有唯一的对侧节点, 且要求与源车次同站点；
 *          - 合法性: 结构预检与 PDP 的 pick 先于 drop 约束。
 *          preview 与 apply 使用同一套落点规则, 前者只算站点序列, 后者改链。
 *          链上的指针操作全部委托给 LsNodeBlock。
 */
class NodeMoveAdapter : public LsMoveAdapter {
 public:
  NodeMoveAdapter(const PickDropPattern* pattern, PickDropPatternType type);

  [[nodiscard]] int movable_unit_count(const Solution& sol, int load_ind) const override;

  [[nodiscard]] std::vector<std::vector<int>> load_unit_orders(const Solution& sol,
                                                               int load_ind) const override;

  [[nodiscard]] std::vector<int> candidate_target_loads(const Solution& sol,
                                                        const LsBlock& moved) const override;

  [[nodiscard]] int pick_unit_count(const Solution& sol, int load_ind) const override;

  [[nodiscard]] std::vector<int> target_slots(const Solution& sol, const LsBlock& moved,
                                              int to_load) const override;

  [[nodiscard]] Load::UPtr copy_load(const Load& load) const override;

  [[nodiscard]] bool is_legal(const Solution& sol, const LsMove& move) const override;

  [[nodiscard]] std::optional<LsMovePreview> preview(const Solution& sol,
                                                     const LsMove& move) const override;

  bool apply(Load* from, Load* to, const LsMove& move) const override;

  void canonicalize(Load* load) const override;

 private:
  /** @brief 块的节点视图: 所在侧、侧内起点、节点列表 */
  struct BlockRef {
    ActivityType side{ActivityType::kDrop};
    int first{0};
    int count{0};
    std::vector<Node*> nodes;
  };

  // ---- 单元与槽位 ----
  [[nodiscard]] BlockRef block_ref(const Load& load, const LsBlock& block) const;
  [[nodiscard]] bool target_allowed(const Load& from, const Load& to) const;
  /** @brief 同车 PDP 搬块后, 块内订单的另一侧节点是否仍在合法一侧 */
  [[nodiscard]] bool slot_legal_intra(const Load& load, const BlockRef& ref, int slot) const;
  /** @brief 2-opt 反转区间是否不含完整订单对(MPMD 还要求区间不跨两侧区块) */
  [[nodiscard]] bool reverse_span_legal(const Load& load, const BlockRef& ref) const;

  // ---- 对侧 activity 的落点 ----
  /** @brief 对侧 activity 的落点规则 */
  [[nodiscard]] std::vector<LsNodeBlock::CounterpartPlacement> counterpart_placements(
      const Node::UPtr& first_node, ActivityType side,
      const std::vector<Activity::UPtr>& activities, int block_first_pos, int block_last_pos) const;
  /** @brief 目标车次上可并入对侧 activity 的同站点节点；没有则返回 nullptr */
  [[nodiscard]] Node* find_merge_node(const Node::UPtr& first_node, ActivityType side,
                                      const Location* loc, int block_first_pos,
                                      int block_last_pos) const;
  /** @brief 把随块迁入的对侧 activity 放进目标车次(并入同站点节点或新建) */
  bool place_moved_counterparts(Load* target, const std::vector<Node*>& block,
                                ActivityType moved_side,
                                std::vector<Activity::UPtr>& activities) const;

  // ---- 结构预检 ----
  [[nodiscard]] bool relocate_legal(const Solution& sol, const LsRelocateMove& move) const;
  [[nodiscard]] bool exchange_legal(const Solution& sol, const LsExchangeMove& move) const;
  [[nodiscard]] bool reverse_legal(const Solution& sol, const LsReverseMove& move) const;

  // ---- 候选预览 ----
  [[nodiscard]] std::optional<LsMovePreview> relocate_preview(const Solution& sol,
                                                              const LsRelocateMove& move) const;
  [[nodiscard]] std::optional<LsMovePreview> relocate_preview_intra(const Load& load, int load_ind,
                                                                    const BlockRef& ref,
                                                                    int to_slot) const;
  [[nodiscard]] std::optional<LsMovePreview> relocate_preview_cross(const Load& from, int from_ind,
                                                                    const Load& to, int to_ind,
                                                                    const BlockRef& ref,
                                                                    int to_slot) const;
  [[nodiscard]] std::optional<LsMovePreview> exchange_preview(const Solution& sol,
                                                              const LsExchangeMove& move) const;
  [[nodiscard]] std::optional<LsMovePreview> exchange_preview_intra(const Load& load, int load_ind,
                                                                    const BlockRef& first,
                                                                    const BlockRef& second) const;
  [[nodiscard]] std::optional<LsMovePreview> exchange_preview_cross(
      const Load& first_load, int first_ind, const Load& second_load, int second_ind,
      const BlockRef& first, const BlockRef& second) const;
  [[nodiscard]] std::optional<LsMovePreview> reverse_preview(const Solution& sol,
                                                             const LsReverseMove& move) const;

  // ---- 结构编辑 ----
  bool relocate_apply(Load* from, Load* to, const LsRelocateMove& move) const;
  bool relocate_apply_cross(Load* from, Load* to, const BlockRef& ref, int to_slot) const;
  bool exchange_apply(Load* from, Load* to, const LsExchangeMove& move) const;
  bool exchange_apply_cross(Load* from, Load* to, const BlockRef& first,
                            const BlockRef& second) const;
  bool reverse_apply(Load* from, Load* to, const LsReverseMove& move) const;

  const PickDropPattern* pattern_{nullptr};
  PickDropPatternType type_{PickDropPatternType::kSpmd};
};
