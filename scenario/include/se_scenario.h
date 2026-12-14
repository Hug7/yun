/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <memory>

#include "bdm_cargo_order.h"
#include "bdm_carrier.h"
#include "bdm_charge.h"
#include "bdm_dimension.h"
#include "bdm_dist_matrix.h"
#include "bdm_label.h"
#include "bdm_location.h"
#include "bdm_vehicle_model.h"

/**
 * @brief 场景
 * @details 基础数据集合。设计原则约定：数据在加载+预处理后不应被修改
 */
class Scenario {
 public:
  /**
   * @brief 维度管理器
   */
  std::unique_ptr<DimensionManager> dim_manager;
  /**
   * @brief 标签管理器
   */
  std::unique_ptr<LabelManager> label_manager;
  /**
   * @brief 车型管理器
   */
  std::unique_ptr<VehicleModelManager> vehicle_model_manager;
  /**
   * @brief 承运商管理器
   */
  std::unique_ptr<CarrierManager> carrier_manager;
  /**
   * @brief 位置管理器
   */
  std::unique_ptr<LocationManager> location_manager;
  /**
   * @brief 距离矩阵管理器
   */
  std::unique_ptr<DistMatrixManager> dist_matrix_manager;
  /**
   * @brief 货物订单管理器
   */
  std::unique_ptr<CargoOrderManager> cargo_order_manager;
  /**
   * @brief 计费管理器
   */
  std::unique_ptr<ChargeManager> charge_manager;

  Scenario() = default;

  ~Scenario() = default;
};
