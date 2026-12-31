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

void StandardCsvReader::loading_vehicle(CarrierManager* carrier_manager,
                                        VehicleModelManager* vehicle_model_manager,
                                        LocationManager* location_manager) const {
  // === loading Vehicle.csv ===
  this->logger->info("Loading {} ...", VehicleSchema::kFileName);
  const std::string vehicle_file_path = this->root_dir + "/" + VehicleSchema::kFileName;
  FileUtils::file_exists(vehicle_file_path, VehicleSchema::kFileName);
  rapidcsv::Document vehicle_doc(vehicle_file_path);
  CsvUtils::check_column_exist(vehicle_doc, VehicleSchema::kHeaders, VehicleSchema::kFileName);

  size_t vehicle_count = vehicle_doc.GetRowCount();
  for (size_t u = 0; u < vehicle_count; u++) {
    const std::string carrier_code =
        vehicle_doc.GetCell<std::string>(VehicleSchema::kHeaders[VehicleSchema::kCarrierCode], u);
    const std::string vehicle_model_code = vehicle_doc.GetCell<std::string>(
        VehicleSchema::kHeaders[VehicleSchema::kVehicleModelCode], u);
    const int count = vehicle_doc.GetCell<int>(VehicleSchema::kHeaders[VehicleSchema::kCount], u);
    const std::string origin_location_code = vehicle_doc.GetCell<std::string>(
        VehicleSchema::kHeaders[VehicleSchema::kOriginLocationCode], u);
    const std::string destination_location_code = vehicle_doc.GetCell<std::string>(
        VehicleSchema::kHeaders[VehicleSchema::kDestinationLocationCode], u);

    Carrier* carrier = carrier_manager->get_carrier(carrier_code);
    if (carrier == nullptr) {
      throw std::runtime_error("Carrier " + carrier_code + " was not found in " +
                               VehicleSchema::kFileName);
    }

    VehicleModel* vehicle_model = vehicle_model_manager->get_vehicle_model(vehicle_model_code);
    if (vehicle_model == nullptr) {
      throw std::runtime_error("Vehicle model " + vehicle_model_code + " was not found in " +
                               VehicleSchema::kFileName);
    }

    Location* orig_loc = location_manager->get_location(LocationParameter::kDefaultLocationCode);
    if (!origin_location_code.empty()) {
      orig_loc = location_manager->get_location(origin_location_code);
      if (orig_loc == nullptr) {
        throw std::invalid_argument("Location " + origin_location_code + " was not found in " +
                                    VehicleSchema::kFileName);
      }
    }

    Location* dest_loc = location_manager->get_location(LocationParameter::kDefaultLocationCode);
    if (!destination_location_code.empty()) {
      dest_loc = location_manager->get_location(destination_location_code);
      if (dest_loc == nullptr) {
        throw std::invalid_argument("Location " + destination_location_code + " was not found in " +
                                    VehicleSchema::kFileName);
      }
    }

    carrier_manager->create_vehicle(carrier_code, vehicle_model, count, orig_loc, dest_loc);
  }
  vehicle_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     VehicleSchema::kFileName, vehicle_count);
}
