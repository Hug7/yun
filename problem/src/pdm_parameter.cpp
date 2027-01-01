/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_parameter.h"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>

#include "bdm_time_window.h"
#include "c_enum_utils.h"
#include "c_time_utils.h"
#include "c_yaml_utils.h"

namespace {
constexpr char kParameterFileName[] = "Parameter.yaml";  // 参数文件名
constexpr char kKeyStartTime[] = "start_time";
constexpr char kKeyEndTime[] = "end_time";
constexpr char kKeyStrategyFile[] = "strategy_file";
constexpr char kKeyGlobalSeed[] = "global_seed";
constexpr char kKeyPickDropPattern[] = "pick_drop_pattern";
constexpr char kKeyLoadUnloadPolicy[] = "load_unload_policy";
constexpr char kKeyTimeWindowMode[] = "time_window_mode";
constexpr char kKeyCargoOrderGroupRule[] = "cargo_order_group_rule";
constexpr char kKeyCargoOrderGroupRuleLabelCode[] = "label_code";
constexpr char kKeyCargoOrderGroupRuleLabelValueGroup[] = "label_value_group";
constexpr char kKeyHardConstraints[] = "hard_constraints";
constexpr char kKeyHardConstrPrecheck[] = "hard_constr_precheck";
constexpr char kKeySoftConstraints[] = "soft_constraints";
constexpr char kKeySolutionConstraints[] = "solution_constraints";
constexpr char kKeyUnassignedOrderPenalty[] = "unassigned_order_penalty";
constexpr double kMaxUnassignedOrderPenalty = 1'000'000'000.0;

[[noreturn]] void fail(const std::string& path, const std::string& reason,
                       const std::shared_ptr<spdlog::logger>& logger) {
  logger->error(std::format("{} {}: {}", kParameterFileName, path, reason));
  throw std::runtime_error(std::format("{} {}: {}", kParameterFileName, path, reason));
}

}  // namespace

// ====== implement of PlanDateTimeRange ======
void PlanDatetimeRange::set_start_datetime(const std::string& start_datetime) {
  this->start_time = TimeParse::parse_tm_to_sec(start_datetime, TimeParse::fmt_yyyymmddhhmm_1);
}

void PlanDatetimeRange::set_end_datetime(const std::string& end_datetime) {
  this->end_time = TimeParse::parse_tm_to_sec(end_datetime, TimeParse::fmt_yyyymmddhhmm_1);
}

TimeWindow PlanDatetimeRange::create_default_time_window() const {
  return {this->start_time, this->end_time};
}

// ====== implement of CargoOrderGroupRule ======
void CargoOrderGroupRule::set_rule(
    std::string label_code, const std::vector<std::vector<std::string>>& label_value_groups) {
  this->label = this->order_labelset->get_label(label_code);
  this->label_ind4labelset = this->order_labelset->get_label_ind(label_code);
  // 校验 label code 是否存在
  if (this->label == nullptr) {
    throw std::runtime_error(
        std::format("CargoOrderGroupRule: label code {} not exists in order labelset", label_code));
  }
  if (label_value_groups.empty()) {
    return;
  }
  // 校验 label value 是否存在，并收集分组内 label value 的索引
  for (const auto& label_value_codes : label_value_groups) {
    std::vector<int> label_value_indices;
    label_value_indices.reserve(label_value_codes.size());
    for (const auto& label_value_code : label_value_codes) {
      const LabelValue* label_value = this->label->get_label_value(label_value_code);
      if (label_value == nullptr) {
        throw std::runtime_error(
            std::format("CargoOrderGroupRule: label code {} not contains label value code {}",
                        label_code, label_value_code));
      }
      label_value_indices.push_back(label_value->ind);
    }
    std::ranges::sort(label_value_indices);
    label_value_indices.erase(std::ranges::unique(label_value_indices).begin(),
                              label_value_indices.end());
    this->label_value_ind_groups.push_back(std::move(label_value_indices));
  }
}

// ====== implement of Parameter ======
void Parameter::parse_plan_datetime_range(const YamlNode& param_node) {
  this->plan_datetime_range = std::make_unique<PlanDatetimeRange>();
  if (param_node.contains_key(kKeyStartTime)) {
    this->plan_datetime_range->set_start_datetime(param_node.parse_string(kKeyStartTime));
  }
  if (param_node.contains_key(kKeyEndTime)) {
    this->plan_datetime_range->set_end_datetime(param_node.parse_string(kKeyEndTime));
  }
}

void Parameter::parse_strategy_file_name(const YamlNode& param_node) {
  if (param_node.contains_key(kKeyStrategyFile)) {
    this->strategy_file_name = param_node.parse_string(kKeyStrategyFile);
  }
}

void Parameter::parse_global_seed(const YamlNode& param_node) {
  if (!param_node.contains_key(kKeyGlobalSeed)) {
    return;
  }
  const auto node = param_node.get_node(kKeyGlobalSeed);
  try {
    this->global_seed = node.as<int>();
  } catch (const YAML::Exception&) {
    fail(kKeyGlobalSeed, "数据类型不符合预期`int`", this->logger);
  }
}

void Parameter::parse_pick_drop_pattern(const YamlNode& param_node) {
  if (param_node.contains_key(kKeyPickDropPattern)) {
    const auto name = param_node.parse_string(kKeyPickDropPattern);
    const auto pattern = EnumUtil::parse_ignore_case<PickDropPatternType>(name);
    if (!pattern.has_value()) {
      fail(kKeyPickDropPattern,
           std::format("未知提卸模式: {}，合法取值: {}", name,
                       EnumUtil::valid_names<PickDropPatternType>()),
           this->logger);
    }
    this->pick_drop_pattern = *pattern;
  }
}

void Parameter::parse_load_unload_policy(const YamlNode& param_node) {
  if (param_node.contains_key(kKeyLoadUnloadPolicy)) {
    const auto name = param_node.parse_string(kKeyLoadUnloadPolicy);
    const auto policy = EnumUtil::parse_ignore_case<LoadUnloadPolicyType>(name);
    if (!policy.has_value()) {
      fail(kKeyLoadUnloadPolicy,
           std::format("未知装卸策略: {}，合法取值: {}", name,
                       EnumUtil::valid_names<LoadUnloadPolicyType>()),
           this->logger);
    }
    this->load_unload_policy = *policy;
  }
}

void Parameter::parse_time_window_mode(const YamlNode& param_node) {
  if (param_node.contains_key(kKeyTimeWindowMode)) {
    const auto name = param_node.parse_string(kKeyTimeWindowMode);
    const auto mode = EnumUtil::parse_ignore_case<TimeWindowMode>(name);
    if (!mode.has_value()) {
      fail(kKeyTimeWindowMode,
           std::format("未知时间窗作业口径: {}，合法取值: {}", name,
                       EnumUtil::valid_names<TimeWindowMode>()),
           this->logger);
    }
    this->time_window_mode = *mode;
  }
}

void Parameter::parse_cargo_order_group_rule(const YamlNode& param_node,
                                             const Labelset* order_labelset) {
  this->cargo_order_group_rule = std::make_unique<CargoOrderGroupRule>(order_labelset);
  if (param_node.contains_key(kKeyCargoOrderGroupRule)) {
    const auto cargo_order_group_rule_yaml_node = param_node.parse_map(kKeyCargoOrderGroupRule);
    const auto label_code =
        cargo_order_group_rule_yaml_node.parse_string(kKeyCargoOrderGroupRuleLabelCode);
    const auto label_value_group =
        cargo_order_group_rule_yaml_node.get_node(kKeyCargoOrderGroupRuleLabelValueGroup)
            .as<std::vector<std::vector<std::string>>>();
    this->cargo_order_group_rule->set_rule(label_code, label_value_group);
  }
}

void Parameter::parse_hard_constraints(const YamlNode& param_node) {
  if (!param_node.contains_key(kKeyHardConstraints)) {
    return;
  }
  const auto hard_constr_nodes = param_node.parse_list(kKeyHardConstraints);
  this->hard_constr_items = parse_hard_constr_items(hard_constr_nodes);
}

void Parameter::parse_hard_constr_precheck(const YamlNode& param_node) {
  if (!param_node.contains_key(kKeyHardConstrPrecheck)) {
    return;
  }
  const auto node = param_node.get_node(kKeyHardConstrPrecheck);
  try {
    this->hard_constr_precheck = node.as<bool>();
  } catch (const YAML::Exception&) {
    fail(kKeyHardConstrPrecheck, "数据类型不符合预期`bool`", this->logger);
  }
}

void Parameter::parse_soft_constraints(const YamlNode& param_node) {
  if (!param_node.contains_key(kKeySoftConstraints)) {
    return;
  }
  const auto soft_constr_nodes = param_node.parse_list(kKeySoftConstraints);
  this->soft_constr_items = parse_soft_constr_items(soft_constr_nodes);
}

void Parameter::parse_solution_constraints(const YamlNode& param_node) {
  if (!param_node.contains_key(kKeySolutionConstraints)) {
    return;
  }
  const auto solution_constraints_node = param_node.parse_map(kKeySolutionConstraints);
  if (solution_constraints_node.contains_key(kKeyUnassignedOrderPenalty)) {
    const double penalty = solution_constraints_node.parse_double(kKeyUnassignedOrderPenalty);
    if (!(penalty >= 0.0 && penalty <= kMaxUnassignedOrderPenalty)) {
      fail(std::format("{}.{}", kKeySolutionConstraints, kKeyUnassignedOrderPenalty),
           std::format("必须在 [0, {:.0f}] 范围内", kMaxUnassignedOrderPenalty), this->logger);
    }
    this->solution_constraints.unassigned_order_penalty = penalty;
  }
}

void Parameter::post_process(const Scenario* scenario) {}

std::unique_ptr<Parameter> load_parameter(const std::string& root_dir, const Scenario* scenario,
                                          const std::shared_ptr<spdlog::logger>& logger) {
  // 实例化参数
  auto parameter = std::make_unique<Parameter>(logger);
  // 读取参数yaml文件
  auto param_node = read_yaml(root_dir + "/" + kParameterFileName, logger);
  // 解析参数
  parameter->parse_plan_datetime_range(param_node);
  parameter->parse_strategy_file_name(param_node);
  parameter->parse_global_seed(param_node);
  parameter->parse_pick_drop_pattern(param_node);
  parameter->parse_load_unload_policy(param_node);
  parameter->parse_time_window_mode(param_node);
  parameter->parse_cargo_order_group_rule(param_node,
                                          scenario->label_manager->order_labelset.get());
  // 解析-硬约束项
  parameter->parse_hard_constraints(param_node);
  parameter->parse_hard_constr_precheck(param_node);
  // 解析-软约束项
  parameter->parse_soft_constraints(param_node);
  // 解析-solution级约束项
  parameter->parse_solution_constraints(param_node);
  // 参数后处理
  parameter->post_process(scenario);

  return parameter;
}
