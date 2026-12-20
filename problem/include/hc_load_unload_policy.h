/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "hc_constraint.h"

/**
 * @brief 硬约束-装卸策略FILO
 */
class HcLoadUnloadPolicyFILO : public HardConstraint {
 public:
  HcLoadUnloadPolicyFILO()
      : HardConstraint(HardConstrCode::kLoadUnloadPolicyFILO, 0, true, false) {}

  HardConstrScore eval(Load* load) override;
};

/**
 * @brief 硬约束-装卸策略FIFO
 */
class HcLoadUnloadPolicyFIFO : public HardConstraint {
 public:
  HcLoadUnloadPolicyFIFO()
      : HardConstraint(HardConstrCode::kLoadUnloadPolicyFIFO, 0, true, false) {}

  HardConstrScore eval(Load* load) override;
};

/**
 * @brief 校验车次是否满足装载规则
 * @param load 车次
 * @param fifo 是否为 FIFO
 * @return 是否符合 FIFO or FILO
 */
bool satisfies_load_unload_policy(const Load* load, bool fifo);