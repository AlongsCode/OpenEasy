#pragma once
#include "edk_fne_host.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/project.hpp"
#include "platform/ec_os_platform.h"
#include <edk/lib_package.hpp>
#include <yyjson.h>
#include <expected>
#include <filesystem>
#include <memory>
#include <string>

namespace migrate {
namespace fs = std::filesystem;
namespace ids = eobjparse::library_identity;
namespace app = easycore_ide;
namespace core = app::core;
namespace sec = eobjparse::sections;
namespace prog = eobjparse::program;
using eobjparse::Project;
using eobjparse::u8;
using eobjparse::u16;
using eobjparse::u32;
using Result = std::expected<void, std::string>;

// A library type stores (slot + 1) in the high word. Array values add a flag.
inline bool retained_type(const Project& project, u32 type) {
    if (!edk::ids::IsLibraryDataType(type)) return false;
    const auto key = (type & ~0x20000000u) >> 16;
    return key > 1 && key <= project.program.libraries.size() && (type & 0xffffu);
}

inline std::string utf8(const fs::path& file) {
    const auto s = file.u8string();
    return {reinterpret_cast<const char*>(s.data()), s.size()};
}
inline std::string sha256(const fs::path& file) {
    char hash[65]{};
    return ec_sha256_file_hex(utf8(file).c_str(), hash) ? hash : "";
}

// Verify that canonical_path strictly resides inside canonical_root (rejecting symlinks/escapes outside root).
inline bool path_is_within(const fs::path& canonical_root, const fs::path& canonical_path) {
    if (canonical_root.empty() || canonical_path.empty()) return false;
    auto root_it = canonical_root.begin();
    auto path_it = canonical_path.begin();
    for (; root_it != canonical_root.end(); ++root_it) {
        if (root_it->empty()) continue;
        while (path_it != canonical_path.end() && path_it->empty()) ++path_it;
        if (path_it == canonical_path.end() || *root_it != *path_it) return false;
        ++path_it;
    }
    while (path_it != canonical_path.end() && path_it->empty()) ++path_it;
    return path_it != canonical_path.end();
}

struct Report {
    using Value = yyjson_mut_val;
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc{yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free};
    Value* root = yyjson_mut_obj(doc.get());
    Value* sources = array("dependencies");
    Value* loaded = array("resolved");
    Value* bindings = array("bindings");
    Value* issues = array("issues");
    u32 restored = 0;
    u32 pending = 0;
    u32 dll_boundary_encoding_added = 0;
    u32 dll_calling_convention_migrated = 0;
    bool needs_repair = false;
    Report() {
        yyjson_mut_doc_set_root(doc.get(), root);
        put(root, "schema", 1);
    }
    Value* array(const char* key) { return yyjson_mut_obj_add_arr(doc.get(), root, key); }
    Value* append(Value* arr) { return yyjson_mut_arr_add_obj(doc.get(), arr); }
    void put(Value* obj, const char* key, std::string_view value) {
        yyjson_mut_obj_add_strncpy(doc.get(), obj, key, value.data(), value.size());
    }
    void put(Value* obj, const char* key, uint64_t value) {
        yyjson_mut_obj_add_uint(doc.get(), obj, key, value);
    }
    void problem(std::string_view severity, std::string_view message, const sec::Handler* handler = nullptr, u32 offset = 0) {
        auto* item = append(issues);
        put(item, "severity", severity);
        put(item, "message", message);
        if (handler) {
            put(item, "handler", handler->name);
            put(item, "handlerId", handler->id);
            put(item, "offset", offset);
        }
        if (severity == "repair") needs_repair = true;
    }
};

// The source and target hosts have disjoint lifetimes. Only copied metadata crosses the boundary.
struct Environment {
    core::SdkMetadataIndex sdk;
    std::vector<sec::LibraryDescriptor> libraries;
    std::vector<sec::LibraryRequirement> requirements;
};

struct ExtSearchPaths {
    fs::path legacy_core_dir;
    std::vector<fs::path> dirs;
};

ExtSearchPaths build_ext_search_dirs(const fs::path& legacy_dir, const fs::path& target_dir,
                                     const fs::path& input_file);
std::vector<fs::path> find_extension_library_candidates(std::string_view file_ref, std::string_view guid,
                                                        const std::vector<fs::path>& search_dirs);
bool extension_guid_matches(std::string_view ref_file, std::string_view ref_guid,
                            std::string_view loaded_file, std::string_view loaded_guid) noexcept;
Result read_environment(const Project& project, const fs::path& dir, bool legacy, Environment& env, Report& report,
                        app::EdkFneHost* live = nullptr);
Result restore_statements(Project& project, const Environment& old, const Environment* target, Report& report,
                          const ExtSearchPaths* ext_search = nullptr);
std::expected<const core::SdkTypeMeta*, std::string> resolve_type(const core::SdkTypeMeta& source,
                                                                  const Environment& target);
Result rebind_declarations(Project& project, const Environment& old, const Environment& target, Report& report);
size_t migrate_legacy_dll_cdecl_prefix(Project& project, Report* report = nullptr);
size_t inject_legacy_dll_boundary_encoding(Project& project, eobjparse::text::Charset original_charset,
                                           Report* report = nullptr);
} // namespace migrate
