/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_parameter.h"

#include <algorithm>
#include <format>
#include <magic_enum/magic_enum.hpp>
#include <stdexcept>
#include <utility>

#include "bdm_time_window.h"
#include "c_time_utils.h"
#include "c_yaml_utils.h"

namespace {
constexpr char PARAMETER_FILE_NAME[] = "Parameter.yaml";  // 参数文件名
constexpr char KEY_START_TIME[] = "start_time";
constexpr char KEY_END_TIME[] = "end_time";
constexpr char KEY_STRATEGY_FILE[] = "strategy_file";
constexpr char KEY_GLOBAL_SEED[] = "global_seed";
constexpr char KEY_PICK_DROP_PATTERN[] = "pick_drop_pattern";
constexpr char KEY_LOAD_UNLOAD_POLICY[] = "load_unload_policy";
constexpr char KEY_CARGO_ORDER_GROUP_RULE[] = "cargo_order_group_rule";
constexpr char KEY_CARGO_ORDER_GROUP_RULE_LABEL_CODE[] = "label_code";
constexpr char KEY_CARGO_ORDER_GROUP_RULE_LABEL_VALUE_GROUP[] = "label_value_group";
constexpr char KEY_HARD_CONSTRAINTS[] = "hard_constraints";
constexpr char KEY_HARD_CONSTR_PRECHECK[] = "hard_constr_precheck";
constexpr char KEY_SOFT_CONSTRAINTS[] = "soft_constraints";
constexpr char KEY_SOLUTION_CONSTRAINTS[] = "solution_constraints";
constexpr char KEY_UNASSIGNED_ORDER_PENALTY[] = "unassigned_order_penalty";
constexpr double MAX_UNASSIGNED_ORDER_PENALTY = 1'000'000'000.0;

[[noreturn]] void fail(const std::string& path, const std::string& reason,
                       const std::shared_ptr<spdlog::logger>& logger) {
  logger->error(std::format("{} {}: {}", PARAMETER_FILE_NAME, path, reason));
  throw std::runtime_error(std::format("{} {}: {}", PARAMETER_FILE_NAME, path, reason));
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
  if (param_node.contains_key(KEY_START_TIME)) {
    this->plan_datetime_range->set_start_datetime(param_node.parse_string(KEY_START_TIME));
  }
  if (param_node.contains_key(KEY_END_TIME)) {
    this->plan_datetime_range->set_end_datetime(param_node.parse_string(KEY_END_TIME));
  }
}

void Parameter::parse_strategy_file_name(const YamlNode& param_node) {
  if (param_node.contains_key(KEY_STRATEGY_FILE)) {
    this->strategy_file_name = param_node.parse_string(KEY_STRATEGY_FILE);
  }
}

void Parameter::parse_global_seed(const YamlNode& param_node) {
  if (!param_node.contains_key(KEY_GLOBAL_SEED)) {
    return;
  }
  const auto node = param_node.get_node(KEY_GLOBAL_SEED);
  try {
    this->global_seed = node.as<int>();
  } catch (const YAML::Exception&) {
    fail(KEY_GLOBAL_SEED, "数据类型不符合预期`int`", this->logger);
  }
}

void Parameter::parse_pick_drop_pattern(const YamlNode& param_node) {
  if (param_node.contains_key(KEY_PICK_DROP_PATTERN)) {
    const auto name = param_node.parse_string(KEY_PICK_DROP_PATTERN);
    const auto pattern = magic_enum::enum_cast<PickDropPatternType>(name);
    if (!pattern.has_value()) {
      fail(KEY_PICK_DROP_PATTERN, std::format("未知提卸模式: {}", name), this->logger);
    }
    this->pick_drop_pattern = *pattern;
  }
}

void Parameter::parse_load_unload_policy(const YamlNode& param_node) {
  if (param_node.contains_key(KEY_LOAD_UNLOAD_POLICY)) {
    const auto name = param_node.parse_string(KEY_LOAD_UNLOAD_POLICY);
    const auto policy = magic_enum::enum_cast<LoadUnloadPolicyType>(name);
    if (!policy.has_value()) {
      fail(KEY_LOAD_UNLOAD_POLICY, std::format("未知装卸策略: {}", name), this->logger);
    }
    this->load_unload_policy = *policy;
  }
}

void Parameter::parse_cargo_order_group_rule(const YamlNode& param_node,
                                             const Labelset* order_labelset) {
  this->cargo_order_group_rule = std::make_unique<CargoOrderGroupRule>(order_labelset);
  if (param_node.contains_key(KEY_CARGO_ORDER_GROUP_RULE)) {
    const auto cargo_order_group_rule_yaml_node = param_node.parse_map(KEY_CARGO_ORDER_GROUP_RULE);
    const auto label_code =
        cargo_order_group_rule_yaml_node.parse_string(KEY_CARGO_ORDER_GROUP_RULE_LABEL_CODE);
    const auto label_value_group =
        cargo_order_group_rule_yaml_node.get_node(KEY_CARGO_ORDER_GROUP_RULE_LABEL_VALUE_GROUP)
            .as<std::vector<std::vector<std::string>>>();
    this->cargo_order_group_rule->set_rule(label_code, label_value_group);
  }
}

void Parameter::parse_hard_constraints(const YamlNode& param_node) {
  if (!param_node.contains_key(KEY_HARD_CONSTRAINTS)) {
    return;
  }
  const auto hard_constr_nodes = param_node.parse_list(KEY_HARD_CONSTRAINTS);
  this->hard_constr_items = parse_hard_constr_items(hard_constr_nodes);
}

void Parameter::parse_hard_constr_precheck(const YamlNode& param_node) {
  if (!param_node.contains_key(KEY_HARD_CONSTR_PRECHECK)) {
    return;
  }
  const auto node = param_node.get_node(KEY_HARD_CONSTR_PRECHECK);
  try {
    this->hard_constr_precheck = node.as<bool>();
  } catch (const YAML::Exception&) {
    fail(KEY_HARD_CONSTR_PRECHECK, "数据类型不符合预期`bool`", this->logger);
  }
}

void Parameter::parse_soft_constraints(const YamlNode& param_node) {
  if (!param_node.contains_key(KEY_SOFT_CONSTRAINTS)) {
    return;
  }
  const auto soft_constr_nodes = param_node.parse_list(KEY_SOFT_CONSTRAINTS);
  this->soft_constr_items = parse_soft_constr_items(soft_constr_nodes);
}

void Parameter::parse_solution_constraints(const YamlNode& param_node) {
  if (!param_node.contains_key(KEY_SOLUTION_CONSTRAINTS)) {
    return;
  }
  const auto solution_constraints_node = param_node.parse_map(KEY_SOLUTION_CONSTRAINTS);
  if (solution_constraints_node.contains_key(KEY_UNASSIGNED_ORDER_PENALTY)) {
    const double penalty = solution_constraints_node.parse_double(KEY_UNASSIGNED_ORDER_PENALTY);
    if (!(penalty >= 0.0 && penalty <= MAX_UNASSIGNED_ORDER_PENALTY)) {
      fail(std::format("{}.{}", KEY_SOLUTION_CONSTRAINTS, KEY_UNASSIGNED_ORDER_PENALTY),
           std::format("必须在 [0, {:.0f}] 范围内", MAX_UNASSIGNED_ORDER_PENALTY), this->logger);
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
  auto param_node = read_yaml(root_dir + "/" + PARAMETER_FILE_NAME, logger);
  // 解析参数
  parameter->parse_plan_datetime_range(param_node);
  parameter->parse_strategy_file_name(param_node);
  parameter->parse_global_seed(param_node);
  parameter->parse_pick_drop_pattern(param_node);
  parameter->parse_load_unload_policy(param_node);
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
