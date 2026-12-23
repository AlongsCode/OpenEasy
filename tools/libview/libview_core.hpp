#pragma once

// 支持库检查模型、包扫描与离线/沙盒加载器。

#include "binary_deps_parser.hpp"

#include <easy_libmeta/meta_catalog.hpp>
#include <easy_libmeta/meta_json_io.hpp>
#include <easy_libmeta/meta_model.hpp>
#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/lib_package.hpp>
#include <edk/platform.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace libview {

enum class LoadSource : std::uint8_t {
    None = 0,
    OfflineMetaJson,      // Loaded from lib.meta.json / *.meta.json (zero code execution)
    SandboxProbe32,       // Live probed via isolated 32-bit easy_fne_host32.exe
    SandboxProbe64,       // Live probed via isolated 64-bit easy_fne_host64.exe
};

struct ArtifactFile {
    std::string           filename;
    std::filesystem::path full_path;
    std::uint64_t         bytes = 0;
    std::uint32_t         pe_bitness = 0; // 32 / 64 for .fne/.fnl/.dll, 0 otherwise
    bool                  is_fne = false;
};

struct TargetArtifacts {
    std::string               target_id;     // e.g. "win32", "win64", "linux-x64-glibc"
    std::string               display_name;  // e.g. "Windows x86"
    std::string               short_tag;     // e.g. "Win32"
    std::filesystem::path     dir_path;
    bool                      present = false;
    std::vector<ArtifactFile> files;
};

struct PackageScan {
    std::filesystem::path        package_dir;
    std::filesystem::path        meta_json_path;
    bool                         has_meta_json = false;
    std::uint64_t                meta_json_bytes = 0;
    bool                         has_android_bundle = false;
    std::filesystem::path        android_manifest_path;
    std::vector<TargetArtifacts> targets;
};

struct ArchDiffInfo {
    bool        has_diff = false;
    std::string arch_name = "x64";
    std::string x86_ret;
    std::string x64_ret;
    bool        ret_changed = false;
    std::vector<std::pair<int, std::pair<std::string, std::string>>> arg_diffs; // (arg_idx, (x86, x64))
};

struct LoadedLibrary {
    easy_libmeta::LibraryMeta meta;
    std::string               raw_json;          // Pretty EDK v2 JSON
    LoadSource                source = LoadSource::None;
    std::filesystem::path     opened_path;       // Path originally requested by user
    std::filesystem::path     probed_fne_path;   // If probed from a real .fne/.fnl
    std::uint32_t             pe_bitness = 0;    // 32 / 64 if from PE file
    std::uint64_t             file_bytes = 0;
    std::string               sha256_hex;
    bool                      sandbox_isolated = false;
    double                      load_ms = 0.0;
    PackageScan                 package;
    std::vector<BinaryDepsInfo> binary_deps; // Static PE/ELF import & export tables of opened .fne and package binaries

    // Precomputed quick metrics for responsive UI
    edk::platform::os_mask_t  os_mask = 0;
    int                       platform_count = 0;
    int                       ui_unit_count = 0;
    int                       universal_unit_count = 0;
    int                       enum_type_count = 0;
    int                       async_cmd_count = 0;
    int                       fallible_cmd_count = 0;
    int                       arch_diff_cmd_count = 0;
    int                       arch_diff_type_count = 0;
    int                       visible_cmd_count = 0;
};

struct SidebarEntry {
    std::string           stem;
    std::string           display_name;
    std::string           version_str;
    std::string           guid;
    std::filesystem::path package_dir;
    std::filesystem::path meta_path;
    std::filesystem::path fne32_path;
    std::filesystem::path fne64_path;
    int                   cmd_count = 0;
    int                   type_count = 0;
    int                   const_count = 0;
    edk::platform::os_mask_t os_mask = 0;
    bool                  has_win32 = false;
    bool                  has_win64 = false;
    bool                  has_linux = false;
    bool                  has_android = false;
    bool                  has_ide_contributes = false;
    bool                  has_attr_schemas = false;
};

// ---- Human-Readable Chinese ABI Decoders ----

[[nodiscard]] std::string clean_category_name(std::string_view raw);
[[nodiscard]] std::string decode_language_name(std::int32_t lang_id);
[[nodiscard]] std::string decode_data_type_name(edk::abi::data_type_t dt,
                                                const easy_libmeta::LibraryMeta* self_lib = nullptr);
[[nodiscard]] std::string decode_property_kind_name(std::int16_t kind);
[[nodiscard]] std::string decode_user_level_name(std::int16_t lvl);
[[nodiscard]] std::string decode_const_type_name(edk::abi::ConstType kind);
[[nodiscard]] std::string format_const_value(const easy_libmeta::ConstantMeta& c);
[[nodiscard]] std::string format_typed_default(const easy_libmeta::TypedDefault& d);
[[nodiscard]] std::string format_byte_size(std::uint64_t bytes);

[[nodiscard]] std::vector<std::string> decode_lib_state_tags(std::uint32_t state);
[[nodiscard]] std::vector<std::string> decode_cmd_state_tags(std::uint16_t state);
[[nodiscard]] std::vector<std::string> decode_arg_state_tags(std::uint32_t state);
[[nodiscard]] std::vector<std::string> decode_type_state_tags(std::uint32_t state);
[[nodiscard]] std::vector<std::string> decode_prop_state_tags(std::uint16_t state);
[[nodiscard]] std::vector<std::string> decode_event_state_tags(std::uint32_t state);
[[nodiscard]] std::vector<std::string> decode_attr_target_tags(std::uint32_t target_mask);
[[nodiscard]] std::string              decode_attr_value_kind(std::uint8_t value_kind);
[[nodiscard]] std::string              decode_type_primary_kind(const easy_libmeta::TypeMeta& t);

[[nodiscard]] std::string format_command_signature(const easy_libmeta::LibraryMeta& lib,
                                                   const easy_libmeta::CommandMeta& cmd,
                                                   std::string_view arch = {});

[[nodiscard]] ArchDiffInfo inspect_command_arch_diff(const easy_libmeta::LibraryMeta& lib,
                                                     std::int32_t cmd_index,
                                                     std::string_view arch = "x64");

[[nodiscard]] std::string format_load_source_label(LoadSource src);

// ---- Workspace Discovery & Package Scanning ----

// Locate `<install_root>/libs` starting from executable directory (and parents / cwd).
[[nodiscard]] std::filesystem::path discover_libs_root(const std::filesystem::path& exe_dir);

// Scan all canonical packages under `<libs_root>` for the sidebar browser.
[[nodiscard]] std::vector<SidebarEntry> scan_installed_libraries(const std::filesystem::path& libs_root);

// Inspect all target directories & artifacts inside a single `libs/<name>/` package dir.
[[nodiscard]] PackageScan scan_package_directory(const std::filesystem::path& package_dir);

// Infer `libs/<name>/` package dir if `file_path` lies inside one (e.g. `libs/ert/native/win64/ert.fne`).
[[nodiscard]] std::filesystem::path infer_package_dir_from_path(const std::filesystem::path& file_path);

// ---- Unified Loader ----

struct LoadOptions {
    std::filesystem::path exe_dir;
    bool                  force_sandbox_probe = false; // If true on .fne, always run sandbox host (ignore sibling lib.meta.json)
    std::uint32_t         sandbox_timeout_ms  = 12000;
};

// Load any `.fne` / `.fnl`, `lib.meta.json` / `*.meta.json`, or `libs/<name>/` package folder.
[[nodiscard]] bool load_library_target(const std::filesystem::path& target_path,
                                       const LoadOptions& opts,
                                       LoadedLibrary& out,
                                       std::string& out_error);

// Recompute summary metrics on `out` after loading `out.meta`.
void compute_library_metrics(LoadedLibrary& out);

// ---- CLI Dump Formatter ----
[[nodiscard]] std::string format_cli_dump(const LoadedLibrary& lib);

} // namespace libview
