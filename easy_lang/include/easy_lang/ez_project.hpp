#pragma once

#include "easy_lang/source_map.hpp"
#include "eobjparse/project.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Easy 文本工程布局（e26/e27 仅作为语言演进版本元数据）：
//   <名>.eproj        工程清单（JSONC，standard 规范为 "easy"，兼容旧 "e26"），libraries 只放真实依赖，IDE 勾选的支持库在 workspace 里
//   src/              sourceDir：*.ez 普通程序集，*.cls.ez 类，*.win.ez 窗口程序集（与同名 *.ui.json/*.ui.ez 配对），
//                     *.global.ez / *.type.ez / *.const.ez / *.extern.ez 分别是全局变量、数据类型、常量资源、DLL 命令
//   forms/            formsDir：窗口定义及闭源控件二进制属性文件 *.bin
//   assets/           assetsDir：图片、声音等，常量里用 "@file:assets/..." 引用
//   .easy/<名>.workspace.json   本机 IDE 状态，不入库
// 同目录迁移时用 <名>.eproj + <名>.src/，靠 sourceDir/formsDir/assetsDir 隔离多个工程。
// 未写 sources 时按字典序递归扫描 sourceDir 与 formsDir，跳过 .easy/。

namespace easy_lang {

// 0. 语言标准标识与演进版本元数据

inline constexpr std::string_view kCanonicalProjectStandard = "easy";

enum class LanguageEdition : uint8_t {
    Easy26 = 0, // 26 标准（当前稳定版本）
    Easy27 = 1, // 27 标准（演进预留）
};

// 规范化工程 standard 字段：接受 "easy" 与历史 "e26"（含大小写及首尾空白变体），统一返回 "easy"；未知标准返回 nullopt。
[[nodiscard]] std::optional<std::string_view> normalize_project_standard(std::string_view raw) noexcept;
[[nodiscard]] bool is_supported_project_standard(std::string_view raw) noexcept;

// 语言版本元数据（edition）："e26"/"easy26"/"26" <-> Easy26，"e27"/"easy27"/"27" <-> Easy27。
[[nodiscard]] std::string_view language_edition_to_string(LanguageEdition edition) noexcept;
[[nodiscard]] std::optional<LanguageEdition> language_edition_from_string(std::string_view raw) noexcept;

// 1. .ez / .ui 文件分类

enum class EzFileKind : uint8_t {
    Unknown = 0,
    Assembly,        // *.ez (ordinary / startup assembly)
    Class,           // *.cls.ez
    WindowAssembly,  // *.win.ez
    Globals,         // *.global.ez
    DataTypes,       // *.type.ez
    Constants,       // *.const.ez
    ExternalLibrary, // *.extern.ez (DLL / .so / .dylib)
    UiDsl,           // *.ui.ez
    UiJson,          // *.ui.json
};

[[nodiscard]] EzFileKind classify_ez_file(std::string_view path) noexcept;
[[nodiscard]] std::string_view ez_file_kind_name(EzFileKind kind) noexcept;
[[nodiscard]] std::string ez_file_stem(std::string_view path);

// UTF-8 <-> std::filesystem::path helpers (cross-platform, zero Win32 headers).
[[nodiscard]] std::filesystem::path utf8_to_fs_path(std::string_view utf8);
[[nodiscard]] std::string fs_path_to_utf8(const std::filesystem::path& path);

// 2. *.eproj — Project Manifest (Real Project Dependencies ONLY)

struct EzVersion {
    uint32_t major = 1;
    uint32_t minor = 0;
    uint32_t build = 0;
    uint32_t revision = 0;

    [[nodiscard]] bool operator==(const EzVersion&) const = default;
};

struct EzEntry {
    std::string window;
    std::string subprogram;

    [[nodiscard]] bool empty() const noexcept { return window.empty() && subprogram.empty(); }
    [[nodiscard]] bool operator==(const EzEntry&) const = default;
};

struct EzLibraryRef {
    std::string stem;
    std::string guid;
    std::string min_version;
    bool optional = false;

    [[nodiscard]] bool operator==(const EzLibraryRef&) const = default;
};

struct EzConditionProfile {
    std::string label;
    std::vector<std::string> macros;

    [[nodiscard]] bool operator==(const EzConditionProfile&) const = default;
};

struct EzConditions {
    std::string active;
    std::vector<EzConditionProfile> profiles;

    [[nodiscard]] bool empty() const noexcept { return active.empty() && profiles.empty(); }
    [[nodiscard]] bool operator==(const EzConditions&) const = default;
};

struct EzModuleRef {
    std::string path;
    std::string alias;
    bool optional = false;
    bool re_export = false;

    [[nodiscard]] bool operator==(const EzModuleRef&) const = default;
};

struct EzMetadata {
    std::string author;
    std::string email;
    std::string homepage;
    std::string copyright;
    std::string description;
    std::string remark;
    std::string icon;
    std::string debug_args;

    [[nodiscard]] bool empty() const noexcept {
        return author.empty() && email.empty() && homepage.empty() && copyright.empty() &&
               description.empty() && remark.empty() && icon.empty() && debug_args.empty();
    }
    [[nodiscard]] bool operator==(const EzMetadata&) const = default;
};

struct EzBuildHints {
    std::string default_arch;
    std::string link;
    std::optional<bool> check_bounds;

    [[nodiscard]] bool empty() const noexcept {
        return default_arch.empty() && link.empty() && !check_bounds.has_value();
    }
    [[nodiscard]] bool operator==(const EzBuildHints&) const = default;
};

struct EzManifest {
    std::string standard = std::string(kCanonicalProjectStandard);
    LanguageEdition edition = LanguageEdition::Easy26;
    std::string name;
    EzVersion version;
    eobjparse::sections::CompileTarget target = eobjparse::sections::CompileTarget::UniversalApp;
    std::string source_dir;
    std::string forms_dir;
    std::string assets_dir;
    EzEntry entry;
    std::vector<EzLibraryRef> libraries; // Real project dependencies ONLY (never IDE-only checkboxes)
    EzConditions conditions;
    std::vector<EzModuleRef> modules;
    std::vector<std::string> sources;
    EzMetadata metadata;
    EzBuildHints build;

    [[nodiscard]] std::string effective_source_dir() const;
    [[nodiscard]] std::string effective_forms_dir() const;
    [[nodiscard]] std::string effective_assets_dir() const;
};

[[nodiscard]] std::string_view compile_target_to_string(eobjparse::sections::CompileTarget target) noexcept;
[[nodiscard]] std::optional<eobjparse::sections::CompileTarget> compile_target_from_string(std::string_view s) noexcept;

[[nodiscard]] bool is_eproj_path(const std::filesystem::path& path) noexcept;
[[nodiscard]] std::filesystem::path find_eproj_in_dir(const std::filesystem::path& dir);
[[nodiscard]] std::filesystem::path resolve_eproj_manifest(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path workspace_file_for_eproj(const std::filesystem::path& manifest_path);
[[nodiscard]] std::string default_eproj_filename(std::string_view project_name);

[[nodiscard]] bool parse_ez_manifest(std::string_view jsonc_utf8,
                                     EzManifest& out,
                                     std::string* error = nullptr);
[[nodiscard]] std::string write_ez_manifest(const EzManifest& manifest, bool pretty = true);
[[nodiscard]] bool load_ez_manifest_file(const std::filesystem::path& path,
                                         EzManifest& out,
                                         std::string* error = nullptr);
[[nodiscard]] bool save_ez_manifest_file(const std::filesystem::path& path,
                                         const EzManifest& manifest,
                                         std::string* error = nullptr);

// 3. .easy/<stem>.workspace.json — User-Local IDE State (Gitignored)

struct EzOpenTab {
    std::string file;
    std::string kind = "code";
    bool pinned = false;

    [[nodiscard]] bool operator==(const EzOpenTab&) const = default;
};

struct EzEditorCursor {
    uint32_t line = 1;
    uint32_t col = 1;
    int32_t scroll_y = 0;
    std::vector<std::string> folded_subs;

    [[nodiscard]] bool operator==(const EzEditorCursor&) const = default;
};

struct EzBreakpoint {
    std::string file;
    uint32_t line = 1;
    bool enabled = true;
    std::string condition;
    uint32_t hit_count = 0;
    std::string log_message;

    [[nodiscard]] bool operator==(const EzBreakpoint&) const = default;
};

struct EzActiveBuildTarget {
    std::string os;
    std::string arch;
    std::string link;
    bool debug = true;
    bool present = false;

    [[nodiscard]] bool operator==(const EzActiveBuildTarget&) const = default;
};

struct EzWorkspaceState {
    uint32_t version = 1;
    std::vector<EzOpenTab> open_tabs;
    std::string active_tab;
    std::map<std::string, EzEditorCursor> cursors;
    std::vector<EzBreakpoint> breakpoints;
    std::vector<std::string> watches;
    // IDE-visible support library checkboxes; strictly separate from *.eproj#libraries.
    std::vector<std::string> ide_enabled_libraries;
    std::string active_condition_profile;
    EzActiveBuildTarget active_build_target;
};

[[nodiscard]] bool parse_ez_workspace_state(std::string_view jsonc_utf8,
                                            EzWorkspaceState& out,
                                            std::string* error = nullptr);
[[nodiscard]] std::string write_ez_workspace_state(const EzWorkspaceState& state, bool pretty = true);
[[nodiscard]] bool load_ez_workspace_state_file(const std::filesystem::path& path,
                                                EzWorkspaceState& out,
                                                std::string* error = nullptr);
[[nodiscard]] bool save_ez_workspace_state_file(const std::filesystem::path& path,
                                                const EzWorkspaceState& state,
                                                std::string* error = nullptr);

// 4. Project Directory Scanner

struct EzScannedFile {
    std::string rel_path; // Normalized POSIX relative path
    EzFileKind kind = EzFileKind::Unknown;
    std::string stem;
};

struct EzProjectScan {
    std::filesystem::path root_dir;
    bool has_manifest = false;
    std::string manifest_rel_path;
    bool has_workspace = false;
    std::string workspace_rel_path;
    std::vector<EzScannedFile> source_files; // Sorted lexicographically by rel_path
    std::vector<EzScannedFile> ui_files;     // Sorted lexicographically by rel_path
    std::vector<std::string> asset_files;    // Sorted lexicographically by rel_path
    std::vector<std::string> blob_files;     // External *.bin property blobs, sorted lexicographically
};

[[nodiscard]] bool scan_ez_project_dir(const std::filesystem::path& root_dir,
                                       EzProjectScan& out,
                                       std::string* error = nullptr,
                                       const EzManifest* manifest = nullptr,
                                       const std::filesystem::path& manifest_path = {});

[[nodiscard]] std::optional<EzScannedFile> find_paired_ui_file(const EzProjectScan& scan,
                                                               std::string_view win_ez_rel_path);

// 5. Two-Pass Declaration Skeleton Loader & Deterministic Exporter

struct EzSourceInput {
    std::string rel_path;
    EzFileKind kind = EzFileKind::Unknown;
    std::string content;
};

struct EzUiInput {
    std::string rel_path;
    EzFileKind kind = EzFileKind::UiJson;
    std::string stem;
    std::string content;
};

struct EzDiagnostic {
    SourceLocation location;
    std::string code;
    std::string message;
    bool is_error = true;
};

struct EzSkeletonResult {
    bool ok = true;
    eobjparse::Project project;
    SourceMap source_map;
    std::vector<EzDiagnostic> diagnostics;
};

[[nodiscard]] EzSkeletonResult parse_ez_declarations(
    const EzManifest& manifest,
    const std::vector<EzSourceInput>& sources,
    const std::vector<EzUiInput>& ui_files = {});

[[nodiscard]] EzSkeletonResult load_ez_project_skeleton(
    const std::filesystem::path& root_dir,
    EzManifest* out_manifest = nullptr,
    EzProjectScan* out_scan = nullptr);

struct EzExportedFile {
    std::string rel_path;
    EzFileKind kind = EzFileKind::Unknown;
    std::string content;
};

[[nodiscard]] std::vector<EzExportedFile> format_ez_project_skeleton(
    const eobjparse::Project& project,
    const EzManifest* manifest_override = nullptr);

[[nodiscard]] bool write_ez_project_skeleton(
    const std::filesystem::path& root_dir,
    const eobjparse::Project& project,
    const EzManifest* manifest_override = nullptr,
    std::string* error = nullptr);

} // namespace easy_lang
