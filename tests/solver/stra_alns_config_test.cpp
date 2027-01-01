/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_alns_config.h"

#include <gtest/gtest.h>

#include <memory>
#include <sol/sol.hpp>
#include <stdexcept>
#include <string>
#include <variant>

#include "algo_ls.h"
#include "c_log.h"

namespace {

/**
 * @brief Lua→POD 解析测试夹具
 * @details logger 设为 off, 避免解析期间打印参数清单干扰测试输出
 */
class StraAlnsConfigTest : public ::testing::Test {
 protected:
  void SetUp() override {
    this->lua.open_libraries(sol::lib::base, sol::lib::table);
    this->logger = LogManager::create("stra_alns_config_test", "", "", "off");
  }

  sol::state lua;
  std::shared_ptr<spdlog::logger> logger;
};

}  // namespace

TEST_F(StraAlnsConfigTest, EmptyConfigKeepsGlobalDefaultsAndEmptyOperatorLists) {
  const sol::table cfg = this->lua.create_table();

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  ASSERT_NE(config.parameter, nullptr);
  const AlnsParameter default_parameter;
  EXPECT_EQ(config.parameter->max_iter, default_parameter.max_iter);
  EXPECT_EQ(config.parameter->seed, default_parameter.seed);
  EXPECT_TRUE(config.ruin_operator_params.empty());
  EXPECT_TRUE(config.repair_operator_params.empty());
}

TEST_F(StraAlnsConfigTest, ZeroMaxUnimprovedIterIsAccepted) {
  this->lua.script(R"(
    cfg = { max_unimproved_iter = 0 }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  ASSERT_NE(config.parameter, nullptr);
  EXPECT_EQ(config.parameter->max_unimproved_iter, 0);
}

TEST_F(StraAlnsConfigTest, NegativeMaxUnimprovedIterThrows) {
  this->lua.script(R"(
    cfg = { max_unimproved_iter = -1 }
  )");
  const sol::table cfg = this->lua["cfg"];

  try {
    const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);
    FAIL() << "expected std::invalid_argument";
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string(e.what()).find("max_unimproved_iter"), std::string::npos);
  }
}

TEST_F(StraAlnsConfigTest, RuinOperatorParamsAreConvertedToTypedPods) {
  this->lua.script(R"(
    cfg = {
      ruin_operator_params = {
        {
          code = "RuinRandomRemovalLoad",
          params = {
            seed = 7,
            min_rate = 0.2,
            max_rate = 0.5,
            shaw_min_rate = 0.05,
            shaw_max_rate = 0.15,
          },
        },
        {
          code = "RuinRandomRemovalOrder",
          params = {
            min_rate = 0.3,
            shaw_min_rate = 0.05,
            shaw_max_rate = 0.2,
            shaw_noise_exponent = 2.0,
            shaw_spatial_weight = 0.6,
            shaw_time_weight = 0.4,
          },
        },
        {
          code = "RuinWorstRemovalOrder",
          params = {
            noise_exponent = 2.5,
            shaw_min_rate = 0.01,
            shaw_max_rate = 0.1,
            shaw_noise_exponent = 4.0,
          },
        },
        {
          code = "RuinRandomSegmentRemoval",
          params = {
            min_rate = 0.15,
            max_ruin_load_count = 4,
            shaw_min_rate = 0.02,
            shaw_max_rate = 0.06,
          },
        },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  ASSERT_EQ(config.ruin_operator_params.size(), 4U);

  const auto& load_param = std::get<AlnsRuinRandomRemovalLoadParam>(config.ruin_operator_params[0]);
  EXPECT_EQ(load_param.seed, 7 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(load_param.min_rate, 0.2);
  EXPECT_DOUBLE_EQ(load_param.max_rate, 0.5);
  EXPECT_DOUBLE_EQ(load_param.shaw.min_rate, 0.05);
  EXPECT_DOUBLE_EQ(load_param.shaw.max_rate, 0.15);

  // 未显式配置的字段保持结构体默认值
  const AlnsRuinRandomRemovalOrderParam default_order_param{};
  const auto& order_param =
      std::get<AlnsRuinRandomRemovalOrderParam>(config.ruin_operator_params[1]);
  EXPECT_EQ(order_param.seed, default_order_param.seed + config.parameter->seed);
  EXPECT_DOUBLE_EQ(order_param.min_rate, 0.3);
  EXPECT_DOUBLE_EQ(order_param.max_rate, default_order_param.max_rate);
  EXPECT_DOUBLE_EQ(order_param.shaw.min_rate, 0.05);
  EXPECT_DOUBLE_EQ(order_param.shaw.max_rate, 0.2);
  EXPECT_DOUBLE_EQ(order_param.shaw.noise_exponent, 2.0);
  EXPECT_DOUBLE_EQ(order_param.shaw.spatial_weight, 0.6);
  EXPECT_DOUBLE_EQ(order_param.shaw.time_weight, 0.4);

  const auto& worst_param =
      std::get<AlnsRuinWorstRemovalOrderParam>(config.ruin_operator_params[2]);
  EXPECT_DOUBLE_EQ(worst_param.noise_exponent, 2.5);
  EXPECT_DOUBLE_EQ(worst_param.shaw.min_rate, 0.01);
  EXPECT_DOUBLE_EQ(worst_param.shaw.max_rate, 0.1);
  EXPECT_DOUBLE_EQ(worst_param.shaw.noise_exponent, 4.0);
  EXPECT_DOUBLE_EQ(worst_param.shaw.spatial_weight,
                   AlnsRuinWorstRemovalOrderParam{}.shaw.spatial_weight);
  EXPECT_DOUBLE_EQ(worst_param.shaw.time_weight, AlnsRuinWorstRemovalOrderParam{}.shaw.time_weight);

  const AlnsRuinRandomSegmentRemovalParam default_segment_param{};
  const auto& segment_param =
      std::get<AlnsRuinRandomSegmentRemovalParam>(config.ruin_operator_params[3]);
  EXPECT_EQ(segment_param.seed, default_segment_param.seed + config.parameter->seed);
  EXPECT_DOUBLE_EQ(segment_param.min_rate, 0.15);
  EXPECT_DOUBLE_EQ(segment_param.max_rate, default_segment_param.max_rate);
  EXPECT_EQ(segment_param.max_ruin_load_count, 4);
  EXPECT_DOUBLE_EQ(segment_param.shaw.min_rate, 0.02);
  EXPECT_DOUBLE_EQ(segment_param.shaw.max_rate, 0.06);
  EXPECT_DOUBLE_EQ(segment_param.shaw.noise_exponent, default_segment_param.shaw.noise_exponent);
}

TEST_F(StraAlnsConfigTest, RepairOperatorParamsAreConvertedToTypedPods) {
  this->lua.script(R"(
    cfg = {
      repair_operator_params = {
        { code = "RepairGreedy", params = { random_seed = 11, top_rate = 0.5 } },
        { code = "RepairRegretK", params = { regret_k = 4 } },
        { code = "RepairNoiseGreedy", params = { random_seed = 5, noise_strength = 0.3, min_noise_scale = 2.0 } },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  ASSERT_EQ(config.repair_operator_params.size(), 3U);
  const auto& greedy_param = std::get<AlnsRepairGreedyParam>(config.repair_operator_params[0]);
  EXPECT_EQ(greedy_param.random_seed, 11 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(greedy_param.top_rate, 0.5);

  const auto& regret_param = std::get<AlnsRepairRegretKParam>(config.repair_operator_params[1]);
  EXPECT_EQ(regret_param.regret_k, 4);

  const auto& noise_param = std::get<AlnsRepairNoiseGreedyParam>(config.repair_operator_params[2]);
  EXPECT_EQ(noise_param.random_seed, 5 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(noise_param.noise_strength, 0.3);
  EXPECT_DOUBLE_EQ(noise_param.min_noise_scale, 2.0);
}

TEST_F(StraAlnsConfigTest, MissingOperatorParamsUsesStructDefaults) {
  this->lua.script(R"(
    cfg = {
      ruin_operator_params = { { code = "RuinRandomRemovalLoad" } },
      repair_operator_params = { { code = "RepairGreedy" }, { code = "RepairNoiseGreedy" } },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  ASSERT_EQ(config.ruin_operator_params.size(), 1U);
  ASSERT_EQ(config.repair_operator_params.size(), 2U);

  const AlnsRuinRandomRemovalLoadParam default_load_param{};
  const auto& load_param = std::get<AlnsRuinRandomRemovalLoadParam>(config.ruin_operator_params[0]);
  EXPECT_EQ(load_param.seed, default_load_param.seed + config.parameter->seed);
  EXPECT_DOUBLE_EQ(load_param.min_rate, default_load_param.min_rate);
  EXPECT_DOUBLE_EQ(load_param.max_rate, default_load_param.max_rate);

  const AlnsRepairGreedyParam default_greedy_param{};
  const auto& greedy_param = std::get<AlnsRepairGreedyParam>(config.repair_operator_params[0]);
  EXPECT_EQ(greedy_param.random_seed, default_greedy_param.random_seed + config.parameter->seed);
  EXPECT_DOUBLE_EQ(greedy_param.top_rate, default_greedy_param.top_rate);

  const AlnsRepairNoiseGreedyParam default_noise_param{};
  const auto& noise_param = std::get<AlnsRepairNoiseGreedyParam>(config.repair_operator_params[1]);
  EXPECT_EQ(noise_param.random_seed, default_noise_param.random_seed + config.parameter->seed);
  EXPECT_DOUBLE_EQ(noise_param.noise_strength, default_noise_param.noise_strength);
  EXPECT_DOUBLE_EQ(noise_param.min_noise_scale, default_noise_param.min_noise_scale);
}

TEST_F(StraAlnsConfigTest, MissingOperatorCodeThrows) {
  this->lua.script(R"(
    cfg = { ruin_operator_params = { { params = {} } } }
  )");
  const sol::table cfg = this->lua["cfg"];

  try {
    const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& e) {
    EXPECT_NE(std::string(e.what()).find("missing 'code'"), std::string::npos);
  }
}

TEST_F(StraAlnsConfigTest, UnknownRuinOperatorCodeThrows) {
  this->lua.script(R"(
    cfg = { ruin_operator_params = { { code = "RuinNotExist" } } }
  )");
  const sol::table cfg = this->lua["cfg"];

  try {
    const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);
    FAIL() << "expected std::invalid_argument";
  } catch (const std::invalid_argument& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find("RuinNotExist"), std::string::npos);
    EXPECT_NE(message.find("RuinRandomRemovalLoad, RuinRandomRemovalOrder, RuinWorstRemovalOrder, "
                           "RuinRandomSegmentRemoval"),
              std::string::npos);
  }
}

TEST_F(StraAlnsConfigTest, RuinAndRepairOperatorCodesAreCaseInsensitive) {
  this->lua.script(R"(
    cfg = {
      ruin_operator_params = {
        { code = "ruinRandomRemovalLOAD" },
        { code = "RUINWORSTREMOVALORDER" },
        { code = "ruinrandomremovalorder" },
      },
      repair_operator_params = {
        { code = "repairgreedy" },
        { code = "REPAIRNOISEGREEDY" },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  ASSERT_EQ(config.ruin_operator_params.size(), 3U);
  EXPECT_TRUE(
      std::holds_alternative<AlnsRuinRandomRemovalLoadParam>(config.ruin_operator_params[0]));
  EXPECT_TRUE(
      std::holds_alternative<AlnsRuinWorstRemovalOrderParam>(config.ruin_operator_params[1]));
  EXPECT_TRUE(
      std::holds_alternative<AlnsRuinRandomRemovalOrderParam>(config.ruin_operator_params[2]));
  ASSERT_EQ(config.repair_operator_params.size(), 2U);
  EXPECT_TRUE(std::holds_alternative<AlnsRepairGreedyParam>(config.repair_operator_params[0]));
  EXPECT_TRUE(std::holds_alternative<AlnsRepairNoiseGreedyParam>(config.repair_operator_params[1]));
}

TEST_F(StraAlnsConfigTest, UnknownRepairOperatorCodeKeepsInputAndListsValidNames) {
  this->lua.script(R"(
    cfg = { repair_operator_params = { { code = "RepairNotExist" } } }
  )");
  const sol::table cfg = this->lua["cfg"];

  try {
    const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);
    FAIL() << "expected std::invalid_argument";
  } catch (const std::invalid_argument& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find("RepairNotExist"), std::string::npos);
    EXPECT_NE(message.find("RepairGreedy, RepairRegretK, RepairNoiseGreedy"), std::string::npos);
  }
}

TEST_F(StraAlnsConfigTest, NonTableOperatorParamsThrows) {
  this->lua.script(R"(
    cfg = { repair_operator_params = { { code = "RepairGreedy", params = 1 } } }
  )");
  const sol::table cfg = this->lua["cfg"];

  EXPECT_THROW(parse_alns_strategy_config(cfg, this->logger), std::runtime_error);
}

TEST_F(StraAlnsConfigTest, MissingLocalSearchConfigLeavesLocalSearchDisabled) {
  const sol::table cfg = this->lua.create_table();

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  EXPECT_FALSE(config.local_search.has_value());
}

TEST_F(StraAlnsConfigTest, EmptyLocalSearchTableEnablesWithDefaults) {
  this->lua.script(R"(
    cfg = { local_search = {} }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  ASSERT_TRUE(config.local_search.has_value());
  EXPECT_DOUBLE_EQ(config.local_search->parameter.epsilon, LsParameter{}.epsilon);
  EXPECT_EQ(config.local_search->parameter.improvement, LsImprovement::kBest);
  EXPECT_EQ(config.local_search->parameter.max_evaluated, 0);
  EXPECT_TRUE(config.local_search->operators.empty());
}

TEST_F(StraAlnsConfigTest, LocalSearchSubtableIsPassedThrough) {
  this->lua.script(R"(
    cfg = {
      local_search = {
        epsilon = 1e-6,
        improvement = "first",
        operators = { { code = "LsTwoOpt", params = { min_span_len = 3 } } },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger);

  ASSERT_TRUE(config.local_search.has_value());
  EXPECT_DOUBLE_EQ(config.local_search->parameter.epsilon, 1e-6);
  EXPECT_EQ(config.local_search->parameter.improvement, LsImprovement::kFirst);
  ASSERT_EQ(config.local_search->operators.size(), 1U);
  ASSERT_TRUE(std::holds_alternative<LsTwoOptParam>(config.local_search->operators[0]));
  EXPECT_EQ(std::get<LsTwoOptParam>(config.local_search->operators[0]).min_span_len, 3);
}

TEST_F(StraAlnsConfigTest, InvalidLocalSearchConfigIsDisabledWithoutThrowing) {
  // 内层解析失败只禁用, 不影响 alns 本身
  this->lua.script(R"(
    cfg = { local_search = { operators = { { code = "LsNotExist" } } } }
  )");
  const sol::table unknown_code_cfg = this->lua["cfg"];
  EXPECT_NO_THROW({
    const AlnsStrategyConfig config = parse_alns_strategy_config(unknown_code_cfg, this->logger);
    EXPECT_FALSE(config.local_search.has_value());
  });

  this->lua.script(R"(
    cfg = { local_search = 1 }
  )");
  const sol::table non_table_cfg = this->lua["cfg"];
  EXPECT_NO_THROW({
    const AlnsStrategyConfig config = parse_alns_strategy_config(non_table_cfg, this->logger);
    EXPECT_FALSE(config.local_search.has_value());
  });
}
