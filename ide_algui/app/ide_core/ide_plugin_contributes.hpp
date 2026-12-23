#pragma once

#include "ide_code_compiler.hpp"

#include <easy_libmeta/meta_catalog.hpp>
#include <easy_libmeta/meta_model.hpp>
#include <eobjparse/project.hpp>

#include <cstddef>
#include <map>
#include <string>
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

// Built-in Tier 1 declarative sample contribution for the `internet` library
// ("internet.newRoute" — "插入新路由...").
[[nodiscard]] easy_libmeta::IdeInsertItem make_builtin_internet_route_item();

// 收集当前已启用的支持库短名（小写）
[[nodiscard]] std::vector<std::string> collect_enabled_library_stems(
    const SdkMetadataIndex& sdk,
    const eobjparse::Project* proj = nullptr);

// 按已启用支持库过滤并分组收集插入模板菜单项（internet 启用且无外部配置时附带内置路由示例）
[[nodiscard]] std::vector<IdePluginMenuGroup> collect_enabled_insert_contributions(
    const easy_libmeta::LibraryMetaCatalog& catalog,
    const std::vector<std::string>& enabled_lib_stems,
    const SdkMetadataIndex* sdk = nullptr);

// 展开模板并追加编译到目标程序集
[[nodiscard]] bool apply_insert_template_to_project(
    eobjparse::Project& proj,
    size_t asm_index,
    const SdkMetadataIndex& sdk,
    const easy_libmeta::IdeInsertItem& item,
    const std::map<std::string, std::string>& values,
    CodeCommitResult& out_result,
    std::string* out_rendered = nullptr,
    StatementPolicy policy = StatementPolicy::RequireCompiled);

} // namespace easycore_ide::core
