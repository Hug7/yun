/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include "sc_dist.h"

// ====== implement of ScDistance ======
SoftConstrScore ScDistance::eval(Load* load) {
  return SoftConstrScore(this->code, 1,
                         this->dist_factor * static_cast<double>(load->get_total_travel_dist()));
}
