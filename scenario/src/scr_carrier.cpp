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

std::unique_ptr<CarrierManager> StandardCsvReader::loading_carrier(
    LabelManager* label_manager) const {
  auto carrier_manager = std::make_unique<CarrierManager>(label_manager->carrier_labelset.get());

  // === loading Carrier.csv ===
  this->logger->info("Loading {} ...", CarrierSchema::kFileName);
  const std::string carrier_file_path = this->root_dir + "/" + CarrierSchema::kFileName;
  FileUtils::file_exists(carrier_file_path, CarrierSchema::kFileName);
  rapidcsv::Document carrier_doc(carrier_file_path);
  CsvUtils::check_column_exist(carrier_doc, CarrierSchema::kHeaders, CarrierSchema::kFileName);

  size_t carrier_count = carrier_doc.GetRowCount();
  for (size_t u = 0; u < carrier_count; u++) {
    const std::string carrier_code =
        carrier_doc.GetCell<std::string>(CarrierSchema::kHeaders[CarrierSchema::kCode], u);
    const std::string carrier_name =
        carrier_doc.GetCell<std::string>(CarrierSchema::kHeaders[CarrierSchema::kName], u);

    carrier_manager->create_carrier(carrier_code, carrier_name);
  }
  carrier_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     CarrierSchema::kFileName, carrier_count);

  // === loading CarrierLabelValue.csv ===
  this->logger->info("Loading {} ...", CarrierLabelValueSchema::kFileName);
  const std::string carrier_label_value_file_path =
      this->root_dir + "/" + CarrierLabelValueSchema::kFileName;
  FileUtils::file_exists(carrier_label_value_file_path, CarrierLabelValueSchema::kFileName);
  rapidcsv::Document carrier_label_value_doc(carrier_label_value_file_path);
  CsvUtils::check_column_exist(carrier_label_value_doc, CarrierLabelValueSchema::kHeaders,
                               CarrierLabelValueSchema::kFileName);

  size_t carrier_label_value_count = carrier_label_value_doc.GetRowCount();
  for (size_t u = 0; u < carrier_label_value_count; u++) {
    const std::string carrier_code = carrier_label_value_doc.GetCell<std::string>(
        CarrierLabelValueSchema::kHeaders[CarrierLabelValueSchema::kCarrierCode], u);
    const std::string label_code = carrier_label_value_doc.GetCell<std::string>(
        CarrierLabelValueSchema::kHeaders[CarrierLabelValueSchema::kLabelCode], u);
    const std::string label_value = carrier_label_value_doc.GetCell<std::string>(
        CarrierLabelValueSchema::kHeaders[CarrierLabelValueSchema::kLabelValue], u);

    Carrier* carrier = carrier_manager->get_carrier(carrier_code);
    if (carrier == nullptr) {
      throw std::runtime_error("Carrier " + carrier_code + " was not found in " +
                               CarrierLabelValueSchema::kFileName);
    }

    Label* label = label_manager->get_label(label_code);
    if (label == nullptr) {
      throw std::runtime_error("Label " + label_code + " was not found in " +
                               CarrierLabelValueSchema::kFileName);
    }

    LabelValue* label_value_ptr = label->get_label_value(label_value);
    if (label_value_ptr == nullptr) {
      throw std::runtime_error("Label value " + label_value + " was not found for Label " +
                               label_code + " in " + CarrierLabelValueSchema::kFileName);
    }

    int label_ind4labelset = carrier_manager->labelset->get_label_ind(label_code);
    if (label_ind4labelset == -1) {
      throw std::runtime_error("Label " + label_code + " was not found in labelset of carrier" +
                               carrier_code);
    }

    carrier->update_labelset_value(label_ind4labelset, label_value_ptr);
  }
  carrier_label_value_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     CarrierLabelValueSchema::kFileName, carrier_label_value_count);

  return carrier_manager;
}
