/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "bdm_location.h"

#include <stdexcept>

#include "bdm_available_vehicle.h"

// ====== implement of Location ======
Location::Location(const std::string& code, const std::string& name, const int ind,
                   const double lat, const double lng, std::unique_ptr<WorkPlan> work_plan,
                   LabelsetValue::UPtr labelset_value,
                   LabelsetValueBitset::UPtr labelset_value_bitset)
    : Item(code, name, ind),
      lat(lat),
      lng(lng),
      work_plan(std::move(work_plan)),
      labelset_value(std::move(labelset_value)),
      labelset_value_bitset(std::move(labelset_value_bitset)) {}

Location::~Location() = default;

void Location::add_label_value(int label_ind, LabelValue* label_value) const {
  this->labelset_value->add_label_value(label_ind, label_value);
  this->labelset_value_bitset->add_label_value(label_ind, label_value);
}

void Location::set_available_vehicle(std::unique_ptr<AvailableVehicle> available_vehicle) {
  this->available_vehicle = std::move(available_vehicle);
}

// ====== implement of LocationManager ======
LocationManager::LocationManager(Labelset* labelset, const DimensionManager* dim_manager)
    : generate_index(std::make_unique<GenerateIndex>()),
      locations(),
      location_map(),
      labelset(labelset),
      dim_manager(dim_manager),
      len(0) {
  // add default location
  this->create_location(LocationParameter::DEFAULT_LOCATION_CODE,
                        LocationParameter::DEFAULT_LOCATION_CODE, 0, 0);
}

LocationManager::~LocationManager() {
  for (const auto& location : this->locations) {
    delete location;
  }
  this->locations.clear();
  this->location_map.clear();
}

Location* LocationManager::create_location(const std::string& code, const std::string& name,
                                           const double lat, const double lng) {
  if (this->location_map.count(code)) {
    throw std::runtime_error("Location " + code + " already exists in LocationManager");
  } else {
    const int ind = this->generate_index->next();
    auto work_plan = std::make_unique<WorkPlan>(this->dim_manager);
    auto labelset_value = this->labelset->empty_labelset_value();
    auto labelset_value_bitset = this->labelset->empty_labelset_value_bitset();
    Location* location = new Location(code, name, ind, lat, lng, std::move(work_plan),
                                      std::move(labelset_value), std::move(labelset_value_bitset));
    this->locations.push_back(location);
    this->location_map[code] = location;
    ++this->len;
    return location;
  }
}

Location* LocationManager::get_location(const std::string& code) {
  auto it = this->location_map.find(code);
  if (it != this->location_map.end()) {
    return it->second;
  } else {
    return nullptr;
  }
}

Location* LocationManager::get_default_location() {
  return this->get_location(LocationParameter::DEFAULT_LOCATION_CODE);
}
