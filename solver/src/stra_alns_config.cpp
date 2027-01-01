/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "stra_alns_config.h"

#include <algorithm>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "c_enum_utils.h"

namespace {
/**
 * @brief ALNS 全局参数在 Lua 中的字段集合
 */
class AlnsParameterLuaField {
 public:
  static constexpr const char* kWorkerCount = "worker_count";
  static constexpr const char* kMaxIter = "max_iter";
  static constexpr const char* kMaxSubIter = "max_sub_iter";
  static constexpr const char* kMaxUnimprovedIter = "max_unimproved_iter";
  static constexpr const char* kMaxStagnateIter = "max_stagnate_iter";
  static constexpr const char* kPrintLogIntervalIter = "print_log_interval_iter";
  static constexpr const char* kMaxRunningTimeSec = "max_running_time_sec";
  static constexpr const char* kOperatorLearningFactor = "operator_learning_factor";
  static constexpr const char* kOperatorInitialWeight = "operator_initial_weight";
  static constexpr const char* kOperatorMinWeight = "operator_min_weight";
  static constexpr const char* kOperatorWeightUpdateIntervalIter =
      "operator_weight_update_interval_iter";
  static constexpr const char* kPrintOperatorStatistics = "print_operator_statistics";
  static constexpr const char* kInitialTemperature = "initial_temperature";
  static constexpr const char* kMinTemperature = "min_temperature";
  static constexpr const char* kAnnealingFactor = "annealing_factor";
  static constexpr const char* kSeed = "seed";
};

/**
 * @brief ALNS 算子配置在 Lua 中的字段集合
 */
class AlnsOperatorLuaField {
 public:
  static constexpr const char* kRuinOperatorParams = "ruin_operator_params";
  static constexpr const char* kRepairOperatorParams = "repair_operator_params";
  static constexpr const char* kOperatorCode = "code";
  static constexpr const char* kOperatorParams = "params";
};

/**
 * @brief ALNS 内嵌 local search 在 Lua 中的字段集合
 */
class AlnsLocalSearchLuaField {
 public:
  static constexpr const char* kLocalSearch = "local_search";
};

/**
 * @brief ruin 算子`RuinRandomRemovalLoad`的参数在 Lua 中的字段集合
 */
class AlnsRuinRandomRemovalLoadLuaField {
 public:
  static constexpr const char* kSeed = "seed";
  static constexpr const char* kMinRate = "min_rate";
  static constexpr const char* kMaxRate = "max_rate";
};

/**
 * @brief ruin 算子`RuinRandomRemovalOrder`的参数在 Lua 中的字段集合
 */
class AlnsRuinRandomRemovalOrderLuaField {
 public:
  static constexpr const char* kSeed = "seed";
  static constexpr const char* kMinRate = "min_rate";
  static constexpr const char* kMaxRate = "max_rate";
};

/**
 * @brief ruin 算子`RuinWorstRemovalOrder`的参数在 Lua 中的字段集合
 */
class AlnsRuinWorstRemovalOrderLuaField {
 public:
  static constexpr const char* kSeed = "seed";
  static constexpr const char* kMinRate = "min_rate";
  static constexpr const char* kMaxRate = "max_rate";
  static constexpr const char* kNoiseExponent = "noise_exponent";
};

/**
 * @brief ruin 算子`RuinRandomSegmentRemoval`的参数在 Lua 中的字段集合
 */
class AlnsRuinRandomSegmentRemovalLuaField {
 public:
  static constexpr const char* kSeed = "seed";
  static constexpr const char* kMinRate = "min_rate";
  static constexpr const char* kMaxRate = "max_rate";
  static constexpr const char* kMaxRuinLoadCount = "max_ruin_load_count";
};

/**
 * @brief ruin 算子 Shaw 补选的参数在 Lua 中的字段集合
 */
class AlnsRuinShawRemovalLuaField {
 public:
  static constexpr const char* kMinRate = "shaw_min_rate";
  static constexpr const char* kMaxRate = "shaw_max_rate";
  static constexpr const char* kNoiseExponent = "shaw_noise_exponent";
  static constexpr const char* kSpatialWeight = "shaw_spatial_weight";
  static constexpr const char* kTimeWeight = "shaw_time_weight";
};

/**
 * @brief repair 算子`RepairGreedy`的参数在 Lua 中的字段集合
 */
class AlnsRepairGreedyLuaField {
 public:
  static constexpr const char* kRandomSeed = "random_seed";
  static constexpr const char* kTopRate = "top_rate";
};

/**
 * @brief repair 算子`RepairRegretK`的参数在 Lua 中的字段集合
 */
class AlnsRepairRegretKLuaField {
 public:
  static constexpr const char* kRegretK = "regret_k";
};

/**
 * @brief repair 算子`RepairNoiseGreedy`的参数在 Lua 中的字段集合
 */
class AlnsRepairNoiseGreedyLuaField {
 public:
  static constexpr const char* kRandomSeed = "random_seed";
  static constexpr const char* kNoiseStrength = "noise_strength";
  static constexpr const char* kMinNoiseScale = "min_noise_scale";
};

// ====== implement of parse_alns_parameter ======
std::unique_ptr<AlnsParameter> parse_alns_parameter(const sol::table& cfg,
                                                    const std::shared_ptr<spdlog::logger>& logger,
                                                    std::optional<int> global_seed) {
  auto alns_parameter = std::make_unique<AlnsParameter>();

  if (cfg[AlnsParameterLuaField::kWorkerCount].valid()) {
    const int worker_count = static_cast<int>(cfg[AlnsParameterLuaField::kWorkerCount]);
    if (worker_count == 0 || worker_count < -1) {
      throw std::invalid_argument("AlnsParameter: `worker_count` must be -1 (auto) or > 0");
    }
    const int n = std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
    if (worker_count >= n) {
      const int fallback_worker_count = std::max(1, n - 1);
      logger->warn(
          std::format("AlnsParameter: worker_count={} exceed the maximum number of parallel "
                      "execute {}, degrade the "
                      "number of threads to {}",
                      worker_count, n, fallback_worker_count));
      alns_parameter->worker_count = fallback_worker_count;
    } else {
      alns_parameter->worker_count = worker_count;
    }
  }
  if (cfg[AlnsParameterLuaField::kMaxIter].valid()) {
    alns_parameter->max_iter = static_cast<int>(cfg[AlnsParameterLuaField::kMaxIter]);
    if (alns_parameter->max_iter <= 0 || alns_parameter->max_iter > 10000) {
      throw std::invalid_argument("AlnsParameter: `max_iter` must be > 0 and <= 10000");
    }
  }
  if (cfg[AlnsParameterLuaField::kMaxSubIter].valid()) {
    alns_parameter->max_sub_iter = static_cast<int>(cfg[AlnsParameterLuaField::kMaxSubIter]);
    if (alns_parameter->max_sub_iter <= 0 || alns_parameter->max_sub_iter > 40) {
      throw std::invalid_argument("AlnsParameter: `max_sub_iter` must be > 0 and <= 40");
    }
  }
  if (cfg[AlnsParameterLuaField::kMaxUnimprovedIter].valid()) {
    alns_parameter->max_unimproved_iter =
        static_cast<int>(cfg[AlnsParameterLuaField::kMaxUnimprovedIter]);
    if (alns_parameter->max_unimproved_iter < 0) {
      throw std::invalid_argument("AlnsParameter: `max_unimproved_iter` must be >= 0");
    }
  }
  if (cfg[AlnsParameterLuaField::kMaxStagnateIter].valid()) {
    alns_parameter->max_stagnate_iter =
        static_cast<int>(cfg[AlnsParameterLuaField::kMaxStagnateIter]);
    if (alns_parameter->max_stagnate_iter <= 0) {
      throw std::invalid_argument("AlnsParameter: `max_stagnate_iter` must be > 0");
    }
  }
  if (cfg[AlnsParameterLuaField::kPrintLogIntervalIter].valid()) {
    alns_parameter->print_log_interval_iter =
        static_cast<int>(cfg[AlnsParameterLuaField::kPrintLogIntervalIter]);
    if (alns_parameter->print_log_interval_iter <= 0) {
      throw std::invalid_argument("AlnsParameter: `print_log_interval_iter` must be > 0");
    }
  }
  if (cfg[AlnsParameterLuaField::kMaxRunningTimeSec].valid()) {
    alns_parameter->max_running_time_sec =
        static_cast<int>(cfg[AlnsParameterLuaField::kMaxRunningTimeSec]);
    if (alns_parameter->max_running_time_sec <= 0) {
      throw std::invalid_argument("AlnsParameter: `max_running_time_sec` must be > 0");
    }
  }
  if (cfg[AlnsParameterLuaField::kOperatorLearningFactor].valid()) {
    alns_parameter->operator_learning_factor =
        static_cast<double>(cfg[AlnsParameterLuaField::kOperatorLearningFactor]);
    if (alns_parameter->operator_learning_factor <= 0 ||
        alns_parameter->operator_learning_factor >= 1.0) {
      throw std::invalid_argument("AlnsParameter: `operator_learning_factor` must be > 0 and < 1");
    }
  }

  if (cfg[AlnsParameterLuaField::kOperatorInitialWeight].valid()) {
    alns_parameter->operator_initial_weight =
        static_cast<double>(cfg[AlnsParameterLuaField::kOperatorInitialWeight]);
    if (alns_parameter->operator_initial_weight <= 0) {
      throw std::invalid_argument("AlnsParameter: `operator_initial_weight` must be > 0");
    }
  }

  if (cfg[AlnsParameterLuaField::kOperatorMinWeight].valid()) {
    alns_parameter->operator_min_weight =
        static_cast<double>(cfg[AlnsParameterLuaField::kOperatorMinWeight]);
    if (alns_parameter->operator_min_weight <= 0) {
      throw std::invalid_argument("AlnsParameter: `operator_min_weight` must be > 0");
    }
  }
  if (alns_parameter->operator_min_weight >= alns_parameter->operator_initial_weight) {
    throw std::invalid_argument(
        "AlnsParameter: `operator_min_weight` must be < `operator_initial_weight`");
  }

  if (cfg[AlnsParameterLuaField::kOperatorWeightUpdateIntervalIter].valid()) {
    alns_parameter->operator_weight_update_interval_iter =
        static_cast<int>(cfg[AlnsParameterLuaField::kOperatorWeightUpdateIntervalIter]);
    if (alns_parameter->operator_weight_update_interval_iter <= 0 ||
        alns_parameter->operator_weight_update_interval_iter > 20) {
      throw std::invalid_argument(
          "AlnsParameter: `operator_weight_update_interval_iter` must be > 0 and < 20");
    }
  }

  if (cfg[AlnsParameterLuaField::kPrintOperatorStatistics].valid()) {
    const sol::object print_operator_statistics =
        cfg[AlnsParameterLuaField::kPrintOperatorStatistics];
    if (!print_operator_statistics.is<bool>()) {
      throw std::invalid_argument("AlnsParameter: `print_operator_statistics` must be a boolean");
    }
    alns_parameter->print_operator_statistics = print_operator_statistics.as<bool>();
  }

  if (cfg[AlnsParameterLuaField::kInitialTemperature].valid()) {
    alns_parameter->initial_temperature =
        static_cast<double>(cfg[AlnsParameterLuaField::kInitialTemperature]);
  }
  if (cfg[AlnsParameterLuaField::kMinTemperature].valid()) {
    alns_parameter->min_temperature =
        static_cast<double>(cfg[AlnsParameterLuaField::kMinTemperature]);
  }
  if (cfg[AlnsParameterLuaField::kAnnealingFactor].valid()) {
    alns_parameter->annealing_factor =
        static_cast<double>(cfg[AlnsParameterLuaField::kAnnealingFactor]);
  }
  if (cfg[AlnsParameterLuaField::kSeed].valid()) {
    alns_parameter->seed = static_cast<int>(cfg[AlnsParameterLuaField::kSeed]);
  }
  alns_parameter->seed += global_seed.value_or(0);

  // metropolis 使用相对温度: P = exp(-delta / (tau * f0)), tau 无量纲
  // 因此要求 0 < tau_end <= tau_0, 且 tau_0 不应大于 1
  if (alns_parameter->initial_temperature <= 0) {
    throw std::invalid_argument("AlnsParameter: `initial_temperature` (tau_0) must be > 0");
  }
  if (alns_parameter->min_temperature <= 0) {
    throw std::invalid_argument("AlnsParameter: `min_temperature` (tau_end) must be > 0");
  }
  if (alns_parameter->min_temperature > alns_parameter->initial_temperature) {
    throw std::invalid_argument(
        "AlnsParameter: `min_temperature` (tau_end) must not exceed `initial_temperature` (tau_0)");
  }
  if (alns_parameter->initial_temperature > 1.0) {
    logger->warn(
        std::format("AlnsParameter: initial_temperature={} looks like an absolute temperature. It "
                    "is now a dimensionless relative temperature tau_0, expected in [1e-3, 1e-1]",
                    alns_parameter->initial_temperature));
  }
  if (alns_parameter->annealing_factor > 0 && alns_parameter->annealing_factor >= 1.0) {
    throw std::invalid_argument(
        "AlnsParameter: `annealing_factor` must be in (0, 1), or <= 0 to derive it automatically");
  }

  logger->info(
      "{}",
      std::format(
          "alns parameters:\n"
          "  worker_count={}\n"
          "  max_iter={}\n"
          "  max_sub_iter={}\n"
          "  max_unimproved_iter={}\n"
          "  max_stagnate_iter={}\n"
          "  print_log_interval_iter={}\n"
          "  max_running_time_sec={}\n"
          "  operator_learning_factor={}\n"
          "  operator_initial_weight={}\n"
          "  operator_min_weight={}\n"
          "  operator_weight_update_interval_iter={}\n"
          "  print_operator_statistics={}\n"
          "  initial_temperature={}\n"
          "  min_temperature={}\n"
          "  annealing_factor={}\n"
          "  seed={}",
          alns_parameter->worker_count, alns_parameter->max_iter, alns_parameter->max_sub_iter,
          alns_parameter->max_unimproved_iter, alns_parameter->max_stagnate_iter,
          alns_parameter->print_log_interval_iter, alns_parameter->max_running_time_sec,
          alns_parameter->operator_learning_factor, alns_parameter->operator_initial_weight,
          alns_parameter->operator_min_weight, alns_parameter->operator_weight_update_interval_iter,
          alns_parameter->print_operator_statistics, alns_parameter->initial_temperature,
          alns_parameter->min_temperature, alns_parameter->annealing_factor, alns_parameter->seed));

  return alns_parameter;
}

// ====== implement of operator parameter parsing ======
/**
 * @brief 解析 ruin 算子 Shaw 补选的参数
 */
void parse_ruin_shaw_removal_param(const sol::table& params, AlnsRuinShawRemovalParam& shaw);

/**
 * @brief 解析 ruin 算子`RuinRandomRemovalLoad`的结构化参数
 */
AlnsRuinRandomRemovalLoadParam parse_ruin_random_removal_load_param(const sol::table& params,
                                                                    int alns_seed) {
  AlnsRuinRandomRemovalLoadParam operator_param;
  if (params[AlnsRuinRandomRemovalLoadLuaField::kSeed].valid()) {
    operator_param.seed = static_cast<int>(params[AlnsRuinRandomRemovalLoadLuaField::kSeed]);
  }
  if (params[AlnsRuinRandomRemovalLoadLuaField::kMinRate].valid()) {
    operator_param.min_rate =
        static_cast<double>(params[AlnsRuinRandomRemovalLoadLuaField::kMinRate]);
  }
  if (params[AlnsRuinRandomRemovalLoadLuaField::kMaxRate].valid()) {
    operator_param.max_rate =
        static_cast<double>(params[AlnsRuinRandomRemovalLoadLuaField::kMaxRate]);
  }
  parse_ruin_shaw_removal_param(params, operator_param.shaw);
  operator_param.seed += alns_seed;
  return operator_param;
}

/**
 * @brief 解析 ruin 算子 Shaw 补选的参数
 */
void parse_ruin_shaw_removal_param(const sol::table& params, AlnsRuinShawRemovalParam& shaw) {
  if (params[AlnsRuinShawRemovalLuaField::kMinRate].valid()) {
    shaw.min_rate = static_cast<double>(params[AlnsRuinShawRemovalLuaField::kMinRate]);
  }
  if (params[AlnsRuinShawRemovalLuaField::kMaxRate].valid()) {
    shaw.max_rate = static_cast<double>(params[AlnsRuinShawRemovalLuaField::kMaxRate]);
  }
  if (params[AlnsRuinShawRemovalLuaField::kNoiseExponent].valid()) {
    shaw.noise_exponent = static_cast<double>(params[AlnsRuinShawRemovalLuaField::kNoiseExponent]);
  }
  if (params[AlnsRuinShawRemovalLuaField::kSpatialWeight].valid()) {
    shaw.spatial_weight = static_cast<double>(params[AlnsRuinShawRemovalLuaField::kSpatialWeight]);
  }
  if (params[AlnsRuinShawRemovalLuaField::kTimeWeight].valid()) {
    shaw.time_weight = static_cast<double>(params[AlnsRuinShawRemovalLuaField::kTimeWeight]);
  }
}

/**
 * @brief 解析 ruin 算子`RuinRandomRemovalOrder`的结构化参数
 */
AlnsRuinRandomRemovalOrderParam parse_ruin_random_removal_order_param(const sol::table& params,
                                                                      int alns_seed) {
  AlnsRuinRandomRemovalOrderParam operator_param;
  if (params[AlnsRuinRandomRemovalOrderLuaField::kSeed].valid()) {
    operator_param.seed = static_cast<int>(params[AlnsRuinRandomRemovalOrderLuaField::kSeed]);
  }
  if (params[AlnsRuinRandomRemovalOrderLuaField::kMinRate].valid()) {
    operator_param.min_rate =
        static_cast<double>(params[AlnsRuinRandomRemovalOrderLuaField::kMinRate]);
  }
  if (params[AlnsRuinRandomRemovalOrderLuaField::kMaxRate].valid()) {
    operator_param.max_rate =
        static_cast<double>(params[AlnsRuinRandomRemovalOrderLuaField::kMaxRate]);
  }
  parse_ruin_shaw_removal_param(params, operator_param.shaw);
  operator_param.seed += alns_seed;

  return operator_param;
}

/**
 * @brief 解析 ruin 算子`RuinWorstRemovalOrder`的结构化参数
 */
AlnsRuinWorstRemovalOrderParam parse_ruin_worst_removal_order_param(const sol::table& params,
                                                                    int alns_seed) {
  AlnsRuinWorstRemovalOrderParam operator_param;
  if (params[AlnsRuinWorstRemovalOrderLuaField::kSeed].valid()) {
    operator_param.seed = static_cast<int>(params[AlnsRuinWorstRemovalOrderLuaField::kSeed]);
  }
  if (params[AlnsRuinWorstRemovalOrderLuaField::kMinRate].valid()) {
    operator_param.min_rate =
        static_cast<double>(params[AlnsRuinWorstRemovalOrderLuaField::kMinRate]);
  }
  if (params[AlnsRuinWorstRemovalOrderLuaField::kMaxRate].valid()) {
    operator_param.max_rate =
        static_cast<double>(params[AlnsRuinWorstRemovalOrderLuaField::kMaxRate]);
  }
  if (params[AlnsRuinWorstRemovalOrderLuaField::kNoiseExponent].valid()) {
    operator_param.noise_exponent =
        static_cast<double>(params[AlnsRuinWorstRemovalOrderLuaField::kNoiseExponent]);
  }
  parse_ruin_shaw_removal_param(params, operator_param.shaw);
  operator_param.seed += alns_seed;

  return operator_param;
}

/**
 * @brief 解析 ruin 算子`RuinRandomSegmentRemoval`的结构化参数
 */
AlnsRuinRandomSegmentRemovalParam parse_ruin_random_segment_removal_param(const sol::table& params,
                                                                          int alns_seed) {
  AlnsRuinRandomSegmentRemovalParam operator_param;
  if (params[AlnsRuinRandomSegmentRemovalLuaField::kSeed].valid()) {
    operator_param.seed = static_cast<int>(params[AlnsRuinRandomSegmentRemovalLuaField::kSeed]);
  }
  if (params[AlnsRuinRandomSegmentRemovalLuaField::kMinRate].valid()) {
    operator_param.min_rate =
        static_cast<double>(params[AlnsRuinRandomSegmentRemovalLuaField::kMinRate]);
  }
  if (params[AlnsRuinRandomSegmentRemovalLuaField::kMaxRate].valid()) {
    operator_param.max_rate =
        static_cast<double>(params[AlnsRuinRandomSegmentRemovalLuaField::kMaxRate]);
  }
  if (params[AlnsRuinRandomSegmentRemovalLuaField::kMaxRuinLoadCount].valid()) {
    operator_param.max_ruin_load_count =
        static_cast<int>(params[AlnsRuinRandomSegmentRemovalLuaField::kMaxRuinLoadCount]);
  }
  parse_ruin_shaw_removal_param(params, operator_param.shaw);
  operator_param.seed += alns_seed;

  return operator_param;
}

/**
 * @brief 解析 repair 算子`RepairGreedy`的结构化参数
 */
AlnsRepairGreedyParam parse_repair_greedy_param(const sol::table& params, int alns_seed) {
  AlnsRepairGreedyParam operator_param;
  if (params[AlnsRepairGreedyLuaField::kRandomSeed].valid()) {
    operator_param.random_seed = static_cast<int>(params[AlnsRepairGreedyLuaField::kRandomSeed]);
  }
  if (params[AlnsRepairGreedyLuaField::kTopRate].valid()) {
    operator_param.top_rate = static_cast<double>(params[AlnsRepairGreedyLuaField::kTopRate]);
  }
  operator_param.random_seed += alns_seed;
  return operator_param;
}

/**
 * @brief 解析 repair 算子`RepairRegretK`的结构化参数
 */
AlnsRepairRegretKParam parse_repair_regret_k_param(const sol::table& params) {
  AlnsRepairRegretKParam operator_param;
  if (params[AlnsRepairRegretKLuaField::kRegretK].valid()) {
    operator_param.regret_k = static_cast<int>(params[AlnsRepairRegretKLuaField::kRegretK]);
  }
  return operator_param;
}

/**
 * @brief 解析 repair 算子`RepairNoiseGreedy`的结构化参数
 */
AlnsRepairNoiseGreedyParam parse_repair_noise_greedy_param(const sol::table& params,
                                                           int alns_seed) {
  AlnsRepairNoiseGreedyParam operator_param;
  if (params[AlnsRepairNoiseGreedyLuaField::kRandomSeed].valid()) {
    operator_param.random_seed =
        static_cast<int>(params[AlnsRepairNoiseGreedyLuaField::kRandomSeed]);
  }
  if (params[AlnsRepairNoiseGreedyLuaField::kNoiseStrength].valid()) {
    operator_param.noise_strength =
        static_cast<double>(params[AlnsRepairNoiseGreedyLuaField::kNoiseStrength]);
  }
  if (params[AlnsRepairNoiseGreedyLuaField::kMinNoiseScale].valid()) {
    operator_param.min_noise_scale =
        static_cast<double>(params[AlnsRepairNoiseGreedyLuaField::kMinNoiseScale]);
  }
  operator_param.random_seed += alns_seed;
  return operator_param;
}

/**
 * @brief 按 code 分发 ruin 算子的结构化参数, code 按枚举规范名匹配, 忽略 ASCII 大小写
 */
AlnsRuinOperatorParam parse_ruin_operator_param(const std::string& code, const sol::table& params,
                                                int alns_seed) {
  const auto invalid_code = [&code]() {
    return std::invalid_argument("Invalid AlnsRuinOperatorCode = " + code + ", valid values: " +
                                 EnumUtil::valid_names<AlnsRuinOperatorCode>());
  };
  const auto operator_code = EnumUtil::parse_ignore_case<AlnsRuinOperatorCode>(code);
  if (!operator_code.has_value()) {
    throw invalid_code();
  }
  switch (*operator_code) {
    case AlnsRuinOperatorCode::kRuinRandomRemovalLoad:
      return parse_ruin_random_removal_load_param(params, alns_seed);
    case AlnsRuinOperatorCode::kRuinRandomRemovalOrder:
      return parse_ruin_random_removal_order_param(params, alns_seed);
    case AlnsRuinOperatorCode::kRuinWorstRemovalOrder:
      return parse_ruin_worst_removal_order_param(params, alns_seed);
    case AlnsRuinOperatorCode::kRuinRandomSegmentRemoval:
      return parse_ruin_random_segment_removal_param(params, alns_seed);
  }
  throw invalid_code();
}

/**
 * @brief 按 code 分发 repair 算子的结构化参数, code 按枚举规范名匹配, 忽略 ASCII 大小写
 */
AlnsRepairOperatorParam parse_repair_operator_param(const std::string& code,
                                                    const sol::table& params, int alns_seed) {
  const auto invalid_code = [&code]() {
    return std::invalid_argument("Invalid AlnsRepairOperatorCode = " + code + ", valid values: " +
                                 EnumUtil::valid_names<AlnsRepairOperatorCode>());
  };
  const auto operator_code = EnumUtil::parse_ignore_case<AlnsRepairOperatorCode>(code);
  if (!operator_code.has_value()) {
    throw invalid_code();
  }
  switch (*operator_code) {
    case AlnsRepairOperatorCode::kRepairGreedy:
      return parse_repair_greedy_param(params, alns_seed);
    case AlnsRepairOperatorCode::kRepairRegretK:
      return parse_repair_regret_k_param(params);
    case AlnsRepairOperatorCode::kRepairNoiseGreedy:
      return parse_repair_noise_greedy_param(params, alns_seed);
  }
  throw invalid_code();
}

/**
 * @brief 取算子的 params 表, 字段缺失时返回空表, 存在但不是表时报错
 */
sol::table get_operator_params(const sol::table& item) {
  const sol::object obj = item[AlnsOperatorLuaField::kOperatorParams];
  if (!obj.valid()) {
    return sol::table(item.lua_state(), sol::create);
  }
  if (!obj.is<sol::table>()) {
    throw std::runtime_error(std::string(AlnsOperatorLuaField::kOperatorParams) +
                             " must be a table");
  }
  return obj.as<sol::table>();
}

/**
 * @brief 解析一个算子数组
 * @tparam OperatorParam ruin / repair 的结构化参数 variant
 * @param cfg lua 配置表
 * @param array_field 算子数组在 lua 中的字段名
 * @param parse_operator_param 单个算子的 code+params 转换函数
 * @param alns_seed ALNS 随机种子, 加到每个算子的自身种子上
 * @details 数组缺失时返回空; 数组元素不是表时跳过, 与旧实现保持一致
 */
template <typename OperatorParam, typename ParseOperatorParam>
std::vector<OperatorParam> parse_operator_params(const sol::table& cfg, const char* array_field,
                                                 ParseOperatorParam&& parse_operator_param,
                                                 int alns_seed) {
  std::vector<OperatorParam> operator_params;
  if (!cfg[array_field].valid()) {
    return operator_params;
  }
  const sol::table items = cfg[array_field].get<sol::table>();
  items.for_each([&](const sol::object& key, const sol::object& value) {
    // key = 1, 2, 3... (数组下标)
    // value = 每个元素 table
    if (!value.is<sol::table>()) {
      return;  // 跳过非表元素
    }
    const sol::table item = value.as<sol::table>();
    if (!item.valid()) {
      return;  // 防御: 跳过非表元素
    }
    const auto missing_code_error = [&]() {
      return std::runtime_error(std::string(array_field) + "[" + std::to_string(key.as<int>()) +
                                "]: missing '" + AlnsOperatorLuaField::kOperatorCode + "'");
    };
    // 取 code（必填）: 先判类型, 避免 sol2 把 nil 往 string 转换时 panic
    const sol::object code_object = item[AlnsOperatorLuaField::kOperatorCode];
    if (code_object.get_type() != sol::type::string) {
      throw missing_code_error();
    }
    const std::string code = code_object.as<std::string>();
    if (code.empty()) {
      throw missing_code_error();
    }
    // 取 params（可选，缺省给空表）并转换成结构化参数
    operator_params.push_back(parse_operator_param(code, get_operator_params(item), alns_seed));
  });
  return operator_params;
}

/**
 * @brief 解析 alns 的 local search 子表
 * @return local search 配置; 键缺失 / 解析失败时为空 optional
 * @details 解析失败只告警并禁用, 不拖垮 alns
 */
std::optional<LsStrategyConfig> parse_local_search_config(
    const sol::table& cfg, const std::shared_ptr<spdlog::logger>& logger) {
  try {
    const sol::object local_search_object = cfg[AlnsLocalSearchLuaField::kLocalSearch];
    if (!local_search_object.valid() || local_search_object.get_type() == sol::type::lua_nil) {
      return std::nullopt;
    }
    if (local_search_object.get_type() != sol::type::table) {
      throw std::invalid_argument(std::string("alns: `") + AlnsLocalSearchLuaField::kLocalSearch +
                                  "` must be a table");
    }
    const sol::table local_search_cfg = local_search_object.as<sol::table>();
    return parse_local_search_strategy_config(local_search_object, LsParameter{}, logger);
  } catch (const std::invalid_argument& e) {
    // 配置非法时禁用内嵌 local search, 保证 alns 本身照常运行
    logger->warn("alns: local search disabled: {}", e.what());
    return std::nullopt;
  }
}
}  // namespace

// ====== implement of parse_alns_strategy_config ======
AlnsStrategyConfig parse_alns_strategy_config(const sol::table& cfg,
                                              const std::shared_ptr<spdlog::logger>& logger,
                                              std::optional<int> global_seed) {
  AlnsStrategyConfig config;
  // 全局参数
  config.parameter = parse_alns_parameter(cfg, logger, global_seed);
  // 算子随机种子 = 算子自身种子（未配置时取默认值）+ ALNS 随机种子
  const int alns_seed = config.parameter->seed;
  // 算子参数
  config.ruin_operator_params = parse_operator_params<AlnsRuinOperatorParam>(
      cfg, AlnsOperatorLuaField::kRuinOperatorParams, parse_ruin_operator_param, alns_seed);
  config.repair_operator_params = parse_operator_params<AlnsRepairOperatorParam>(
      cfg, AlnsOperatorLuaField::kRepairOperatorParams, parse_repair_operator_param, alns_seed);
  // 内嵌 local search 参数, 默认关闭
  config.local_search = parse_local_search_config(cfg, logger);
  return config;
}
