/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "bdm_carrier.h"

#include <stdexcept>

Vehicle* Carrier::get_vehicle(const std::string& vehicle_model_code) {
  auto iter = this->vehicle_map.find(vehicle_model_code);
  if (iter == this->vehicle_map.end()) {
    return nullptr;
  }
  return iter->second;
}

void Carrier::update_labelset_value(const int label_ind4labelset, LabelValue* label_value) const {
  this->labelset_value->add_label_value(label_ind4labelset, label_value);
  this->labelset_value_bitset->add_label_value(label_ind4labelset, label_value);
}

// ====== implement of Carrier ======
Carrier* CarrierManager::create_carrier(const std::string& code, const std::string& name) {
  if (this->carrier_map.contains(code)) {
    throw std::runtime_error("Carrier with code " + code + " already exists.");
  }
  auto carrier = std::make_unique<Carrier>(code, name, this->carrier_generate_index->next(),
                                           this->labelset->empty_labelset_value(),
                                           this->labelset->empty_labelset_value_bitset());
  Carrier* carrier_ptr = carrier.get();
  this->carriers.push_back(std::move(carrier));
  this->carrier_map[code] = carrier_ptr;

  return carrier_ptr;
}

Carrier* CarrierManager::get_carrier(const std::string& code) {
  auto iter = this->carrier_map.find(code);
  if (iter == this->carrier_map.end()) {
    return nullptr;
  }
  return iter->second;
}

Vehicle* CarrierManager::create_vehicle(const std::string& carrier_code,
                                        const VehicleModel* vehicle_model, const int count,
                                        const Location* orig_loc, const Location* dest_loc) {
  Carrier* carrier = this->get_carrier(carrier_code);
  if (carrier == nullptr) {
    throw std::runtime_error("Carrier with code " + carrier_code + " does not exist.");
  }
  if (carrier->get_vehicle(vehicle_model->code) != nullptr) {
    throw std::runtime_error("Vehicle with carrier " + carrier_code + " and vehicle model " +
                             vehicle_model->code + " already exists.");
  }
  auto vehicle = std::make_unique<Vehicle>(carrier, this->vehicle_generate_index->next(),
                                           vehicle_model, count, orig_loc, dest_loc);
  Vehicle* vehicle_ptr = vehicle.get();
  this->vehicles.push_back(std::move(vehicle));
  carrier->vehicles.push_back(vehicle_ptr);
  carrier->vehicle_map[vehicle_model->code] = vehicle_ptr;
  ++this->vehicle_len;
  return vehicle_ptr;
}

Bitset CarrierManager::empty_vehicle_bitset() const { return Bitset(this->vehicle_len); }

Bitset CarrierManager::full_vehicle_bitset() const {
  Bitset bitset(this->vehicle_len);
  bitset.set_all();
  return bitset;
}

std::unique_ptr<AvailableVehicle> CarrierManager::empty_available_vehicle() const {
  const std::vector<Vehicle*> cur_vehicles = std::vector<Vehicle*>();
  return std::make_unique<AvailableVehicle>(cur_vehicles, this->empty_vehicle_bitset());
}

std::unique_ptr<AvailableVehicle> CarrierManager::full_available_vehicle() const {
  std::vector<Vehicle*> cur_vehicles;
  cur_vehicles.reserve(this->vehicles.size());
  for (const auto& vehicle : this->vehicles) {
    cur_vehicles.push_back(vehicle.get());
  }
  return std::make_unique<AvailableVehicle>(cur_vehicles, this->full_vehicle_bitset());
}
