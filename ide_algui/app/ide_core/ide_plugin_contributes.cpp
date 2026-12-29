#include "ide_plugin_contributes.hpp"

#include "ide_project_store.hpp"
#include "ide_text_utils.hpp"
#include "../ec_core/ec_formatter.h"

#include <easy_lang/ez_project.hpp>
#include <eobjparse/library_identity.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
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

bool is_safe_stem_segment(std::string_view stem) noexcept {
    if (stem.empty() || stem == "." || stem == "..") return false;
    for (char ch : stem) {
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '\0') return false;
    }
    return true;
}

std::string normalize_attr_badge_key(std::string_view raw) {
    raw = trim_ascii_sv(raw);
    while (!raw.empty()) {
        if (raw.front() == '@') {
            raw.remove_prefix(1);
            raw = trim_ascii_sv(raw);
        } else if (raw.size() >= 3 &&
                   raw[0] == '\xEF' && raw[1] == '\xBC' && raw[2] == '\xA0') {
            raw.remove_prefix(3);
            raw = trim_ascii_sv(raw);
        } else {
            break;
        }
    }
    return to_lower_ascii(raw);
}

std::vector<std::string> dedup_enabled_stems(const std::vector<std::string>& enabled_lib_stems) {
    std::vector<std::string> ordered;
    std::unordered_set<std::string> seen;
    ordered.reserve(enabled_lib_stems.size());
    for (const auto& raw : enabled_lib_stems) {
        const std::string st = normalize_stem_lower(raw);
        if (!st.empty() && seen.insert(st).second) {
            ordered.push_back(st);
        }
    }
    return ordered;
}

std::string lookup_platform_executable_rel(const std::map<std::string, std::string>& exec_map) {
#ifdef _WIN32
    #if defined(_WIN64) || defined(__x86_64__) || defined(_M_X64) || defined(_M_ARM64)
    constexpr std::array<std::string_view, 5> kKeys = {
        "win-x64", "windows-x64", "win64", "win32", "default"
    };
    #else
    constexpr std::array<std::string_view, 4> kKeys = {
        "win-x86", "windows-x86", "win32", "default"
    };
    #endif
#else
    constexpr std::array<std::string_view, 2> kKeys = {
        "linux-x64", "default"
    };
#endif
    for (std::string_view want : kKeys) {
        for (const auto& [k, v] : exec_map) {
            if (ascii_iequal(trim_ascii_sv(k), want)) {
                const std::string trimmed = trim_ascii_str(v);
                if (!trimmed.empty()) return trimmed;
            }
        }
    }
    return {};
}

bool has_disallowed_absolute_or_root_prefix(std::string_view raw,
                                            const std::filesystem::path& p) noexcept {
    if (raw.empty()) return true;
    if (raw.find('\0') != std::string_view::npos) return true;
    if (raw.front() == '/' || raw.front() == '\\') return true;
    if (raw.size() >= 2 &&
        std::isalpha(static_cast<unsigned char>(raw[0])) != 0 &&
        raw[1] == ':') {
        return true;
    }
    if (p.is_absolute() || p.has_root_name() || p.has_root_directory()) return true;
    return false;
}

bool has_parent_traversal_segment(std::string_view raw,
                                  const std::filesystem::path& p) noexcept {
    size_t i = 0;
    while (i < raw.size()) {
        while (i < raw.size() && (raw[i] == '/' || raw[i] == '\\')) ++i;
        const size_t start = i;
        while (i < raw.size() && raw[i] != '/' && raw[i] != '\\') ++i;
        if (i > start && raw.substr(start, i - start) == "..") return true;
    }
    for (const auto& comp : p) {
        if (comp == "..") return true;
    }
    for (const auto& comp : p.lexically_normal()) {
        if (comp == "..") return true;
    }
    return false;
}

bool is_path_strictly_within_root(const std::filesystem::path& root,
                                  const std::filesystem::path& candidate) {
    namespace fs = std::filesystem;
    const fs::path nr = root.lexically_normal();
    const fs::path nc = candidate.lexically_normal();
    auto is_skip = [](const fs::path& comp) {
        return comp.empty() || comp == ".";
    };
    auto comp_eq = [](const fs::path& a, const fs::path& b) {
#ifdef _WIN32
        return ascii_iequal(fs_path_to_utf8(a), fs_path_to_utf8(b));
#else
        return a == b;
#endif
    };
    auto r_it = nr.begin();
    const auto r_end = nr.end();
    auto c_it = nc.begin();
    const auto c_end = nc.end();
    while (r_it != r_end) {
        if (is_skip(*r_it)) { ++r_it; continue; }
        while (c_it != c_end && is_skip(*c_it)) ++c_it;
        if (c_it == c_end) return false;
        if (!comp_eq(*r_it, *c_it)) return false;
        ++r_it;
        ++c_it;
    }
    bool has_child = false;
    while (c_it != c_end) {
        if (is_skip(*c_it)) { ++c_it; continue; }
        if (*c_it == "..") return false;
        has_child = true;
        ++c_it;
    }
    return has_child;
}

bool split_command_template_args(std::string_view cmd,
                                 std::vector<std::string>& out_tokens,
                                 std::string& out_err) {
    out_tokens.clear();
    out_err.clear();
    std::string cur;
    bool in_token = false;
    char quote = '\0';

    for (size_t i = 0; i < cmd.size(); ++i) {
        const char ch = cmd[i];
        if (quote != '\0') {
            if (quote == '"' && ch == '\\' && i + 1 < cmd.size() && cmd[i + 1] == '"') {
                cur.push_back('"');
                ++i;
            } else if (ch == quote) {
                quote = '\0';
            } else {
                cur.push_back(ch);
            }
            continue;
        }
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            if (in_token) {
                out_tokens.push_back(std::move(cur));
                cur.clear();
                in_token = false;
            }
            continue;
        }
        if (ch == '"' || ch == '\'') {
            quote = ch;
            in_token = true;
            continue;
        }
        cur.push_back(ch);
        in_token = true;
    }
    if (quote != '\0') {
        out_err = "工具命令参数中存在未闭合的引号";
        return false;
    }
    if (in_token) {
        out_tokens.push_back(std::move(cur));
    }
    return true;
}

std::string expand_tool_placeholders(std::string_view src,
                                     std::string_view input_file,
                                     std::string_view project_dir,
                                     std::string_view project_file,
                                     std::string_view lib_dir,
                                     std::string_view out_dir) {
    std::string out;
    out.reserve(src.size());
    size_t pos = 0;
    while (pos < src.size()) {
        const size_t open = src.find("{{", pos);
        if (open == std::string_view::npos) {
            out.append(src.substr(pos));
            break;
        }
        out.append(src.substr(pos, open - pos));
        const size_t close = src.find("}}", open + 2);
        if (close == std::string_view::npos) {
            out.append(src.substr(open));
            break;
        }
        const std::string_view key = trim_ascii_sv(src.substr(open + 2, close - (open + 2)));
        if (key == "inputFile") out.append(input_file);
        else if (key == "projectDir") out.append(project_dir);
        else if (key == "projectFile") out.append(project_file);
        else if (key == "libDir") out.append(lib_dir);
        else if (key == "outDir") out.append(out_dir);
        else out.append(src.substr(open, close + 2 - open));
        pos = close + 2;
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

bool starts_with_tpl_directive(std::string_view line, std::string_view directive) noexcept {
    if (!line.starts_with(directive)) return false;
    if (line.size() == directive.size()) return true;
    const unsigned char next = static_cast<unsigned char>(line[directive.size()]);
    return next <= 0x20u || next == ',';
}

bool ends_with_ascii_ci(std::string_view text, std::string_view suffix) noexcept {
    if (text.size() < suffix.size()) return false;
    return ascii_iequal(text.substr(text.size() - suffix.size()), suffix);
}

std::string append_template_block(std::string base, std::string_view rendered) {
    if (!base.empty() && base.back() != '\n') {
        base.push_back('\n');
    }
    base.push_back('\n');
    base.append(rendered);
    if (!base.empty() && base.back() != '\n') {
        base.push_back('\n');
    }
    return base;
}

} // namespace

PluginInsertTargetKind detect_insert_template_target_from_source(std::string_view source_utf8) noexcept {
    size_t pos = 0;
    while (pos < source_utf8.size()) {
        size_t nl = source_utf8.find('\n', pos);
        if (nl == std::string_view::npos) nl = source_utf8.size();
        std::string_view line = trim_ascii_sv(source_utf8.substr(pos, nl - pos));
        pos = (nl < source_utf8.size()) ? (nl + 1) : source_utf8.size();
        if (line.empty() || line.front() == '\'') continue;
        if (starts_with_tpl_directive(line, ".版本") || starts_with_tpl_directive(line, ".支持库")) {
            continue;
        }
        if (starts_with_tpl_directive(line, ".数据类型")) return PluginInsertTargetKind::DataTypes;
        if (starts_with_tpl_directive(line, ".常量")) return PluginInsertTargetKind::Constants;
        if (starts_with_tpl_directive(line, ".全局变量")) return PluginInsertTargetKind::Globals;
        if (starts_with_tpl_directive(line, ".DLL命令")) return PluginInsertTargetKind::DllCommands;
        return PluginInsertTargetKind::Assembly;
    }
    return PluginInsertTargetKind::Assembly;
}

PluginInsertTargetKind detect_insert_template_target(const easy_libmeta::IdeInsertItem& item) noexcept {
    for (const auto& raw_line : item.template_lines) {
        const std::string_view line = trim_ascii_sv(raw_line);
        if (line.empty() || line.front() == '\'') continue;
        if (starts_with_tpl_directive(line, ".版本") || starts_with_tpl_directive(line, ".支持库")) {
            continue;
        }
        if (starts_with_tpl_directive(line, ".数据类型")) return PluginInsertTargetKind::DataTypes;
        if (starts_with_tpl_directive(line, ".常量")) return PluginInsertTargetKind::Constants;
        if (starts_with_tpl_directive(line, ".全局变量")) return PluginInsertTargetKind::Globals;
        if (starts_with_tpl_directive(line, ".DLL命令")) return PluginInsertTargetKind::DllCommands;
        return PluginInsertTargetKind::Assembly;
    }
    return PluginInsertTargetKind::Assembly;
}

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
    StatementPolicy policy,
    PluginInsertTargetKind* out_target) {
    out_result = CodeCommitResult{};
    out_result.ok = false;

    const std::string rendered = easy_libmeta::render_insert_template(item, values);
    if (out_rendered) *out_rendered = rendered;
    if (rendered.empty()) {
        out_result.diagnostics.push_back({1, "IDE002", "插入模板渲染结果为空", {}});
        return false;
    }

    const PluginInsertTargetKind target = detect_insert_template_target_from_source(rendered);
    if (out_target) *out_target = target;

    switch (target) {
    case PluginInsertTargetKind::DataTypes: {
        const std::string combined = append_template_block(
            ec::core::format_datatypes_source(proj, &sdk), rendered);
        const bool committed = commit_datatypes_source(proj, combined, sdk, out_result);
        return committed && out_result.ok;
    }
    case PluginInsertTargetKind::Constants: {
        const std::string combined = append_template_block(
            ec::core::format_constants_source(proj, edk::ids::ResourceKind::Constant), rendered);
        const bool committed = commit_constants_source(
            proj, edk::ids::ResourceKind::Constant, combined, out_result, &sdk);
        return committed && out_result.ok;
    }
    case PluginInsertTargetKind::Globals: {
        const std::string combined = append_template_block(
            ec::core::format_globals_source(proj, &sdk), rendered);
        const bool committed = commit_globals_source(proj, combined, sdk, out_result);
        return committed && out_result.ok;
    }
    case PluginInsertTargetKind::DllCommands: {
        const std::string combined = append_template_block(
            ec::core::format_dll_commands_source(proj, &sdk), rendered);
        const bool committed = commit_dll_commands_source(proj, combined, sdk, out_result);
        return committed && out_result.ok;
    }
    case PluginInsertTargetKind::Assembly:
    default: {
        if (asm_index >= proj.program.assemblies.size()) {
            out_result.diagnostics.push_back({1, "IDE001", "程序集索引越界", {}});
            return false;
        }
        const std::string combined = append_template_block(
            ec::core::format_assembly_source(proj, asm_index, &sdk), rendered);
        const bool committed = commit_assembly_source(proj, asm_index, combined, sdk, out_result, policy);
        return committed && out_result.ok;
    }
    }
}

std::vector<IdePluginToolGroup> collect_enabled_tool_contributions(
    const easy_libmeta::LibraryMetaCatalog& catalog,
    const std::vector<std::string>& enabled_lib_stems,
    const SdkMetadataIndex* sdk,
    std::string_view location_filter) {
    const std::string want_loc = trim_ascii_str(location_filter);
    const auto ordered_enabled = dedup_enabled_stems(enabled_lib_stems);
    std::vector<IdePluginToolGroup> groups;
    for (const std::string& stem : ordered_enabled) {
        const auto* meta = catalog.find_by_stem(stem);
        if (!meta || meta->ide_contributes.tools.empty()) continue;

        IdePluginToolGroup grp;
        grp.lib_stem = stem;
        grp.lib_display_name = resolve_library_display_name(stem, meta, sdk);
        for (const auto& tool : meta->ide_contributes.tools) {
            if (trim_ascii_sv(tool.id).empty() || trim_ascii_sv(tool.label).empty()) {
                continue;
            }
            if (!want_loc.empty()) {
                const std::string tool_loc = trim_ascii_str(tool.location);
                if (!tool_loc.empty() && !ascii_iequal(tool_loc, want_loc)) {
                    continue;
                }
            }
            IdePluginToolEntry entry;
            entry.lib_stem = stem;
            entry.lib_display_name = grp.lib_display_name;
            entry.tool = tool;
            grp.tools.push_back(std::move(entry));
        }
        if (!grp.tools.empty()) {
            groups.push_back(std::move(grp));
        }
    }
    return groups;
}

std::optional<easy_libmeta::IdeAttrBadge> find_enabled_attr_badge(
    const easy_libmeta::LibraryMetaCatalog& catalog,
    const std::vector<std::string>& enabled_lib_stems,
    std::string_view attr_name) {
    const std::string want_key = normalize_attr_badge_key(attr_name);
    if (want_key.empty()) return std::nullopt;

    const auto ordered_enabled = dedup_enabled_stems(enabled_lib_stems);
    for (const std::string& stem : ordered_enabled) {
        const auto* meta = catalog.find_by_stem(stem);
        if (!meta || meta->ide_contributes.attr_badges.empty()) continue;
        for (const auto& badge : meta->ide_contributes.attr_badges) {
            if (normalize_attr_badge_key(badge.attr) == want_key) {
                return badge;
            }
        }
    }
    return std::nullopt;
}

bool resolve_plugin_tool_exec_plan(
    const IdePluginToolEntry& entry,
    std::string_view app_root_dir,
    std::string_view support_lib_dir,
    std::string_view project_file_path,
    std::string_view input_file_path,
    IdePluginToolExecPlan& out_plan,
    std::string& out_err) {
    namespace fs = std::filesystem;
    out_plan = IdePluginToolExecPlan{};
    out_err.clear();

    const std::string tool_name = !entry.tool.label.empty()
        ? entry.tool.label
        : (!entry.tool.id.empty() ? entry.tool.id : std::string("未命名插件工具"));

    const std::string raw_stem = trim_ascii_str(entry.lib_stem);
    if (!raw_stem.empty()) {
        for (char ch : raw_stem) {
            if (ch == '/' || ch == '\\' || ch == ':' || ch == '\0') {
                out_err = "安全校验失败：支持库标识包含非法路径字符";
                return false;
            }
        }
    }
    const std::string stem = normalize_stem_lower(raw_stem);
    if (!raw_stem.empty() && !is_safe_stem_segment(stem)) {
        out_err = "安全校验失败：支持库标识不合法";
        return false;
    }

    const std::string raw_exe = lookup_platform_executable_rel(entry.tool.executable);
    if (raw_exe.empty()) {
        if (!trim_ascii_sv(entry.tool.command).empty()) {
            out_err = "工具 \"" + tool_name +
                      "\" 缺少当前平台 executable 路径配置（安全策略禁止直接从 command 启动外部可执行文件）";
        } else {
            out_err = "工具 \"" + tool_name + "\" 未配置当前平台 executable 路径";
        }
        return false;
    }

    const fs::path exe_rel = utf8_to_fs_path(raw_exe);
    if (has_disallowed_absolute_or_root_prefix(raw_exe, exe_rel)) {
        out_err = "安全校验失败：工具可执行路径不允许使用绝对路径或根路径 (" + raw_exe + ")";
        return false;
    }
    if (has_parent_traversal_segment(raw_exe, exe_rel)) {
        out_err = "安全校验失败：工具可执行路径禁止包含上级目录穿越 (..) (" + raw_exe + ")";
        return false;
    }

    const std::string project_file_utf8 = trim_ascii_str(project_file_path);
    fs::path project_dir;
    if (!project_file_utf8.empty()) {
        const fs::path p = utf8_to_fs_path(project_file_utf8);
        std::error_code pec;
        if (fs::is_directory(p, pec) && !pec) {
            project_dir = p.lexically_normal();
        } else if (p.has_parent_path()) {
            project_dir = p.parent_path().lexically_normal();
        }
    }

    struct CandidateRoot {
        fs::path dir;
        bool     is_lib_root = true;
    };
    std::vector<CandidateRoot> roots;
    auto push_root = [&](const fs::path& dir, bool is_lib_root) {
        if (dir.empty()) return;
        const fs::path norm = dir.lexically_normal();
        for (const auto& existing : roots) {
#ifdef _WIN32
            if (ascii_iequal(fs_path_to_utf8(existing.dir), fs_path_to_utf8(norm))) return;
#else
            if (existing.dir == norm) return;
#endif
        }
        roots.push_back(CandidateRoot{norm, is_lib_root});
    };

    if (!stem.empty()) {
        if (!support_lib_dir.empty()) {
            push_root(utf8_to_fs_path(std::string(support_lib_dir)) / utf8_to_fs_path(stem), true);
        }
        if (!app_root_dir.empty()) {
            push_root(utf8_to_fs_path(std::string(app_root_dir)) / "libs" / utf8_to_fs_path(stem), true);
        }
        if (!project_dir.empty()) {
            push_root(project_dir / "libs" / utf8_to_fs_path(stem), true);
        }
    }
    if (!app_root_dir.empty()) {
        push_root(utf8_to_fs_path(std::string(app_root_dir)) / "tools", false);
    }

    std::vector<fs::path> rel_variants;
    rel_variants.push_back(exe_rel);
#ifdef _WIN32
    if (!exe_rel.has_extension()) {
        fs::path with_exe = exe_rel;
        with_exe += ".exe";
        rel_variants.push_back(std::move(with_exe));
    }
#endif

    fs::path matched_exe;
    fs::path lib_dir_path;
    for (const auto& root : roots) {
        std::error_code dir_ec;
        if (!fs::is_directory(root.dir, dir_ec) || dir_ec) continue;
        std::error_code rc_ec;
        const fs::path canon_root = fs::weakly_canonical(root.dir, rc_ec);
        const fs::path eff_root = (!rc_ec && !canon_root.empty()) ? canon_root : root.dir;

        for (const auto& rel : rel_variants) {
            const fs::path cand = (root.dir / rel).lexically_normal();
            if (!is_path_strictly_within_root(root.dir, cand)) {
                out_err = "安全校验失败：工具可执行路径逃逸出受控目录 (" + raw_exe + ")";
                return false;
            }
            std::error_code file_ec;
            if (!fs::is_regular_file(cand, file_ec) || file_ec) continue;

            std::error_code cc_ec;
            const fs::path canon_cand = fs::weakly_canonical(cand, cc_ec);
            if (cc_ec || canon_cand.empty() || !is_path_strictly_within_root(eff_root, canon_cand)) {
                out_err = "安全校验失败：工具可执行文件规范路径逃逸出受控目录 (" + raw_exe + ")";
                return false;
            }
            matched_exe = canon_cand;
            if (root.is_lib_root) {
                lib_dir_path = eff_root;
            } else {
                for (const auto& lr : roots) {
                    if (!lr.is_lib_root) continue;
                    std::error_code lec;
                    if (fs::is_directory(lr.dir, lec) && !lec) {
                        std::error_code lcec;
                        const fs::path cl = fs::weakly_canonical(lr.dir, lcec);
                        lib_dir_path = (!lcec && !cl.empty()) ? cl : lr.dir;
                        break;
                    }
                }
                if (lib_dir_path.empty()) lib_dir_path = eff_root;
            }
            break;
        }
        if (!matched_exe.empty()) break;
    }

    if (matched_exe.empty()) {
        out_err = "未在受控支持库或工具目录中找到工具 \"" + tool_name + "\" 的可执行文件: " + raw_exe;
        return false;
    }

    std::vector<std::string> raw_args;
    if (!split_command_template_args(entry.tool.command, raw_args, out_err)) {
        return false;
    }

    const std::string project_dir_utf8 = project_dir.empty() ? std::string{} : fs_path_to_utf8(project_dir);
    const std::string lib_dir_utf8 = lib_dir_path.empty() ? std::string{} : fs_path_to_utf8(lib_dir_path);

    // 计算 {{outDir}}：
    // 1. 若打开的是有效 .eproj 工程，优先解析 manifest.effective_source_dir()（默认 src/），确保生成的
    //    .type.ez / .const.ez / _service.ez 落入 scan_ez_project_dir 扫描的源码目录；
    // 2. 若工程目录存在但未解析到 manifest，若为 .eproj 目录且存在 src/ 子目录则优先 src/，否则用 projectDir；
    // 3. 若工程尚未保存（projectDir 为空），回退到 inputFile 所在父目录，避免空路径或污染支持库目录。
    fs::path out_dir_path;
    if (!project_dir.empty()) {
        out_dir_path = project_dir;
        const bool is_eproj_proj = ends_with_ascii_ci(project_file_utf8, ".eproj");
        bool resolved_from_manifest = false;
        if (is_eproj_proj) {
            easy_lang::EzManifest manifest;
            if (easy_lang::load_ez_manifest_file(utf8_to_fs_path(project_file_utf8), manifest)) {
                const std::string src_rel = manifest.effective_source_dir();
                const fs::path src_rel_p = utf8_to_fs_path(src_rel);
                if (!src_rel.empty() &&
                    !has_disallowed_absolute_or_root_prefix(src_rel, src_rel_p) &&
                    !has_parent_traversal_segment(src_rel, src_rel_p)) {
                    const fs::path src_cand = (project_dir / src_rel_p).lexically_normal();
                    std::error_code src_ec;
                    if (is_path_strictly_within_root(project_dir, src_cand) &&
                        fs::is_directory(src_cand, src_ec) && !src_ec) {
                        out_dir_path = src_cand;
                        resolved_from_manifest = true;
                    }
                }
            }
        }
        if (!resolved_from_manifest) {
            std::error_code dir_ec;
            const bool is_dir_proj = fs::is_directory(utf8_to_fs_path(project_file_utf8), dir_ec) && !dir_ec;
            if (is_eproj_proj || is_dir_proj) {
                std::error_code src_ec;
                const fs::path src_cand = project_dir / "src";
                if (fs::is_directory(src_cand, src_ec) && !src_ec) {
                    out_dir_path = src_cand.lexically_normal();
                }
            }
        }
    } else if (!trim_ascii_sv(input_file_path).empty()) {
        const fs::path input_p = utf8_to_fs_path(trim_ascii_str(input_file_path));
        if (input_p.has_parent_path()) {
            out_dir_path = input_p.parent_path().lexically_normal();
        }
    }
    const std::string out_dir_utf8 = out_dir_path.empty() ? std::string{} : fs_path_to_utf8(out_dir_path);

    out_plan.exe_path = fs_path_to_utf8(matched_exe);
    out_plan.out_dir = out_dir_utf8;
    out_plan.args.reserve(raw_args.size());
    for (const auto& tok : raw_args) {
        out_plan.args.push_back(expand_tool_placeholders(
            tok, input_file_path, project_dir_utf8, project_file_utf8, lib_dir_utf8, out_dir_utf8));
    }
    out_plan.cwd = !project_dir_utf8.empty() ? project_dir_utf8 : lib_dir_utf8;
    return true;
}

} // namespace easycore_ide::core
