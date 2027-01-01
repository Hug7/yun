/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "hc_manager.h"

#include <algorithm>
#include <format>
#include <magic_enum/magic_enum.hpp>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

#include "bdm_dist_matrix.h"
#include "bdm_vehicle_model.h"
#include "c_enum_utils.h"
#include "hc_constraint_code.h"
#include "hc_load_unload_policy.h"
#include "hc_vehicle.h"
#include "pdm_resource.h"
#include "pdm_segment.h"
#include "prob_policy.h"

namespace {

/**
 * @brief 时间窗槽位预检取最短站间行驶时间用的矩阵集合
 * @details 取全部车型的矩阵, 不参考车辆占用, 保证判据只依赖静态数据
 */
std::vector<const DistMatrix*> collect_dist_matrices(const Scenario* scenario) {
  std::vector<const DistMatrix*> dist_matrices;
  if (scenario == nullptr || scenario->vehicle_model_manager == nullptr) {
    return dist_matrices;
  }
  dist_matrices.reserve(scenario->vehicle_model_manager->vehicle_models.size());
  for (const auto& vehicle_model : scenario->vehicle_model_manager->vehicle_models) {
    const DistMatrix* dist_matrix = vehicle_model->dist_matrix;
    // 同一距离矩阵可能被多个车型共用; 重复只让最小值多算一次, 这里顺手去掉
    if (dist_matrix != nullptr &&
        std::ranges::find(dist_matrices, dist_matrix) == dist_matrices.end()) {
      dist_matrices.push_back(dist_matrix);
    }
  }
  return dist_matrices;
}

}  // namespace

// ====== implement of HardConstraintManager ======
HardConstraintManager::HardConstraintManager(const Scenario* scenario, const Parameter* parameter) {
  this->precheck_enabled = parameter->hard_constr_precheck;

  // 基础硬约束
  this->add_constr(std::make_unique<HcVehicleCapacity>());
  this->add_constr(std::make_unique<HcAvailableVehicle>());
  this->add_constr(std::make_unique<HcTimeWindow>(collect_dist_matrices(scenario)));

  // 参数配置硬约束
  // SPMD/MPSD 的提货或卸货站点唯一，规划阶段不校验装卸顺序约束
  if (parameter->pick_drop_pattern != PickDropPatternType::kSpmd &&
      parameter->pick_drop_pattern != PickDropPatternType::kMpsd) {
    if (parameter->load_unload_policy == LoadUnloadPolicyType::kFilo) {
      this->add_constr(std::make_unique<HcLoadUnloadPolicyFILO>());
    } else if (parameter->load_unload_policy == LoadUnloadPolicyType::kFifo) {
      this->add_constr(std::make_unique<HcLoadUnloadPolicyFIFO>());
    }
  }

  // 可配置硬约束
  for (const auto& hard_constr_item : parameter->hard_constr_items) {
    switch (hard_constr_item.code) {
      case HardConstrCode::kMaxPickNodeCount:
        this->add_constr(HardConstrParser::max_pick_node_count(hard_constr_item));
        break;
      case HardConstrCode::kMaxDropNodeCount:
        this->add_constr(HardConstrParser::max_drop_node_count(hard_constr_item));
        break;
      case HardConstrCode::kLabelValueExclusive:
        this->add_constr(HardConstrParser::label_value_exclusive(scenario, hard_constr_item));
        break;
      case HardConstrCode::kLabelValueCompatible:
        this->add_constr(HardConstrParser::label_value_compatible(scenario, hard_constr_item));
        break;
      case HardConstrCode::kLabelValueMaxCount:
        this->add_constr(HardConstrParser::label_value_max_count(scenario, hard_constr_item));
        break;
      default:
        throw std::invalid_argument(std::format("unknown hard constraint code={}",
                                                magic_enum::enum_name(hard_constr_item.code)));
    }
  }
}

void HardConstraintManager::add_constr(HardConstraint::UPtr constr) {
  this->constrs.push_back(std::move(constr));
  ++this->len;

  // sort the constraints in the order of their priority
  std::ranges::sort(this->constrs,
                    [](const HardConstraint::UPtr& a, const HardConstraint::UPtr& b) {
                      return a->priority > b->priority;
                    });
}

void HardConstraintManager::eval_constrs(Load* load,
                                         const LoadConstrProfile::UPtr& constr_profile) const {
  for (const auto& constr : this->constrs) {
    constr_profile->hard_constr_scores.push_back(constr->eval(load));
    const HardConstrScore& hard_score = constr_profile->hard_constr_scores.back();
    constr_profile->infeasible |= hard_score.is_infeasible();
    constr_profile->total_hard_penalty += hard_score.get_score();
  }
}

HcPrecheckVerdict HardConstraintManager::precheck(Load* load, const Segment* segment,
                                                  const VehicleResource& vehicle_resource) const {
  // 关闭预检、车次本身不可行时不做任何推断, 交回 eval
  if (!this->precheck_enabled || load->is_infeasible()) {
    return HcPrecheckVerdict::kUnknown;
  }

  const HcPrecheckInput input{
      .load = load, .segment = segment, .vehicle_resource = &vehicle_resource};

  bool all_pass = true;
  for (const auto& constr : this->constrs) {
    const HcPrecheckVerdict verdict = constr->precheck(input);
    if (verdict == HcPrecheckVerdict::kInfeasible) {
      return HcPrecheckVerdict::kInfeasible;
    }
    if (verdict == HcPrecheckVerdict::kUnknown) {
      all_pass = false;
    }
  }
  return all_pass ? HcPrecheckVerdict::kPass : HcPrecheckVerdict::kUnknown;
}

HcPrecheckVerdict HardConstraintManager::precheck_slot(
    const Load* load, const std::span<const Node* const> changed_nodes) const {
  // 关闭预检或没有受影响节点时不做任何推断, 交回 eval; 槽位判定只看被改动节点的静态窗口,
  // 不依赖 load 上一次求值的结论
  if (!this->precheck_enabled || changed_nodes.empty()) {
    return HcPrecheckVerdict::kUnknown;
  }

  const HcSlotPrecheckInput input{.load = load, .changed_nodes = changed_nodes};

  bool all_pass = true;
  for (const auto& constr : this->constrs) {
    const HcPrecheckVerdict verdict = constr->precheck_slot(input);
    if (verdict == HcPrecheckVerdict::kInfeasible) {
      return HcPrecheckVerdict::kInfeasible;
    }
    if (verdict == HcPrecheckVerdict::kUnknown) {
      all_pass = false;
    }
  }
  return all_pass ? HcPrecheckVerdict::kPass : HcPrecheckVerdict::kUnknown;
}

// ====== implement of HardConstrParser ======
std::unique_ptr<HcMaxPickNodeCount> HardConstrParser::max_pick_node_count(
    const HardConstrItem& hard_constr_item) {
  const int max_pick_node_count = hard_constr_item.params.parse_int("max_pick_node_count");
  return std::make_unique<HcMaxPickNodeCount>(max_pick_node_count);
}

std::unique_ptr<HcMaxDropNodeCount> HardConstrParser::max_drop_node_count(
    const HardConstrItem& hard_constr_item) {
  const int max_drop_node_count = hard_constr_item.params.parse_int("max_drop_node_count");
  return std::make_unique<HcMaxDropNodeCount>(max_drop_node_count);
}

namespace {

LabelValueEntity label_value_entity(const std::string& entity, const YamlNode& params) {
  const auto entity_value = EnumUtil::parse_ignore_case<LabelValueEntity>(entity);
  if (!entity_value.has_value()) {
    params.fail("entity", std::format("不支持的标签实体={}，合法取值: {}", entity,
                                      EnumUtil::valid_names<LabelValueEntity>()));
    return LabelValueEntity::kOrder;
  }
  return *entity_value;
}

const Labelset* label_value_labelset(const Scenario* scenario, const LabelValueEntity entity,
                                     const YamlNode& params) {
  if (scenario->label_manager == nullptr) {
    params.fail("entity", "scenario 未初始化标签管理器");
  }
  return entity == LabelValueEntity::kOrder ? scenario->label_manager->order_labelset.get()
                                            : scenario->label_manager->location_labelset.get();
}

LabelValueSide label_value_side(const LabelValueEntity entity, const YamlNode& params) {
  if (entity == LabelValueEntity::kOrder) {
    if (params.contains_key("side")) {
      params.fail("side", "entity 为 Order 时不支持 side 参数，side 仅用于 Location");
    }
    return LabelValueSide::kBoth;
  }
  if (!params.contains_key("side")) {
    return LabelValueSide::kBoth;
  }
  const std::string side = params.parse_string("side");
  const auto side_value = EnumUtil::parse_ignore_case<LabelValueSide>(side);
  if (!side_value.has_value()) {
    params.fail("side", std::format("不支持的站点侧别={}，合法取值: {}", side,
                                    EnumUtil::valid_names<LabelValueSide>()));
    return LabelValueSide::kBoth;
  }
  return *side_value;
}

std::vector<std::vector<std::string>> label_value_groups(const YamlNode& params) {
  try {
    return params.get_node("groups").as<std::vector<std::vector<std::string>>>();
  } catch (const YAML::Exception& e) {
    params.fail("groups", std::format("groups 必须是二维字符串数组: {}", e.what()));
  }
  return {};
}

struct ParsedLabelValueGroups {
  LabelValueScope scope;
  std::vector<std::vector<int>> groups;
};

LabelValueScope parse_label_value_scope(const Scenario* scenario,
                                        const HardConstrItem& hard_constr_item) {
  const std::string label_code = hard_constr_item.params.parse_string("label_code");
  const std::string entity_code = hard_constr_item.params.parse_string("entity");
  const LabelValueEntity entity = label_value_entity(entity_code, hard_constr_item.params);
  const LabelValueSide side = label_value_side(entity, hard_constr_item.params);
  const Labelset* labelset = label_value_labelset(scenario, entity, hard_constr_item.params);

  const int label_ind = labelset->get_label_ind(label_code);
  if (label_ind < 0) {
    hard_constr_item.params.fail(
        "label_code", std::format("标签编码 {} 不存在于 {} labelset", label_code, entity_code));
  }
  return {.labelset = labelset, .label_ind = label_ind, .entity = entity, .side = side};
}

ParsedLabelValueGroups parse_label_value_groups(const Scenario* scenario,
                                                const HardConstrItem& hard_constr_item,
                                                const bool allow_cross_group_duplicate) {
  const LabelValueScope scope = parse_label_value_scope(scenario, hard_constr_item);
  const Label* label = scope.labelset->labels[scope.label_ind];
  const std::string label_code = label->code;

  const auto raw_groups = label_value_groups(hard_constr_item.params);
  if (raw_groups.empty()) {
    hard_constr_item.params.fail("groups", "groups 不能为空");
  }

  std::vector<std::vector<int>> groups;
  groups.reserve(raw_groups.size());
  std::unordered_set<int> seen_values;
  for (size_t group_ind = 0; group_ind < raw_groups.size(); ++group_ind) {
    const auto& raw_group = raw_groups[group_ind];
    if (raw_group.empty()) {
      hard_constr_item.params.fail("groups", std::format("groups[{}] 不能为空", group_ind));
    }
    std::vector<int> group;
    group.reserve(raw_group.size());
    std::unordered_set<int> in_group;
    for (const auto& value_code : raw_group) {
      const LabelValue* value = label->get_label_value(value_code);
      if (value == nullptr) {
        hard_constr_item.params.fail(
            "groups", std::format("标签值 {} 不存在于标签 {}", value_code, label_code));
      }
      if (!in_group.insert(value->ind).second) {
        hard_constr_item.params.fail(
            "groups", std::format("groups[{}] 中标签值 {} 重复", group_ind, value_code));
      }
      if (!allow_cross_group_duplicate && !seen_values.insert(value->ind).second) {
        hard_constr_item.params.fail(
            "groups",
            std::format("标签值 {} 在多个组中重复（可拼模式的组必须两两不相交）", value_code));
      }
      group.push_back(value->ind);
    }
    groups.push_back(std::move(group));
  }

  return {.scope = scope, .groups = std::move(groups)};
}

}  // namespace

std::unique_ptr<HcLabelValueExclusive> HardConstrParser::label_value_exclusive(
    const Scenario* scenario, const HardConstrItem& hard_constr_item) {
  auto parsed = parse_label_value_groups(scenario, hard_constr_item, true);
  return std::make_unique<HcLabelValueExclusive>(parsed.scope, parsed.groups);
}

std::unique_ptr<HcLabelValueCompatible> HardConstrParser::label_value_compatible(
    const Scenario* scenario, const HardConstrItem& hard_constr_item) {
  auto parsed = parse_label_value_groups(scenario, hard_constr_item, false);
  return std::make_unique<HcLabelValueCompatible>(parsed.scope, parsed.groups);
}

std::unique_ptr<HcLabelValueMaxCount> HardConstrParser::label_value_max_count(
    const Scenario* scenario, const HardConstrItem& hard_constr_item) {
  const LabelValueScope scope = parse_label_value_scope(scenario, hard_constr_item);
  const int max_count = hard_constr_item.params.parse_int("max_count");
  if (max_count < 0) {
    hard_constr_item.params.fail("max_count", "max_count 必须是非负整数");
  }
  return std::make_unique<HcLabelValueMaxCount>(scope, max_count);
}
