/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "pdm_load.h"

/**
 * @brief the load of MPMD VRP pattern
 */
class LoadMPMD : public Load {
 public:
  explicit LoadMPMD(LoadContext* context) : Load(context) {};

  explicit LoadMPMD(const Load* other) : Load(other) {};

  ~LoadMPMD() override;

  int get_pick_node_count() override;

  int get_drop_node_count() override;

  [[nodiscard]] const std::vector<std::int64_t>& get_peak_load_dims() const override;

  [[nodiscard]] const std::vector<std::int64_t>& get_total_load_dims() const override;

  LabelsetValueBitset* get_pick_loc_labelset_value_bitset() override;

  LabelsetValueBitset* get_drop_loc_labelset_value_bitset() override;

  LabelsetValueBitset* get_order_labelset_value_bitset() override;

  void fill_orders(std::vector<const Order*>& orders,
                   OrderFillMode mode = OrderFillMode::kStandard) override;

  std::vector<Activity*> get_pick_activities() override;

  [[nodiscard]] int get_order_count() const override;

  [[nodiscard]] int get_activity_count() const override;

  [[nodiscard]] bool more_pick_nodes() const override;

  [[nodiscard]] bool more_drop_nodes() const override;
};
