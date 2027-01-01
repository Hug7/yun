/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <yaml-cpp/yaml.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "bdm_label.h"
#include "bdm_time_window.h"
#include "c_constant.h"
#include "c_yaml_utils.h"
#include "pdm_parameter_constraint.h"
#include "se_scenario.h"

/**
 * @brief 计划时间范围
 * @details
 */
class PlanDatetimeRange {
 public:
  /**
   * @brief 开始时间
   * @details 格式为 "yyyy-mm-dd hh:mm" 的时间戳(s)
   */
  std::int64_t start_time{TimeWindowParameter::kDefaultPlanDatetimeRangeStart};
  /**
   * @brief 结束时间
   * @details 格式为 "yyyy-mm-dd hh:mm" 的时间戳(s)
   */
  std::int64_t end_time{TimeWindowParameter::kDefaultPlanDatetimeRangeEnd};

  PlanDatetimeRange() = default;

  void set_start_datetime(const std::string& start_datetime);

  void set_end_datetime(const std::string& end_datetime);

  /**
   * @brief 创建默认的时间窗口
   * @details 根据计划时间范围创建一个时间窗口
   */
  [[nodiscard]] TimeWindow create_default_time_window() const;
};

/**
 * @brief cargo order分组规则
 */
class CargoOrderGroupRule {
 public:
  /**
   * @brief 订单的labelset
   */
  const Labelset* order_labelset;
  /**
   * @brief group的参考label
   */
  Label* label;
  /**
   * @brief label在labelset的索引
   */
  int label_ind4labelset;
  /**
   * @brief 执行group动作的参考分组
   * @details 外层是分组列表，顺序即拼装轮次；内层是分组内`label value`的索引，升序、无重复，
   * 供子集判定使用。同一个`label value`可以出现在多个分组中；不被任何分组命中的cargo order
   * 在最后一轮不再做标签过滤地拼装
   */
  std::vector<std::vector<int>> label_value_ind_groups;

  explicit CargoOrderGroupRule(const Labelset* order_labelset)
      : order_labelset{order_labelset},
        label(nullptr),
        label_ind4labelset(-1),
        label_value_ind_groups() {};

  /**
   * @brief 设置分组规则
   * @param label_code 标签编码
   * @param label_value_groups
   */
  void set_rule(std::string label_code,
                const std::vector<std::vector<std::string>>& label_value_groups);
};

/**
 * @brief solution级约束参数
 */
class SolutionConstraints {
 public:
  /**
   * @brief 未指派订单惩罚系数的默认值
   */
  static constexpr double kDefaultUnassignedOrderPenalty = 10000.0;
  /**
   * @brief 未指派订单的惩罚系数
   * @details 每个cargo order计一次
   */
  double unassigned_order_penalty{kDefaultUnassignedOrderPenalty};
};

/**
 * @brief parameter configuration
 */
class Parameter {
 public:
  /**
   * @brief logger
   */
  const std::shared_ptr<spdlog::logger> logger;
  /**
   * @brief 计划时间范围
   */
  std::unique_ptr<PlanDatetimeRange> plan_datetime_range{nullptr};
  /**
   * @brief 策略文件名
   */
  std::string strategy_file_name{"Strategy.lua"};
  /**
   * @brief 全局随机种子
   * @details 未配置时为空, 各模块使用各自的默认种子; 配置后作为未显式设置种子的模块的默认值
   */
  std::optional<int> global_seed{std::nullopt};
  /**
   * @brief 提货和卸货站点的模式
   */
  PickDropPatternType pick_drop_pattern{PickDropPatternType::kSpmd};
  /**
   * @brief 装货和卸货顺序的规则
   */
  LoadUnloadPolicyType load_unload_policy{LoadUnloadPolicyType::kFilo};
  /**
   * @brief 时间窗作业口径
   */
  TimeWindowMode time_window_mode{TimeWindowMode::kStartByLate};

  // order
  /**
   * @brief cargo order分组规则
   */
  std::unique_ptr<CargoOrderGroupRule> cargo_order_group_rule{nullptr};

  // constraints
  /**
   * @brief 硬约束条目列表
   */
  std::vector<HardConstrItem> hard_constr_items{};
  /**
   * @brief 硬约束预检开关
   * @details 默认关闭; 开启后在插入前用与插入位置无关的硬约束剪枝, 不改变可行性判定结果
   */
  bool hard_constr_precheck{false};
  /**
   * @brief 硬约束条目列表
   */
  std::vector<SoftConstrItem> soft_constr_items{};

  /**
   * @brief solution级约束参数
   */
  SolutionConstraints solution_constraints{};

  explicit Parameter(const std::shared_ptr<spdlog::logger>& logger) : logger{logger} {};

  void parse_plan_datetime_range(const YamlNode& param_node);

  void parse_strategy_file_name(const YamlNode& param_node);

  /**
   * @brief 解析全局随机种子
   */
  void parse_global_seed(const YamlNode& param_node);

  void parse_pick_drop_pattern(const YamlNode& param_node);

  void parse_load_unload_policy(const YamlNode& param_node);

  void parse_time_window_mode(const YamlNode& param_node);

  void parse_cargo_order_group_rule(const YamlNode& param_node, const Labelset* order_labelset);

  void parse_hard_constraints(const YamlNode& param_node);

  /**
   * @brief 解析硬约束预检开关
   */
  void parse_hard_constr_precheck(const YamlNode& param_node);

  void parse_soft_constraints(const YamlNode& param_node);

  /**
   * @brief 解析solution级约束参数
   */
  void parse_solution_constraints(const YamlNode& param_node);

  /**
   * @brief 后处理
   * @details 根据场景数据更新参数
   * @param scenario 场景数据
   */
  void post_process(const Scenario* scenario);
};

/**
 * @brief 读取参数
 * @param root_dir 根文件夹
 * @param scenario 场景
 * @param logger logger
 */
std::unique_ptr<Parameter> load_parameter(const std::string& root_dir, const Scenario* scenario,
                                          const std::shared_ptr<spdlog::logger>& logger);
