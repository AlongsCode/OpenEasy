#pragma once

#include "ide_project_store.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_set>

namespace easycore_ide::core::store_detail {

// Defined in ide_project_store.cpp
eobjparse::bytes make_empty_statement_bytes();

bool write_bytes_atomic(const std::filesystem::path& target,
                        const uint8_t* data, size_t size,
                        std::string& out_error);

uint32_t next_project_serial(const eobjparse::Project& raw);

std::string trim_utf8(std::string_view sv);

std::string path_compare_key(std::string_view p);

void ensure_section_slot(eobjparse::Project& raw, eobjparse::archive::SectionKind kind);

void erase_handlers_and_sync_pkg(eobjparse::Project& raw,
                                 const std::unordered_set<uint32_t>& asm_ids,
                                 const std::unordered_set<uint32_t>& member_ids,
                                 std::unordered_set<uint32_t>& out_erased_ids);

// Defined in ide_project_store_forms.cpp
size_t total_form_units(const eobjparse::Project& raw);
size_t total_form_menus(const eobjparse::Project& raw);
bool upgrade_designer_forms(eobjparse::Project& raw, std::string& error);

} // namespace easycore_ide::core::store_detail
