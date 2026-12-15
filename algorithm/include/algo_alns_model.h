/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <memory>
#include <optional>

#include "algo_alns_operator.h"
#include "algo_alns_parameter.h"
#include "algo_alns_solution_manager.h"
#include "algo_ls.h"
#include "algo_ls_search.h"
#include "algo_segment_builder.h"
#include "pdm_solution.h"
#include "pdm_workspace.h"

class LoadPool;

class AlnsModel {
 public:
  /**
   * @brief 工作台
   */
  Workspace* workspace;
  /**
   * @brief alns 算法参数
   */
  const AlnsParameter* parameter;
  /**
   * @brief alns 算子管理器
   */
  AlnsOperatorManager* operator_manager;
  /**
   * @brief alns solution管理器
   */
  std::unique_ptr<AlnsSolutionManager> sol_manager;
  /**
   * @brief segment 生成器
   */
  std::unique_ptr<SegmentBuilder> segment_builder;
  /**
   * @brief 内嵌邻域搜索器, 首次使用时创建
   * @details 搜索器持有 KNN 剪枝图, 整个 solve() 里只建一次图并复用
   */
  mutable std::optional<LsSearch> ls_search;
  /**
   * @brief 归档目标车次池, 为空时不归档
   */
  LoadPool* load_pool;

  explicit AlnsModel(Workspace* _workspace, const AlnsParameter* _parameter,
                     AlnsOperatorManager* operator_manager, std::optional<LsSearchConfig> ls_config,
                     LoadPool* _load_pool);

  ~AlnsModel();

  [[nodiscard]] Solution::UPtr solve() const;
};
