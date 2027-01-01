/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_parameter.h"

#include <gtest/gtest.h>
#include <yaml-cpp/yaml.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "c_log.h"

namespace {

std::shared_ptr<spdlog::logger> MakeLogger() {
  return LogManager::create("pdm_parameter_test", "", "", "off");
}

YamlNode MakeYamlNode(const std::string& content) { return YamlNode(YAML::Load(content)); }

}  // namespace

TEST(ParameterGlobalSeedTest, MissingGlobalSeedLeavesItUnset) {
  Parameter parameter(MakeLogger());

  parameter.parse_global_seed(MakeYamlNode("strategy_file: Strategy.lua\n"));

  EXPECT_FALSE(parameter.global_seed.has_value());
}

TEST(ParameterGlobalSeedTest, ParsesGlobalSeed) {
  Parameter parameter(MakeLogger());

  parameter.parse_global_seed(MakeYamlNode("global_seed: 20261129\n"));

  ASSERT_TRUE(parameter.global_seed.has_value());
  EXPECT_EQ(*parameter.global_seed, 20261129);
}

TEST(ParameterGlobalSeedTest, NonIntegerGlobalSeedThrows) {
  Parameter parameter(MakeLogger());

  EXPECT_THROW(parameter.parse_global_seed(MakeYamlNode("global_seed: abc\n")), std::runtime_error);
}

TEST(ParameterGlobalSeedTest, NullGlobalSeedThrows) {
  Parameter parameter(MakeLogger());

  EXPECT_THROW(parameter.parse_global_seed(MakeYamlNode("global_seed:\n")), std::runtime_error);
}

TEST(ParameterSolutionConstraintsTest, MissingSectionKeepsDefaultPenalty) {
  Parameter parameter(MakeLogger());

  parameter.parse_solution_constraints(MakeYamlNode("strategy_file: Strategy.lua\n"));

  EXPECT_DOUBLE_EQ(parameter.solution_constraints.unassigned_order_penalty, 10000.0);
}

TEST(ParameterSolutionConstraintsTest, ParsesUnassignedOrderPenalty) {
  Parameter parameter(MakeLogger());

  parameter.parse_solution_constraints(
      MakeYamlNode("solution_constraints:\n  unassigned_order_penalty: 1234.5\n"));

  EXPECT_DOUBLE_EQ(parameter.solution_constraints.unassigned_order_penalty, 1234.5);
}

TEST(ParameterSolutionConstraintsTest, AcceptsZeroPenalty) {
  Parameter parameter(MakeLogger());

  parameter.parse_solution_constraints(
      MakeYamlNode("solution_constraints:\n  unassigned_order_penalty: 0\n"));

  EXPECT_DOUBLE_EQ(parameter.solution_constraints.unassigned_order_penalty, 0.0);

  parameter.parse_solution_constraints(
      MakeYamlNode("solution_constraints:\n  unassigned_order_penalty: 1000000000\n"));

  EXPECT_DOUBLE_EQ(parameter.solution_constraints.unassigned_order_penalty, 1'000'000'000.0);
}

TEST(ParameterSolutionConstraintsTest, RejectsPenaltyOutsideRange) {
  Parameter negative(MakeLogger());
  EXPECT_THROW(negative.parse_solution_constraints(
                   MakeYamlNode("solution_constraints:\n  unassigned_order_penalty: -1\n")),
               std::runtime_error);

  Parameter too_large(MakeLogger());
  EXPECT_THROW(too_large.parse_solution_constraints(
                   MakeYamlNode("solution_constraints:\n  unassigned_order_penalty: 1000000001\n")),
               std::runtime_error);
}

TEST(ParameterSolutionConstraintsTest, RejectsNonFinitePenalty) {
  Parameter parameter(MakeLogger());

  EXPECT_THROW(parameter.parse_solution_constraints(
                   MakeYamlNode("solution_constraints:\n  unassigned_order_penalty: .nan\n")),
               std::runtime_error);
}

TEST(ParameterSolutionConstraintsTest, NonNumericUnassignedOrderPenaltyThrows) {
  Parameter parameter(MakeLogger());

  EXPECT_THROW(parameter.parse_solution_constraints(
                   MakeYamlNode("solution_constraints:\n  unassigned_order_penalty: abc\n")),
               std::runtime_error);
}

TEST(ParameterPickDropPatternTest, ParsesPdpPattern) {
  Parameter parameter(MakeLogger());

  parameter.parse_pick_drop_pattern(MakeYamlNode("pick_drop_pattern: PDP\n"));

  EXPECT_EQ(parameter.pick_drop_pattern, PickDropPatternType::kPdp);
}

TEST(ParameterPickDropPatternTest, ParsesPatternIgnoreCase) {
  const std::vector<std::pair<std::string, PickDropPatternType>> cases = {
      {"spmd", PickDropPatternType::kSpmd}, {"sPmD", PickDropPatternType::kSpmd},
      {"mpmd", PickDropPatternType::kMpmd}, {"MpmD", PickDropPatternType::kMpmd},
      {"mpsd", PickDropPatternType::kMpsd}, {"MpSd", PickDropPatternType::kMpsd},
      {"pdp", PickDropPatternType::kPdp},   {"PdP", PickDropPatternType::kPdp},
  };
  for (const auto& [text, expected] : cases) {
    Parameter parameter(MakeLogger());
    parameter.parse_pick_drop_pattern(MakeYamlNode("pick_drop_pattern: " + text + "\n"));
    EXPECT_EQ(parameter.pick_drop_pattern, expected) << text;
  }
}

TEST(ParameterPickDropPatternTest, UnknownPatternKeepsInputAndListsValidNames) {
  Parameter parameter(MakeLogger());

  try {
    parameter.parse_pick_drop_pattern(MakeYamlNode("pick_drop_pattern: PDSM\n"));
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find("PDSM"), std::string::npos);
    EXPECT_NE(message.find("SPMD, MPMD, MPSD, PDP"), std::string::npos);
  }
}

TEST(ParameterPickDropPatternTest, DoesNotTrimWhitespace) {
  Parameter parameter(MakeLogger());

  EXPECT_THROW(parameter.parse_pick_drop_pattern(MakeYamlNode("pick_drop_pattern: ' spmd'\n")),
               std::runtime_error);
}

TEST(ParameterLoadUnloadPolicyTest, ParsesPolicyIgnoreCase) {
  const std::vector<std::pair<std::string, LoadUnloadPolicyType>> cases = {
      {"filo", LoadUnloadPolicyType::kFilo}, {"FiLo", LoadUnloadPolicyType::kFilo},
      {"fifo", LoadUnloadPolicyType::kFifo}, {"FiFo", LoadUnloadPolicyType::kFifo},
      {"none", LoadUnloadPolicyType::kNone}, {"NoNe", LoadUnloadPolicyType::kNone},
  };
  for (const auto& [text, expected] : cases) {
    Parameter parameter(MakeLogger());
    parameter.parse_load_unload_policy(MakeYamlNode("load_unload_policy: " + text + "\n"));
    EXPECT_EQ(parameter.load_unload_policy, expected) << text;
  }
}

TEST(ParameterLoadUnloadPolicyTest, UnknownPolicyKeepsInputAndListsValidNames) {
  Parameter parameter(MakeLogger());

  try {
    parameter.parse_load_unload_policy(MakeYamlNode("load_unload_policy: LIFO\n"));
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find("LIFO"), std::string::npos);
    EXPECT_NE(message.find("FILO, FIFO, NONE"), std::string::npos);
  }
}

TEST(ParameterConstraintCodeTest, ParsesHardConstraintCodeIgnoreCase) {
  for (const std::string& code :
       {"MaxPickNodeCount", "maxpicknodecount", "MAXPICKNODECOUNT", "maxPickNodeCount"}) {
    const YamlNode root = MakeYamlNode("hard_constraints:\n  - code: " + code + "\n");

    const std::vector<HardConstrItem> items =
        parse_hard_constr_items(root.get_yaml_node("hard_constraints"));

    ASSERT_EQ(items.size(), 1U);
    EXPECT_EQ(items[0].code, HardConstrCode::kMaxPickNodeCount) << code;
  }
}

TEST(ParameterConstraintCodeTest, UnknownHardConstraintCodeKeepsInputAndListsValidNames) {
  const YamlNode root = MakeYamlNode("hard_constraints:\n  - code: NotExist\n");

  try {
    (void)parse_hard_constr_items(root.get_yaml_node("hard_constraints"));
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find("NotExist"), std::string::npos);
    EXPECT_NE(message.find("VehicleCapacity"), std::string::npos);
    EXPECT_NE(message.find("LabelValueMaxCount"), std::string::npos);
  }
}

TEST(ParameterConstraintCodeTest, ParsesSoftConstraintCodeIgnoreCase) {
  const YamlNode root = MakeYamlNode("soft_constraints:\n  - code: DiStAnCe\n");

  const std::vector<SoftConstrItem> items =
      parse_soft_constr_items(root.get_yaml_node("soft_constraints"));

  ASSERT_EQ(items.size(), 1U);
  EXPECT_EQ(items[0].code, SoftConstrCode::kDistance);
}

TEST(ParameterTimeWindowModeTest, MissingModeKeepsStartByLate) {
  Parameter parameter(MakeLogger());

  parameter.parse_time_window_mode(MakeYamlNode("strategy_file: Strategy.lua\n"));

  EXPECT_EQ(parameter.time_window_mode, TimeWindowMode::kStartByLate);
}

TEST(ParameterTimeWindowModeTest, ParsesModeIgnoreCase) {
  const std::vector<std::pair<std::string, TimeWindowMode>> cases = {
      {"START_BY_LATE", TimeWindowMode::kStartByLate},
      {"start_by_late", TimeWindowMode::kStartByLate},
      {"StArT_bY_lAtE", TimeWindowMode::kStartByLate},
      {"FINISH_BY_LATE", TimeWindowMode::kFinishByLate},
      {"finish_by_late", TimeWindowMode::kFinishByLate},
      {"FiNiSh_By_LaTe", TimeWindowMode::kFinishByLate},
  };
  for (const auto& [text, expected] : cases) {
    Parameter parameter(MakeLogger());
    parameter.parse_time_window_mode(MakeYamlNode("time_window_mode: " + text + "\n"));
    EXPECT_EQ(parameter.time_window_mode, expected) << text;
  }
}

TEST(ParameterTimeWindowModeTest, UnknownModeKeepsInputAndListsValidNames) {
  Parameter parameter(MakeLogger());

  try {
    parameter.parse_time_window_mode(MakeYamlNode("time_window_mode: FINISH\n"));
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find("FINISH"), std::string::npos);
    EXPECT_NE(message.find("START_BY_LATE, FINISH_BY_LATE"), std::string::npos);
  }
}
