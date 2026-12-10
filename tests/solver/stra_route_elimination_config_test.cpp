/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_route_elimination_config.h"

#include <gtest/gtest.h>

#include <memory>
#include <sol/sol.hpp>
#include <stdexcept>
#include <string>

#include "algo_route_elimination.h"
#include "c_log.h"

namespace {

class StraRouteEliminationConfigTest : public ::testing::Test {
 protected:
  void SetUp() override {
    this->lua.open_libraries(sol::lib::base, sol::lib::table);
    this->logger = LogManager::create("stra_route_elimination_config_test", "", "", "off");
  }

  [[nodiscard]] RouteEliminationParam parse(const sol::object& cfg) const {
    return parse_route_elimination_strategy_config(cfg, this->logger);
  }

  sol::state lua;
  std::shared_ptr<spdlog::logger> logger;
};

}  // namespace

TEST_F(StraRouteEliminationConfigTest, NilConfigUsesDefaults) {
  const RouteEliminationParam param = this->parse(this->lua["not_defined"]);
  EXPECT_EQ(param.max_eject_per_insert, RouteEliminationParam{}.max_eject_per_insert);
  EXPECT_EQ(param.beam_width, RouteEliminationParam{}.beam_width);
  EXPECT_DOUBLE_EQ(param.gls_alpha, RouteEliminationParam{}.gls_alpha);
  EXPECT_DOUBLE_EQ(param.gls_beta, RouteEliminationParam{}.gls_beta);
  EXPECT_EQ(param.max_delete_routes, RouteEliminationParam{}.max_delete_routes);
  EXPECT_EQ(param.starts, RouteEliminationParam{}.starts);
  EXPECT_DOUBLE_EQ(param.eps, RouteEliminationParam{}.eps);
}

TEST_F(StraRouteEliminationConfigTest, EmptyTableUsesDefaults) {
  sol::table cfg = this->lua.create_table();
  const RouteEliminationParam param = this->parse(cfg);
  EXPECT_EQ(param.max_eject_per_insert, 3);
  EXPECT_EQ(param.beam_width, 12);
  EXPECT_EQ(param.max_delete_routes, 0);
  EXPECT_EQ(param.starts, 1);
  EXPECT_EQ(param.max_pool_retries, 2);
  EXPECT_DOUBLE_EQ(param.gls_alpha, 1.0);
  EXPECT_DOUBLE_EQ(param.gls_beta, 1.0);
}

TEST_F(StraRouteEliminationConfigTest, ParsesAllFields) {
  sol::table cfg = this->lua.create_table();
  cfg["max_eject_per_insert"] = 2;
  cfg["beam_width"] = 4;
  cfg["gls_alpha"] = 2.5;
  cfg["gls_beta"] = 0.5;
  cfg["max_delete_routes"] = 3;
  cfg["starts"] = 4;
  cfg["max_pool_retries"] = 1;
  cfg["eps"] = 1e-6;

  const RouteEliminationParam param = this->parse(cfg);
  EXPECT_EQ(param.max_eject_per_insert, 2);
  EXPECT_EQ(param.beam_width, 4);
  EXPECT_DOUBLE_EQ(param.gls_alpha, 2.5);
  EXPECT_DOUBLE_EQ(param.gls_beta, 0.5);
  EXPECT_EQ(param.max_delete_routes, 3);
  EXPECT_EQ(param.starts, 4);
  EXPECT_EQ(param.max_pool_retries, 1);
  EXPECT_DOUBLE_EQ(param.eps, 1e-6);
}

TEST_F(StraRouteEliminationConfigTest, RejectsNonTable) {
  const sol::object cfg = sol::make_object(this->lua, 3);
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "route_elimination: parameter must be a table or nil");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraRouteEliminationConfigTest, RejectsUnknownField) {
  sol::table cfg = this->lua.create_table();
  cfg["beam_size"] = 4;
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "route_elimination: unknown parameter `beam_size`");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraRouteEliminationConfigTest, RejectsWrongType) {
  sol::table cfg = this->lua.create_table();
  cfg["max_eject_per_insert"] = "3";
  EXPECT_THROW(
      {
        try {
          (void)this->parse(cfg);
        } catch (const std::invalid_argument& err) {
          EXPECT_STREQ(err.what(), "route_elimination.max_eject_per_insert must be a number");
          throw;
        }
      },
      std::invalid_argument);
}

TEST_F(StraRouteEliminationConfigTest, RejectsOutOfRangeValues) {
  {
    sol::table cfg = this->lua.create_table();
    cfg["max_eject_per_insert"] = 0;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
  {
    sol::table cfg = this->lua.create_table();
    cfg["max_eject_per_insert"] = 4;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
  {
    sol::table cfg = this->lua.create_table();
    cfg["beam_width"] = 0;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
  {
    sol::table cfg = this->lua.create_table();
    cfg["max_delete_routes"] = -1;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
  {
    sol::table cfg = this->lua.create_table();
    cfg["max_pool_retries"] = -1;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
  {
    sol::table cfg = this->lua.create_table();
    cfg["starts"] = 0;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
  {
    sol::table cfg = this->lua.create_table();
    cfg["gls_alpha"] = -1.0;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
  {
    sol::table cfg = this->lua.create_table();
    cfg["gls_beta"] = -0.5;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
  {
    sol::table cfg = this->lua.create_table();
    cfg["eps"] = 0.0;
    EXPECT_THROW((void)this->parse(cfg), std::invalid_argument);
  }
}
