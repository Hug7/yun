/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_spp_config.h"

#include <gtest/gtest.h>

#include <memory>
#include <sol/sol.hpp>
#include <stdexcept>
#include <string>

#include "c_log.h"

namespace {

class StraSppConfigTest : public ::testing::Test {
 protected:
  void SetUp() override {
    this->lua.open_libraries(sol::lib::base, sol::lib::table);
    this->logger = LogManager::create("stra_spp_config_test", "", "", "off");
  }

  [[nodiscard]] SppParam parse(const sol::object& cfg) const {
    return parse_spp_strategy_config(cfg, this->logger);
  }

  sol::state lua;
  std::shared_ptr<spdlog::logger> logger;
};

}  // namespace

TEST_F(StraSppConfigTest, NilConfigUsesDefaults) {
  const SppParam param = this->parse(this->lua["not_defined"]);
  EXPECT_DOUBLE_EQ(param.time_limit, SppParam{}.time_limit);
  EXPECT_TRUE(param.presolve);
  EXPECT_FALSE(param.log);
  EXPECT_DOUBLE_EQ(param.mip_rel_gap, SppParam{}.mip_rel_gap);
}

TEST_F(StraSppConfigTest, ParsesAllFields) {
  sol::table cfg = this->lua.create_table();
  cfg["time_limit"] = 5.0;
  cfg["presolve"] = false;
  cfg["log"] = true;
  cfg["mip_rel_gap"] = 0.01;

  const SppParam param = this->parse(cfg);
  EXPECT_DOUBLE_EQ(param.time_limit, 5.0);
  EXPECT_FALSE(param.presolve);
  EXPECT_TRUE(param.log);
  EXPECT_DOUBLE_EQ(param.mip_rel_gap, 0.01);
}

TEST_F(StraSppConfigTest, RejectsNonTable) {
  const sol::object cfg = sol::make_object(this->lua, 3);
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "spp: parameter must be a table or nil");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraSppConfigTest, RejectsUnknownField) {
  sol::table cfg = this->lua.create_table();
  cfg["timeout"] = 5.0;
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "spp: unknown parameter `timeout`");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraSppConfigTest, RejectsWrongType) {
  sol::table cfg = this->lua.create_table();
  cfg["presolve"] = 1;
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "spp.presolve must be a boolean");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraSppConfigTest, RejectsOutOfRange) {
  sol::table cfg = this->lua.create_table();
  cfg["time_limit"] = 0.0;
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "spp.time_limit must be positive");
          throw;
        }
      },
      std::invalid_argument);
}
