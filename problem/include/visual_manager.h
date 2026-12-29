/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <spdlog/spdlog.h>

#include <memory>
#include <string>
#include <vector>

#include "pdm_func_timing.h"
#include "pdm_infeasible_order.h"
#include "pdm_load.h"
#include "pdm_order.h"
#include "visual_plan_result.h"

/**
 * @brief 可视化管理器
 */
class VisualManager {
 private:
  /**
   * @brief 输出文件目录
   */
  const std::string output_dir;
  /**
   * @brief 场景数据
   */
  const Scenario* scenario;
  /**
   * @brief 日志器，本次请求专属
   */
  const std::shared_ptr<spdlog::logger> logger;
  /**
   * @brief 解析目标目录, 不存在则创建
   * @param target_dir 目标目录名, 为空时直接使用输出目录
   * @return 目标目录的完整路径
   */
  [[nodiscard]] std::string resolve_target_dir(const std::string& target_dir) const;
  /**
   * @brief 将 load 转化为 visual load
   * @param loads 车次列表
   * @return visual loads
   */
  [[nodiscard]] std::vector<VisualLoad> loads_to_visual_loads(
      const std::vector<Load*>& loads) const;
  /**
   * @brief 将 load 转化为 visual load
   * @param visual_loads 可视化车次列表
   * @param loads 车次列表
   * @return visual loads
   */
  [[nodiscard]] std::vector<VisualLoadLocation> loads_to_visual_load_locations(
      const std::vector<VisualLoad>& visual_loads, const std::vector<Load*>& loads) const;

 public:
  VisualManager(std::string output_dir, const Scenario* scenario,
                const std::shared_ptr<spdlog::logger>& logger);

  /**
   * @brief 不可解订单生成json文件
   * @param infeasible_cargo_orders 不可解订单集合
   */
  void visual_infeasible_cargo_order_to_json(
      const InfeasibleCargoOrder::VecUPtr& infeasible_cargo_orders) const;
  /**
   * @brief 将 visual loads 转换为车次维度的json文件
   * @param visual_loads 结果车次列表
   * @param target_dir_path 目标目录路径
   */
  void visual_load_to_json(const std::vector<VisualLoad>& visual_loads,
                           const std::string& target_dir_path) const;
  /**
   * @brief 将可视化车次-站点维度转换为json
   * @param visual_load_locations 站点维度可视化车次列表
   * @param target_dir_path 目标目录路径
   */
  void visual_load_location_to_json(const std::vector<VisualLoadLocation>& visual_load_locations,
                                    const std::string& target_dir_path) const;
  /**
   * @brief 将未指派订单转换为json
   * @param unassigned_orders 未指派订单
   * @param target_dir_path 目标目录路径
   */
  void unassigned_order_to_json(const std::vector<const Order*>& unassigned_orders,
                                const std::string& target_dir_path) const;
  /**
   * @brief 将规划结果汇总转换为json
   * @param visual_plan_summary 规划结果汇总
   * @param target_dir_path 目标目录路径
   */
  void visual_plan_summary_to_json(const VisualPlanSummary& visual_plan_summary,
                                   const std::string& target_dir_path) const;

  /**
   * @brief 将规划结果本地化
   * @param loads 车次列表
   * @param unassigned_orders 未指派订单
   * @param func_timings 函数计数列表
   * @param target_dir 目标目录
   */
  void localization_plan_result(const std::vector<Load*>& loads,
                                const std::vector<const Order*>& unassigned_orders,
                                const FuncTiming::VecUPtr& func_timings,
                                const std::string& target_dir) const;

  /**
   * @brief 将规划结果本地化
   * @param loads 车次列表
   * @param unassigned_orders 未指派订单
   * @param func_timings 函数计数列表
   */
  void localization_plan_result(const std::vector<Load*>& loads,
                                const std::vector<const Order*>& unassigned_orders,
                                const FuncTiming::VecUPtr& func_timings) const;
};

/**
 * @brief 按装卸策略计算车次各节点内 activity 的导出顺序
 * @details 只重排节点内 activity, 不调整节点本身。同一 pick 节点内的 activity 按 drop 节点
 *          先后排列, 同一 drop 节点内的 activity 按 pick 节点先后排列: FIFO 均为升序, FILO 均为
 *          降序, 且 pick 与 drop 都相同的订单在两侧按订单序号反向排列。NONE 保持链上原顺序。
 * @param nodes 车次节点链(首 -> 尾)
 * @param policy 装卸策略
 * @return 与 nodes 等长, 第 u 项是 nodes[u] 内 activity 的导出顺序
 * @pre 车次已满足节点级装卸策略: 相邻非空卸货节点的 pick 节点范围 FIFO 不下降、FILO 不上升
 */
std::vector<std::vector<const Activity*>> order_activities_for_export(
    const std::vector<Node*>& nodes, LoadUnloadPolicyType policy);
