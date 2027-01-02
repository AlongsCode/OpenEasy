#include "ez_export_internal.hpp"

#include "ec_core/ec_formatter.h"
#include "easy_lang/ez_project.hpp"
#include "easy_lang/ui_dsl.hpp"
#include "edk/form_layout.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "fne_bridge/fne_prop_codec.hpp"
#include "ide_core/ide_project_store.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>

namespace migrate::ez_detail {

constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

std::string ascii_lower(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

std::string_view trim_sv(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
        s.remove_suffix(1);
    return s;
}

std::string normalize_slashes(std::string_view path) {
    std::string out(path);
    for (char& c : out) {
        if (c == '\\') c = '/';
    }
    return out;
}

bool is_windows_reserved_stem(std::string_view stem) noexcept {
    const std::string low = ascii_lower(stem);
    if (low == "con" || low == "prn" || low == "aux" || low == "nul") return true;
    if (low.size() == 4 && (low.starts_with("com") || low.starts_with("lpt")) &&
        low[3] >= '1' && low[3] <= '9') {
        return true;
    }
    return false;
}

std::string sanitize_stem(std::string_view raw, std::string_view fallback) {
    std::string out;
    out.reserve(raw.size());
    for (const char ch : raw) {
        const auto uc = static_cast<unsigned char>(ch);
        if (uc < 0x20u || ch == '\\' || ch == '/' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            out.push_back('_');
        } else {
            out.push_back(ch);
        }
    }
    while (!out.empty() && (out.front() == ' ' || out.front() == '\t')) out.erase(out.begin());
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t' || out.back() == '.')) out.pop_back();
    if (out.empty() || out == "." || out == "..") {
        out = std::string(fallback);
    }
    if (is_windows_reserved_stem(out)) {
        out.insert(out.begin(), '_');
    }
    return out;
}

std::string strip_window_assembly_prefix(std::string_view name) {
    static constexpr std::string_view kPrefix = "窗口程序集_";
    if (name.starts_with(kPrefix) && name.size() > kPrefix.size()) {
        return std::string(name.substr(kPrefix.size()));
    }
    return std::string(name);
}

std::string asset_extension_for_resource(const u8* data, size_t size, edk::ids::ResourceKind kind) {
    const std::string_view fmt = core::detect_binary_resource_format(data, size, kind);
    if (fmt == "PNG")  return ".png";
    if (fmt == "JPEG") return ".jpg";
    if (fmt == "BMP")  return ".bmp";
    if (fmt == "GIF")  return ".gif";
    if (fmt == "ICO")  return ".ico";
    if (fmt == "CUR")  return ".cur";
    if (fmt == "WEBP") return ".webp";
    if (fmt == "WAV")  return ".wav";
    if (fmt == "MIDI") return ".mid";
    if (fmt == "OGG")  return ".ogg";
    if (fmt == "FLAC") return ".flac";
    if (fmt == "MP3")  return ".mp3";
    return ".bin";
}

std::string format_constant_double(double v) {
    char buf[64]{};
    if (std::isfinite(v) && v == std::floor(v) && std::fabs(v) < 1e15) {
        std::snprintf(buf, sizeof(buf), "%.0f", v);
    } else {
        std::snprintf(buf, sizeof(buf), "%.15g", v);
    }
    return buf;
}

void mut_obj_set_str(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val) {
    yyjson_mut_obj_remove_key(obj, key);
    yyjson_mut_obj_add_strncpy(doc, obj, key, val.data(), val.size());
}

void mut_obj_set_val(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, yyjson_mut_val* val) {
    yyjson_mut_obj_remove_key(obj, key);
    yyjson_mut_obj_add_val(doc, obj, key, val);
}

std::string serialize_mut_json(yyjson_mut_doc* doc) {
    size_t len = 0;
    std::unique_ptr<char, decltype(&std::free)> raw(yyjson_mut_write(doc, YYJSON_WRITE_NOFLAG, &len), std::free);
    if (!raw) return {};
    return std::string(raw.get(), len);
}

bool ExportCollector::is_taken(std::string_view rel_path) const {
    return used_paths_ci.contains(ascii_lower(rel_path));
}

std::string ExportCollector::reserve_path(std::string_view dir, std::string_view raw_stem,
                         std::string_view fallback_stem, std::string_view suffix) {
    const std::string base_stem = sanitize_stem(raw_stem, fallback_stem);
    const std::string prefix = dir.empty() ? std::string{} : (std::string(dir) + "/");
    for (int attempt = 1; ; ++attempt) {
        std::string candidate = prefix + base_stem;
        if (attempt > 1) candidate += "_" + std::to_string(attempt);
        candidate += suffix;
        if (!is_taken(candidate) && easy_lang::is_safe_project_rel_path(candidate)) {
            used_paths_ci.insert(ascii_lower(candidate));
            return candidate;
        }
    }
}

// Reserve a paired stem for <src_dir>/<stem>.ui.ez (and optionally <src_dir>/<stem>.win.ez) so
// easy_lang::find_paired_ui_file() always locates them together.
std::string ExportCollector::reserve_form_pair_stem(std::string_view raw_stem, std::string_view fallback_stem, bool with_win) {
    const std::string base_stem = sanitize_stem(raw_stem, fallback_stem);
    for (int attempt = 1; ; ++attempt) {
        std::string stem = base_stem;
        if (attempt > 1) stem += "_" + std::to_string(attempt);
        const std::string ui_rel = src_dir + "/" + stem + ".ui.ez";
        const std::string win_rel = src_dir + "/" + stem + ".win.ez";
        if (!is_taken(ui_rel) && (!with_win || !is_taken(win_rel)) &&
            easy_lang::is_safe_project_rel_path(ui_rel) &&
            easy_lang::is_safe_project_rel_path(win_rel)) {
            used_paths_ci.insert(ascii_lower(ui_rel));
            if (with_win) used_paths_ci.insert(ascii_lower(win_rel));
            return stem;
        }
    }
}

void ExportCollector::add_text(std::string rel_path, std::string_view text) {
    used_paths_ci.insert(ascii_lower(rel_path));
    std::vector<u8> buf(text.size());
    if (!text.empty()) std::memcpy(buf.data(), text.data(), text.size());
    files.push_back(EmittedFile{std::move(rel_path), std::move(buf)});
}

void ExportCollector::add_bytes(std::string rel_path, std::span<const u8> data) {
    used_paths_ci.insert(ascii_lower(rel_path));
    files.push_back(EmittedFile{std::move(rel_path), std::vector<u8>(data.begin(), data.end())});
}

std::string resolve_win32_unit_type(const Project& proj,
                                    const core::SdkMetadataIndex* sdk,
                                    u32 data_type,
                                    std::set<std::string>& used_ext_libs) {
    const u32 high = data_type >> 16u;
    const u32 ord = data_type & 0xFFFFu;
    const size_t slot = high > 0u ? static_cast<size_t>(high - 1u) : std::string::npos;

    bool is_core_or_win32 = (slot == 0u);
    std::string lib_stem;
    if (slot < proj.program.libraries.size()) {
        const auto& lib = proj.program.libraries[slot];
        lib_stem = std::string(ids::stem(lib.file.empty() ? lib.name : lib.file));
        if (ids::matches(lib.guid, edk::abi::kWin32LibraryGuid) ||
            ids::matches(lib.guid, edk::abi::kErtLibraryGuid) ||
            ids::matches(lib.guid, edk::abi::kCoreLibraryGuid) ||
            ids::equal(lib_stem, "win32") || ids::equal(lib_stem, "ert") || ids::equal(lib_stem, "krnln")) {
            is_core_or_win32 = true;
        }
    }

    if (sdk) {
        if (const auto* tm = sdk->find_type_by_id(data_type); tm && !tm->name.empty()) {
            if (!is_core_or_win32 && !lib_stem.empty()) {
                used_ext_libs.insert(lib_stem);
                return lib_stem + "::" + tm->name;
            }
            return tm->name;
        }
    }

    if (!is_core_or_win32 && !lib_stem.empty()) {
        used_ext_libs.insert(lib_stem);
        return lib_stem + "::类型_" + std::to_string(ord);
    }
    if (is_core_or_win32 && ord > 0u) {
        return "win32::类型_" + std::to_string(ord);
    }
    return "类型_" + std::to_string(data_type);
}

void attach_unit_cursor(yyjson_mut_doc* doc,
                        yyjson_mut_val* node,
                        const sec::FormUnit& unit,
                        std::string_view form_stem,
                        std::string_view unit_label,
                        ExportCollector& collector) {
    if (unit.cursorData.empty()) return;
    if (unit.cursorData.size() == 4u) {
        u32 cid = 0u;
        std::memcpy(&cid, unit.cursorData.data(), 4u);
        if (cid == 0u) return; // Default cursor
        for (const auto& entry : easycore_ide::fne_codec::kPropertyCursors) {
            if (entry.id > 0 && static_cast<u32>(entry.id) == cid) {
                yyjson_mut_obj_add_strcpy(doc, node, "cursor", entry.name);
                return;
            }
        }
        yyjson_mut_obj_add_uint(doc, node, "cursor", cid);
        return;
    }
    // Custom .CUR file payload -> <assets_dir>/<form>.<unit>.cur
    const std::string cur_rel = collector.reserve_path(
        collector.assets_dir, std::string(form_stem) + "." + std::string(unit_label), "cursor", ".cur");
    collector.add_bytes(cur_rel, {unit.cursorData.data(), unit.cursorData.size()});
    collector.assets.push_back(cur_rel);
    const std::string ref = "@file:" + cur_rel;
    yyjson_mut_obj_add_strncpy(doc, node, "cursor", ref.data(), ref.size());
}

void attach_unit_legacy_blob(yyjson_mut_doc* doc,
                             yyjson_mut_val* node,
                             const sec::FormUnit& unit,
                             std::string_view form_stem,
                             std::string_view unit_label,
                             ExportCollector& collector) {
    if (unit.properties.empty()) return;
    const std::string blob_rel = collector.reserve_path(
        collector.forms_dir, std::string(form_stem) + "." + std::string(unit_label), "unit", ".win32.bin");
    collector.add_bytes(blob_rel, {unit.properties.data(), unit.properties.size()});
    collector.sidecar_blobs.push_back(blob_rel);
    const std::string ref = "@file:" + blob_rel;
    yyjson_mut_obj_add_strncpy(doc, node, "legacyBlob", ref.data(), ref.size());
}

void populate_win32_unit_fields(yyjson_mut_doc* doc,
                                yyjson_mut_val* node,
                                const sec::FormUnit& unit,
                                bool is_root,
                                std::string_view form_remark,
                                std::string_view form_stem,
                                std::string_view unit_label,
                                std::optional<int> tab_page,
                                ExportCollector& collector) {
    yyjson_mut_val* rect = yyjson_mut_obj_add_arr(doc, node, "rect");
    yyjson_mut_arr_add_sint(doc, rect, unit.left);
    yyjson_mut_arr_add_sint(doc, rect, unit.top);
    yyjson_mut_arr_add_sint(doc, rect, unit.width);
    yyjson_mut_arr_add_sint(doc, rect, unit.height);

    const std::string_view remark = (is_root && !form_remark.empty()) ? form_remark : std::string_view(unit.remark);
    if (!remark.empty()) {
        yyjson_mut_obj_add_strncpy(doc, node, "remark", remark.data(), remark.size());
    }

    const bool visible = edk::form::HasUnitFlag(unit.flags, edk::form::UnitFlag::Visible);
    yyjson_mut_obj_add_bool(doc, node, "visible", visible);
    if (edk::form::HasUnitFlag(unit.flags, edk::form::UnitFlag::Disabled)) {
        yyjson_mut_obj_add_bool(doc, node, "disabled", true);
    }
    if (edk::form::HasUnitFlag(unit.flags, edk::form::UnitFlag::TabStop)) {
        yyjson_mut_obj_add_bool(doc, node, "tabStop", true);
    }
    if (is_root && edk::form::HasUnitFlag(unit.flags, edk::form::UnitFlag::OwnerDrawMenu)) {
        yyjson_mut_obj_add_bool(doc, node, "ownerDrawMenu", true);
    }
    if (unit.tabIndex != 0) {
        yyjson_mut_obj_add_sint(doc, node, "tabIndex", unit.tabIndex);
    }
    if (tab_page.has_value()) {
        yyjson_mut_obj_add_sint(doc, node, "tabPage", *tab_page);
    }
    if (!unit.tag.empty()) {
        yyjson_mut_obj_add_strncpy(doc, node, "tag", unit.tag.data(), unit.tag.size());
    }
    attach_unit_cursor(doc, node, unit, form_stem, unit_label, collector);
    attach_unit_legacy_blob(doc, node, unit, form_stem, unit_label, collector);
}

void build_win32_menus_json(yyjson_mut_doc* doc,
                            yyjson_mut_val* root_obj,
                            const std::vector<sec::FormMenu>& menus) {
    if (menus.empty()) return;
    yyjson_mut_val* menus_arr = yyjson_mut_obj_add_arr(doc, root_obj, "menus");
    struct Frame {
        int level = 0;
        yyjson_mut_val* obj = nullptr;
    };
    std::vector<Frame> stack;

    for (const auto& m : menus) {
        while (!stack.empty() && stack.back().level >= m.level) {
            stack.pop_back();
        }
        yyjson_mut_val* item = yyjson_mut_obj(doc);
        if (!m.name.empty()) {
            yyjson_mut_obj_add_strncpy(doc, item, "name", m.name.data(), m.name.size());
        }
        if (!m.caption.empty()) {
            yyjson_mut_obj_add_strncpy(doc, item, "caption", m.caption.data(), m.caption.size());
        }
        if (m.hotKey != 0u) {
            yyjson_mut_obj_add_uint(doc, item, "hotKey", m.hotKey);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Checked)) {
            yyjson_mut_obj_add_bool(doc, item, "checked", true);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Disabled)) {
            yyjson_mut_obj_add_bool(doc, item, "disabled", true);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Hidden)) {
            yyjson_mut_obj_add_bool(doc, item, "visible", false);
        }
        if (!m.remark.empty()) {
            yyjson_mut_obj_add_strncpy(doc, item, "remark", m.remark.data(), m.remark.size());
        }

        if (stack.empty()) {
            yyjson_mut_arr_append(menus_arr, item);
        } else {
            yyjson_mut_val* children = yyjson_mut_obj_get(stack.back().obj, "children");
            if (!children) {
                children = yyjson_mut_obj_add_arr(doc, stack.back().obj, "children");
            }
            yyjson_mut_arr_append(children, item);
        }
        stack.push_back(Frame{m.level, item});
    }
}

Result export_algui_form_ui(const Project& project,
                            const sec::Form& form,
                            const eobjparse::universal::Window& udesc,
                            std::string_view form_stem,
                            std::string_view paired_asm_name,
                            ExportCollector& collector,
                            Report* report) {
    const auto* layout_const = eobjparse::universal::layout(project.resource, form);
    const auto* style_const = eobjparse::universal::style(project.resource, form);

    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(nullptr, yyjson_mut_doc_free);
    if (layout_const && !layout_const->decodedValue.text.empty()) {
        const std::string& raw = layout_const->decodedValue.text;
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> parsed(
            yyjson_read_opts(const_cast<char*>(raw.data()), raw.size(), kJsoncReadFlags, nullptr, nullptr),
            yyjson_doc_free);
        if (parsed && yyjson_is_obj(yyjson_doc_get_root(parsed.get()))) {
            mdoc.reset(yyjson_doc_mut_copy(parsed.get(), nullptr));
        } else if (report) {
            report->problem("warning", "AlGUI 布局 JSON 解析失败，已回退为空白窗口框架：" + form.name);
        }
    }
    if (!mdoc) {
        mdoc.reset(yyjson_mut_doc_new(nullptr));
        yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
        yyjson_mut_doc_set_root(mdoc.get(), root);
        yyjson_mut_obj_add_int(mdoc.get(), root, "version", 1);
        yyjson_mut_obj_add_obj(mdoc.get(), root, "window");
    }

    yyjson_mut_val* root = yyjson_mut_doc_get_root(mdoc.get());
    if (!yyjson_mut_obj_get(root, "version")) {
        yyjson_mut_obj_add_int(mdoc.get(), root, "version", 1);
    }
    mut_obj_set_str(mdoc.get(), root, "backend", "algui");
    mut_obj_set_str(mdoc.get(), root, "kind", udesc.page ? "algui_page" : "algui_window");
    if (!form.name.empty()) {
        mut_obj_set_str(mdoc.get(), root, "name", form.name);
    }
    if (!paired_asm_name.empty() && paired_asm_name != ("窗口程序集_" + form.name)) {
        mut_obj_set_str(mdoc.get(), root, "assembly", paired_asm_name);
    }
    if (!yyjson_mut_obj_get(root, "window")) {
        yyjson_mut_obj_add_obj(mdoc.get(), root, "window");
    }

    if (style_const && !style_const->decodedValue.text.empty() && !yyjson_mut_obj_get(root, "styleCss")) {
        const std::string& css = style_const->decodedValue.text;
        yyjson_mut_val* arr = yyjson_mut_arr(mdoc.get());
        size_t pos = 0;
        while (pos <= css.size()) {
            size_t nl = css.find('\n', pos);
            const bool last = (nl == std::string::npos);
            if (last) nl = css.size();
            std::string_view line(css.data() + pos, nl - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (!(last && line.empty() && pos > 0)) {
                yyjson_mut_arr_add_strncpy(mdoc.get(), arr, line.data(), line.size());
            }
            if (last) break;
            pos = nl + 1;
        }
        mut_obj_set_val(mdoc.get(), root, "styleCss", arr);
    }

    const std::string ui_json = serialize_mut_json(mdoc.get());
    easy_lang::UiConvertOptions conv_opts;
    conv_opts.pretty = true;
    conv_opts.indent_spaces = 4;
    conv_opts.validate_paths = true;
    conv_opts.default_backend = "algui";
    const auto conv = easy_lang::json_to_eui(ui_json, conv_opts);
    if (!conv.ok) {
        return std::unexpected("转换 AlGUI 窗体到 .ui.ez 失败（" + form.name + "）：" + conv.error);
    }
    const std::string ui_rel = collector.src_dir + "/" + std::string(form_stem) + ".ui.ez";
    collector.add_text(ui_rel, conv.output);
    collector.ui_files.push_back(ui_rel);
    return {};
}

Result export_win32_form_ui(const Project& project,
                            const sec::Form& form,
                            const core::SdkMetadataIndex* sdk,
                            std::string_view form_stem,
                            std::string_view paired_asm_name,
                            ExportCollector& collector) {
    std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> mdoc(
        yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);

    yyjson_mut_obj_add_int(mdoc.get(), root, "version", 1);
    yyjson_mut_obj_add_str(mdoc.get(), root, "backend", "win32");
    yyjson_mut_obj_add_str(mdoc.get(), root, "kind", "win32_form");
    if (!form.name.empty()) {
        yyjson_mut_obj_add_strncpy(mdoc.get(), root, "name", form.name.data(), form.name.size());
    }
    if (!paired_asm_name.empty() && paired_asm_name != ("窗口程序集_" + form.name)) {
        yyjson_mut_obj_add_strncpy(mdoc.get(), root, "assembly", paired_asm_name.data(), paired_asm_name.size());
    }

    std::set<std::string> used_ext_libs;
    yyjson_mut_val* win_obj = yyjson_mut_obj(mdoc.get());

    if (!form.units.empty()) {
        std::unordered_map<u32, size_t> id_to_idx;
        id_to_idx.reserve(form.units.size());
        for (size_t i = 0; i < form.units.size(); ++i) {
            id_to_idx.emplace(form.units[i].id, i);
        }

        const auto& root_unit = form.units.front();
        const std::string root_label = root_unit.name.empty() ? "root" : sanitize_stem(root_unit.name, "root");
        populate_win32_unit_fields(mdoc.get(), win_obj, root_unit, /*is_root=*/true,
                                   form.remark, form_stem, root_label, std::nullopt, collector);

        // Build ordered child adjacency preserving FormUnit::childIds & tab-page 0 separators.
        struct ChildLink {
            size_t idx = 0;
            std::optional<int> tab_page;
        };
        std::vector<std::vector<ChildLink>> tree(form.units.size());
        std::vector<bool> attached(form.units.size(), false);
        attached[0] = true;

        for (size_t i = 0; i < form.units.size(); ++i) {
            const auto& u = form.units[i];
            const bool has_tab_seps = std::ranges::find(u.childIds, 0u) != u.childIds.end();
            int tab_page = 0;
            for (const u32 cid : u.childIds) {
                if (cid == 0u) {
                    ++tab_page;
                    continue;
                }
                const auto it = id_to_idx.find(cid);
                if (it == id_to_idx.end() || it->second == 0 || it->second == i || attached[it->second]) continue;
                attached[it->second] = true;
                tree[i].push_back(ChildLink{it->second, has_tab_seps ? std::optional<int>(tab_page) : std::nullopt});
            }
        }
        // Attach any remaining units via FormUnit::parent (or root as fallback).
        for (size_t i = 1; i < form.units.size(); ++i) {
            if (attached[i]) continue;
            size_t parent_idx = 0;
            if (form.units[i].parent != 0u) {
                if (const auto it = id_to_idx.find(form.units[i].parent); it != id_to_idx.end() && it->second != i) {
                    parent_idx = it->second;
                }
            }
            attached[i] = true;
            tree[parent_idx].push_back(ChildLink{i, std::nullopt});
        }

        std::vector<bool> emitted(form.units.size(), false);
        emitted[0] = true;

        auto emit_children = [&](auto&& self, size_t parent_idx, yyjson_mut_val* parent_obj) -> void {
            if (tree[parent_idx].empty()) return;
            yyjson_mut_val* arr = yyjson_mut_obj_add_arr(mdoc.get(), parent_obj, "children");
            for (const auto& link : tree[parent_idx]) {
                if (emitted[link.idx]) continue;
                emitted[link.idx] = true;
                const auto& u = form.units[link.idx];
                yyjson_mut_val* cobj = yyjson_mut_arr_add_obj(mdoc.get(), arr);
                const std::string type_name = resolve_win32_unit_type(project, sdk, u.dataType, used_ext_libs);
                yyjson_mut_obj_add_strncpy(mdoc.get(), cobj, "type", type_name.data(), type_name.size());
                const std::string unit_name = u.name.empty()
                    ? ("组件_" + std::to_string(u.id & 0xFFFFu))
                    : u.name;
                yyjson_mut_obj_add_strncpy(mdoc.get(), cobj, "name", unit_name.data(), unit_name.size());
                const std::string unit_label = sanitize_stem(unit_name, "unit");
                populate_win32_unit_fields(mdoc.get(), cobj, u, /*is_root=*/false,
                                           {}, form_stem, unit_label, link.tab_page, collector);
                self(self, link.idx, cobj);
            }
        };

        emit_children(emit_children, 0, win_obj);

        // Catch any unreachable cycle members by attaching them directly under root window.
        for (size_t i = 1; i < form.units.size(); ++i) {
            if (emitted[i]) continue;
            yyjson_mut_val* arr = yyjson_mut_obj_get(win_obj, "children");
            if (!arr) arr = yyjson_mut_obj_add_arr(mdoc.get(), win_obj, "children");
            emitted[i] = true;
            const auto& u = form.units[i];
            yyjson_mut_val* cobj = yyjson_mut_arr_add_obj(mdoc.get(), arr);
            const std::string type_name = resolve_win32_unit_type(project, sdk, u.dataType, used_ext_libs);
            yyjson_mut_obj_add_strncpy(mdoc.get(), cobj, "type", type_name.data(), type_name.size());
            const std::string unit_name = u.name.empty()
                ? ("组件_" + std::to_string(u.id & 0xFFFFu))
                : u.name;
            yyjson_mut_obj_add_strncpy(mdoc.get(), cobj, "name", unit_name.data(), unit_name.size());
            const std::string unit_label = sanitize_stem(unit_name, "unit");
            populate_win32_unit_fields(mdoc.get(), cobj, u, /*is_root=*/false,
                                       {}, form_stem, unit_label, std::nullopt, collector);
            emit_children(emit_children, i, cobj);
        }
    }

    if (!used_ext_libs.empty()) {
        yyjson_mut_val* using_arr = yyjson_mut_obj_add_arr(mdoc.get(), root, "using");
        for (const auto& stem : used_ext_libs) {
            yyjson_mut_arr_add_strncpy(mdoc.get(), using_arr, stem.data(), stem.size());
        }
    }
    yyjson_mut_obj_add_val(mdoc.get(), root, "window", win_obj);
    build_win32_menus_json(mdoc.get(), root, form.menus);

    const std::string ui_json = serialize_mut_json(mdoc.get());
    easy_lang::UiConvertOptions conv_opts;
    conv_opts.pretty = true;
    conv_opts.indent_spaces = 4;
    conv_opts.validate_paths = true;
    conv_opts.default_backend = "win32";
    const auto conv = easy_lang::json_to_eui(ui_json, conv_opts);
    if (!conv.ok) {
        return std::unexpected("转换 Win32 窗体到 .ui.ez 失败（" + form.name + "）：" + conv.error);
    }
    const std::string ui_rel = collector.src_dir + "/" + std::string(form_stem) + ".ui.ez";
    collector.add_text(ui_rel, conv.output);
    collector.ui_files.push_back(ui_rel);
    return {};
}

std::string format_constants_with_assets(const Project& project,
                                         const std::unordered_set<u32>& consumed_ids,
                                         ExportCollector& collector) {
    std::string body;
    for (const auto& c : project.resource.constants) {
        if (c.hidden || consumed_ids.contains(c.id) || sec::ModuleCoversId(project.moduleRecords, c.id)) {
            continue;
        }
        const std::string name = ec::core::clean_field(c.name.empty() ? ("常量_" + std::to_string(c.id & 0xFFFFu)) : c.name);
        const bool is_pub = sec::IsConstantPublic(c.type);
        std::string kw = ".常量";
        std::string literal;

        if (c.kind == edk::ids::ResourceKind::Picture || c.kind == edk::ids::ResourceKind::Sound) {
            kw = (c.kind == edk::ids::ResourceKind::Picture) ? ".图片" : ".声音";
            const auto& blob = !c.decodedValue.binary.empty() ? c.decodedValue.binary : c.rawValue;
            const std::string ext = asset_extension_for_resource(blob.data(), blob.size(), c.kind);
            const std::string asset_rel = collector.reserve_path(collector.assets_dir, c.name, "resource", ext);
            collector.add_bytes(asset_rel, {blob.data(), blob.size()});
            collector.assets.push_back(asset_rel);
            literal = "\"@file:" + asset_rel + "\"";
        } else {
            using Kind = sec::ConstantValue::Kind;
            switch (c.decodedValue.kind) {
                case Kind::Empty:
                    literal.clear();
                    break;
                case Kind::Boolean:
                    literal = c.decodedValue.booleanRaw ? "真" : "假";
                    break;
                case Kind::Number:
                    literal = format_constant_double(c.decodedValue.number);
                    break;
                case Kind::UInt64:
                    literal = std::to_string(c.decodedValue.uint64Value);
                    break;
                case Kind::DateTime:
                    literal = ec::core::format_ole_date_val(c.decodedValue.dateTime);
                    break;
                case Kind::Text: {
                    const std::string text = ec::core::strip_nul(c.decodedValue.text);
                    const bool has_ascii_q = text.find('"') != std::string::npos;
                    const bool has_cn_q = text.find("“") != std::string::npos || text.find("”") != std::string::npos;
                    const bool externalize =
                        (c.type & sec::kConstantLongTextFlag) != 0u ||
                        core::constant_text_uses_length_placeholder(text) ||
                        (has_ascii_q && has_cn_q);
                    if (externalize) {
                        const std::string asset_rel = collector.reserve_path(collector.assets_dir, c.name, "text", ".txt");
                        collector.add_text(asset_rel, text);
                        collector.assets.push_back(asset_rel);
                        literal = "\"@file:" + asset_rel + "\"";
                    } else if (!has_cn_q) {
                        literal = "“" + text + "”";
                    } else {
                        literal = "\"" + text + "\"";
                    }
                    break;
                }
                case Kind::Raw:
                case Kind::Binary:
                default: {
                    const auto& blob = !c.decodedValue.binary.empty() ? c.decodedValue.binary : c.rawValue;
                    if (!blob.empty()) {
                        const std::string asset_rel = collector.reserve_path(collector.assets_dir, c.name, "const", ".bin");
                        collector.add_bytes(asset_rel, {blob.data(), blob.size()});
                        collector.assets.push_back(asset_rel);
                        literal = "\"@file:" + asset_rel + "\"";
                    }
                    break;
                }
            }
        }

        body += kw + " " + name + ", " + literal;
        if (is_pub || !c.remark.empty()) {
            body += ", ";
            if (is_pub) body += "公开";
            if (!c.remark.empty()) body += ", " + ec::core::clean_field(c.remark);
        }
        body += "\n";
        ec::core::append_extended_attributes(body, project, c.id, 0u, "    ");
    }
    if (body.empty()) return {};
    return ".版本 2\n\n" + body;
}

} // namespace migrate::ez_detail
