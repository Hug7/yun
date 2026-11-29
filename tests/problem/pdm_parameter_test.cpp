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
