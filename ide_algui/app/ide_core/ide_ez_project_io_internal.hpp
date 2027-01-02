#pragma once

#include "ide_ez_project_io.hpp"

#include <edk/ids.hpp>
#include <yyjson.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace easycore_ide::core::ez_io_detail {

inline constexpr yyjson_read_flag kJsoncFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

// ---- 通用文本 / 文件 I/O / 移动端前导缓存辅助（定义于 ide_ez_project_io.cpp） ----

std::string_view trim_sv(std::string_view sv) noexcept;
std::string normalize_lib_stem(std::string_view raw);
std::string sanitize_filename_stem(std::string_view name, std::string_view fallback);
std::string alloc_unique_rel_path(std::unordered_set<std::string>& used_lower,
                                  const std::string& dir_prefix,
                                  const std::string& base_stem,
                                  const std::string& suffix);

bool write_bytes_atomic_ez(const std::filesystem::path& target,
                           const void* data,
                           size_t size,
                           std::string& out_err);
bool write_text_atomic_ez(const std::filesystem::path& target,
                          std::string_view text,
                          std::string& out_err);
bool read_text_file_utf8_ez(const std::filesystem::path& p, std::string& out);

std::string extract_mobile_preamble(std::string_view src);
std::string inject_mobile_preamble(std::string body, std::string_view preamble);
void clear_mobile_preambles(std::string_view project_path_utf8);
void store_mobile_preamble(std::string_view project_path_utf8, uint32_t asm_id, std::string preamble);
std::string lookup_mobile_preamble(std::string_view project_path_utf8, uint32_t asm_id);

std::string ensure_version_header(std::string src);
std::string guess_binary_asset_ext(edk::ids::ResourceKind kind, std::span<const uint8_t> data);
bool text_constant_needs_asset_file(std::string_view text) noexcept;
std::string serialize_yyjson_mut(yyjson_mut_doc* doc, bool pretty = true);
std::vector<std::string> split_macro_list(std::string_view raw);

// ---- Win32 窗体 JSON / DSL 转换辅助（定义于 ide_ez_project_io_ui_dsl.cpp） ----

uint32_t resolve_dsl_type_for_project(const eobjparse::Project& proj,
                                      const SdkMetadataIndex& sdk,
                                      std::string_view type_name);

yyjson_mut_val* build_win32_unit_json(
    yyjson_mut_doc* doc,
    const eobjparse::sections::Form& form,
    size_t unit_idx,
    const std::unordered_map<uint32_t, std::vector<size_t>>& children_by_parent,
    const SdkMetadataIndex& sdk,
    const std::filesystem::path& root_dir,
    const std::string& forms_prefix,
    const std::string& form_stem,
    std::unordered_set<std::string>& used_paths,
    std::vector<std::string>& used_ext_libs,
    const std::unordered_map<uint32_t, int32_t>& tab_page_of_unit,
    bool is_root,
    std::string& out_err);

yyjson_mut_val* build_win32_menus_json(yyjson_mut_doc* doc,
                                       const std::vector<eobjparse::sections::FormMenu>& menus);

} // namespace easycore_ide::core::ez_io_detail
