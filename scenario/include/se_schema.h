/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <array>

class ParameterSchema {
 public:
  static constexpr char kFileName[] = "Parameter.csv";

  enum Col {
    kCode,
    kValue,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Value",
  };
};

class ChargeCodeSchema {
 public:
  static constexpr char kFileName[] = "ChargeCode.csv";

  enum Col {
    kCode,
    kName,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Name",
  };
};

class ChargeRuleSchema {
 public:
  static constexpr char kFileName[] = "ChargeRule.csv";

  enum Col {
    kRuleCode,
    kChargeCode,
    kChargeSecondaryCode,
    kCarrierCode,
    kVehicleModelCode,
    kChargePathType,
    kLocationLabelCode,
    kChargePathLabelValues,
    kTierConditionType,
    kTierDimensionCode,
  };

  static constexpr std::array kHeaders{
      "RuleCode",          "ChargeCode",        "ChargeSecondaryCode", "CarrierCode",
      "VehicleModelCode",  "ChargePathType",    "LocationLabelCode",   "ChargePathLabelValues",
      "TierConditionType", "TierDimensionCode",
  };
};

class ChargeTierSchema {
 public:
  static constexpr char kFileName[] = "ChargeTier.csv";

  enum Col {
    kRuleCode,
    kTierSeq,
    kLowerBound,
    kUpperBound,
  };

  static constexpr std::array kHeaders{
      "RuleCode",
      "TierSeq",
      "LowerBound",
      "UpperBound",
  };
};

class ChargeItemSchema {
 public:
  static constexpr char kFileName[] = "ChargeItem.csv";

  enum Col {
    kRuleCode,
    kTierSeq,
    kItemType,
    kPrice,
    kDimensionCode,
  };

  static constexpr std::array kHeaders{
      "RuleCode", "TierSeq", "ItemType", "Price", "DimensionCode",
  };
};

class CargoOrderSchema {
 public:
  static constexpr char kFileName[] = "CargoOrder.csv";

  enum Col {
    kCode,
    kName,
    kPickLocationCode,
    kDropLocationCode,
    kEarliestPickDateTime,
    kLatestPickDateTime,
    kEarliestDropDateTime,
    kLatestDropDateTime,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Name",
      "PickLocationCode",
      "DropLocationCode",
      "EarliestPickDateTime",
      "LatestPickDateTime",
      "EarliestDropDateTime",
      "LatestDropDateTime",
  };
};

class CargoSubOrderSchema {
 public:
  static constexpr char kFileName[] = "CargoSubOrder.csv";

  enum Col {
    kCargoOrderCode,
    kCargoSubOrderCode,
    kCargoSubOrderName,
    kQuantity,
  };

  static constexpr std::array kHeaders{
      "CargoOrderCode",
      "CargoSubOrderCode",
      "CargoSubOrderName",
      "Quantity",
  };
};

class CargoSubOrderDimensionValueSchema {
 public:
  static constexpr char kFileName[] = "CargoSubOrderDimensionValue.csv";

  enum Col {
    kCargoOrderCode,
    kCargoSubOrderCode,
    kDimensionCode,
    kDimensionValue,
  };

  static constexpr std::array kHeaders{
      "CargoOrderCode",
      "CargoSubOrderCode",
      "DimensionCode",
      "DimensionValue",
  };
};

class CargoSubOrderLabelValueSchema {
 public:
  static constexpr char kFileName[] = "CargoSubOrderLabelValue.csv";

  enum Col {
    kCargoOrderCode,
    kCargoSubOrderCode,
    kLabelCode,
    kLabelValue,
  };

  static constexpr std::array kHeaders{
      "CargoOrderCode",
      "CargoSubOrderCode",
      "LabelCode",
      "LabelValue",
  };
};

class CarrierSchema {
 public:
  static constexpr char kFileName[] = "Carrier.csv";

  enum Col {
    kCode,
    kName,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Name",
  };
};

class CarrierLabelValueSchema {
 public:
  static constexpr char kFileName[] = "CarrierLabelValue.csv";

  enum Col {
    kCarrierCode,
    kLabelCode,
    kLabelValue,
  };

  static constexpr std::array kHeaders{
      "CarrierCode",
      "LabelCode",
      "LabelValue",
  };
};

class DimensionSchema {
 public:
  static constexpr char kFileName[] = "Dimension.csv";

  enum Col {
    kCode,
    kName,
    kPrecision,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Name",
      "Precision",
  };
};

class DistMatrixCodeSchema {
 public:
  static constexpr char kFileName[] = "DistMatrixCode.csv";

  enum Col {
    kCode,
    kName,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Name",
  };
};

class DistMatrixSchema {
 public:
  static constexpr char kFileName[] = "DistMatrix.csv";

  enum Col {
    kFromLocationCode,
    kToLocationCode,
    kDistMatrixCode,
    kDistance,
    kTime,
  };

  static constexpr std::array kHeaders{
      "FromLocationCode", "ToLocationCode", "DistMatrixCode", "Distance", "Time",
  };
};

class LabelSchema {
 public:
  static constexpr char kFileName[] = "Label.csv";

  enum Col {
    kCode,
    kName,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Name",
  };
};

class LabelApplySchema {
 public:
  static constexpr char kFileName[] = "LabelApply.csv";

  enum Col {
    kLabelCode,
    kApplyItem,
  };

  static constexpr std::array kHeaders{
      "LabelCode",
      "ApplyItem",
  };
};

class LabelValueSchema {
 public:
  static constexpr char kFileName[] = "LabelValue.csv";

  enum Col {
    kLabelCode,
    kLabelValue,
  };

  static constexpr std::array kHeaders{
      "LabelCode",
      "LabelValue",
  };
};

class LocationSchema {
 public:
  static constexpr char kFileName[] = "Location.csv";

  enum Col {
    kCode,
    kName,
    kLng,
    kLat,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Name",
      "Lng",
      "Lat",
  };
};

class LocationAvailableVehicleSchema {
 public:
  static constexpr char kFileName[] = "LocationAvailableVehicle.csv";

  enum Col {
    kLocationCode,
    kCarrierCode,
    kVehicleModelCode,
  };

  static constexpr std::array kHeaders{
      "LocationCode",
      "CarrierCode",
      "VehicleModelCode",
  };
};

class LocationLabelValueSchema {
 public:
  static constexpr char kFileName[] = "LocationLabelValue.csv";

  enum Col {
    kLocationCode,
    kLabelCode,
    kLabelValue,
  };

  static constexpr std::array kHeaders{
      "LocationCode",
      "LabelCode",
      "LabelValue",
  };
};

class VehicleSchema {
 public:
  static constexpr char kFileName[] = "Vehicle.csv";

  enum Col {
    kCarrierCode,
    kVehicleModelCode,
    kCount,
    kOriginLocationCode,
    kDestinationLocationCode,
  };

  static constexpr std::array kHeaders{
      "CarrierCode", "VehicleModelCode", "Count", "OriginLocationCode", "DestinationLocationCode",
  };
};

class VehicleModelSchema {
 public:
  static constexpr char kFileName[] = "VehicleModel.csv";

  enum Col {
    kCode,
    kName,
    kDistMatrixCode,
  };

  static constexpr std::array kHeaders{
      "Code",
      "Name",
      "DistMatrixCode",
  };
};

class VehicleModelDimensionValueSchema {
 public:
  static constexpr char kFileName[] = "VehicleModelDimensionValue.csv";

  enum Col {
    kVehicleModelCode,
    kDimensionCode,
    kDimensionValue,
  };

  static constexpr std::array kHeaders{
      "VehicleModelCode",
      "DimensionCode",
      "DimensionValue",
  };
};

class VehicleModelLabelValueSchema {
 public:
  static constexpr char kFileName[] = "VehicleModelLabelValue.csv";

  enum Col {
    kVehicleModelCode,
    kLabelCode,
    kLabelValue,
  };

  static constexpr std::array kHeaders{
      "VehicleModelCode",
      "LabelCode",
      "LabelValue",
  };
};

class WorkCalendarDailySchema {
 public:
  static constexpr char kFileName[] = "WorkCalendarDaily.csv";

  enum Col {
    kLocationCode,
    kCalendarType,
    kDaily,
  };

  static constexpr std::array kHeaders{
      "LocationCode",
      "CalendarType",
      "Daily",
  };
};

class WorkCalendarWeeklySchema {
 public:
  static constexpr char kFileName[] = "WorkCalendarWeekly.csv";

  enum Col {
    kLocationCode,
    kCalendarType,
    kMonday,
    kTuesday,
    kWednesday,
    kThursday,
    kFriday,
    kSaturday,
    kSunday,
  };

  static constexpr std::array kHeaders{
      "LocationCode", "CalendarType", "Monday",   "Tuesday", "Wednesday",
      "Thursday",     "Friday",       "Saturday", "Sunday",
  };
};

class WorkEffectSchema {
 public:
  static constexpr char kFileName[] = "WorkEffect.csv";

  enum Col {
    kLocationCode,
    kActivityType,
    kDimensionCode,
    kPerHourProcessQuantity,
  };

  static constexpr std::array kHeaders{
      "LocationCode",
      "ActivityType",
      "DimensionCode",
      "PerHourProcessQuantity",
  };
};

class WorkFixedSchema {
 public:
  static constexpr char kFileName[] = "WorkFixed.csv";

  enum Col {
    kLocationCode,
    kFixedPickTime,
    kFixedDropTime,
  };

  static constexpr std::array kHeaders{
      "LocationCode",
      "FixedPickTime",
      "FixedDropTime",
  };
};