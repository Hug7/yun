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

std::unique_ptr<LocationManager> StandardCsvReader::loading_location(
    LabelManager* label_manager, DimensionManager* dim_manager) const {
  auto location_manager =
      std::make_unique<LocationManager>(label_manager->location_labelset.get(), dim_manager);
  // === loading Location.csv ===
  this->logger->info("Loading {} ...", LocationSchema::kFileName);
  const std::string location_file_name =
      this->root_dir + "/" + std::string(LocationSchema::kFileName);
  FileUtils::file_exists(location_file_name, LocationSchema::kFileName);
  rapidcsv::Document location_doc(location_file_name);
  CsvUtils::check_column_exist(location_doc, LocationSchema::kHeaders, LocationSchema::kFileName);

  size_t location_count = location_doc.GetRowCount();
  for (size_t u = 0; u < location_count; u++) {
    const std::string location_code =
        location_doc.GetCell<std::string>(LocationSchema::kHeaders[LocationSchema::kCode], u);
    const std::string location_name =
        location_doc.GetCell<std::string>(LocationSchema::kHeaders[LocationSchema::kName], u);
    const double lng =
        location_doc.GetCell<double>(LocationSchema::kHeaders[LocationSchema::kLng], u);
    const double lat =
        location_doc.GetCell<double>(LocationSchema::kHeaders[LocationSchema::kLat], u);

    if (location_manager->get_location(location_code) != nullptr) {
      throw std::runtime_error(std::string(LocationSchema::kFileName) + " location code " +
                               location_code + " is repetitive");
    }
    location_manager->create_location(location_code, location_name, lat, lng);
  }
  location_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     LocationSchema::kFileName, location_count);

  // === loading LocationLabelValue.csv ===
  this->logger->info("Loading {} ...", LocationLabelValueSchema::kFileName);
  const std::string location_label_value_file_name =
      this->root_dir + "/" + std::string(LocationLabelValueSchema::kFileName);
  FileUtils::file_exists(location_label_value_file_name, LocationLabelValueSchema::kFileName);
  rapidcsv::Document location_label_value_doc(location_label_value_file_name);
  CsvUtils::check_column_exist(location_label_value_doc, LocationLabelValueSchema::kHeaders,
                               LocationLabelValueSchema::kFileName);

  size_t location_label_value_count = location_label_value_doc.GetRowCount();
  for (size_t u = 0; u < location_label_value_count; u++) {
    const std::string location_code = location_label_value_doc.GetCell<std::string>(
        LocationLabelValueSchema::kHeaders[LocationLabelValueSchema::kLocationCode], u);
    const std::string label_code = location_label_value_doc.GetCell<std::string>(
        LocationLabelValueSchema::kHeaders[LocationLabelValueSchema::kLabelCode], u);
    const std::string label_value = location_label_value_doc.GetCell<std::string>(
        LocationLabelValueSchema::kHeaders[LocationLabelValueSchema::kLabelValue], u);

    Location* location = location_manager->get_location(location_code);
    if (location == nullptr) {
      throw std::runtime_error(std::string(LocationLabelValueSchema::kFileName) +
                               " location code " + location_code + " not exist");
    }
    Label* label = label_manager->get_label(label_code);
    if (label == nullptr) {
      throw std::runtime_error(std::string(LocationLabelValueSchema::kFileName) + " label code " +
                               label_code + " not exist");
    }
    LabelValue* label_value_ptr = label->get_label_value(label_value);
    if (label_value_ptr == nullptr) {
      throw std::runtime_error("Label value " + label_value + " was not found for Label " +
                               label_code + " in " +
                               std::string(LocationLabelValueSchema::kFileName));
    }
    int label_ind4labelset = location_manager->labelset->get_label_ind(label_code);
    if (label_ind4labelset == -1) {
      throw std::runtime_error("Label " + label_code + " was not found in labelset of location" +
                               location_code);
    }

    location->add_label_value(label_ind4labelset, label_value_ptr);
  }
  location_label_value_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     LocationLabelValueSchema::kFileName, location_label_value_count);

  return location_manager;
}
