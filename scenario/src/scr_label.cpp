/**
 * Copyright (c) 2026 Qi Li
 * SPDX-License-Identifier: Apache-2.0
 */

#include <spdlog/spdlog.h>

#include <stdexcept>
#include <string>

#include "c_csv_utils.h"
#include "c_file_utils.h"
#include "c_rapidcsv.h"
#include "scr_standard_csv_reader.h"
#include "se_schema.h"

std::unique_ptr<LabelManager> StandardCsvReader::loading_label() const {
  auto label_manager = std::make_unique<LabelManager>();
  // === loading Label.csv ===
  this->logger->info("Loading {} ...", LabelSchema::kFileName);
  const std::string label_file_path = this->root_dir + "/" + LabelSchema::kFileName;
  FileUtils::file_exists(label_file_path, LabelSchema::kFileName);
  rapidcsv::Document label_doc(label_file_path);
  // 校验 label 文件列是否缺失
  CsvUtils::check_column_exist(label_doc, LabelSchema::kHeaders, LabelSchema::kFileName);

  size_t label_count = label_doc.GetRowCount();
  for (size_t u = 0; u < label_count; u++) {
    const std::string dim_code =
        label_doc.GetCell<std::string>(LabelSchema::kHeaders[LabelSchema::kCode], u);
    const std::string dim_name =
        label_doc.GetCell<std::string>(LabelSchema::kHeaders[LabelSchema::kName], u);
    label_manager->create_label(dim_code, dim_name);
  }
  label_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     LabelSchema::kFileName, label_count);

  // === loading LabelValue.csv ===
  this->logger->info("Loading {} ...", LabelValueSchema::kFileName);
  const std::string label_value_file_path = this->root_dir + "/" + LabelValueSchema::kFileName;
  FileUtils::file_exists(label_value_file_path, LabelValueSchema::kFileName);
  rapidcsv::Document label_value_doc(label_value_file_path);
  // 校验 label value 文件列是否缺失
  CsvUtils::check_column_exist(label_value_doc, LabelValueSchema::kHeaders,
                               LabelValueSchema::kFileName);

  size_t label_value_count = label_value_doc.GetRowCount();
  for (size_t u = 0; u < label_value_count; u++) {
    const std::string label_code = label_value_doc.GetCell<std::string>(
        LabelValueSchema::kHeaders[LabelValueSchema::kLabelCode], u);
    const std::string label_value = label_value_doc.GetCell<std::string>(
        LabelValueSchema::kHeaders[LabelValueSchema::kLabelValue], u);
    Label* label = label_manager->get_label(label_code);
    if (label == nullptr) {
      throw std::runtime_error(std::string(LabelValueSchema::kFileName) +
                               " label_code: " + label_code + " not found");
    }
    LabelValue* label_value_ptr = label->add_label_value(label_value);
    if (label_value_ptr == nullptr) {
      throw std::runtime_error(std::string(LabelValueSchema::kFileName) +
                               " label_value: " + label_value + " is repetitive");
    }
  }
  label_value_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     LabelValueSchema::kFileName, label_value_count);

  // === loading LabelApply.csv ===
  this->logger->info("Loading {} ...", LabelApplySchema::kFileName);
  const std::string label_apply_file_path = this->root_dir + "/" + LabelApplySchema::kFileName;
  FileUtils::file_exists(label_apply_file_path, LabelApplySchema::kFileName);
  rapidcsv::Document label_apply_doc(label_apply_file_path);
  // 校验 label apply 文件列是否缺失
  CsvUtils::check_column_exist(label_apply_doc, LabelApplySchema::kHeaders,
                               LabelApplySchema::kFileName);

  size_t label_apply_row_count = label_apply_doc.GetRowCount();
  for (size_t u = 0; u < label_apply_row_count; u++) {
    const std::string label_code = label_apply_doc.GetCell<std::string>(
        LabelApplySchema::kHeaders[LabelApplySchema::kLabelCode], u);
    const std::string apply_item = label_apply_doc.GetCell<std::string>(
        LabelApplySchema::kHeaders[LabelApplySchema::kApplyItem], u);
    // 校验 label code 是否存在
    if (label_manager->get_label(label_code) == nullptr) {
      throw std::runtime_error(std::string(LabelApplySchema::kFileName) +
                               " label code: " + label_code + " not exist");
    }
    // 解析label和实体的映射关系
    if (!LabelSetSupportItem::kItemMap.count(apply_item)) {
      throw std::runtime_error(std::string(LabelApplySchema::kFileName) +
                               " apply item: " + apply_item + " not support");
    }
    label_manager->labelset_add_label(label_code, apply_item);
  }
  label_apply_doc.Clear();
  this->logger->info("Loading {} is complete. A total of {} pieces of data have been obtained.",
                     LabelApplySchema::kFileName, label_apply_row_count);

  return label_manager;
}
