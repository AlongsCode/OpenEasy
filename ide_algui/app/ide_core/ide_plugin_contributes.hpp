#pragma once

#include "ide_code_compiler.hpp"

#include <easy_libmeta/meta_catalog.hpp>
#include <easy_libmeta/meta_model.hpp>
#include <eobjparse/project.hpp>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

struct IdePluginInsertEntry {
    std::string                 lib_stem;
    std::string                 lib_display_name;
    easy_libmeta::IdeInsertItem item;
};

struct IdePluginMenuGroup {
    std::string                       lib_stem;
    std::string                       lib_display_name; // Submenu label under 插入 → [支持库名]
    std::vector<IdePluginInsertEntry> items;
};

struct IdePluginToolEntry {
    std::string                       lib_stem;
    std::string                       lib_display_name;
    easy_libmeta::IdeToolContribution tool;
};

struct IdePluginToolGroup {
    std::string                     lib_stem;
    std::string                     lib_display_name;
    std::vector<IdePluginToolEntry> tools;
};

enum class PluginInsertTargetKind {
    Assembly,
    DataTypes,
    Constants,
    Globals,
    DllCommands,
};

struct IdePluginToolExecPlan {
    std::string              exe_path;
    std::vector<std::string> args;
    std::string              cwd;
    std::string              out_dir;
};

// Built-in Tier 1 declarative sample contribution for the `internet` library
// ("internet.newRoute" — "插入新路由...").
[[nodiscard]] easy_libmeta::IdeInsertItem make_builtin_internet_route_item();

// 识别插入模板目标页（.数据类型 / .常量 / .全局变量 / .DLL命令 / 程序集）
[[nodiscard]] PluginInsertTargetKind detect_insert_template_target_from_source(
    std::string_view source_utf8) noexcept;
[[nodiscard]] PluginInsertTargetKind detect_insert_template_target(
    const easy_libmeta::IdeInsertItem& item) noexcept;

// 收集当前已启用的支持库短名（小写）
[[nodiscard]] std::vector<std::string> collect_enabled_library_stems(
    const SdkMetadataIndex& sdk,
    const eobjparse::Project* proj = nullptr);

// 按已启用支持库过滤并分组收集插入模板菜单项（internet 启用且无外部配置时附带内置路由示例）
[[nodiscard]] std::vector<IdePluginMenuGroup> collect_enabled_insert_contributions(
    const easy_libmeta::LibraryMetaCatalog& catalog,
    const std::vector<std::string>& enabled_lib_stems,
    const SdkMetadataIndex* sdk = nullptr);

// 按已启用支持库过滤并分组收集 Tier-2 工具插件（忽略空 id/label；location_filter 非空时按 location 过滤，空 location 默认视为通用）
[[nodiscard]] std::vector<IdePluginToolGroup> collect_enabled_tool_contributions(
    const easy_libmeta::LibraryMetaCatalog& catalog,
    const std::vector<std::string>& enabled_lib_stems,
    const SdkMetadataIndex* sdk = nullptr,
    std::string_view location_filter = {});

// 在已启用支持库中按属性名查询 attrBadges（规范化去除 @ / ＠ 并忽略 ASCII 大小写）
[[nodiscard]] std::optional<easy_libmeta::IdeAttrBadge> find_enabled_attr_badge(
    const easy_libmeta::LibraryMetaCatalog& catalog,
    const std::vector<std::string>& enabled_lib_stems,
    std::string_view attr_name);

// 解析支持库工具插件的安全执行计划（拒绝绝对路径与 .. 路径穿越，仅允许受控目录内的相对可执行文件）
[[nodiscard]] bool resolve_plugin_tool_exec_plan(
    const IdePluginToolEntry& entry,
    std::string_view app_root_dir,
    std::string_view support_lib_dir,
    std::string_view project_file_path,
    std::string_view input_file_path,
    IdePluginToolExecPlan& out_plan,
    std::string& out_err);

// 展开模板并按模板首指令分流追加编译到目标程序集 / 自定义数据类型 / 常量 / 全局变量 / DLL命令表
[[nodiscard]] bool apply_insert_template_to_project(
    eobjparse::Project& proj,
    size_t asm_index,
    const SdkMetadataIndex& sdk,
    const easy_libmeta::IdeInsertItem& item,
    const std::map<std::string, std::string>& values,
    CodeCommitResult& out_result,
    std::string* out_rendered = nullptr,
    StatementPolicy policy = StatementPolicy::RequireCompiled,
    PluginInsertTargetKind* out_target = nullptr);

} // namespace easycore_ide::core
