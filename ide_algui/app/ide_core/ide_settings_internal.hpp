#pragma once

#include "ide_core/ide_settings.hpp"

#include <yyjson.h>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace easycore_ide::core::settings_detail {

using DocPtr    = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;

// Defined in ide_settings.cpp
std::string get_env_utf8(const char* name);
std::string get_exe_dir_utf8();

std::string trim_copy(std::string_view sv);
std::string lower_ascii_copy(std::string_view sv);

bool is_regular_file_safe(const std::filesystem::path& p);
bool is_dir_safe(const std::filesystem::path& p);
bool exists_safe(const std::filesystem::path& p);

void read_str(yyjson_val* obj, const char* key, std::string& dst);
void read_int(yyjson_val* obj, const char* key, int& dst);
void read_bool(yyjson_val* obj, const char* key, bool& dst);

void put_or_replace_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val);
void put_or_replace_int(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, int val);
void put_or_replace_bool(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, bool val);
void put_or_replace_real(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, double val);

DocPtr read_json_doc_allow_comments(const std::filesystem::path& p);
MutDocPtr load_or_create_settings_mut_doc(const std::filesystem::path& target, std::string* out_error);

bool write_json_atomic(const std::filesystem::path& target,
                       const std::string& payload,
                       std::string* out_error);

bool write_mut_doc_atomic(yyjson_mut_doc* mdoc,
                          const std::filesystem::path& target,
                          const char* serialize_err_msg,
                          std::string* out_error);

} // namespace easycore_ide::core::settings_detail
