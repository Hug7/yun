/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <spdlog/spdlog.h>

#include <string>

#include "c_csv_utils.h"
#include "c_file_utils.h"
#include "c_rapidcsv.h"
#include "scr_standard_csv_reader.h"
#include "se_schema.h"

std::unique_ptr<DimensionManager> StandardCsvReader::loading_dimension() const {
  this->logger->info("Loading {} ...", DimensionSchema::kFileName);
  const std::string dimension_file_path = this->root_dir + "/" + DimensionSchema::kFileName;
  FileUtils::file_exists(dimension_file_path, DimensionSchema::kFileName);
  rapidcsv::Document dim_doc(dimension_file_path);
  CsvUtils::check_column_exist(dim_doc, DimensionSchema::kHeaders, DimensionSchema::kFileName);

  auto dimension_manager = std::make_unique<DimensionManager>();
  size_t row_count = dim_doc.GetRowCount();
  for (size_t u = 0; u < row_count; u++) {
    const std::string dimension_code =
        dim_doc.GetCell<std::string>(DimensionSchema::kHeaders[DimensionSchema::kCode], u);
    const std::string dimension_name =
        dim_doc.GetCell<std::string>(DimensionSchema::kHeaders[DimensionSchema::kName], u);
    const int percision =
        dim_doc.GetCell<int>(DimensionSchema::kHeaders[DimensionSchema::kPrecision], u);

    dimension_manager->create_dimension(dimension_code, dimension_name, percision);
  }
  dim_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     DimensionSchema::kFileName, row_count);

  return dimension_manager;
}
