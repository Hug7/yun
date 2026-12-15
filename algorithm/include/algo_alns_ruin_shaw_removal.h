/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <string>

/**
 * @brief ruin 算子 Shaw 补选的参数
 * @details 关闭时(`max_rate == 0`)不参与移除, 也不消耗随机数
 */
struct AlnsRuinShawRemovalParam {
  /**
   * @brief Shaw 补选订单数的最小比例
   */
  double min_rate{0.0};
  /**
   * @brief Shaw 补选订单数的最大比例
   */
  double max_rate{0.0};
  /**
   * @brief Shaw 补选的贪心指数 p
   * @details 1 表示均匀随机, 越大越集中在与已选集合最相近的订单上
   */
  double noise_exponent{3.0};
  /**
   * @brief Shaw 补选的空间项权重
   */
  double spatial_weight{0.5};
  /**
   * @brief Shaw 补选的时间项权重
   */
  double time_weight{0.5};

  /**
   * @brief 是否启用 Shaw 补选
   */
  [[nodiscard]] bool enabled() const;

  /**
   * @brief 校验参数
   * @param operator_code 算子 code, 用于异常消息前缀
   * @throws std::invalid_argument 参数越界或组合非法
   */
  void validate(const std::string& operator_code) const;

  /**
   * @brief 格式化参数
   */
  [[nodiscard]] std::string format_parameters() const;
};
