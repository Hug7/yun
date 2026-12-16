/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "scr_standard_csv_reader.h"

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

class StandardCsvReaderTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const auto* test_info = ::testing::UnitTest::GetInstance()->current_test_info();
    this->test_dir = std::filesystem::temp_directory_path() /
                     ("yun_scenario_reader_test_" + std::string(test_info->name()));
    this->logger = std::make_shared<spdlog::logger>(
        "scenario_csv_reader_test", std::make_shared<spdlog::sinks::null_sink_mt>());
    this->Reset();
  }

  void TearDown() override { std::filesystem::remove_all(this->test_dir); }

  void Reset() const {
    std::filesystem::remove_all(this->test_dir);
    std::filesystem::copy(YUN_SCENARIO_TEMPLATE_DIR, this->test_dir,
                          std::filesystem::copy_options::recursive);
  }

  void Append(const std::string& file_name, const std::string& rows) const {
    std::ofstream file(this->test_dir / file_name, std::ios::app);
    file << rows;
    ASSERT_TRUE(file.good());
  }

  void AddMinimalScenario() const {
    this->Append("Dimension.csv", "W,Weight,0\n");
    this->Append("Location.csv", "L1,Location1,0,0\nL2,Location2,1,0\n");
    this->Append("DistMatrixCode.csv", "DM,Matrix\n");
    this->Append("VehicleModel.csv", "VM,VehicleModel,DM\n");
    this->Append("Carrier.csv", "C,Carrier\n");
    this->Append("Vehicle.csv", "C,VM,1,L1,L2\n");
    this->Append("Label.csv", "Tag,Tag\n");
    this->Append("LabelValue.csv", "Tag,A\n");
    this->Append("LabelApply.csv", "Tag,Location\n");
    this->Append("LocationLabelValue.csv", "L1,Tag,A\n");
  }

  std::unique_ptr<Scenario> Load() const {
    StandardCsvReader reader(this->test_dir.string(), this->logger);
    return reader.loading_scenario();
  }

  std::filesystem::path test_dir;
  std::shared_ptr<spdlog::logger> logger;
};

TEST_F(StandardCsvReaderTest, LoadsMinimalScenario) {
  this->AddMinimalScenario();

  auto scenario = this->Load();

  EXPECT_EQ(scenario->dim_manager->len, 1);
  EXPECT_NE(scenario->location_manager->get_location("L1"), nullptr);
  EXPECT_EQ(scenario->vehicle_model_manager->vehicle_models.size(), 1);
  EXPECT_EQ(scenario->carrier_manager->vehicle_len, 1);
}

TEST_F(StandardCsvReaderTest, LoadsPickAndDropWorkEffects) {
  this->AddMinimalScenario();
  this->Append("WorkEffect.csv", "L1,PICK,W,10\nL1,DROP,W,20\n");

  EXPECT_NO_THROW(this->Load());
}

TEST_F(StandardCsvReaderTest, LoadsWorkCalendarDaily) {
  this->AddMinimalScenario();
  this->Append("WorkCalendarDaily.csv", "L1,PICK,08000900\n");

  auto scenario = this->Load();

  auto* calendar = scenario->location_manager->get_location("L1")->work_plan->pick_calendar.get();
  ASSERT_NE(calendar, nullptr);
  EXPECT_EQ(calendar->day_time_ranges[0], (std::vector<std::pair<int, int>>{{8 * 3600, 9 * 3600}}));
}

TEST_F(StandardCsvReaderTest, LoadsCarrierLabelValue) {
  this->AddMinimalScenario();
  this->Append("Label.csv", "CarrierTag,CarrierTag\n");
  this->Append("LabelValue.csv", "CarrierTag,A\n");
  this->Append("LabelApply.csv", "CarrierTag,Carrier\n");
  this->Append("CarrierLabelValue.csv", "C,CarrierTag,A\n");

  EXPECT_NO_THROW(this->Load());
}

TEST_F(StandardCsvReaderTest, WeeklyCalendarMapsMondayToMonday) {
  this->AddMinimalScenario();
  this->Append("WorkCalendarWeekly.csv", "L1,PICK,08000900,,,,,,\n");

  auto scenario = this->Load();

  auto* calendar = scenario->location_manager->get_location("L1")->work_plan->pick_calendar.get();
  ASSERT_NE(calendar, nullptr);
  EXPECT_EQ(calendar->day_time_ranges[1], (std::vector<std::pair<int, int>>{{8 * 3600, 9 * 3600}}));
  EXPECT_EQ(calendar->day_time_ranges[0],
            (std::vector<std::pair<int, int>>{WorkPlanParameter::DEFAULT_CALENDAR_TIME_RANGE}));
}

TEST_F(StandardCsvReaderTest, RejectsUnsupportedWorkEffectActivityType) {
  for (const std::string activity_type : {"START", "END", "NONE"}) {
    this->Reset();
    this->AddMinimalScenario();
    this->Append("WorkEffect.csv", "L1," + activity_type + ",W,10\n");

    EXPECT_THROW(this->Load(), std::runtime_error) << activity_type;
  }
}

TEST_F(StandardCsvReaderTest, RejectsDuplicateWorkEffect) {
  this->AddMinimalScenario();
  this->Append("WorkEffect.csv", "L1,PICK,W,10\nL1,PICK,W,20\n");

  EXPECT_THROW(this->Load(), std::runtime_error);
}

TEST_F(StandardCsvReaderTest, RejectsDuplicateWorkCalendar) {
  this->AddMinimalScenario();
  this->Append("WorkCalendarWeekly.csv", "L1,PICK,08000900,,,,,,\nL1,PICK,08301000,,,,,,\n");

  EXPECT_THROW(this->Load(), std::runtime_error);
}

TEST_F(StandardCsvReaderTest, RejectsDuplicateVehicle) {
  this->AddMinimalScenario();
  this->Append("Vehicle.csv", "C,VM,1,L1,L2\n");

  EXPECT_THROW(this->Load(), std::runtime_error);
}

TEST_F(StandardCsvReaderTest, RejectsDuplicateLocationLabelValue) {
  this->AddMinimalScenario();
  this->Append("LocationLabelValue.csv", "L1,Tag,A\n");

  EXPECT_THROW(this->Load(), std::runtime_error);
}

}  // namespace
