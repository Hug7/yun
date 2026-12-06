/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <gtest/gtest.h>

#include <memory>

#include "pdm_load_profile.h"

namespace {

LoadConstrProfile::UPtr MakeProfile() {
  auto profile = std::make_unique<LoadConstrProfile>();
  profile->hard_constr_scores.push_back(HardConstrScore(
      HardConstrCode::TimeWindow, false, 1, 1, true, true, InfeasibleReasonCollection::TIME_WINDOW));
  profile->soft_constr_scores.push_back(SoftConstrScore(SoftConstrCode::Distance, 2, 3));
  profile->cost_constr_scores.push_back(
      CostConstrScore(CostConstrCode::Charge, 1, 4.5, true, true));
  profile->total_hard_penalty = 1;
  profile->total_soft_penalty = 6;
  profile->total_cost = 4.5;
  profile->obj_val = 11.5;
  profile->infeasible = true;
  return profile;
}

}  // namespace

TEST(LoadConstrProfileTest, CopyKeepsAggregatesObjectiveAndScores) {
  const auto source = MakeProfile();
  const auto copy = std::make_unique<LoadConstrProfile>(source);

  EXPECT_EQ(copy->total_hard_penalty, 1);
  EXPECT_EQ(copy->total_soft_penalty, 6);
  EXPECT_EQ(copy->total_cost, 4.5);
  EXPECT_EQ(copy->obj_val, 11.5);
  EXPECT_TRUE(copy->is_infeasible());

  ASSERT_EQ(copy->hard_constr_scores.size(), 1u);
  EXPECT_TRUE(copy->hard_constr_scores[0].is_infeasible());
  EXPECT_TRUE(copy->hard_constr_scores[0].is_seq());
  EXPECT_TRUE(copy->hard_constr_scores[0].is_vehicle());
  EXPECT_EQ(copy->hard_constr_scores[0].reason.code, InfeasibleReasonCollection::TIME_WINDOW.code);

  ASSERT_EQ(copy->soft_constr_scores.size(), 1u);
  EXPECT_EQ(copy->soft_constr_scores[0].get_score(), 6);

  ASSERT_EQ(copy->cost_constr_scores.size(), 1u);
  EXPECT_EQ(copy->cost_constr_scores[0].get_score(), 4.5);
}

TEST(LoadConstrProfileTest, ResetClearsScoresAndKeepsCapacity) {
  auto profile = MakeProfile();
  const size_t hard_capacity = profile->hard_constr_scores.capacity();

  profile->reset();

  EXPECT_TRUE(profile->hard_constr_scores.empty());
  EXPECT_TRUE(profile->soft_constr_scores.empty());
  EXPECT_TRUE(profile->cost_constr_scores.empty());
  EXPECT_EQ(profile->total_hard_penalty, 0);
  EXPECT_EQ(profile->total_soft_penalty, 0);
  EXPECT_EQ(profile->total_cost, 0);
  EXPECT_FALSE(profile->is_infeasible());
  EXPECT_GE(profile->hard_constr_scores.capacity(), hard_capacity);
}
