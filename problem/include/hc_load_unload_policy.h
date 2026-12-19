/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "hc_constraint.h"

/**
 * @brief 判断 load 的节点链是否满足装卸策略
 */
bool satisfies_load_unload_policy(const Load* load, LoadUnloadPolicyType policy);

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
