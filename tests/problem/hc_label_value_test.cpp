/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "hc_label_value.h"

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>
#include <yaml-cpp/yaml.h>

#include <cstdint>
#include <magic_enum/magic_enum.hpp>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "bdm_carrier.h"
#include "bdm_dimension.h"
#include "bdm_label.h"
#include "bdm_location.h"
#include "c_yaml_utils.h"
#include "hc_constraint_code.h"
#include "hc_manager.h"
#include "pdm_infeasible.h"
#include "pdm_load.h"
#include "pdm_parameter.h"
#include "pdm_parameter_constraint.h"
#include "pdm_score.h"
#include "se_scenario.h"

namespace {

// Both Load constructors dereference their argument (pdm_load.cpp:27 / :39), so the
// fake needs a real, minimally-initialized LoadContext. Set exactly the managers
// LoadContext and LoadRouteProfile read: dim_manager, label_manager,
// location_manager, carrier_manager.
struct FakeLoadContext {
  std::unique_ptr<Scenario> scenario;
  std::unique_ptr<Parameter> parameter;
  std::unique_ptr<LoadContext> context;
};

FakeLoadContext MakeContext() {
  FakeLoadContext context;
  context.scenario = std::make_unique<Scenario>();
  context.scenario->dim_manager = std::make_unique<DimensionManager>();
  context.scenario->label_manager = std::make_unique<LabelManager>();
  context.scenario->location_manager =
      std::make_unique<LocationManager>(context.scenario->label_manager->location_labelset.get(),
                                        context.scenario->dim_manager.get());
  context.scenario->carrier_manager =
      std::make_unique<CarrierManager>(context.scenario->label_manager->carrier_labelset.get());
  // Build an unregistered logger directly: spdlog::null_logger_mt() would register
  // a named logger and throw on the second MakeContext() call in this test suite.
  auto logger =
      std::make_shared<spdlog::logger>("test", std::make_shared<spdlog::sinks::null_sink_mt>());
  context.parameter = std::make_unique<Parameter>(logger);
  context.parameter->plan_datetime_range = std::make_unique<PlanDatetimeRange>();
  context.context = std::make_unique<LoadContext>(context.scenario.get(), context.parameter.get());
  return context;
}

// Minimal Load stand-in: eval only uses the label value bitset accessors.
class FakeLoad : public Load {
 public:
  explicit FakeLoad(LabelsetValueBitset::UPtr order_bitset,
                    LabelsetValueBitset::UPtr pick_bitset = nullptr,
                    LabelsetValueBitset::UPtr drop_bitset = nullptr)
      : FakeLoad(MakeContext(), std::move(order_bitset), std::move(pick_bitset),
                 std::move(drop_bitset)) {}

  const std::vector<std::int64_t>& get_peak_load_dims() const override { return dims_; }
  const std::vector<std::int64_t>& get_total_load_dims() const override { return dims_; }
  int get_pick_node_count() override { return 0; }
  int get_drop_node_count() override { return 0; }
  LabelsetValueBitset* get_pick_loc_labelset_value_bitset() override {
    return this->pick_bitset_.get();
  }
  LabelsetValueBitset* get_drop_loc_labelset_value_bitset() override {
    return this->drop_bitset_.get();
  }
  LabelsetValueBitset* get_order_labelset_value_bitset() override {
    return this->order_bitset_.get();
  }
  std::vector<const Order*> get_orders() override { return {}; }
  void fill_orders(std::vector<const Order*>& orders) override { orders.clear(); }
  std::vector<Activity*> get_pick_activities() override { return {}; }
  int get_order_count() const override { return 0; }
  int get_activity_count() const override { return 0; }
  bool more_pick_nodes() const override { return false; }
  bool more_drop_nodes() const override { return false; }

 private:
  FakeLoad(FakeLoadContext context, LabelsetValueBitset::UPtr order_bitset,
           LabelsetValueBitset::UPtr pick_bitset, LabelsetValueBitset::UPtr drop_bitset)
      : Load(context.context.get()),
        context_(std::move(context)),
        order_bitset_(std::move(order_bitset)),
        pick_bitset_(std::move(pick_bitset)),
        drop_bitset_(std::move(drop_bitset)) {}

  FakeLoadContext context_;
  std::vector<std::int64_t> dims_;
  LabelsetValueBitset::UPtr order_bitset_;
  LabelsetValueBitset::UPtr pick_bitset_;
  LabelsetValueBitset::UPtr drop_bitset_;
};

struct LabelsetFixture {
  std::unique_ptr<Labelset> labelset = std::make_unique<Labelset>();
  Label::VecUPtr labels;

  Labelset* operator->() const { return this->labelset.get(); }
  Labelset* get() const { return this->labelset.get(); }

  void add_label(std::unique_ptr<Label> label) {
    this->labelset->add_label(label.get());
    this->labels.push_back(std::move(label));
  }
};

LabelsetFixture MakeLabelset(const std::string& code, std::initializer_list<const char*> values) {
  LabelsetFixture labelset;
  auto label = std::make_unique<Label>(code, code, 0);
  for (const char* value : values) {
    label->add_label_value(value);
  }
  labelset.add_label(std::move(label));
  return labelset;
}

// temperature: cold=0, ambient=1, dangerous=2, fragile=3.
LabelsetFixture MakeTemperatureLabelset() {
  return MakeLabelset("temperature", {"cold", "ambient", "dangerous", "fragile"});
}

// region: north=0, south=1, east=2, west=3.
LabelsetFixture MakeRegionLabelset() {
  return MakeLabelset("region", {"north", "south", "east", "west"});
}

// big: v0=0 ... v129=129, used to exercise multi-word label bitmaps.
LabelsetFixture MakeBigLabelset() {
  LabelsetFixture labelset;
  auto label = std::make_unique<Label>("big", "big", 0);
  for (int value_ind = 0; value_ind < 130; ++value_ind) {
    label->add_label_value("v" + std::to_string(value_ind));
  }
  labelset.add_label(std::move(label));
  return labelset;
}

void SetValues(LabelsetValueBitset& bitset, int label_ind, const std::vector<int>& values) {
  for (int value_ind : values) {
    bitset.set(label_ind, value_ind);
  }
}

HardConstrScore EvalExclusiveOrder(const std::vector<std::vector<int>>& groups,
                                   const std::vector<int>& values) {
  auto labelset = MakeTemperatureLabelset();
  auto bitset = labelset->empty_labelset_value_bitset();
  SetValues(*bitset, 0, values);
  HcLabelValueExclusive constraint({labelset.get(), 0, LabelValueEntity::kOrder}, groups);
  FakeLoad load(std::move(bitset));
  return constraint.eval(&load);
}

HardConstrScore EvalCompatibleOrder(const std::vector<std::vector<int>>& groups,
                                    const std::vector<int>& values) {
  auto labelset = MakeTemperatureLabelset();
  auto bitset = labelset->empty_labelset_value_bitset();
  SetValues(*bitset, 0, values);
  HcLabelValueCompatible constraint({labelset.get(), 0, LabelValueEntity::kOrder}, groups);
  FakeLoad load(std::move(bitset));
  return constraint.eval(&load);
}

HardConstrScore EvalExclusiveLocation(const std::vector<std::vector<int>>& groups,
                                      const std::vector<int>& pick_values,
                                      const std::vector<int>& drop_values,
                                      LabelValueSide side = LabelValueSide::kBoth) {
  auto labelset = MakeRegionLabelset();
  auto pick_bitset = labelset->empty_labelset_value_bitset();
  auto drop_bitset = labelset->empty_labelset_value_bitset();
  SetValues(*pick_bitset, 0, pick_values);
  SetValues(*drop_bitset, 0, drop_values);
  HcLabelValueExclusive constraint({labelset.get(), 0, LabelValueEntity::kLocation, side}, groups);
  FakeLoad load(nullptr, std::move(pick_bitset), std::move(drop_bitset));
  return constraint.eval(&load);
}

HardConstrScore EvalCompatibleLocation(const std::vector<std::vector<int>>& groups,
                                       const std::vector<int>& pick_values,
                                       const std::vector<int>& drop_values,
                                       LabelValueSide side = LabelValueSide::kBoth) {
  auto labelset = MakeRegionLabelset();
  auto pick_bitset = labelset->empty_labelset_value_bitset();
  auto drop_bitset = labelset->empty_labelset_value_bitset();
  SetValues(*pick_bitset, 0, pick_values);
  SetValues(*drop_bitset, 0, drop_values);
  HcLabelValueCompatible constraint({labelset.get(), 0, LabelValueEntity::kLocation, side}, groups);
  FakeLoad load(nullptr, std::move(pick_bitset), std::move(drop_bitset));
  return constraint.eval(&load);
}

HardConstrScore EvalMaxCountOrder(const std::vector<int>& values, const int max_count) {
  auto labelset = MakeTemperatureLabelset();
  auto bitset = labelset->empty_labelset_value_bitset();
  SetValues(*bitset, 0, values);
  HcLabelValueMaxCount constraint({labelset.get(), 0, LabelValueEntity::kOrder}, max_count);
  FakeLoad load(std::move(bitset));
  return constraint.eval(&load);
}

HardConstrScore EvalMaxCountLocation(const std::vector<int>& pick_values,
                                     const std::vector<int>& drop_values, const int max_count,
                                     LabelValueSide side = LabelValueSide::kBoth) {
  auto labelset = MakeRegionLabelset();
  auto pick_bitset = labelset->empty_labelset_value_bitset();
  auto drop_bitset = labelset->empty_labelset_value_bitset();
  SetValues(*pick_bitset, 0, pick_values);
  SetValues(*drop_bitset, 0, drop_values);
  HcLabelValueMaxCount constraint({labelset.get(), 0, LabelValueEntity::kLocation, side},
                                  max_count);
  FakeLoad load(nullptr, std::move(pick_bitset), std::move(drop_bitset));
  return constraint.eval(&load);
}

// Scenario owns its managers through unique_ptr members; zero-init with {} before use.
std::unique_ptr<Scenario> MakeScenarioWithLabels() {
  auto scenario = std::unique_ptr<Scenario>(new Scenario{});
  auto* label_manager = new LabelManager();
  scenario->label_manager.reset(label_manager);

  auto order_label = std::make_unique<Label>("temperature", "温度", 0);
  for (const char* value : {"cold", "ambient", "dangerous", "fragile"}) {
    order_label->add_label_value(value);
  }
  label_manager->order_labelset->add_label(order_label.get());
  label_manager->labels.push_back(std::move(order_label));

  auto location_label = std::make_unique<Label>("region", "区域", 0);
  for (const char* value : {"north", "south", "east", "west"}) {
    location_label->add_label_value(value);
  }
  label_manager->location_labelset->add_label(location_label.get());
  label_manager->labels.push_back(std::move(location_label));
  return scenario;
}

HardConstrItem MakeItem(HardConstrCode code, const std::string& params_yaml) {
  return HardConstrItem(code, YamlNode(YAML::Load(params_yaml)));
}

}  // namespace

TEST(HcLabelValueReasonTest, ReasonCodesAreUnique) {
  const std::vector<const InfeasibleReason*> reasons = {
      &InfeasibleReasonCollection::kFeasible,
      &InfeasibleReasonCollection::kUndefined,
      &InfeasibleReasonCollection::kVehicleResource,
      &InfeasibleReasonCollection::kMaxPickNodeCount,
      &InfeasibleReasonCollection::kMaxDropNodeCount,
      &InfeasibleReasonCollection::kVehicleCapacity,
      &InfeasibleReasonCollection::kAvailableVehicle,
      &InfeasibleReasonCollection::kFiloLoadUnloadPolicy,
      &InfeasibleReasonCollection::kFifoLoadUnloadPolicy,
      &InfeasibleReasonCollection::kTimeWindow,
      &InfeasibleReasonCollection::kNoChargeRate,
      &InfeasibleReasonCollection::kOrderLabelValueExclusive,
      &InfeasibleReasonCollection::kPickLocationLabelValueExclusive,
      &InfeasibleReasonCollection::kDropLocationLabelValueExclusive,
      &InfeasibleReasonCollection::kOrderLabelValueCompatible,
      &InfeasibleReasonCollection::kPickLocationLabelValueCompatible,
      &InfeasibleReasonCollection::kDropLocationLabelValueCompatible,
      &InfeasibleReasonCollection::kOrderLabelValueMaxCount,
      &InfeasibleReasonCollection::kPickLocationLabelValueMaxCount,
      &InfeasibleReasonCollection::kDropLocationLabelValueMaxCount,
      &InfeasibleReasonCollection::kLocationLabelValueMaxCount,
  };
  std::unordered_set<std::string> codes;
  codes.reserve(reasons.size());
  for (const auto* reason : reasons) {
    EXPECT_TRUE(codes.insert(std::string(reason->code)).second)
        << "duplicate code " << reason->code;
  }
  EXPECT_EQ(InfeasibleReasonCollection::kFiloLoadUnloadPolicy.code, "1007");
  EXPECT_EQ(InfeasibleReasonCollection::kFifoLoadUnloadPolicy.code, "1008");
  EXPECT_EQ(InfeasibleReasonCollection::kTimeWindow.code, "1009");
  EXPECT_EQ(InfeasibleReasonCollection::kNoChargeRate.code, "1010");
  EXPECT_EQ(InfeasibleReasonCollection::kOrderLabelValueExclusive.code, "1011");
  EXPECT_EQ(InfeasibleReasonCollection::kPickLocationLabelValueExclusive.code, "1012");
  EXPECT_EQ(InfeasibleReasonCollection::kDropLocationLabelValueExclusive.code, "1013");
  EXPECT_EQ(InfeasibleReasonCollection::kOrderLabelValueCompatible.code, "1014");
  EXPECT_EQ(InfeasibleReasonCollection::kPickLocationLabelValueCompatible.code, "1015");
  EXPECT_EQ(InfeasibleReasonCollection::kDropLocationLabelValueCompatible.code, "1016");
  EXPECT_EQ(InfeasibleReasonCollection::kOrderLabelValueMaxCount.code, "1017");
  EXPECT_EQ(InfeasibleReasonCollection::kPickLocationLabelValueMaxCount.code, "1018");
  EXPECT_EQ(InfeasibleReasonCollection::kDropLocationLabelValueMaxCount.code, "1019");
  EXPECT_EQ(InfeasibleReasonCollection::kLocationLabelValueMaxCount.code, "1020");
}

TEST(HcLabelValueCodeTest, EnumRoundTrip) {
  for (const char* name : {"LabelValueExclusive", "LabelValueCompatible", "LabelValueMaxCount"}) {
    const auto code = magic_enum::enum_cast<HardConstrCode>(name);
    ASSERT_TRUE(code.has_value()) << name;
    EXPECT_EQ(magic_enum::enum_name(*code), name);
  }
}

TEST(HcLabelValueExclusiveTest, OrderSameGroupIsInfeasible) {
  const auto score = EvalExclusiveOrder({{0, 1}, {2, 3}}, {0, 1});
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.code, HardConstrCode::kLabelValueExclusive);
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kOrderLabelValueExclusive.code);
  EXPECT_DOUBLE_EQ(score.get_score(), 1.0);
}

TEST(HcLabelValueExclusiveTest, OrderDifferentGroupsIsFeasible) {
  const auto score = EvalExclusiveOrder({{0, 1}, {2, 3}}, {0, 2});
  EXPECT_TRUE(score.is_feasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kFeasible.code);
}

TEST(HcLabelValueExclusiveTest, OrderOverlappingGroupsAreNotMerged) {
  // [cold, ambient, dangerous] and [dangerous, fragile]: dangerous/fragile are
  // exclusive, but cold/fragile and ambient/fragile are allowed.
  const auto cold_fragile = EvalExclusiveOrder({{0, 1, 2}, {2, 3}}, {0, 3});
  EXPECT_TRUE(cold_fragile.is_feasible());

  const auto ambient_fragile = EvalExclusiveOrder({{0, 1, 2}, {2, 3}}, {1, 3});
  EXPECT_TRUE(ambient_fragile.is_feasible());

  const auto dangerous_fragile = EvalExclusiveOrder({{0, 1, 2}, {2, 3}}, {2, 3});
  EXPECT_TRUE(dangerous_fragile.is_infeasible());

  const auto cold_dangerous = EvalExclusiveOrder({{0, 1, 2}, {2, 3}}, {0, 2});
  EXPECT_TRUE(cold_dangerous.is_infeasible());
}

TEST(HcLabelValueExclusiveTest, OrderUnlistedValuesAreIgnored) {
  const auto score = EvalExclusiveOrder({{0, 1}}, {2, 3});
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueExclusiveTest, OrderSingleValueIsFeasible) {
  const auto score = EvalExclusiveOrder({{0}, {1}}, {0});
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueExclusiveTest, OrderOtherLabelDoesNotInterfere) {
  auto labelset = MakeTemperatureLabelset();
  auto other = std::make_unique<Label>("route_type", "线路类型", 1);
  other->add_label_value("urban");
  labelset.add_label(std::move(other));

  auto bitset = labelset->empty_labelset_value_bitset();
  bitset->set(1, 0);  // other label's value
  bitset->set(0, 0);  // cold only
  HcLabelValueExclusive constraint({labelset.get(), 0, LabelValueEntity::kOrder}, {{0, 1}, {2, 3}});
  FakeLoad load(std::move(bitset));
  EXPECT_TRUE(constraint.eval(&load).is_feasible());
}

TEST(HcLabelValueExclusiveTest, CrossWordGroups) {
  auto labelset = MakeBigLabelset();
  const auto eval = [&](const std::vector<std::vector<int>>& groups,
                        const std::vector<int>& values) {
    auto bitset = labelset->empty_labelset_value_bitset();
    SetValues(*bitset, 0, values);
    HcLabelValueExclusive constraint({labelset.get(), 0, LabelValueEntity::kOrder}, groups);
    FakeLoad load(std::move(bitset));
    return constraint.eval(&load);
  };

  EXPECT_TRUE(eval({{0, 64, 128}}, {0, 128}).is_infeasible());
  EXPECT_TRUE(eval({{0, 64}, {65, 129}}, {0, 65}).is_feasible());
  EXPECT_TRUE(eval({{0, 64}, {65, 129}}, {0, 64}).is_infeasible());
  EXPECT_TRUE(eval({{0, 65}, {64, 129}}, {64, 129}).is_infeasible());
  EXPECT_TRUE(eval({{0, 65}, {64, 129}}, {0, 64}).is_feasible());
}

TEST(HcLabelValueCompatibleTest, OrderSameGroupIsFeasible) {
  const auto score = EvalCompatibleOrder({{0, 1}, {2, 3}}, {0, 1});
  EXPECT_TRUE(score.is_feasible());
  EXPECT_EQ(score.code, HardConstrCode::kLabelValueCompatible);
}

TEST(HcLabelValueCompatibleTest, OrderDifferentGroupsIsInfeasible) {
  const auto score = EvalCompatibleOrder({{0, 1}, {2, 3}}, {0, 2});
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kOrderLabelValueCompatible.code);
}

TEST(HcLabelValueCompatibleTest, OrderUnlistedValuesFormDefaultGroup) {
  // dangerous and fragile are unlisted together, so they can share a load.
  const auto score = EvalCompatibleOrder({{0, 1}}, {2, 3});
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueCompatibleTest, OrderListedAndUnlistedIsInfeasible) {
  const auto score = EvalCompatibleOrder({{0, 1}}, {0, 2});
  EXPECT_TRUE(score.is_infeasible());
}

TEST(HcLabelValueCompatibleTest, OrderAllValuesListedHasNoDefaultGroup) {
  auto labelset = MakeTemperatureLabelset();
  HcLabelValueCompatible constraint({labelset.get(), 0, LabelValueEntity::kOrder},
                                    {{0, 1}, {2, 3}});
  ASSERT_EQ(constraint.groups.size(), 2u);
  EXPECT_EQ(constraint.groups[0], (std::vector<int>{0, 1}));
  EXPECT_EQ(constraint.groups[1], (std::vector<int>{2, 3}));
}

TEST(HcLabelValueExclusiveTest, LocationPickViolationIsInfeasible) {
  const auto score = EvalExclusiveLocation({{0, 1}, {2, 3}}, {0, 1}, {});
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kPickLocationLabelValueExclusive.code);
}

TEST(HcLabelValueExclusiveTest, LocationDropViolationIsInfeasible) {
  const auto score = EvalExclusiveLocation({{0, 1}, {2, 3}}, {}, {0, 1});
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kDropLocationLabelValueExclusive.code);
}

TEST(HcLabelValueExclusiveTest, LocationCrossSideIsNotJudged) {
  const auto score = EvalExclusiveLocation({{0, 1}, {2, 3}}, {0}, {2});
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueExclusiveTest, LocationPickSideIgnoresDropViolation) {
  const auto score = EvalExclusiveLocation({{0, 1}, {2, 3}}, {0}, {0, 1}, LabelValueSide::kPick);
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueExclusiveTest, LocationPickSideChecksPickViolation) {
  const auto score = EvalExclusiveLocation({{0, 1}, {2, 3}}, {0, 1}, {}, LabelValueSide::kPick);
  EXPECT_TRUE(score.is_infeasible());
}

TEST(HcLabelValueExclusiveTest, LocationDropSideIgnoresPickViolation) {
  const auto score = EvalExclusiveLocation({{0, 1}, {2, 3}}, {0, 1}, {2}, LabelValueSide::kDrop);
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueExclusiveTest, LocationDropSideChecksDropViolation) {
  const auto score = EvalExclusiveLocation({{0, 1}, {2, 3}}, {}, {0, 1}, LabelValueSide::kDrop);
  EXPECT_TRUE(score.is_infeasible());
}

TEST(HcLabelValueCompatibleTest, CrossWordDefaultGroup) {
  auto labelset = MakeBigLabelset();
  const auto eval = [&](const std::vector<std::vector<int>>& groups,
                        const std::vector<int>& values) {
    auto bitset = labelset->empty_labelset_value_bitset();
    SetValues(*bitset, 0, values);
    HcLabelValueCompatible constraint({labelset.get(), 0, LabelValueEntity::kOrder}, groups);
    FakeLoad load(std::move(bitset));
    return constraint.eval(&load);
  };

  // Explicit groups {0, 64} and {65, 129}; the remaining values form the default group.
  EXPECT_TRUE(eval({{0, 64}, {65, 129}}, {0, 64}).is_feasible());
  EXPECT_TRUE(eval({{0, 64}, {65, 129}}, {0, 65}).is_infeasible());
  EXPECT_TRUE(eval({{0, 64}, {65, 129}}, {1, 2}).is_feasible());
  EXPECT_TRUE(eval({{0, 64}, {65, 129}}, {128, 1}).is_feasible());
  EXPECT_TRUE(eval({{0, 64}, {65, 129}}, {0, 1}).is_infeasible());
}

TEST(HcLabelValueCompatibleTest, LocationPickViolationIsInfeasible) {
  const auto score = EvalCompatibleLocation({{0, 1}, {2, 3}}, {0, 2}, {});
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kPickLocationLabelValueCompatible.code);
}

TEST(HcLabelValueCompatibleTest, LocationCrossSideIsNotJudged) {
  const auto score = EvalCompatibleLocation({{0, 1}, {2, 3}}, {0}, {2});
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueCompatibleTest, LocationPickSideIgnoresDropViolation) {
  const auto score = EvalCompatibleLocation({{0, 1}, {2, 3}}, {0}, {0, 2}, LabelValueSide::kPick);
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueCompatibleTest, LocationDropSideChecksDropViolation) {
  const auto score = EvalCompatibleLocation({{0, 1}, {2, 3}}, {}, {0, 2}, LabelValueSide::kDrop);
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kDropLocationLabelValueCompatible.code);
}

TEST(HcLabelValueMaxCountTest, OrderCountAtLimitIsFeasible) {
  const auto score = EvalMaxCountOrder({0, 1, 2}, 3);
  EXPECT_TRUE(score.is_feasible());
  EXPECT_EQ(score.code, HardConstrCode::kLabelValueMaxCount);
}

TEST(HcLabelValueMaxCountTest, OrderCountOverLimitIsInfeasible) {
  const auto score = EvalMaxCountOrder({0, 1, 2, 3}, 3);
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kOrderLabelValueMaxCount.code);
  EXPECT_DOUBLE_EQ(score.get_score(), 1.0);
}

TEST(HcLabelValueMaxCountTest, OrderEmptyIsFeasible) {
  EXPECT_TRUE(EvalMaxCountOrder({}, 0).is_feasible());
}

TEST(HcLabelValueMaxCountTest, OrderZeroLimitRejectsAnyValue) {
  EXPECT_TRUE(EvalMaxCountOrder({0}, 0).is_infeasible());
}

TEST(HcLabelValueMaxCountTest, LocationPickSideOnlyCountsPick) {
  const auto score = EvalMaxCountLocation({0, 1}, {2, 3}, 2, LabelValueSide::kPick);
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueMaxCountTest, LocationPickSideViolation) {
  const auto score = EvalMaxCountLocation({0, 1, 2}, {}, 2, LabelValueSide::kPick);
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kPickLocationLabelValueMaxCount.code);
}

TEST(HcLabelValueMaxCountTest, LocationDropSideOnlyCountsDrop) {
  const auto score = EvalMaxCountLocation({0, 1}, {2, 3}, 2, LabelValueSide::kDrop);
  EXPECT_TRUE(score.is_feasible());
}

TEST(HcLabelValueMaxCountTest, LocationDropSideViolation) {
  const auto score = EvalMaxCountLocation({}, {0, 1, 2}, 2, LabelValueSide::kDrop);
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kDropLocationLabelValueMaxCount.code);
}

TEST(HcLabelValueMaxCountTest, LocationBothMergesSidesAndDeduplicates) {
  // 提货 {north, south} 与卸货 {south, east}：单侧都是 2 种，合并去重后是 3 种。
  EXPECT_TRUE(EvalMaxCountLocation({0, 1}, {1, 2}, 3).is_feasible());
  const auto score = EvalMaxCountLocation({0, 1}, {1, 2}, 2);
  EXPECT_TRUE(score.is_infeasible());
  EXPECT_EQ(score.reason.code, InfeasibleReasonCollection::kLocationLabelValueMaxCount.code);
}

TEST(HcLabelValueMaxCountTest, LocationBothIsNotTwoSeparateChecks) {
  // 每侧各 2 种（都在上限 2 内），但合并后共 4 种，必须判为不可行。
  EXPECT_TRUE(EvalMaxCountLocation({0, 1}, {2, 3}, 2).is_infeasible());
}

TEST(HcLabelValueMaxCountTest, LocationCrossSideSameValueCountsOnce) {
  // north 同时出现在两侧，合并后只有 {north, south} 两种。
  EXPECT_TRUE(EvalMaxCountLocation({0}, {0, 1}, 2).is_feasible());
  EXPECT_TRUE(EvalMaxCountLocation({0}, {0, 1}, 1).is_infeasible());
}

TEST(HcLabelValueMaxCountTest, CrossWordUnion) {
  auto labelset = MakeBigLabelset();
  const auto eval = [&](const std::vector<int>& pick_values, const std::vector<int>& drop_values,
                        const int max_count) {
    auto pick_bitset = labelset->empty_labelset_value_bitset();
    auto drop_bitset = labelset->empty_labelset_value_bitset();
    SetValues(*pick_bitset, 0, pick_values);
    SetValues(*drop_bitset, 0, drop_values);
    HcLabelValueMaxCount constraint({labelset.get(), 0, LabelValueEntity::kLocation}, max_count);
    FakeLoad load(nullptr, std::move(pick_bitset), std::move(drop_bitset));
    return constraint.eval(&load);
  };

  EXPECT_TRUE(eval({0, 128}, {64}, 3).is_feasible());
  EXPECT_TRUE(eval({0, 128}, {64}, 2).is_infeasible());
  EXPECT_TRUE(eval({128}, {128}, 1).is_feasible());
  EXPECT_TRUE(eval({129}, {129}, 0).is_infeasible());
}

TEST(HcLabelValueParserTest, ExclusiveParsesGroups) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Order\n"
                       "groups: [[cold, ambient], [ambient, dangerous]]");
  std::unique_ptr<HcLabelValueExclusive> constraint(
      HardConstrParser::label_value_exclusive(scenario.get(), item));
  ASSERT_NE(constraint, nullptr);
  EXPECT_EQ(constraint->scope.label_ind, 0);
  EXPECT_EQ(constraint->scope.entity, LabelValueEntity::kOrder);
  ASSERT_EQ(constraint->groups.size(), 2u);
  EXPECT_EQ(constraint->groups[0], (std::vector<int>{0, 1}));
  EXPECT_EQ(constraint->groups[1], (std::vector<int>{1, 2}));
}

TEST(HcLabelValueParserTest, ParsesFromHardConstraintsYaml) {
  const auto root =
      YamlNode(YAML::Load("hard_constraints:\n"
                          "  - code: LabelValueExclusive\n"
                          "    params:\n"
                          "      label_code: temperature\n"
                          "      entity: Order\n"
                          "      groups: [[cold, ambient]]\n"));
  const auto items = parse_hard_constr_items(root.get_yaml_node("hard_constraints"));
  ASSERT_EQ(items.size(), 1u);
  EXPECT_EQ(items[0].code, HardConstrCode::kLabelValueExclusive);

  auto scenario = MakeScenarioWithLabels();
  std::unique_ptr<HcLabelValueExclusive> constraint(
      HardConstrParser::label_value_exclusive(scenario.get(), items[0]));
  ASSERT_NE(constraint, nullptr);
  EXPECT_EQ(constraint->scope.label_ind, 0);
  ASSERT_EQ(constraint->groups.size(), 1u);
  EXPECT_EQ(constraint->groups[0], (std::vector<int>{0, 1}));
}

TEST(HcLabelValueParserTest, CompatibleAppendsUnlistedDefaultGroup) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueCompatible,
                       "label_code: temperature\nentity: Order\ngroups: [[cold, ambient]]");
  std::unique_ptr<HcLabelValueCompatible> constraint(
      HardConstrParser::label_value_compatible(scenario.get(), item));
  ASSERT_NE(constraint, nullptr);
  ASSERT_EQ(constraint->groups.size(), 2u);
  EXPECT_EQ(constraint->groups[0], (std::vector<int>{0, 1}));
  EXPECT_EQ(constraint->groups[1], (std::vector<int>{2, 3}));
}

TEST(HcLabelValueParserTest, LocationEntityUsesLocationLabelset) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: region\nentity: Location\ngroups: [[north, south]]");
  std::unique_ptr<HcLabelValueExclusive> constraint(
      HardConstrParser::label_value_exclusive(scenario.get(), item));
  ASSERT_NE(constraint, nullptr);
  EXPECT_EQ(constraint->scope.label_ind, 0);
  EXPECT_EQ(constraint->scope.entity, LabelValueEntity::kLocation);
  EXPECT_EQ(constraint->scope.side, LabelValueSide::kBoth);
  EXPECT_EQ(constraint->scope.labelset, scenario->label_manager->location_labelset.get());
}

TEST(HcLabelValueParserTest, ParsesLocationSide) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: region\nentity: Location\nside: Pick\n"
                       "groups: [[north, south]]");
  std::unique_ptr<HcLabelValueExclusive> constraint(
      HardConstrParser::label_value_exclusive(scenario.get(), item));
  ASSERT_NE(constraint, nullptr);
  EXPECT_EQ(constraint->scope.side, LabelValueSide::kPick);
}

TEST(HcLabelValueParserTest, ParsesEntityIgnoreCase) {
  auto scenario = MakeScenarioWithLabels();
  for (const std::string& entity : {"order", "ORDER", "OrDeR"}) {
    auto item =
        MakeItem(HardConstrCode::kLabelValueExclusive,
                 "label_code: temperature\nentity: " + entity + "\ngroups: [[cold, ambient]]");
    std::unique_ptr<HcLabelValueExclusive> constraint(
        HardConstrParser::label_value_exclusive(scenario.get(), item));
    ASSERT_NE(constraint, nullptr);
    EXPECT_EQ(constraint->scope.entity, LabelValueEntity::kOrder) << entity;
  }
}

TEST(HcLabelValueParserTest, ParsesLocationSideIgnoreCase) {
  auto scenario = MakeScenarioWithLabels();
  const std::vector<std::pair<std::string, LabelValueSide>> cases = {
      {"pick", LabelValueSide::kPick}, {"PICK", LabelValueSide::kPick},
      {"drop", LabelValueSide::kDrop}, {"Drop", LabelValueSide::kDrop},
      {"both", LabelValueSide::kBoth},
  };
  for (const auto& [text, expected] : cases) {
    auto item = MakeItem(
        HardConstrCode::kLabelValueExclusive,
        "label_code: region\nentity: location\nside: " + text + "\ngroups: [[north, south]]");
    std::unique_ptr<HcLabelValueExclusive> constraint(
        HardConstrParser::label_value_exclusive(scenario.get(), item));
    ASSERT_NE(constraint, nullptr);
    EXPECT_EQ(constraint->scope.side, expected) << text;
  }
}

TEST(HcLabelValueParserTest, UnknownEntityKeepsInputAndListsValidNames) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Vehicle\ngroups: [[cold]]");

  try {
    (void)HardConstrParser::label_value_exclusive(scenario.get(), item);
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find("Vehicle"), std::string::npos);
    EXPECT_NE(message.find("Location, Order"), std::string::npos);
  }
}

TEST(HcLabelValueParserTest, UnknownSideKeepsInputAndListsValidNames) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: region\nentity: Location\nside: Middle\n"
                       "groups: [[north, south]]");

  try {
    (void)HardConstrParser::label_value_exclusive(scenario.get(), item);
    FAIL() << "expected std::runtime_error";
  } catch (const std::runtime_error& e) {
    const std::string message = e.what();
    EXPECT_NE(message.find("Middle"), std::string::npos);
    EXPECT_NE(message.find("Both, Pick, Drop"), std::string::npos);
  }
}

TEST(HcLabelValueParserTest, ThrowsOnInvalidLocationSide) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: region\nentity: Location\nside: Middle\n"
                       "groups: [[north, south]]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnSideForOrder) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Order\nside: Pick\n"
                       "groups: [[cold, ambient]]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnUnknownEntity) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Vehicle\ngroups: [[cold]]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnUnknownLabelCode) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: nonexistent\nentity: Order\ngroups: [[cold]]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnUnknownValueCode) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Order\ngroups: [[cold, nonexistent]]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnEmptyGroups) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Order\ngroups: []");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnEmptyGroup) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Order\ngroups: [[]]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnDuplicateValueInSameGroup) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Order\ngroups: [[cold, cold]]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnCompatibleOverlapAcrossGroups) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueCompatible,
                       "label_code: temperature\nentity: Order\n"
                       "groups: [[cold, ambient], [ambient, dangerous]]");
  EXPECT_THROW(HardConstrParser::label_value_compatible(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ExclusiveOverlapAcrossGroupsIsAllowed) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Order\n"
                       "groups: [[cold, ambient], [ambient, dangerous]]");
  EXPECT_NO_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item));
}

TEST(HcLabelValueParserTest, ThrowsOnMalformedGroups) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueExclusive,
                       "label_code: temperature\nentity: Order\ngroups: [cold, ambient]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, ThrowsOnMissingEntity) {
  auto scenario = MakeScenarioWithLabels();
  auto item =
      MakeItem(HardConstrCode::kLabelValueExclusive, "label_code: temperature\ngroups: [[cold]]");
  EXPECT_THROW(HardConstrParser::label_value_exclusive(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, MaxCountParsesScopeAndLimit) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueMaxCount,
                       "label_code: region\nentity: Location\nside: Pick\nmax_count: 2");
  std::unique_ptr<HcLabelValueMaxCount> constraint(
      HardConstrParser::label_value_max_count(scenario.get(), item));
  ASSERT_NE(constraint, nullptr);
  EXPECT_EQ(constraint->scope.label_ind, 0);
  EXPECT_EQ(constraint->scope.entity, LabelValueEntity::kLocation);
  EXPECT_EQ(constraint->scope.side, LabelValueSide::kPick);
  EXPECT_EQ(constraint->scope.labelset, scenario->label_manager->location_labelset.get());
  EXPECT_EQ(constraint->max_count, 2);
}

TEST(HcLabelValueParserTest, MaxCountDefaultsToBothSide) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueMaxCount,
                       "label_code: region\nentity: Location\nmax_count: 1");
  std::unique_ptr<HcLabelValueMaxCount> constraint(
      HardConstrParser::label_value_max_count(scenario.get(), item));
  ASSERT_NE(constraint, nullptr);
  EXPECT_EQ(constraint->scope.side, LabelValueSide::kBoth);
}

TEST(HcLabelValueParserTest, MaxCountOrderUsesOrderLabelset) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueMaxCount,
                       "label_code: temperature\nentity: Order\nmax_count: 0");
  std::unique_ptr<HcLabelValueMaxCount> constraint(
      HardConstrParser::label_value_max_count(scenario.get(), item));
  ASSERT_NE(constraint, nullptr);
  EXPECT_EQ(constraint->scope.entity, LabelValueEntity::kOrder);
  EXPECT_EQ(constraint->scope.labelset, scenario->label_manager->order_labelset.get());
  EXPECT_EQ(constraint->max_count, 0);
}

TEST(HcLabelValueParserTest, MaxCountThrowsOnNegativeLimit) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueMaxCount,
                       "label_code: temperature\nentity: Order\nmax_count: -1");
  EXPECT_THROW(HardConstrParser::label_value_max_count(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, MaxCountThrowsOnMissingLimit) {
  auto scenario = MakeScenarioWithLabels();
  auto item =
      MakeItem(HardConstrCode::kLabelValueMaxCount, "label_code: temperature\nentity: Order");
  EXPECT_THROW(HardConstrParser::label_value_max_count(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, MaxCountThrowsOnNonIntegerLimit) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueMaxCount,
                       "label_code: temperature\nentity: Order\nmax_count: two");
  EXPECT_THROW(HardConstrParser::label_value_max_count(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, MaxCountThrowsOnSideForOrder) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueMaxCount,
                       "label_code: temperature\nentity: Order\nside: Pick\nmax_count: 2");
  EXPECT_THROW(HardConstrParser::label_value_max_count(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, MaxCountThrowsOnUnknownLabelCode) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueMaxCount,
                       "label_code: nonexistent\nentity: Order\nmax_count: 2");
  EXPECT_THROW(HardConstrParser::label_value_max_count(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueParserTest, MaxCountThrowsOnUnknownEntity) {
  auto scenario = MakeScenarioWithLabels();
  auto item = MakeItem(HardConstrCode::kLabelValueMaxCount,
                       "label_code: temperature\nentity: Vehicle\nmax_count: 2");
  EXPECT_THROW(HardConstrParser::label_value_max_count(scenario.get(), item), std::runtime_error);
}

TEST(HcLabelValueManagerTest, RegistersConfiguredConstraints) {
  auto scenario = MakeScenarioWithLabels();
  auto logger =
      std::make_shared<spdlog::logger>("test", std::make_shared<spdlog::sinks::null_sink_mt>());
  Parameter parameter(logger);
  parameter.hard_constr_items.emplace_back(
      HardConstrCode::kLabelValueExclusive,
      YamlNode(YAML::Load("label_code: temperature\nentity: Order\ngroups: [[cold, ambient]]")));
  parameter.hard_constr_items.emplace_back(
      HardConstrCode::kLabelValueCompatible,
      YamlNode(YAML::Load("label_code: region\nentity: Location\ngroups: [[north, south]]")));
  parameter.hard_constr_items.emplace_back(
      HardConstrCode::kLabelValueMaxCount,
      YamlNode(YAML::Load("label_code: region\nentity: Location\nside: Drop\nmax_count: 2")));

  HardConstraintManager manager(scenario.get(), &parameter);
  bool has_exclusive = false;
  bool has_compatible = false;
  bool has_max_count = false;
  for (const auto& constraint : manager.constrs) {
    has_exclusive |= constraint->code == HardConstrCode::kLabelValueExclusive;
    has_compatible |= constraint->code == HardConstrCode::kLabelValueCompatible;
    has_max_count |= constraint->code == HardConstrCode::kLabelValueMaxCount;
  }
  EXPECT_TRUE(has_exclusive);
  EXPECT_TRUE(has_compatible);
  EXPECT_TRUE(has_max_count);
}
