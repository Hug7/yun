/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <memory>
#include <sol/sol.hpp>
#include <string>
#include <variant>

#include "c_log.h"
#include "stra_alns_config.h"

namespace {

/**
 * @brief 全局随机种子解析测试夹具
 * @details logger 设为 off, 避免解析期间打印参数清单干扰测试输出
 */
class StraAlnsSeedConfigTest : public ::testing::Test {
 protected:
  void SetUp() override {
    this->lua.open_libraries(sol::lib::base, sol::lib::table);
    this->logger = LogManager::create("stra_alns_seed_config_test", "", "", "off");
  }

  sol::state lua;
  std::shared_ptr<spdlog::logger> logger;
};

}  // namespace

TEST_F(StraAlnsSeedConfigTest, GlobalSeedIsAddedToAlnsDefaultAndOperatorSeeds) {
  this->lua.script(R"(
    cfg = {
      ruin_operator_params = {
        { code = "RuinRandomRemovalLoad" },
        { code = "RuinWorstRemovalOrder", params = { seed = 7 } },
      },
      repair_operator_params = {
        { code = "RepairGreedy" },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger, 123);

  // 实际 ALNS 种子 = 默认 37 + global_seed 123
  EXPECT_EQ(config.parameter->seed, 37 + 123);
  ASSERT_EQ(config.ruin_operator_params.size(), 2U);
  const auto& load_param = std::get<AlnsRuinRandomRemovalLoadParam>(config.ruin_operator_params[0]);
  EXPECT_EQ(load_param.seed, 37 + config.parameter->seed);
  // 显式配置的算子种子与 ALNS 随机种子相加
  const auto& worst_param =
      std::get<AlnsRuinWorstRemovalOrderParam>(config.ruin_operator_params[1]);
  EXPECT_EQ(worst_param.seed, 7 + config.parameter->seed);
  ASSERT_EQ(config.repair_operator_params.size(), 1U);
  const auto& greedy_param = std::get<AlnsRepairGreedyParam>(config.repair_operator_params[0]);
  EXPECT_EQ(greedy_param.random_seed, 37 + config.parameter->seed);
}

TEST_F(StraAlnsSeedConfigTest, GlobalSeedIsAddedToExplicitAlnsSeed) {
  this->lua.script(R"(
    cfg = {
      seed = 9,
      ruin_operator_params = {
        { code = "RuinRandomRemovalLoad" },
        { code = "RuinWorstRemovalOrder", params = { seed = 7 } },
      },
      repair_operator_params = {
        { code = "RepairGreedy" },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger, 123);

  // 实际 ALNS 种子 = 策略中显式配置的 seed 9 + global_seed 123
  EXPECT_EQ(config.parameter->seed, 9 + 123);
  const auto& load_param = std::get<AlnsRuinRandomRemovalLoadParam>(config.ruin_operator_params[0]);
  EXPECT_EQ(load_param.seed, 37 + config.parameter->seed);
  const auto& worst_param =
      std::get<AlnsRuinWorstRemovalOrderParam>(config.ruin_operator_params[1]);
  EXPECT_EQ(worst_param.seed, 7 + config.parameter->seed);
  const auto& greedy_param = std::get<AlnsRepairGreedyParam>(config.repair_operator_params[0]);
  EXPECT_EQ(greedy_param.random_seed, 37 + config.parameter->seed);
}

TEST_F(StraAlnsSeedConfigTest, RandomLoadRemovalParamIsParsedFromLua) {
  this->lua.script(R"(
    cfg = {
      ruin_operator_params = {
        {
          code = "RuinRandomRemovalLoad",
          params = {
            min_rate = 0.2,
            max_rate = 0.5,
            shaw_min_rate = 0.05,
            shaw_max_rate = 0.1,
          },
        },
        { code = "RuinRandomRemovalLoad" },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger, 123);

  ASSERT_EQ(config.ruin_operator_params.size(), 2U);
  const auto& load_param = std::get<AlnsRuinRandomRemovalLoadParam>(config.ruin_operator_params[0]);
  // 未配置的算子种子 = 自身默认 37 + ALNS 随机种子
  EXPECT_EQ(load_param.seed, 37 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(load_param.min_rate, 0.2);
  EXPECT_DOUBLE_EQ(load_param.max_rate, 0.5);
  EXPECT_DOUBLE_EQ(load_param.shaw.min_rate, 0.05);
  EXPECT_DOUBLE_EQ(load_param.shaw.max_rate, 0.1);

  // 未配置的字段保持结构体默认值
  const AlnsRuinRandomRemovalLoadParam default_param{};
  const auto& bare_param = std::get<AlnsRuinRandomRemovalLoadParam>(config.ruin_operator_params[1]);
  EXPECT_EQ(bare_param.seed, 37 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(bare_param.min_rate, default_param.min_rate);
  EXPECT_DOUBLE_EQ(bare_param.max_rate, default_param.max_rate);
  EXPECT_DOUBLE_EQ(bare_param.shaw.max_rate, default_param.shaw.max_rate);
}

TEST_F(StraAlnsSeedConfigTest, RandomSegmentRemovalParamIsParsedFromLua) {
  this->lua.script(R"(
    cfg = {
      ruin_operator_params = {
        {
          code = "RuinRandomSegmentRemoval",
          params = {
            min_rate = 0.2,
            max_rate = 0.5,
            max_ruin_load_count = 3,
          },
        },
        { code = "RuinRandomSegmentRemoval" },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger, 123);

  ASSERT_EQ(config.ruin_operator_params.size(), 2U);
  const auto& segment_param =
      std::get<AlnsRuinRandomSegmentRemovalParam>(config.ruin_operator_params[0]);
  // 未配置的算子种子 = 自身默认 37 + ALNS 随机种子
  EXPECT_EQ(segment_param.seed, 37 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(segment_param.min_rate, 0.2);
  EXPECT_DOUBLE_EQ(segment_param.max_rate, 0.5);
  EXPECT_EQ(segment_param.max_ruin_load_count, 3);

  // 未配置的字段保持结构体默认值
  const AlnsRuinRandomSegmentRemovalParam default_param{};
  const auto& bare_param =
      std::get<AlnsRuinRandomSegmentRemovalParam>(config.ruin_operator_params[1]);
  EXPECT_EQ(bare_param.seed, 37 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(bare_param.min_rate, default_param.min_rate);
  EXPECT_DOUBLE_EQ(bare_param.max_rate, default_param.max_rate);
  EXPECT_EQ(bare_param.max_ruin_load_count, default_param.max_ruin_load_count);
}

TEST_F(StraAlnsSeedConfigTest, NoiseGreedyWithoutSeedAddsAlnsSeedToDefaultSeed) {
  this->lua.script(R"(
    cfg = {
      repair_operator_params = {
        { code = "RepairNoiseGreedy" },
        { code = "RepairNoiseGreedy", params = { random_seed = 7, noise_strength = 0.4 } },
      },
    }
  )");
  const sol::table cfg = this->lua["cfg"];

  const AlnsStrategyConfig config = parse_alns_strategy_config(cfg, this->logger, 123);

  ASSERT_EQ(config.repair_operator_params.size(), 2U);
  const auto& unset_param = std::get<AlnsRepairNoiseGreedyParam>(config.repair_operator_params[0]);
  // 未配置的算子种子 = 自身默认 37 + ALNS 随机种子
  EXPECT_EQ(unset_param.random_seed, 37 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(unset_param.noise_strength, 0.1);
  EXPECT_DOUBLE_EQ(unset_param.min_noise_scale, 1.0);

  // 显式配置的种子与 ALNS 随机种子相加, 未配置的字段保持结构体默认值
  const auto& explicit_param =
      std::get<AlnsRepairNoiseGreedyParam>(config.repair_operator_params[1]);
  EXPECT_EQ(explicit_param.random_seed, 7 + config.parameter->seed);
  EXPECT_DOUBLE_EQ(explicit_param.noise_strength, 0.4);
  EXPECT_DOUBLE_EQ(explicit_param.min_noise_scale, 1.0);
}
