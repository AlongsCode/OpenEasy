#include "ide_plugin_contributes.hpp"

#include "../ec_core/ec_formatter.h"

#include <eobjparse/library_identity.hpp>

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {

namespace {

std::string normalize_stem_lower(std::string_view raw) {
    const std::string_view st = eobjparse::library_identity::stem(raw);
    std::string out(st);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

std::string resolve_library_display_name(std::string_view stem_lower,
                                         const easy_libmeta::LibraryMeta* meta,
                                         const SdkMetadataIndex* sdk) {
    if (meta && !meta->name.empty()) return meta->name;
    if (sdk) {
        for (const auto& [slot, info] : sdk->library_infos()) {
            (void)slot;
            if (normalize_stem_lower(info.file_stem) == stem_lower && !info.name.empty()) {
                return info.name;
            }
        }
    }
    if (stem_lower == "internet") return "互联网支持库";
    return std::string(stem_lower);
}

} // namespace

easy_libmeta::IdeInsertItem make_builtin_internet_route_item() {
    easy_libmeta::IdeInsertItem item;
    item.id = "internet.newRoute";
    item.label = "插入新路由...";
    item.submenu = "互联网支持库";
    item.fields = {
        easy_libmeta::IdeInsertField{"name", "子程序名", "text", "处理路由", {}},
        easy_libmeta::IdeInsertField{"method", "HTTP 方法", "enum", "GET", {"GET", "POST", "PUT", "DELETE", "PATCH"}},
        easy_libmeta::IdeInsertField{"path", "路由路径", "text", "/api/hello", {}},
        easy_libmeta::IdeInsertField{"async", "异步子程序", "bool", "假", {}},
    };
    item.template_lines = {
        ".子程序 {{name}}, 文本型",
        ".属性 @路由, \"{{method}} {{path}}\"",
        "{{#if async}}.属性 @异步, 真{{/if}}",
        "' 在此编写路由处理代码",
    };
    return item;
}

std::vector<std::string> collect_enabled_library_stems(
    const SdkMetadataIndex& sdk,
    const eobjparse::Project* proj) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;

    auto push_stem = [&](std::string_view raw) {
        const std::string st = normalize_stem_lower(raw);
        if (!st.empty() && seen.insert(st).second) {
            out.push_back(st);
        }
    };

    // Preserve slot order from SdkMetadataIndex first.
    std::vector<std::pair<uint16_t, std::string>> loaded;
    loaded.reserve(sdk.library_infos().size());
    for (const auto& [slot, info] : sdk.library_infos()) {
        loaded.emplace_back(slot, info.file_stem);
    }
    std::sort(loaded.begin(), loaded.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [slot, stem] : loaded) {
        (void)slot;
        push_stem(stem);
    }

    if (proj) {
        for (const auto& lib : proj->program.libraries) {
            push_stem(lib.file);
        }
    }
    return out;
}

std::vector<IdePluginMenuGroup> collect_enabled_insert_contributions(
    const easy_libmeta::LibraryMetaCatalog& catalog,
    const std::vector<std::string>& enabled_lib_stems,
    const SdkMetadataIndex* sdk) {
    std::vector<std::string> ordered_enabled;
    std::unordered_set<std::string> enabled_set;
    ordered_enabled.reserve(enabled_lib_stems.size());
    for (const auto& raw : enabled_lib_stems) {
        const std::string st = normalize_stem_lower(raw);
        if (!st.empty() && enabled_set.insert(st).second) {
            ordered_enabled.push_back(st);
        }
    }

    std::vector<IdePluginMenuGroup> groups;
    std::unordered_map<std::string, size_t> group_idx_by_stem;

    auto ensure_group = [&](const std::string& stem, const easy_libmeta::LibraryMeta* meta) -> IdePluginMenuGroup& {
        if (auto it = group_idx_by_stem.find(stem); it != group_idx_by_stem.end()) {
            return groups[it->second];
        }
        IdePluginMenuGroup g;
        g.lib_stem = stem;
        g.lib_display_name = resolve_library_display_name(stem, meta, sdk);
        const size_t idx = groups.size();
        group_idx_by_stem.emplace(stem, idx);
        groups.push_back(std::move(g));
        return groups[idx];
    };

    bool has_external_internet_route = false;

    for (const std::string& stem : ordered_enabled) {
        const auto* meta = catalog.find_by_stem(stem);
        if (!meta) continue;
        if (meta->ide_contributes.insert_items.empty()) continue;

        IdePluginMenuGroup& grp = ensure_group(stem, meta);
        for (const auto& item : meta->ide_contributes.insert_items) {
            if (item.label.empty() && item.id.empty()) continue;
            if (stem == "internet" && item.id == "internet.newRoute") {
                has_external_internet_route = true;
            }
            IdePluginInsertEntry entry;
            entry.lib_stem = stem;
            entry.lib_display_name = grp.lib_display_name;
            entry.item = item;
            grp.items.push_back(std::move(entry));
        }
    }

    // Built-in sample fallback for `internet` when enabled and not overridden by external .meta.json.
    if (enabled_set.count("internet") > 0 && !has_external_internet_route) {
        const auto* meta = catalog.find_by_stem("internet");
        IdePluginMenuGroup& grp = ensure_group("internet", meta);
        IdePluginInsertEntry entry;
        entry.lib_stem = "internet";
        entry.lib_display_name = grp.lib_display_name;
        entry.item = make_builtin_internet_route_item();
        grp.items.push_back(std::move(entry));
    }

    return groups;
}

bool apply_insert_template_to_project(
    eobjparse::Project& proj,
    size_t asm_index,
    const SdkMetadataIndex& sdk,
    const easy_libmeta::IdeInsertItem& item,
    const std::map<std::string, std::string>& values,
    CodeCommitResult& out_result,
    std::string* out_rendered,
    StatementPolicy policy) {
    out_result = CodeCommitResult{};
    out_result.ok = false;

    if (asm_index >= proj.program.assemblies.size()) {
        out_result.diagnostics.push_back({1, "IDE001", "程序集索引越界", {}});
        return false;
    }

    const std::string rendered = easy_libmeta::render_insert_template(item, values);
    if (out_rendered) *out_rendered = rendered;
    if (rendered.empty()) {
        out_result.diagnostics.push_back({1, "IDE002", "插入模板渲染结果为空", {}});
        return false;
    }

    std::string combined = ec::core::format_assembly_source(proj, asm_index, &sdk);
    if (!combined.empty() && combined.back() != '\n') {
        combined.push_back('\n');
    }
    combined.push_back('\n');
    combined += rendered;
    if (!combined.empty() && combined.back() != '\n') {
        combined.push_back('\n');
    }

    const bool committed = commit_assembly_source(proj, asm_index, combined, sdk, out_result, policy);
    return committed && out_result.ok;
}

} // namespace easycore_ide::core
