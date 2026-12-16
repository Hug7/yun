/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdexcept>
#include <string>

#include "c_csv_utils.h"
#include "c_file_utils.h"
#include "c_rapidcsv.h"
#include "scr_standard_csv_reader.h"
#include "se_schema.h"

std::unique_ptr<VehicleModelManager> StandardCsvReader::loading_vehicle_model(
    DimensionManager* dimension_manager, LabelManager* label_manager,
    DistMatrixManager* dist_matrix_manager) const {
  // === loading VehicleModel.csv ===
  this->logger->info("Loading {} ...", VehicleModelSchema::kFileName);
  const std::string vehicle_model_file_path = this->root_dir + "/" + VehicleModelSchema::kFileName;
  FileUtils::file_exists(vehicle_model_file_path, VehicleModelSchema::kFileName);
  rapidcsv::Document vehicle_model_doc(vehicle_model_file_path);
  CsvUtils::check_column_exist(vehicle_model_doc, VehicleModelSchema::kHeaders,
                               VehicleModelSchema::kFileName);

  auto vehicle_model_manager = std::make_unique<VehicleModelManager>(
      dimension_manager, label_manager->vehicle_model_labelset.get());

  size_t vehicle_model_count = vehicle_model_doc.GetRowCount();
  for (size_t u = 0; u < vehicle_model_count; u++) {
    const std::string vehicle_model_code = vehicle_model_doc.GetCell<std::string>(
        VehicleModelSchema::kHeaders[VehicleModelSchema::kCode], u);
    const std::string vehicle_model_name = vehicle_model_doc.GetCell<std::string>(
        VehicleModelSchema::kHeaders[VehicleModelSchema::kName], u);
    const std::string dist_matrix_code_str = vehicle_model_doc.GetCell<std::string>(
        VehicleModelSchema::kHeaders[VehicleModelSchema::kDistMatrixCode], u);

    DistMatrixCode* dist_matrix_code =
        dist_matrix_manager->get_dist_matrix_code(dist_matrix_code_str);
    DistMatrix* dist_matrix = dist_matrix_manager->get_dist_matrix(dist_matrix_code);

    vehicle_model_manager->create_vehicle_model(vehicle_model_code, vehicle_model_name,
                                                dist_matrix_code, dist_matrix);
  }
  vehicle_model_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     VehicleModelSchema::kFileName, vehicle_model_count);

  // === loading VehicleModelDimensionValue.csv ===
  this->logger->info("Loading {} ...", VehicleModelDimensionValueSchema::kFileName);
  const std::string vehicle_model_dim_val_file_path =
      this->root_dir + "/" + VehicleModelDimensionValueSchema::kFileName;
  FileUtils::file_exists(vehicle_model_dim_val_file_path,
                         VehicleModelDimensionValueSchema::kFileName);
  rapidcsv::Document vehicle_model_dim_val_doc(vehicle_model_dim_val_file_path);
  CsvUtils::check_column_exist(vehicle_model_dim_val_doc,
                               VehicleModelDimensionValueSchema::kHeaders,
                               VehicleModelDimensionValueSchema::kFileName);

  size_t vehicle_model_dim_val_count = vehicle_model_dim_val_doc.GetRowCount();

  for (size_t u = 0; u < vehicle_model_dim_val_count; u++) {
    const std::string vehicle_model_code = vehicle_model_dim_val_doc.GetCell<std::string>(
        VehicleModelDimensionValueSchema::kHeaders
            [VehicleModelDimensionValueSchema::kVehicleModelCode],
        u);
    const std::string dimension_code = vehicle_model_dim_val_doc.GetCell<std::string>(
        VehicleModelDimensionValueSchema::kHeaders
            [VehicleModelDimensionValueSchema::kDimensionCode],
        u);
    const double dimension_value = vehicle_model_dim_val_doc.GetCell<double>(
        VehicleModelDimensionValueSchema::kHeaders
            [VehicleModelDimensionValueSchema::kDimensionValue],
        u);

    VehicleModel* vehicle_model = vehicle_model_manager->get_vehicle_model(vehicle_model_code);
    if (vehicle_model == nullptr) {
      throw std::runtime_error("Vehicle model not found: " + vehicle_model_code + " in " +
                               VehicleModelDimensionValueSchema::kFileName);
    }

    Dimension* dimension = dimension_manager->get_dimension(dimension_code);
    if (dimension == nullptr) {
      throw std::runtime_error("Dimension not found: " + dimension_code + " in " +
                               VehicleModelDimensionValueSchema::kFileName);
    }

    vehicle_model->update_dim_value(dimension, dimension_value);
  }
  vehicle_model_dim_val_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     VehicleModelDimensionValueSchema::kFileName, vehicle_model_dim_val_count);

  // === loading VehicleModelDimensionValue.csv ===
  this->logger->info("Loading {} ...", VehicleModelLabelValueSchema::kFileName);
  const std::string vehicle_model_label_value_file_path =
      root_dir + "/" + VehicleModelLabelValueSchema::kFileName;
  FileUtils::file_exists(vehicle_model_label_value_file_path,
                         VehicleModelLabelValueSchema::kFileName);
  rapidcsv::Document vehicle_model_label_value_doc(vehicle_model_label_value_file_path);
  CsvUtils::check_column_exist(vehicle_model_label_value_doc,
                               VehicleModelLabelValueSchema::kHeaders,
                               VehicleModelLabelValueSchema::kFileName);

  size_t vehicle_model_label_value_count = vehicle_model_label_value_doc.GetRowCount();

  for (size_t u = 0; u < vehicle_model_label_value_count; u++) {
    const std::string vehicle_model_code = vehicle_model_label_value_doc.GetCell<std::string>(
        VehicleModelLabelValueSchema::kHeaders[VehicleModelLabelValueSchema::kVehicleModelCode], u);
    const std::string label_code = vehicle_model_label_value_doc.GetCell<std::string>(
        VehicleModelLabelValueSchema::kHeaders[VehicleModelLabelValueSchema::kLabelCode], u);
    const std::string label_value_code = vehicle_model_label_value_doc.GetCell<std::string>(
        VehicleModelLabelValueSchema::kHeaders[VehicleModelLabelValueSchema::kLabelValue], u);
    // check vehicle model
    VehicleModel* vehicle_model = vehicle_model_manager->get_vehicle_model(vehicle_model_code);
    if (vehicle_model == nullptr) {
      throw std::runtime_error("Vehicle model " + vehicle_model_code + " was not found in " +
                               VehicleModelLabelValueSchema::kFileName);
    }
    // check label
    Label* label = label_manager->get_label(label_code);
    if (label == nullptr) {
      throw std::runtime_error("Label " + label_code + " was not found in " +
                               VehicleModelLabelValueSchema::kFileName);
    }
    // check label value in label
    LabelValue* label_value = label->get_label_value(label_value_code);
    if (label_value == nullptr) {
      throw std::runtime_error("Label value " + label_value_code + " was not found for Label " +
                               label_code + " in " + VehicleModelLabelValueSchema::kFileName);
    }
    // check label in vehicle model
    int label_ind4labelset = vehicle_model_manager->labelset->get_label_ind(label_code);
    if (label_ind4labelset == -1) {
      throw std::runtime_error("Label " + label_code +
                               " was not found in labelset of vehilce model" + vehicle_model_code);
    }
    // update labelset value
    vehicle_model->update_labelset_value(label_ind4labelset, label_value);
  }
  vehicle_model_label_value_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     VehicleModelLabelValueSchema::kFileName, vehicle_model_label_value_count);

  return vehicle_model_manager;
}
