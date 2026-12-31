/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "algo_ls_move.h"
#include "pdm_load.h"

class Load;
class Problem;
class Solution;

/**
 * @brief 候选 move 的结构预览（只读，不改任何 Load）
 * @details 由适配器按与 apply 相同的落点规则推算，供引擎在深拷贝 Load 之前做两道筛选：
 *          - hash：move 生效后涉事车次的站点序列哈希；
 *            同一 pass 内哈希相同即视为同一候选，只评估一次；
 *          - delta_dist：涉事车次里程增量之和（新里程 - 旧里程），> 0 的候选被里程剪枝丢弃。
 */
struct LsMovePreview {
  /**
   * @brief move 生效后涉事车次整链站点序列的哈希
   * @details 同一 pass 内哈希相同表示候选落到同一组车次序列上；只用于去重，不参与正确性判定
   */
  std::uint64_t hash{0};
  /** @brief 涉事车次里程增量之和（新 START->节点->END 里程 - 旧里程） */
  std::int64_t delta_dist{0};
};

/**
 * @brief move 适配器：把 pattern 无关的 LsMove 下标翻译成具体 pick/drop 模式的节点链读写
 * @details 本地搜索的算子、剪枝与引擎只认「单元 / 槽位」下标，不认识节点与 activity，
 *          本接口把这套下标翻译成车次链上的读写，并提供候选的预检、预览与在副本上的编辑。
 *
 *          名词与约定：
 *          - 单元（unit）：车次链上的一个停靠节点，一个节点可挂多个同站点订单的 activity。
 *            哪些节点可动由模式决定：SPMD 只有 drop 节点，MPSD 只有 pick 节点，
 *            MPMD / PDP 两侧都可动。
 *            双侧模式下的单元编号为「pick 节点按链序在前，drop 节点按链序在后」，
 *            下标从 0 开始，区间长度为 movable_unit_count()。
 *          - 块（block）：LsBlock{load_ind, first_unit, unit_count}，单元序列上的一段连续区间，
 *            只能由同一侧的节点组成（一次 move 只搬 pick 或只搬 drop）。
 *          - 槽位（slot）：整数 s 表示「插入后前面有 s 个同侧单元」。
 *            跨车时按目标车次当前序列计，同车时按移除源块之后的剩余序列计；
 *            取值 0..同侧单元数，同车时的上限还要减去块本身长度。
 *          - 对侧 activity：块内订单在另一侧的 activity（搬 pick 块时为 drop，反之亦然）。
 *            跨车搬块时它们随块迁到目标车次：优先并入目标上同站点的对侧节点，
 *            没有则 drop 加在链尾、pick 加在链首；SPMD / MPSD 下目标只有唯一的对侧节点，
 *            且要求与源车次同站点（candidate_target_loads 已过滤）。
 *
 *          契约：
 *          - 不改 Solution，不改订单指派与车型，不增删车次，也不允许把车次搬空。
 *          - apply / canonicalize 只改调用方传入的 Load 副本；不调 Problem::eval_load，
 *            不读写共享缓存，可行性（时间窗、容量、装卸策略等）由引擎在副本上重评。
 *          - 所有方法都在主线程调用；除 apply / canonicalize 外都只读。
 *
 *          调用关系：
 *          - 算子：movable_unit_count / candidate_target_loads / target_slots，只负责枚举候选；
 *          - KNN 剪枝：load_unit_orders / pick_unit_count，把单元映射成它承载的订单；
 *          - 引擎：is_legal -> preview -> copy_load -> apply -> canonicalize。
 */
class LsMoveAdapter {
 public:
  virtual ~LsMoveAdapter() = default;

  // ---- 单元视图 ----

  /**
   * @brief 该车次的可移动单元数；空 Load 或 load_ind 越界返回 0
   * @details 双侧都可动的模式下单元按「pick 在前、drop 在后」编号，见类注释
   */
  [[nodiscard]] virtual int movable_unit_count(const Solution& sol, int load_ind) const = 0;

  /**
   * @brief 该车次每个单元承载的订单下标，长度等于 movable_unit_count()
   * @details 第 i 个元素是第 i 个单元节点上各 activity 的订单下标（按 activity 链序）；
   *          供 KNN 剪枝判断相邻单元的订单之间是否存在近邻边
   */
  [[nodiscard]] virtual std::vector<std::vector<int>> load_unit_orders(const Solution& sol,
                                                                       int load_ind) const = 0;

  /**
   * @brief 单元序列中提货单元的个数（即提货单元所占的前缀长度）
   * @details 只有 drop 单元的模式（SPMD）返回 0；只有 pick 单元的模式（MPSD）返回单元总数。
   *          KNN 剪枝用它在单元下标与侧内下标之间换算
   */
  [[nodiscard]] virtual int pick_unit_count(const Solution& sol, int load_ind) const = 0;

  // ---- 目标与槽位 ----

  /**
   * @brief 给定块可以搬去的其他车次，按 load 下标升序，不含 moved.load_ind
   * @details 只做结构过滤：SPMD 要求目标与源车次同 PICK 站点，MPSD 要求同 DROP 站点，
   *          MPMD / PDP 不过滤。不检查「会不会把源车次搬空」，那是 is_legal 的事
   */
  [[nodiscard]] virtual std::vector<int> candidate_target_loads(const Solution& sol,
                                                                const LsBlock& moved) const = 0;

  /**
   * @brief 块插入目标车次 to_load 的全部合法槽位，升序
   * @details 槽位 s 表示插入后前面有 s 个同侧单元：跨车按目标当前序列计，
   *          同车（to_load == moved.load_ind）按移除源块后的剩余序列计。
   *          返回的 to_slot 与 preview / apply 使用同一坐标系。
   *          只过滤结构上不成立的位置（如 PDP 同车搬块后会破坏 pick 先于 drop 的槽位），
   *          不判断可行性
   */
  [[nodiscard]] virtual std::vector<int> target_slots(const Solution& sol, const LsBlock& moved,
                                                      int to_load) const = 0;

  // ---- 结构预检与预览 ----

  /**
   * @brief move 是否满足结构前提；引擎在深拷贝 Load 之前调用
   * @details 纯结构判断：块越界、同车挪回原位、跨车站点前提、把源车次搬空、
   *          PDP 同车搬块破坏 pick 先于 drop、2-opt 反转区间含完整订单对、
   *          exchange 两块重叠等。不判断可行性，只读不改 Solution
   */
  [[nodiscard]] virtual bool is_legal(const Solution& sol, const LsMove& move) const = 0;

  /**
   * @brief 推算 move 生效后的站点序列哈希与里程增量；不改任何 Load
   * @details 落点规则必须与 apply 完全一致；涉事车次当前不可行、或里程无法判定时
   *          返回 nullopt，引擎此时跳过去重与里程剪枝、直接进入后续检查
   */
  [[nodiscard]] virtual std::optional<LsMovePreview> preview(const Solution& sol,
                                                             const LsMove& move) const = 0;

  // ---- 结构编辑 ----

  /**
   * @brief 深拷贝一个 Load（保留其派生类型），返回值归调用方所有；拷贝失败返回 nullptr
   * @details 候选评估只在副本上 apply 与重评，不动原 Load
   */
  [[nodiscard]] virtual Load::UPtr copy_load(const Load& load) const = 0;

  /**
   * @brief 在副本上执行 move 的结构编辑
   * @param from 源车次副本
   * @param to   目标车次副本；from == to 表示同车 move
   * @return false 表示结构非法；此时副本可能已被部分修改，调用方必须直接丢弃
   * @pre move 已通过 is_legal，且 from / to 填的是该 move 的涉事车次副本
   */
  virtual bool apply(Load* from, Load* to, const LsMove& move) const = 0;

  /**
   * @brief 把 apply 之后的链恢复规范形：合并相邻同类型同站点节点，删除空节点
   * @details apply 之后必须调用；引擎随后检查每辆涉事车次仍非空，再全量重评
   */
  virtual void canonicalize(Load* load) const = 0;
};

/**
 * @brief 按 Problem 当前的 pick_drop_pattern 创建适配器；problem 为空或无法创建时返回 nullptr
 */
[[nodiscard]] std::unique_ptr<LsMoveAdapter> create_ls_move_adapter(const Problem* problem);
