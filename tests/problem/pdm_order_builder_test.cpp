/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "pdm_order_builder.h"

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/null_sink.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "bdm_cargo_order.h"
#include "bdm_common.h"
#include "bdm_dimension.h"
#include "bdm_label.h"
#include "bdm_location.h"
#include "pdm_parameter.h"
#include "se_scenario.h"

namespace {

constexpr char TEMPERATURE_LABEL_CODE[] = "temperature";

class PdmOrderBuilderTest : public ::testing::Test {
 protected:
  void SetUp() override {
    this->scenario = std::make_unique<Scenario>();
    this->scenario->dim_manager = std::make_unique<DimensionManager>();
    this->scenario->label_manager = std::make_unique<LabelManager>();
    this->scenario->location_manager = std::make_unique<LocationManager>(
        this->scenario->label_manager->location_labelset.get(), this->scenario->dim_manager.get());
    this->scenario->cargo_order_manager = std::make_unique<CargoOrderManager>(
        this->scenario->label_manager->order_labelset.get(), this->scenario->dim_manager.get());
    this->dim_manager = this->scenario->dim_manager.get();
    this->label_manager = this->scenario->label_manager.get();
    this->location_manager = this->scenario->location_manager.get();
    this->cargo_order_manager = this->scenario->cargo_order_manager.get();

    // 订单标签集合加一个 5 取值标签，取值 ind 按添加顺序为 0..4
    auto order_label = std::make_unique<Label>(
        TEMPERATURE_LABEL_CODE, TEMPERATURE_LABEL_CODE,
        static_cast<int>(this->label_manager->order_labelset->labels.size()));
    for (const char* value : {"cold", "ambient", "dangerous", "fragile", "normal"}) {
      order_label->add_label_value(value);
    }
    Label* order_label_ptr = order_label.get();
    this->label_manager->order_labelset->add_label(order_label_ptr);
    this->label_manager->labels.push_back(std::move(order_label));
    this->temperature_label = order_label_ptr;
    this->temperature_label_ind =
        this->label_manager->order_labelset->get_label_ind(TEMPERATURE_LABEL_CODE);

    auto logger = std::make_shared<spdlog::logger>("pdm_order_builder_test",
                                                   std::make_shared<spdlog::sinks::null_sink_mt>());
    this->parameter = std::make_unique<Parameter>(logger);
    this->parameter->plan_datetime_range = std::make_unique<PlanDatetimeRange>();

    this->pick_loc = this->MakeLocation("P0");
    this->drop_loc = this->MakeLocation("D0");
  }

  Location* MakeLocation(const std::string& code) {
    return this->location_manager->create_location(code, code, 0.0, 0.0);
  }

  // 创建一条 cargo order，其唯一子订单在 temperature 标签上取 values 中的取值，重量为 weight
  CargoOrder* MakeCargoOrder(const std::string& code, const std::vector<std::string>& values,
                             int weight = 0) {
    auto* cargo_order =
        this->cargo_order_manager->create_cargo_order(code, code, this->pick_loc, this->drop_loc);
    auto labelset_value = this->label_manager->order_labelset->empty_labelset_value();
    auto labelset_value_bitset = this->label_manager->order_labelset->empty_labelset_value_bitset();
    std::vector<std::int64_t> dim_vals = this->dim_manager->empty_dim_values();
    auto* sub_order = cargo_order->create_cargo_sub_order(code + "_sub", "sub", dim_vals,
                                                          std::move(labelset_value),
                                                          std::move(labelset_value_bitset), 1);
    for (const auto& value : values) {
      sub_order->update_labelset_value(this->temperature_label_ind,
                                       this->temperature_label->get_label_value(value));
    }
    this->weights[cargo_order] = weight;
    return cargo_order;
  }

  CargoOrderGroupRule MakeRule(const std::vector<std::vector<std::string>>& label_value_groups) {
    CargoOrderGroupRule rule(this->label_manager->order_labelset.get());
    rule.set_rule(TEMPERATURE_LABEL_CODE, label_value_groups);
    return rule;
  }

  // 伪可配送判定：组内 cargo order 的重量之和不超过 capacity
  std::vector<std::vector<CargoOrder*>> Group(const std::vector<CargoOrder*>& cargo_orders,
                                              const CargoOrderGroupRule& rule, int capacity) {
    const auto is_deliverable = [this, capacity](const std::vector<CargoOrder*>& group) {
      int weight = 0;
      for (const auto* cargo_order : group) {
        weight += this->weights.at(cargo_order);
      }
      return weight <= capacity;
    };
    return group_cargo_orders_by_label(cargo_orders, &rule, is_deliverable);
  }

  std::unique_ptr<Scenario> scenario;
  DimensionManager* dim_manager{nullptr};
  LabelManager* label_manager{nullptr};
  LocationManager* location_manager{nullptr};
  CargoOrderManager* cargo_order_manager{nullptr};
  std::unique_ptr<Parameter> parameter;
  Label* temperature_label{nullptr};
  int temperature_label_ind{-1};
  Location* pick_loc{nullptr};
  Location* drop_loc{nullptr};
  std::unordered_map<const CargoOrder*, int> weights;
};

// ====== group_cargo_orders_by_label ======
TEST_F(PdmOrderBuilderTest, SameLabelValuesMergeFirstThenGetPickedUpByLabelGroup) {
  // 同一标签值先各自合并成基础分组，拼装时能把基础分组再合并起来
  auto rule = this->MakeRule({{"cold", "ambient"}});
  auto* cold0 = this->MakeCargoOrder("CO0", {"cold"}, 100);
  auto* cold1 = this->MakeCargoOrder("CO1", {"cold"}, 100);
  auto* ambient = this->MakeCargoOrder("CO2", {"ambient"}, 150);

  const auto groups = Group({cold0, cold1, ambient}, rule, 400);

  ASSERT_EQ(groups.size(), 1);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({cold0, cold1, ambient}));
}

TEST_F(PdmOrderBuilderTest, BaseGroupsSplitByWeightThenMergeInLabelPass) {
  // 同一标签值按顺序贪心成两个基础分组，后面的标签分组拼装把首尾两组拼在一起
  auto rule = this->MakeRule({{"cold"}});
  auto* co0 = this->MakeCargoOrder("CO0", {"cold"}, 60);
  auto* co1 = this->MakeCargoOrder("CO1", {"cold"}, 60);
  auto* co2 = this->MakeCargoOrder("CO2", {"cold"}, 40);
  auto* co3 = this->MakeCargoOrder("CO3", {"cold"}, 40);

  const auto groups = Group({co0, co1, co2, co3}, rule, 100);

  ASSERT_EQ(groups.size(), 2);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({co0, co3}));
  EXPECT_EQ(groups[1], std::vector<CargoOrder*>({co1, co2}));
}

TEST_F(PdmOrderBuilderTest, LabelGroupsAreProcessedInListOrder) {
  // 容量 400：组[A,B]拼出(CO1,CO2)，组[A,C]拼出(CO0,CO3)，最后(CO5,CO6)，CO4单独
  auto rule = this->MakeRule({{"cold", "ambient"}, {"cold", "dangerous"}});
  auto* co0 = this->MakeCargoOrder("CO0", {"cold"}, 300);
  auto* co1 = this->MakeCargoOrder("CO1", {"cold", "ambient"}, 150);
  auto* co2 = this->MakeCargoOrder("CO2", {"ambient"}, 200);
  auto* co3 = this->MakeCargoOrder("CO3", {"dangerous"}, 100);
  auto* co4 = this->MakeCargoOrder("CO4", {"cold", "ambient"}, 400);
  auto* co5 = this->MakeCargoOrder("CO5", {"fragile"}, 200);
  auto* co6 = this->MakeCargoOrder("CO6", {"normal"}, 200);

  const auto groups = Group({co0, co1, co2, co3, co4, co5, co6}, rule, 400);

  ASSERT_EQ(groups.size(), 4);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({co1, co2}));
  EXPECT_EQ(groups[1], std::vector<CargoOrder*>({co0, co3}));
  EXPECT_EQ(groups[2], std::vector<CargoOrder*>({co5, co6}));
  EXPECT_EQ(groups[3], std::vector<CargoOrder*>({co4}));
}

TEST_F(PdmOrderBuilderTest, GroupMatchedButNotMergedFlowsToNextLabelGroup) {
  // 第一条在组[cold]里没拼上，流到组[cold,ambient]后与 ambient 合并
  auto rule = this->MakeRule({{"cold"}, {"cold", "ambient"}});
  auto* cold = this->MakeCargoOrder("CO0", {"cold"}, 300);
  auto* ambient = this->MakeCargoOrder("CO1", {"ambient"}, 100);

  const auto groups = Group({cold, ambient}, rule, 400);

  ASSERT_EQ(groups.size(), 1);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({cold, ambient}));
}

TEST_F(PdmOrderBuilderTest, EmptyLabelValuesSkipLabelGroups) {
  // 空标签值不参与任何标签分组，只在最后一轮拼装
  auto rule = this->MakeRule({{"cold"}, {"ambient"}});
  auto* cold = this->MakeCargoOrder("CO0", {"cold"}, 50);
  auto* ambient = this->MakeCargoOrder("CO1", {"ambient"}, 50);
  auto* empty = this->MakeCargoOrder("CO2", {}, 50);

  const auto groups = Group({cold, ambient, empty}, rule, 100);

  ASSERT_EQ(groups.size(), 2);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({cold, ambient}));
  EXPECT_EQ(groups[1], std::vector<CargoOrder*>({empty}));
}

TEST_F(PdmOrderBuilderTest, EmptyLabelValuesMergeInLastRound) {
  // 两条空标签值先各自合并，最后与不符合任何标签分组的订单尝试合并，装不下就分开
  auto rule = this->MakeRule({{"cold"}});
  auto* empty0 = this->MakeCargoOrder("CO0", {}, 50);
  auto* empty1 = this->MakeCargoOrder("CO1", {}, 50);
  auto* fragile = this->MakeCargoOrder("CO2", {"fragile"}, 50);

  const auto groups = Group({empty0, empty1, fragile}, rule, 120);

  ASSERT_EQ(groups.size(), 2);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({empty0, empty1}));
  EXPECT_EQ(groups[1], std::vector<CargoOrder*>({fragile}));
}

TEST_F(PdmOrderBuilderTest, GroupWithoutAnyRuleMergesBucketInOrder) {
  // label 为空表示不按标签值分组，整个桶按顺序贪心合并
  const CargoOrderGroupRule rule(this->label_manager->order_labelset.get());
  auto* cold = this->MakeCargoOrder("CO0", {"cold"}, 60);
  auto* ambient = this->MakeCargoOrder("CO1", {"ambient"}, 60);

  const auto groups = Group({cold, ambient}, rule, 100);

  ASSERT_EQ(groups.size(), 2);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({cold}));
  EXPECT_EQ(groups[1], std::vector<CargoOrder*>({ambient}));
}

TEST_F(PdmOrderBuilderTest, GroupWithoutAnyRuleKeepsWholeBucketWhenDeliverable) {
  const CargoOrderGroupRule rule(this->label_manager->order_labelset.get());
  auto* cold = this->MakeCargoOrder("CO0", {"cold"}, 60);
  auto* ambient = this->MakeCargoOrder("CO1", {"ambient"}, 60);

  const auto groups = Group({cold, ambient}, rule, 400);

  ASSERT_EQ(groups.size(), 1);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({cold, ambient}));
}

TEST_F(PdmOrderBuilderTest, SingleCargoOrderBecomesOneGroup) {
  auto rule = this->MakeRule({{"cold"}});
  auto* cold = this->MakeCargoOrder("CO0", {"cold"}, 60);

  const auto groups = Group({cold}, rule, 100);

  ASSERT_EQ(groups.size(), 1);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({cold}));
}

TEST_F(PdmOrderBuilderTest, EmptyInputReturnsNoGroup) {
  auto rule = this->MakeRule({{"cold"}});
  EXPECT_TRUE(Group({}, rule, 100).empty());
}

// ====== pack_cargo_orders_into_deliverable_groups ======
TEST_F(PdmOrderBuilderTest, PackKeepsWholeGroupWhenDeliverable) {
  auto* co0 = this->MakeCargoOrder("CO0", {}, 1);
  auto* co1 = this->MakeCargoOrder("CO1", {}, 1);
  auto* co2 = this->MakeCargoOrder("CO2", {}, 1);
  // 伪可配送判定：组内 cargo order 条数不超过 3
  const auto is_deliverable = [](const std::vector<CargoOrder*>& group) {
    return group.size() <= 3;
  };

  const auto groups = pack_cargo_orders_into_deliverable_groups({co0, co1, co2}, is_deliverable);

  ASSERT_EQ(groups.size(), 1);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({co0, co1, co2}));
}

TEST_F(PdmOrderBuilderTest, PackSealsCurrentGroupWhenNextOrderMakesItUndeliverable) {
  auto* co0 = this->MakeCargoOrder("CO0", {}, 1);
  auto* co1 = this->MakeCargoOrder("CO1", {}, 1);
  auto* co2 = this->MakeCargoOrder("CO2", {}, 1);
  // 伪可配送判定：组内 cargo order 条数不超过 2
  const auto is_deliverable = [](const std::vector<CargoOrder*>& group) {
    return group.size() <= 2;
  };

  const auto groups = pack_cargo_orders_into_deliverable_groups({co0, co1, co2}, is_deliverable);

  ASSERT_EQ(groups.size(), 2);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({co0, co1}));
  EXPECT_EQ(groups[1], std::vector<CargoOrder*>({co2}));
}

TEST_F(PdmOrderBuilderTest, PackKeepsUndeliverableSingleOrderAlone) {
  auto* co0 = this->MakeCargoOrder("CO0", {}, 1);
  auto* co1 = this->MakeCargoOrder("CO1", {}, 1);
  auto* co2 = this->MakeCargoOrder("CO2", {}, 1);
  // 伪可配送判定：CO0 自身不可配送
  const auto is_deliverable = [co0](const std::vector<CargoOrder*>& group) {
    return std::ranges::find(group, co0) == group.end();
  };

  const auto groups = pack_cargo_orders_into_deliverable_groups({co0, co1, co2}, is_deliverable);

  ASSERT_EQ(groups.size(), 2);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({co0}));
  EXPECT_EQ(groups[1], std::vector<CargoOrder*>({co1, co2}));
}

TEST_F(PdmOrderBuilderTest, PackEmptyInputReturnsNoGroup) {
  const auto is_deliverable = [](const std::vector<CargoOrder*>&) { return true; };
  EXPECT_TRUE(pack_cargo_orders_into_deliverable_groups({}, is_deliverable).empty());
}

// ====== CargoOrderGroupRule::set_rule ======
TEST_F(PdmOrderBuilderTest, SetRuleAllowsSameLabelValueInMultipleGroups) {
  auto rule = this->MakeRule({{"cold"}, {"cold", "ambient"}});

  ASSERT_EQ(rule.label_value_ind_groups.size(), 2);
  EXPECT_EQ(rule.label_value_ind_groups[0],
            std::vector<int>({this->temperature_label->get_label_value("cold")->ind}));
  EXPECT_EQ(rule.label_value_ind_groups[1],
            std::vector<int>({this->temperature_label->get_label_value("cold")->ind,
                              this->temperature_label->get_label_value("ambient")->ind}));
}

TEST_F(PdmOrderBuilderTest, SetRuleSortsLabelValueIndicesInsideGroup) {
  auto rule = this->MakeRule({{"dangerous", "cold"}});

  ASSERT_EQ(rule.label_value_ind_groups.size(), 1);
  EXPECT_EQ(rule.label_value_ind_groups[0],
            std::vector<int>({this->temperature_label->get_label_value("cold")->ind,
                              this->temperature_label->get_label_value("dangerous")->ind}));
}

TEST_F(PdmOrderBuilderTest, SetRuleRejectsUnknownLabelValue) {
  CargoOrderGroupRule rule(this->label_manager->order_labelset.get());
  EXPECT_THROW(rule.set_rule(TEMPERATURE_LABEL_CODE, {{"cold"}, {"frozen"}}), std::runtime_error);
}

TEST_F(PdmOrderBuilderTest, SetRuleKeepsEmptyGroupList) {
  auto rule = this->MakeRule({});

  EXPECT_NE(rule.label, nullptr);
  EXPECT_TRUE(rule.label_value_ind_groups.empty());
}

// 与 docs/domain/cargo_order_merge.md 第 5 节的示例一致：常温=ambient、冷藏=cold、
// 冷冻=fragile、危化=dangerous
TEST_F(PdmOrderBuilderTest, DocExampleMergesElevenCargoOrdersIntoSix) {
  auto rule = this->MakeRule({{"ambient", "cold"}, {"cold", "fragile"}});
  auto* co0 = this->MakeCargoOrder("CO0", {"ambient"}, 150);
  auto* co1 = this->MakeCargoOrder("CO1", {"cold"}, 150);
  auto* co2 = this->MakeCargoOrder("CO2", {"ambient"}, 250);
  auto* co3 = this->MakeCargoOrder("CO3", {"fragile"}, 300);
  auto* co4 = this->MakeCargoOrder("CO4", {"cold", "fragile"}, 100);
  auto* co5 = this->MakeCargoOrder("CO5", {"dangerous"}, 100);
  auto* co6 = this->MakeCargoOrder("CO6", {}, 120);
  auto* co7 = this->MakeCargoOrder("CO7", {}, 120);
  auto* co8 = this->MakeCargoOrder("CO8", {"cold", "ambient"}, 200);
  auto* co9 = this->MakeCargoOrder("CO9", {"fragile"}, 300);
  auto* co10 = this->MakeCargoOrder("CO10", {"dangerous"}, 500);

  const auto groups = Group({co0, co1, co2, co3, co4, co5, co6, co7, co8, co9, co10}, rule, 400);

  ASSERT_EQ(groups.size(), 6);
  EXPECT_EQ(groups[0], std::vector<CargoOrder*>({co1, co8}));
  EXPECT_EQ(groups[1], std::vector<CargoOrder*>({co3, co4}));
  EXPECT_EQ(groups[2], std::vector<CargoOrder*>({co9, co5}));
  EXPECT_EQ(groups[3], std::vector<CargoOrder*>({co0, co2}));
  EXPECT_EQ(groups[4], std::vector<CargoOrder*>({co10}));
  EXPECT_EQ(groups[5], std::vector<CargoOrder*>({co6, co7}));
}

}  // namespace
