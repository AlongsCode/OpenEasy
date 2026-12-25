#pragma once

#include "ide_code_compiler.hpp"
#include "ide_project_store.hpp"

#include <easy_lang/ez_project.hpp>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

struct EzSaveOptions {
    std::vector<easy_lang::EzOpenTab> open_tabs;
    std::string active_tab;
    // IDE-visible support library checkboxes -> stored ONLY in `.easy/<stem>.workspace.json`.
    // Real project dependencies in `*.eproj` are ALWAYS computed via `compute_used_library_slots`.
    std::vector<std::string> ide_enabled_libraries;
    std::string active_condition_profile;
    easy_lang::EzActiveBuildTarget active_build_target;
    std::string source_dir; // Optional sourceDir override (e.g. "<stem>.src" for co-located projects)
    std::string forms_dir;  // Optional formsDir override (empty derives from sourceDir or "forms")
    std::string assets_dir; // Optional assetsDir override (empty derives from sourceDir or "assets")
    bool write_workspace_state = true;
    bool write_gitignore = true;
    bool emit_ui_dsl = true; // true: `<sourceDir>/<win>.ui.ez` via easy_lang::json_to_eui; false: `<sourceDir>/<win>.ui.json`
};

// Resolves a `*.eproj` manifest, a directory containing `*.eproj`, or a `.ez` file inside an e26 project
// to its `*.eproj` manifest path (empty if not found).
[[nodiscard]] std::filesystem::path resolve_ez_manifest_path(const std::filesystem::path& path);

// Returns true when `path` points to a `*.eproj` manifest, a directory containing `*.eproj`,
// or a `.ez` file belonging to an e26 project.
[[nodiscard]] bool is_ez_project_path(const std::filesystem::path& path);
[[nodiscard]] bool is_ez_project_path_utf8(std::string_view path_utf8);

// 将 *.eproj、.ez 或工程目录解析为工程根目录
[[nodiscard]] std::filesystem::path resolve_ez_project_root(const std::filesystem::path& dir_or_eproj);

// 保存/导出为 e26 *.eproj 工程目录（源码、UI、资源与 .easy 工作区状态）
[[nodiscard]] bool save_project_as_ez_dir(
    const IdeProjectDoc& doc,
    const SdkMetadataIndex& sdk,
    const std::filesystem::path& target_dir_or_eproj,
    const EzSaveOptions& opts,
    std::string& out_err,
    std::filesystem::path* out_manifest_path = nullptr);

// 从 *.eproj / 目录 / .ez 源码加载工程及可选工作区状态
[[nodiscard]] bool load_project_from_ez_dir(
    const std::filesystem::path& dir_or_eproj,
    const SdkMetadataIndex& sdk,
    IdeProjectDoc& out_doc,
    easy_lang::EzWorkspaceState* out_ws,
    std::string& out_err,
    StatementPolicy stmt_policy = StatementPolicy::RequireCompiled);

// 带短 TTL 缓存的易模块路径解析（同时缓存命中与缺失，避免项目打开/刷新树重复探测磁盘）
[[nodiscard]] std::string resolve_module_reference_path_cached(
    std::string_view recorded_path_utf8,
    std::string_view project_file_or_dir_utf8 = {},
    const std::vector<std::string>& configured_module_dirs = {});
void clear_module_reference_path_cache();

// e26 惰性编译程序集追踪表（PreservePending 打开大工程时仅预编译首程序集，其余按需/保存/构建时实体化）
void register_deferred_ez_assembly(std::string_view project_path_utf8, uint32_t assembly_id);
void clear_deferred_ez_assembly(std::string_view project_path_utf8, uint32_t assembly_id);
void clear_deferred_ez_project(std::string_view project_path_utf8);
[[nodiscard]] bool is_deferred_ez_assembly(std::string_view project_path_utf8, uint32_t assembly_id);
[[nodiscard]] bool has_deferred_ez_assemblies(std::string_view project_path_utf8);

// Win32 窗口 <-> .ui.ez 界面源码实时转换（供设计器侧栏与 AI 助手共用）
using Win32UnitPropList = std::vector<std::pair<std::string, std::string>>;

[[nodiscard]] bool format_win32_form_to_ui_dsl(
    const eobjparse::sections::Form& form,
    const SdkMetadataIndex& sdk,
    std::string& out_dsl,
    std::string& out_err,
    const std::vector<Win32UnitPropList>* live_fne_props = nullptr);

[[nodiscard]] bool apply_win32_form_ui_dsl(
    IdeProjectDoc& doc,
    size_t form_index,
    std::string_view dsl_utf8,
    const SdkMetadataIndex& sdk,
    std::string& out_err,
    std::vector<std::pair<std::string, Win32UnitPropList>>* out_fne_props = nullptr);

} // namespace easycore_ide::core
