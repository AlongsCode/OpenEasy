#pragma once

// Internal shared helpers for the split ez_project translation units.

#include "easy_lang/decl_line.hpp"
#include "easy_lang/ez_project.hpp"

#include "edk/ids.hpp"

#include <yyjson.h>

#include <cstdint>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easy_lang::ez_proj_detail {

inline constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

// Defined in ez_project_manifest.cpp
std::string_view strip_bom(std::string_view s) noexcept;
std::string to_lower_ascii(std::string_view s);
bool ends_with_ci(std::string_view s, std::string_view suffix) noexcept;
std::string_view trim_sv(std::string_view s) noexcept;
std::string trim_str(std::string_view s);
std::string normalize_rel_dir(std::string_view raw);
bool is_same_or_subdir(std::string_view child, std::string_view parent) noexcept;
bool path_is_under_dir(std::string_view rel_path, std::string_view dir) noexcept;

bool read_text_file(const std::filesystem::path& path, std::string& out, std::string* error);
bool write_text_file(const std::filesystem::path& path, std::string_view content, std::string* error);

std::string get_str(yyjson_val* obj, const char* key, std::string_view def = {});
uint32_t get_u32(yyjson_val* obj, const char* key, uint32_t def = 0) noexcept;
int32_t get_i32(yyjson_val* obj, const char* key, int32_t def = 0) noexcept;
bool get_bool(yyjson_val* obj, const char* key, bool def = false) noexcept;
std::string serialize_mut_doc(yyjson_mut_doc* doc, bool pretty);

bool parse_version_string(std::string_view s, EzVersion& out) noexcept;
std::string strip_window_assembly_prefix(std::string_view asm_name);

// Defined in ez_project_export.cpp (paired .ez table format helpers)
std::string type_name_from_id(uint32_t type_id, const eobjparse::Project& proj);
std::string format_constant_literal(const eobjparse::sections::ConstantValue& cv);
void emit_extended_attrs_for(std::ostringstream& out,
                             const eobjparse::sections::ExtendedAttributes& attrs,
                             uint32_t target_id,
                             uint32_t owner_id,
                             std::string_view indent);

} // namespace easy_lang::ez_proj_detail
