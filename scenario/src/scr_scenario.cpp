/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <filesystem>

#include "c_file_utils.h"
#include "scr_standard_csv_reader.h"
#include "se_scenario.h"

std::unique_ptr<Scenario> StandardCsvReader::loading_scenario() {
  this->logger->info("Loading scenario from files path: {}", this->root_dir);
  if (!FileUtils::file_exists(this->root_dir)) {
    this->logger->error("The files path {} is not exists!", this->root_dir);
    throw std::filesystem::filesystem_error(
        this->root_dir, std::error_code(static_cast<int>(std::errc::no_such_file_or_directory),
                                        std::generic_category()));
  }
  // 读取维度管理器
  auto dim_manager = this->loading_dimension();
  // 读取标签管理器
  auto label_manager = this->loading_label();
  // 读取站点管理器
  auto location_manager = this->loading_location(label_manager.get(), dim_manager.get());
  // 读取work plan
  this->loading_work_plan(location_manager.get(), dim_manager.get());
  // 读取距离矩阵
  auto dist_matrix_manager = this->loading_dist_matrix(location_manager.get());
  // 读取车型管理器
  auto vehicle_model_manager = this->loading_vehicle_model(dim_manager.get(), label_manager.get(),
                                                           dist_matrix_manager.get());
  // 读取承运商
  auto carrier_manager = this->loading_carrier(label_manager.get());
  // 读取车辆
  this->loading_vehicle(carrier_manager.get(), vehicle_model_manager.get(), location_manager.get());
  // 读取计费表（依赖车型、承运商、站点与车辆索引）
  auto charge_manager =
      this->loading_charge(dim_manager.get(), label_manager.get(), carrier_manager.get(),
                           vehicle_model_manager.get(), location_manager.get());
  // 读取可用车辆
  this->loading_available_vehicle(carrier_manager.get(), location_manager.get());
  // 读取订单
  auto cargo_order_manager =
      this->loading_cargo_order(location_manager.get(), dim_manager.get(), label_manager.get());

  this->logger->info("Loading scenario finished!");

  // 构造模型
  auto scenario = std::make_unique<Scenario>();
  scenario->dim_manager = std::move(dim_manager);
  scenario->label_manager = std::move(label_manager);
  scenario->location_manager = std::move(location_manager);
  scenario->vehicle_model_manager = std::move(vehicle_model_manager);
  scenario->dist_matrix_manager = std::move(dist_matrix_manager);
  scenario->carrier_manager = std::move(carrier_manager);
  scenario->cargo_order_manager = std::move(cargo_order_manager);
  scenario->charge_manager = std::move(charge_manager);

  return scenario;
}
