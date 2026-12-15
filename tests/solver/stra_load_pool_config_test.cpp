/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_load_pool_config.h"

#include <gtest/gtest.h>

#include <memory>
#include <sol/sol.hpp>
#include <stdexcept>
#include <string>

#include "c_log.h"

namespace {

class StraLoadPoolConfigTest : public ::testing::Test {
 protected:
  void SetUp() override {
    this->lua.open_libraries(sol::lib::base, sol::lib::table);
    this->logger = LogManager::create("stra_load_pool_config_test", "", "", "off");
  }

  [[nodiscard]] LoadPoolParam parse(const sol::object& cfg) const {
    return parse_load_pool_strategy_config(cfg, this->logger);
  }

  sol::state lua;
  std::shared_ptr<spdlog::logger> logger;
};

}  // namespace

TEST_F(StraLoadPoolConfigTest, NilConfigUsesDefaults) {
  const LoadPoolParam param = this->parse(this->lua["not_defined"]);
  EXPECT_EQ(param.max_size, LoadPoolParam{}.max_size);
  EXPECT_EQ(param.prune_threshold_ratio, LoadPoolParam{}.prune_threshold_ratio);
  EXPECT_EQ(param.prune_check_period, LoadPoolParam{}.prune_check_period);
  EXPECT_DOUBLE_EQ(param.prune_fraction, LoadPoolParam{}.prune_fraction);
  EXPECT_DOUBLE_EQ(param.jaccard_threshold, LoadPoolParam{}.jaccard_threshold);
  EXPECT_DOUBLE_EQ(param.value_used_bonus, LoadPoolParam{}.value_used_bonus);
  EXPECT_DOUBLE_EQ(param.value_recent_bonus, LoadPoolParam{}.value_recent_bonus);
  EXPECT_EQ(param.value_recent_window, LoadPoolParam{}.value_recent_window);
}

TEST_F(StraLoadPoolConfigTest, ParsesAllFields) {
  sol::table cfg = this->lua.create_table();
  cfg["max_size"] = 500;
  cfg["prune_threshold_ratio"] = 60;
  cfg["prune_check_period"] = 10;
  cfg["prune_fraction"] = 0.5;
  cfg["jaccard_threshold"] = 0.9;
  cfg["value_used_bonus"] = 2.0;
  cfg["value_recent_bonus"] = 0.25;
  cfg["value_recent_window"] = 20;

  const LoadPoolParam param = this->parse(cfg);
  EXPECT_EQ(param.max_size, 500u);
  EXPECT_EQ(param.prune_threshold_ratio, 60);
  EXPECT_EQ(param.prune_check_period, 10);
  EXPECT_DOUBLE_EQ(param.prune_fraction, 0.5);
  EXPECT_DOUBLE_EQ(param.jaccard_threshold, 0.9);
  EXPECT_DOUBLE_EQ(param.value_used_bonus, 2.0);
  EXPECT_DOUBLE_EQ(param.value_recent_bonus, 0.25);
  EXPECT_EQ(param.value_recent_window, 20);
}

TEST_F(StraLoadPoolConfigTest, RejectsNonTable) {
  const sol::object cfg = sol::make_object(this->lua, 3);
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "load_pool: parameter must be a table or nil");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraLoadPoolConfigTest, RejectsUnknownField) {
  sol::table cfg = this->lua.create_table();
  cfg["maxsize"] = 500;
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "load_pool: unknown parameter `maxsize`");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraLoadPoolConfigTest, RejectsOutOfRange) {
  sol::table cfg = this->lua.create_table();
  cfg["jaccard_threshold"] = 1.5;
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "load_pool.jaccard_threshold must be within [0, 1]");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraLoadPoolConfigTest, RejectsWrongType) {
  sol::table cfg = this->lua.create_table();
  cfg["prune_fraction"] = "half";
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "load_pool.prune_fraction must be a number");
          throw;
        }
      },
      std::invalid_argument);
}
