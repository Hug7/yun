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

std::unique_ptr<DistMatrixManager> StandardCsvReader::loading_dist_matrix(
    LocationManager* location_manager) const {
  auto dist_matrix_manager = std::make_unique<DistMatrixManager>(location_manager->len);
  // === loading DistMatrix.csv ===
  this->logger->info("Loading {} ...", DistMatrixCodeSchema::kFileName);
  const std::string dist_matrix_code_file_path =
      this->root_dir + "/" + std::string(DistMatrixCodeSchema::kFileName);
  FileUtils::file_exists(dist_matrix_code_file_path, DistMatrixCodeSchema::kFileName);
  rapidcsv::Document dist_matrix_code_doc(dist_matrix_code_file_path);
  CsvUtils::check_column_exist(dist_matrix_code_doc, DistMatrixCodeSchema::kHeaders,
                               DistMatrixCodeSchema::kFileName);

  size_t dist_matrix_code_count = dist_matrix_code_doc.GetRowCount();
  for (size_t u = 0; u < dist_matrix_code_count; u++) {
    const std::string code = dist_matrix_code_doc.GetCell<std::string>(
        DistMatrixCodeSchema::kHeaders[DistMatrixCodeSchema::kCode], u);
    const std::string name = dist_matrix_code_doc.GetCell<std::string>(
        DistMatrixCodeSchema::kHeaders[DistMatrixCodeSchema::kName], u);

    dist_matrix_manager->create_dist_matrix_code(code, name);
  }
  dist_matrix_code_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     DistMatrixCodeSchema::kFileName, dist_matrix_code_count);

  // === loading DistMatrix.csv ===
  this->logger->info("Loading {} ...", DistMatrixSchema::kFileName);
  std::string dist_matrix_file_path = this->root_dir + "/" + DistMatrixSchema::kFileName;
  FileUtils::file_exists(dist_matrix_file_path, DistMatrixSchema::kFileName);
  rapidcsv::Document dist_matrix_doc(dist_matrix_file_path);
  CsvUtils::check_column_exist(dist_matrix_doc, DistMatrixSchema::kHeaders,
                               DistMatrixSchema::kFileName);

  size_t dist_matrix_count = dist_matrix_doc.GetRowCount();
  for (size_t u = 0; u < dist_matrix_count; u++) {
    const std::string from_location_code = dist_matrix_doc.GetCell<std::string>(
        DistMatrixSchema::kHeaders[DistMatrixSchema::kFromLocationCode], u);
    const std::string to_location_code = dist_matrix_doc.GetCell<std::string>(
        DistMatrixSchema::kHeaders[DistMatrixSchema::kToLocationCode], u);
    const std::string dist_matrix_code = dist_matrix_doc.GetCell<std::string>(
        DistMatrixSchema::kHeaders[DistMatrixSchema::kDistMatrixCode], u);
    const std::int64_t cost_dist = dist_matrix_doc.GetCell<std::int64_t>(
        DistMatrixSchema::kHeaders[DistMatrixSchema::kDistance], u);
    const std::int64_t cost_time = dist_matrix_doc.GetCell<std::int64_t>(
        DistMatrixSchema::kHeaders[DistMatrixSchema::kTime], u);
    // find form location
    Location* from_location = location_manager->get_location(from_location_code);
    if (from_location == nullptr) {
      throw std::runtime_error("Location " + from_location_code + " was not found in " +
                               DistMatrixSchema::kFileName);
    }
    Location* to_location = location_manager->get_location(to_location_code);
    if (to_location == nullptr) {
      throw std::runtime_error("Location " + to_location_code + " was not found in " +
                               DistMatrixSchema::kFileName);
    }
    if (cost_dist < 0 || cost_dist > DistMatrixParameter::kMaxDistance) {
      throw std::invalid_argument("cost distance " + std::to_string(cost_dist) +
                                  " was not valid in " + DistMatrixSchema::kFileName);
    }
    if (cost_time < 0 || cost_time > DistMatrixParameter::kMaxTime) {
      throw std::invalid_argument("cost time " + std::to_string(cost_time) + " was not valid in " +
                                  DistMatrixSchema::kFileName);
    }
    dist_matrix_manager->set_dist_time(dist_matrix_code, from_location->ind, to_location->ind,
                                       cost_dist, cost_time);
  }
  dist_matrix_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     DistMatrixSchema::kFileName, dist_matrix_count);

  return dist_matrix_manager;
}
