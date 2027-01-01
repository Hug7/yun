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

TEST(ParameterTimeWindowModeTest, MissingModeKeepsStartByLate) {
  Parameter parameter(MakeLogger());

  parameter.parse_time_window_mode(MakeYamlNode("strategy_file: Strategy.lua\n"));

  EXPECT_EQ(parameter.time_window_mode, TimeWindowMode::kStartByLate);
}

TEST(ParameterTimeWindowModeTest, ParsesStartByLate) {
  Parameter parameter(MakeLogger());

  parameter.parse_time_window_mode(MakeYamlNode("time_window_mode: START_BY_LATE\n"));

  EXPECT_EQ(parameter.time_window_mode, TimeWindowMode::kStartByLate);
}

TEST(ParameterTimeWindowModeTest, ParsesFinishByLate) {
  Parameter parameter(MakeLogger());

  parameter.parse_time_window_mode(MakeYamlNode("time_window_mode: FINISH_BY_LATE\n"));

  EXPECT_EQ(parameter.time_window_mode, TimeWindowMode::kFinishByLate);
}

TEST(ParameterTimeWindowModeTest, UnknownModeThrows) {
  Parameter parameter(MakeLogger());

  EXPECT_THROW(parameter.parse_time_window_mode(MakeYamlNode("time_window_mode: FINISH\n")),
               std::runtime_error);
}
