#pragma once

#include "ide_project_store_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core::decls_detail {

struct OldModuleStubSnapshot {
    std::unordered_map<std::string, uint32_t> classes;
    std::unordered_map<std::string, uint32_t> datatypes;
    std::unordered_map<std::string, uint32_t> dt_members; // dt_name + '\x1F' + mem_name
    std::unordered_map<std::string, uint32_t> globals;
    std::unordered_map<std::string, uint32_t> dlls;
    std::unordered_map<std::string, uint32_t> consts; // kind_char + '\x1F' + name
    std::unordered_map<std::string, std::vector<uint32_t>> subs;
    std::unordered_map<std::string, uint32_t> methods; // cls_name + '\x1F' + method_name
    std::unordered_map<uint32_t, std::string> id_to_name;
    bool had_any = false;
};

// Defined in ide_project_store_decls_module_inspect.cpp
std::string resolve_module_class_name(const eobjparse::Project& mod,
                                      const eobjparse::sections::Assembly& a);

std::string const_stub_key(edk::ids::ResourceKind kind, std::string_view name);

void recompute_module_span_high_water(eobjparse::sections::ModuleRecords& mr) noexcept;

void sync_aux_info2_records(eobjparse::Project& raw);

void remove_module_reference_stubs(eobjparse::Project& raw,
                                   const eobjparse::sections::ModuleRecord& rec,
                                   OldModuleStubSnapshot* out_snapshot = nullptr);

bool module_has_stubbable_public_declarations(const eobjparse::Project& mod);

bool load_ec_module_and_summary(const std::string& path_utf8,
                                const std::string& password_utf8,
                                eobjparse::Project& out_mod,
                                EcModuleSummary& out_summary,
                                std::string& out_error);

// Defined in ide_project_store_decls_module_stubs.cpp
void sync_module_reference_stubs(eobjparse::Project& raw,
                                 size_t mod_index,
                                 const eobjparse::Project& mod,
                                 bool* out_changed = nullptr);

} // namespace easycore_ide::core::decls_detail
