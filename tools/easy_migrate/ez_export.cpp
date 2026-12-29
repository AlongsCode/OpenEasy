#include "ez_export.hpp"

#include "ec_core/ec_formatter.h"
#include "easy_lang/ez_project.hpp"
#include "easy_lang/ui_dsl.hpp"
#include "edk/form_layout.hpp"
#include <edk/lib_package.hpp>
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/universal_controls.hpp"
#include "fne_bridge/fne_prop_codec.hpp"
#include "ide_core/ide_project_store.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace migrate {
namespace {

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

u32 qualify_sdk_type(u32 dt, u16 lib_slot) noexcept {
    if (dt == 0u) return 0u;
    if (edk::ids::IsLibraryDataType(dt) && (dt >> 16u) == 0u) {
        return dt | (static_cast<u32>(lib_slot + 1u) << 16u);
    }
    return dt;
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

struct EmittedFile {
    std::string rel_path;
    std::vector<u8> bytes;
};

struct ExportCollector {
    std::string src_dir = "src";
    std::string forms_dir = "forms";
    std::string assets_dir = "assets";
    std::unordered_set<std::string> used_paths_ci;
    std::vector<EmittedFile> files;
    std::vector<std::string> ui_files;
    std::vector<std::string> sidecar_blobs;
    std::vector<std::string> assets;

    bool is_taken(std::string_view rel_path) const {
        return used_paths_ci.contains(ascii_lower(rel_path));
    }

    std::string reserve_path(std::string_view dir, std::string_view raw_stem,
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
    std::string reserve_form_pair_stem(std::string_view raw_stem, std::string_view fallback_stem, bool with_win) {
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

    void add_text(std::string rel_path, std::string_view text) {
        used_paths_ci.insert(ascii_lower(rel_path));
        std::vector<u8> buf(text.size());
        if (!text.empty()) std::memcpy(buf.data(), text.data(), text.size());
        files.push_back(EmittedFile{std::move(rel_path), std::move(buf)});
    }

    void add_bytes(std::string rel_path, std::span<const u8> data) {
        used_paths_ci.insert(ascii_lower(rel_path));
        files.push_back(EmittedFile{std::move(rel_path), std::vector<u8>(data.begin(), data.end())});
    }
};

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

fs::path strip_trailing_separators(const fs::path& p) {
    std::wstring s = p.native();
    while (s.size() > 1 && (s.back() == L'\\' || s.back() == L'/')) {
        if (s.size() == 3 && s[1] == L':') break; // keep drive root (e.g. C:/ or C:\)
        s.pop_back();
    }
    return fs::path(s);
}

Result write_file_bytes(const fs::path& path, std::span<const u8> data) {
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) return std::unexpected("无法创建目录：" + utf8(path.parent_path()));
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return std::unexpected("无法写入文件：" + utf8(path));
    if (!data.empty()) {
        ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
    if (!ofs.good()) return std::unexpected("写入文件失败：" + utf8(path));
    return {};
}

} // namespace

void populate_sdk_from_libmeta(u16 slot,
                               const easy_libmeta::LibraryMeta& meta,
                               core::SdkMetadataIndex& sdk) {
    core::SdkLibraryInfo info;
    info.slot = slot;
    info.state = meta.state;
    info.language = meta.language;
    info.req_sys_major = meta.requirements.sys_major;
    info.req_sys_minor = meta.requirements.sys_minor;
    info.file_stem = meta.file_stem;
    info.name = meta.name;
    info.guid = meta.guid;
    info.explain = meta.explain;
    info.major_ver = meta.version.major;
    info.minor_ver = meta.version.minor;
    info.author = meta.author.name;
    info.zip_code = meta.author.zip_code;
    info.address = meta.author.address;
    info.phone = meta.author.phone;
    info.qq_fax = meta.author.fax;
    info.email = meta.author.email;
    info.homepage = meta.author.homepage;
    info.other = meta.author.other;
    info.categories = meta.categories;

    std::vector<core::SdkCommandMeta> cmds;
    cmds.reserve(meta.commands.size());
    for (const auto& c : meta.commands) {
        core::SdkCommandMeta m;
        m.library_slot = slot;
        m.command_id = static_cast<u32>(c.index);
        m.state = c.state;
        m.syntax_key = c.syntax_key;
        m.return_type = qualify_sdk_type(c.return_type, slot);
        m.arg_count = static_cast<int32_t>(c.args.size());
        m.category = c.category;
        m.user_level = c.user_level;
        m.hidden = c.category == -1 ||
                   edk::abi::HasFlag(static_cast<edk::abi::CommandState>(c.state),
                                     edk::abi::CommandState::Hidden | edk::abi::CommandState::Error);
        m.name = c.name;
        m.english = c.english;
        m.explain = c.explain;
        m.args.reserve(c.args.size());
        for (const auto& a : c.args) {
            core::SdkArgMeta am;
            am.type = qualify_sdk_type(a.type, slot);
            am.state = a.state;
            am.name = a.name;
            am.explain = a.explain;
            m.args.push_back(std::move(am));
        }
        cmds.push_back(std::move(m));
    }

    std::vector<core::SdkTypeMeta> types;
    types.reserve(meta.types.size());
    for (const auto& t : meta.types) {
        core::SdkTypeMeta tm;
        tm.library_slot = slot;
        tm.type_id = (static_cast<u32>(slot + 1u) << 16u) | static_cast<u32>(t.index + 1);
        tm.state = t.state;
        tm.is_enum = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(t.state), edk::abi::DataTypeState::Enum);
        tm.is_window_unit = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(t.state),
                                              edk::abi::DataTypeState::WindowUnit);
        tm.hidden = edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(t.state),
                                      edk::abi::DataTypeState::Hidden | edk::abi::DataTypeState::Error);
        tm.name = t.name;
        tm.english = t.english;
        tm.explain = t.explain;

        for (const auto& p : t.properties) {
            if (edk::abi::HasFlag(static_cast<edk::abi::PropertyState>(p.state), edk::abi::PropertyState::Hidden) ||
                p.name.empty()) {
                continue;
            }
            core::SdkPropertyMeta pm;
            pm.owner_type = tm.type_id;
            pm.member_id = static_cast<u32>(p.index + 1);
            pm.value_type = edk::abi::UnitPropertyDataType(static_cast<edk::abi::PropertyKind>(p.kind));
            pm.prop_state = p.state;
            pm.prop_kind = p.kind;
            pm.is_element = false;
            pm.pick_options = p.pick_strings;
            pm.name = p.name;
            pm.english = p.english;
            pm.explain = p.explain;
            tm.properties.push_back(std::move(pm));
        }
        for (const auto& el : t.elements) {
            if (edk::abi::HasFlag(static_cast<edk::abi::ElementState>(el.state), edk::abi::ElementState::Hidden) ||
                el.name.empty()) {
                continue;
            }
            core::SdkPropertyMeta pm;
            pm.owner_type = tm.type_id;
            pm.member_id = static_cast<u32>(el.index + 1);
            pm.value_type = qualify_sdk_type(el.type, slot);
            pm.is_element = true;
            pm.element_state = el.state;
            if (el.default_value.has_value()) {
                if (el.default_value->kind == easy_libmeta::TypedDefault::Kind::Int) {
                    pm.default_value = static_cast<int32_t>(el.default_value->int_value);
                } else if (el.default_value->kind == easy_libmeta::TypedDefault::Kind::Bool) {
                    pm.default_value = el.default_value->bool_value ? 1 : 0;
                } else if (el.default_value->kind == easy_libmeta::TypedDefault::Kind::Text) {
                    pm.default_text = el.default_value->text_value;
                }
            }
            if (!el.array_dims.empty()) {
                for (size_t k = 0; k < el.array_dims.size(); ++k) {
                    if (k > 0) pm.array_spec += ",";
                    pm.array_spec += std::to_string(el.array_dims[k]);
                }
            }
            pm.name = el.name;
            pm.english = el.english;
            pm.explain = el.explain;
            tm.properties.push_back(std::move(pm));
        }

        tm.events.reserve(t.events.size());
        for (const auto& ev : t.events) {
            if (ev.name.empty() ||
                edk::abi::HasFlag(static_cast<edk::abi::EventState>(ev.state), edk::abi::EventState::Hidden)) {
                continue;
            }
            core::SdkEventMeta em;
            em.state = ev.state;
            em.return_type = qualify_sdk_type(ev.return_type, slot);
            em.name = ev.name;
            em.explain = ev.explain;
            em.args.reserve(ev.args.size());
            for (const auto& ea : ev.args) {
                core::SdkEventArgMeta am;
                am.type = qualify_sdk_type(ea.type, slot);
                am.by_ref = edk::abi::HasFlag(static_cast<edk::abi::EventArgState>(ea.state),
                                              edk::abi::EventArgState::ByRef);
                am.name = ea.name;
                am.explain = ea.explain;
                em.args.push_back(std::move(am));
            }
            if (edk::runtime::is_universal_unit(tm.state)) em.decode_universal_description();
            tm.events.push_back(std::move(em));
        }

        for (const int32_t cid : t.method_cmd_ids) {
            if (cid >= 0) tm.method_cmd_ids.push_back(static_cast<u32>(cid));
        }
        types.push_back(std::move(tm));
    }

    std::vector<core::SdkConstMeta> consts;
    consts.reserve(meta.constants.size());
    for (const auto& c : meta.constants) {
        core::SdkConstMeta cm;
        cm.library_slot = slot;
        cm.encoded_id = (static_cast<u32>(c.index + 1) << 16u) | static_cast<u32>(slot + 1u);
        cm.const_type = static_cast<int16_t>(c.kind);
        cm.num_value = c.num_value;
        cm.text_value = c.text_value;
        cm.name = c.name;
        cm.english = c.english;
        cm.explain = c.explain;
        consts.push_back(std::move(cm));
    }

    std::vector<core::SdkAttrSchemaMeta> attrs;
    attrs.reserve(meta.attr_schemas.size());
    for (const auto& a : meta.attr_schemas) {
        core::SdkAttrSchemaMeta sm;
        sm.library_slot = slot;
        sm.name = a.name;
        sm.alias = a.alias;
        sm.group = a.group;
        sm.doc = a.doc;
        sm.default_value = a.default_value;
        sm.enum_options = a.enum_options;
        sm.namespace_name = a.namespace_name;
        sm.target_mask = a.target_mask;
        sm.value_kind = a.value_kind;
        sm.origin = a.origin;
        sm.flags = a.flags;
        attrs.push_back(std::move(sm));
    }

    sdk.replace_library_metadata(slot, std::move(cmds), std::move(types), std::move(consts),
                                 std::move(info), std::move(attrs), meta.platform_table);
}

size_t load_libmeta_catalog_into_sdk(const Project& project,
                                     const easy_libmeta::LibraryMetaCatalog& catalog,
                                     core::SdkMetadataIndex& sdk,
                                     Report* report) {
    size_t loaded = 0;
    for (size_t i = 0; i < project.program.libraries.size(); ++i) {
        const auto slot = static_cast<u16>(i);
        if (sdk.has_live_lib_info(slot)) continue;
        const auto& desc = project.program.libraries[i];
        const easy_libmeta::LibraryMeta* meta = nullptr;
        if (!desc.guid.empty()) {
            meta = catalog.find_by_guid(desc.guid, desc.file);
        }
        if (!meta && !desc.file.empty()) {
            meta = catalog.find_by_stem(desc.file);
        }
        if (!meta) continue;
        populate_sdk_from_libmeta(slot, *meta, sdk);
        ++loaded;
        if (report) {
            auto* item = report->append(report->loaded);
            report->put(item, "environment", "libmeta");
            report->put(item, "slot", slot);
            report->put(item, "file", meta->file_stem + ".meta.json");
            report->put(item, "guid", meta->guid);
            report->put(item, "major", static_cast<uint64_t>(std::max(0, meta->version.major)));
            report->put(item, "minor", static_cast<uint64_t>(std::max(0, meta->version.minor)));
            report->put(item, "commands", meta->commands.size());
            report->put(item, "types", meta->types.size());
            report->put(item, "constants", meta->constants.size());
        }
    }
    return loaded;
}

size_t load_unresolved_extension_fne_metadata(const Project& project,
                                              const std::vector<fs::path>& search_dirs,
                                              app::EdkFneHost& host,
                                              core::SdkMetadataIndex& sdk,
                                              Report& report) {
    if (!host.core_loaded() || project.program.libraries.size() <= 1u || search_dirs.empty()) {
        return 0u;
    }
    size_t loaded = 0u;
    std::string err;
    for (size_t i = 1; i < project.program.libraries.size(); ++i) {
        const auto slot = static_cast<u16>(i);
        if (sdk.has_live_lib_info(slot)) continue;
        const auto& ref = project.program.libraries[i];
        const auto candidates = find_extension_library_candidates(ref.file, ref.guid, search_dirs);
        for (const auto& abs : candidates) {
            const std::string hash = sha256(abs);
            if (hash.empty()) continue;

            std::optional<size_t> pos;
            const auto& scanned = host.scanned_libraries();
            for (size_t idx = 0; idx < scanned.size(); ++idx) {
                const auto& entry = scanned[idx];
                if (entry.is_com || entry.loaded_slot == 0) continue;
                std::error_code entry_ec;
                const auto entry_abs = fs::canonical(easy_lang::utf8_to_fs_path(entry.path_utf8), entry_ec);
                if (!entry_ec && entry_abs == abs) {
                    pos = idx;
                    break;
                }
            }
            if (!pos.has_value()) {
                auto& scanned_mut = host.scanned_libraries_mut();
                pos = scanned_mut.size();
                app::FneLibrarySummary entry{};
                entry.file_name = utf8(abs.filename());
                entry.path_utf8 = utf8(abs);
                entry.loaded_slot = 0xFFFFu;
                scanned_mut.push_back(std::move(entry));
            }
            err.clear();
            if (!host.load_authorized_library_slot(*pos, slot, hash, err)) continue;
            const auto& meta = host.scanned_libraries()[*pos];
            if (!ref.guid.empty() && !meta.guid.empty() &&
                !extension_guid_matches(ref.file, ref.guid, meta.file_name, meta.guid)) {
                host.unload_library_slot(slot);
                continue;
            }
            if (meta.sha256.empty() || !host.populate_library_metadata(slot, sdk, project.Charset())) {
                host.unload_library_slot(slot);
                continue;
            }
            auto* item = report.append(report.loaded);
            report.put(item, "environment", "target");
            report.put(item, "slot", slot);
            report.put(item, "file", meta.file_name);
            report.put(item, "guid", meta.guid);
            report.put(item, "major", static_cast<uint64_t>(std::max(0, meta.major_ver)));
            report.put(item, "minor", static_cast<uint64_t>(std::max(0, meta.minor_ver)));
            report.put(item, "commands", static_cast<uint64_t>(std::max(0, meta.cmd_count)));
            report.put(item, "types", static_cast<uint64_t>(std::max(0, meta.type_count)));
            report.put(item, "constants", static_cast<uint64_t>(std::max(0, meta.const_count)));
            report.put(item, "sha256", meta.sha256);
            ++loaded;
            break;
        }
    }
    return loaded;
}

Result load_ert_target_metadata(const Project& project,
                                const fs::path& target_dir,
                                core::SdkMetadataIndex& sdk,
                                Report& report,
                                const fs::path& extra_search_dir) {
    std::error_code ec;
    const auto home = fs::canonical(target_dir, ec);
    if (ec || !fs::is_directory(home, ec)) {
        return std::unexpected("找不到指定的目标支持库目录：" + utf8(target_dir));
    }

    // 1. Offline EDK v2 *.meta.json catalog (zero native code execution).
    easy_libmeta::LibraryMetaCatalog catalog;
    (void)catalog.scan_directory(home, /*recursive=*/true);
    if (!extra_search_dir.empty()) {
        std::error_code eec;
        if (fs::is_directory(extra_search_dir, eec) && !eec) {
            (void)catalog.scan_directory(extra_search_dir, /*recursive=*/false);
        }
    }
    (void)load_libmeta_catalog_into_sdk(project, catalog, sdk, &report);

    // 2. Fall back to trusted FNE host for any unresolved slots if ert.fne is present.
    bool has_unresolved = false;
    for (size_t i = 0; i < project.program.libraries.size(); ++i) {
        if (!sdk.has_live_lib_info(static_cast<u16>(i))) {
            has_unresolved = true;
            break;
        }
    }
    if (!has_unresolved) return {};

    const auto ert_found = edk::pkg::find_fne_in_root(home, "ert.fne", "win32");
    const auto ert_path = ert_found.empty() ? fs::path{} : fs::canonical(ert_found, ec);
    if (ert_found.empty() || ec || !path_is_within(home, ert_path) || !ids::equal("ert.fne", utf8(ert_path.filename()))) {
        return {};
    }

    app::EdkFneHost host;
    std::string err;
    if (!host.load_core_library(utf8(ert_path), err)) {
        report.problem("warning", "未能通过 FNE 宿主加载目标库元数据（将使用已有离线元数据与回退命名）：" + err);
        return {};
    }
    if (!project.program.libraries.empty() && !sdk.has_live_lib_info(0u)) {
        const auto& core_meta = host.core();
        if (!core_meta.sha256.empty() && host.populate_library_metadata(0u, sdk, project.Charset())) {
            auto* item = report.append(report.loaded);
            report.put(item, "environment", "target");
            report.put(item, "slot", 0u);
            report.put(item, "file", core_meta.file_name);
            report.put(item, "guid", core_meta.guid);
            report.put(item, "major", static_cast<uint64_t>(std::max(0, core_meta.major_ver)));
            report.put(item, "minor", static_cast<uint64_t>(std::max(0, core_meta.minor_ver)));
            report.put(item, "commands", static_cast<uint64_t>(std::max(0, core_meta.cmd_count)));
            report.put(item, "types", static_cast<uint64_t>(std::max(0, core_meta.type_count)));
            report.put(item, "constants", static_cast<uint64_t>(std::max(0, core_meta.const_count)));
            report.put(item, "sha256", core_meta.sha256);
        }
    }

    bool need_ext = false;
    for (size_t i = 1; i < project.program.libraries.size(); ++i) {
        if (!sdk.has_live_lib_info(static_cast<u16>(i))) {
            need_ext = true;
            break;
        }
    }
    if (!need_ext) return {};

    host.scan_library_directory(utf8(home));
    std::vector<fs::path> search_dirs{home};
    if (!extra_search_dir.empty()) search_dirs.push_back(extra_search_dir);
    (void)load_unresolved_extension_fne_metadata(project, search_dirs, host, sdk, report);
    return {};
}

std::expected<EzExportSummary, std::string> export_project_to_ez(
    const Project& project,
    const fs::path& out_path,
    const core::SdkMetadataIndex* sdk,
    Report* report,
    const EzExportOptions& opts) {
    const fs::path clean_out = strip_trailing_separators(out_path);
    if (clean_out.empty()) {
        return std::unexpected("输出路径为空。");
    }

    const bool colocated = easy_lang::is_eproj_path(clean_out);
    fs::path root_dir;
    fs::path manifest_path;
    fs::path final_src_dir;
    std::string manifest_filename;
    std::string eproj_stem;
    std::string src_rel;

    std::error_code ec;
    if (colocated) {
        root_dir = (clean_out.has_parent_path() && !clean_out.parent_path().empty())
                       ? clean_out.parent_path()
                       : fs::path(".");
        manifest_path = clean_out;
        manifest_filename = easy_lang::fs_path_to_utf8(clean_out.filename());
        eproj_stem = easy_lang::fs_path_to_utf8(clean_out.stem());
        if (eproj_stem.empty() || eproj_stem == "." || eproj_stem == ".." ||
            !easy_lang::is_safe_project_rel_path(manifest_filename)) {
            return std::unexpected("无效的 .eproj 输出路径：" + utf8(clean_out));
        }
        src_rel = eproj_stem + ".src";
        if (!easy_lang::is_safe_project_rel_path(src_rel)) {
            return std::unexpected("无效的源码目录名：" + src_rel);
        }
        if (!fs::is_directory(root_dir, ec) || ec) {
            return std::unexpected("输出目录不存在或不可用：" + utf8(root_dir));
        }
        ec.clear();
        if (fs::exists(manifest_path, ec) || ec) {
            return std::unexpected("输出工程文件已存在或不可用，不会覆盖：" + utf8(manifest_path));
        }
        final_src_dir = root_dir / easy_lang::utf8_to_fs_path(src_rel);
        ec.clear();
        if (fs::exists(final_src_dir, ec) || ec) {
            return std::unexpected("输出源码目录已存在或不可用，不会覆盖：" + utf8(final_src_dir));
        }
    } else {
        if (fs::exists(clean_out, ec) || ec) {
            return std::unexpected("输出目录已存在或不可用，不会覆盖：" + utf8(clean_out));
        }
        ec.clear();
        if (clean_out.has_parent_path() && !clean_out.parent_path().empty() &&
            (!fs::is_directory(clean_out.parent_path(), ec) || ec)) {
            return std::unexpected("输出目录的父目录不存在：" + utf8(clean_out.parent_path()));
        }
        root_dir = clean_out;
    }

    easy_lang::EzManifest manifest;
    manifest.standard = "e26";
    if (!project.userInfo.programName.empty()) {
        manifest.name = project.userInfo.programName;
    } else if (!opts.fallback_project_name.empty()) {
        manifest.name = opts.fallback_project_name;
    } else if (colocated && !eproj_stem.empty()) {
        manifest.name = eproj_stem;
    } else {
        manifest.name = "EasyProject";
    }
    if (colocated) {
        manifest.source_dir = src_rel;
    } else {
        manifest_filename = easy_lang::default_eproj_filename(manifest.name);
        manifest_path = clean_out / easy_lang::utf8_to_fs_path(manifest_filename);
    }

    ExportCollector collector;
    collector.src_dir = manifest.effective_source_dir();
    collector.forms_dir = manifest.effective_forms_dir();
    collector.assets_dir = manifest.effective_assets_dir();

    // 1. Determine visible assemblies & forms (excluding .ec module stubs).
    const auto asm_visible = core::compute_program_tree_assembly_visibility(project);
    std::vector<size_t> visible_forms;
    std::unordered_map<size_t, std::string> form_stems;
    std::unordered_map<size_t, size_t> form_to_asm;
    std::unordered_map<size_t, size_t> asm_to_form;
    std::unordered_set<u32> consumed_constant_ids;

    for (size_t fi = 0; fi < project.resource.forms.size(); ++fi) {
        const auto& form = project.resource.forms[fi];
        if (sec::ModuleCoversId(project.moduleRecords, form.id)) continue;
        visible_forms.push_back(fi);
        size_t paired_ai = core::assembly_index_for_form(project, form);
        if (paired_ai != std::string::npos &&
            (paired_ai >= asm_visible.size() || !asm_visible[paired_ai])) {
            paired_ai = std::string::npos;
        }
        const std::string fallback = "窗口" + std::to_string(fi + 1);
        const std::string stem = collector.reserve_form_pair_stem(
            form.name.empty() ? fallback : form.name, fallback, paired_ai != std::string::npos);
        form_stems[fi] = stem;
        if (paired_ai != std::string::npos) {
            form_to_asm[fi] = paired_ai;
            asm_to_form[paired_ai] = fi;
        }
    }

    // 2. Export forms -> <src_dir>/<stem>.ui.ez (+ <forms_dir>/<stem>.<unit>.win32.bin for opaque Win32 properties).
    std::string entry_window_name;
    for (const size_t fi : visible_forms) {
        const auto& form = project.resource.forms[fi];
        const std::string& stem = form_stems.at(fi);
        std::string paired_asm_name;
        if (const auto it = form_to_asm.find(fi); it != form_to_asm.end()) {
            paired_asm_name = project.program.assemblies[it->second].name;
        }
        const auto udesc = eobjparse::universal::describe(form);
        if (udesc.id != 0u) {
            if (udesc.layoutId != 0u) consumed_constant_ids.insert(udesc.layoutId);
            if (udesc.styleId != 0u) consumed_constant_ids.insert(udesc.styleId);
            if (entry_window_name.empty() && !udesc.page && !form.name.empty()) {
                entry_window_name = form.name;
            }
            if (auto r = export_algui_form_ui(project, form, udesc, stem, paired_asm_name, collector, report); !r) {
                return std::unexpected(r.error());
            }
        } else {
            if (entry_window_name.empty() && !form.name.empty()) {
                entry_window_name = form.name;
            }
            if (auto r = export_win32_form_ui(project, form, sdk, stem, paired_asm_name, collector); !r) {
                return std::unexpected(r.error());
            }
        }
    }
    if (entry_window_name.empty() && !visible_forms.empty()) {
        entry_window_name = project.resource.forms[visible_forms.front()].name;
    }

    // 3. Export assemblies -> <src_dir>/*.ez, <src_dir>/*.cls.ez, <src_dir>/*.win.ez (formatted via ec_formatter.h).
    for (size_t ai = 0; ai < project.program.assemblies.size(); ++ai) {
        if (ai < asm_visible.size() && !asm_visible[ai]) continue;
        const auto& a = project.program.assemblies[ai];
        std::string content = ".版本 2\n\n" + ec::core::format_assembly_source(project, ai, sdk);
        if (!content.empty() && content.back() != '\n') content.push_back('\n');

        std::string rel_path;
        if (a.IsClass()) {
            rel_path = collector.reserve_path(collector.src_dir, a.name, "类" + std::to_string(ai + 1), ".cls.ez");
        } else if (a.IsWindow()) {
            if (const auto it = asm_to_form.find(ai); it != asm_to_form.end()) {
                rel_path = collector.src_dir + "/" + form_stems.at(it->second) + ".win.ez";
            } else {
                const std::string stem = strip_window_assembly_prefix(a.name);
                rel_path = collector.reserve_path(collector.src_dir, stem, "窗口" + std::to_string(ai + 1), ".win.ez");
            }
        } else {
            rel_path = collector.reserve_path(collector.src_dir, a.name, "程序集" + std::to_string(ai + 1), ".ez");
        }
        collector.add_text(std::move(rel_path), content);
    }

    // 4. Globals -> <src_dir>/globals.global.ez (via ec_formatter.h).
    {
        bool has_visible_globals = false;
        bool needs_module_filter = false;
        for (const auto& g : project.program.globals) {
            if (g.flags & 0x0200u) continue;
            if (sec::ModuleCoversId(project.moduleRecords, g.id)) {
                needs_module_filter = true;
                continue;
            }
            has_visible_globals = true;
        }
        if (has_visible_globals) {
            std::string src;
            if (!needs_module_filter) {
                src = ec::core::format_globals_source(project, sdk);
            } else {
                Project filtered;
                filtered.program.dataTypes = project.program.dataTypes;
                filtered.program.assemblies = project.program.assemblies;
                filtered.extendedAttributes = project.extendedAttributes;
                for (const auto& g : project.program.globals) {
                    if (!(g.flags & 0x0200u) && !sec::ModuleCoversId(project.moduleRecords, g.id)) {
                        filtered.program.globals.push_back(g);
                    }
                }
                src = ec::core::format_globals_source(filtered, sdk);
            }
            collector.add_text(collector.reserve_path(collector.src_dir, "globals", "globals", ".global.ez"), src);
        }
    }

    // 5. Custom DataTypes -> <src_dir>/types.type.ez (via ec_formatter.h).
    {
        bool has_visible_dt = false;
        bool needs_module_filter = false;
        for (const auto& dt : project.program.dataTypes) {
            if (dt.flags & 0x02u) continue;
            if (sec::ModuleCoversId(project.moduleRecords, dt.id)) {
                needs_module_filter = true;
                continue;
            }
            has_visible_dt = true;
        }
        if (has_visible_dt) {
            std::string src;
            if (!needs_module_filter) {
                src = ec::core::format_datatypes_source(project, sdk);
            } else {
                Project filtered;
                filtered.program.assemblies = project.program.assemblies;
                filtered.extendedAttributes = project.extendedAttributes;
                for (const auto& dt : project.program.dataTypes) {
                    auto copy = dt;
                    if (sec::ModuleCoversId(project.moduleRecords, dt.id)) copy.flags |= 0x02u;
                    filtered.program.dataTypes.push_back(std::move(copy));
                }
                src = ec::core::format_datatypes_source(filtered, sdk);
            }
            collector.add_text(collector.reserve_path(collector.src_dir, "types", "types", ".type.ez"), src);
        }
    }

    // 6. External Native Library Commands -> <src_dir>/extern.extern.ez (via ec_formatter.h).
    {
        bool has_visible_dll = false;
        bool needs_module_filter = false;
        for (const auto& cmd : project.program.dllCommands) {
            if (cmd.flags & 0x04u) continue;
            if (sec::ModuleCoversId(project.moduleRecords, cmd.id)) {
                needs_module_filter = true;
                continue;
            }
            has_visible_dll = true;
        }
        if (has_visible_dll) {
            std::string src;
            if (!needs_module_filter) {
                src = ec::core::format_dll_commands_source(project, sdk);
            } else {
                Project filtered;
                filtered.program.dataTypes = project.program.dataTypes;
                filtered.program.assemblies = project.program.assemblies;
                filtered.extendedAttributes = project.extendedAttributes;
                for (const auto& cmd : project.program.dllCommands) {
                    if (!(cmd.flags & 0x04u) && !sec::ModuleCoversId(project.moduleRecords, cmd.id)) {
                        filtered.program.dllCommands.push_back(cmd);
                    }
                }
                src = ec::core::format_dll_commands_source(filtered, sdk);
            }
            collector.add_text(collector.reserve_path(collector.src_dir, "extern", "extern", ".extern.ez"), src);
        }
    }

    // 7. Constants & Binary/Long-Text Resources -> <src_dir>/consts.const.ez + <assets_dir>/*.
    {
        const std::string consts_src = format_constants_with_assets(project, consumed_constant_ids, collector);
        if (!consts_src.empty()) {
            collector.add_text(collector.reserve_path(collector.src_dir, "consts", "consts", ".const.ez"), consts_src);
        }
    }

    // 8. Project icon -> <assets_dir>/app.ico (if present).
    std::string icon_ref;
    if (!project.program.programIcon.empty()) {
        const std::string icon_rel = collector.reserve_path(collector.assets_dir, "app", "app", ".ico");
        collector.add_bytes(icon_rel, {project.program.programIcon.data(), project.program.programIcon.size()});
        collector.assets.push_back(icon_rel);
        icon_ref = "@file:" + icon_rel;
    }

    // 9. Populate *.eproj manifest via easy_lang::EzManifest.
    manifest.target = project.hasSystemInfo ? project.systemInfo.target : sec::CompileTarget::UniversalApp;
    if (project.hasUserInfo) {
        manifest.version = easy_lang::EzVersion{
            project.userInfo.major, project.userInfo.minor,
            project.userInfo.build, project.userInfo.revision};
    } else {
        manifest.version = easy_lang::EzVersion{1, 0, 0, 0};
    }

    if (const auto* main_h = project.program.FindHandler(project.program.mainMethod)) {
        manifest.entry.subprogram = main_h->name;
    } else {
        for (const auto& h : project.program.handlers) {
            if (h.name == "_启动子程序" && !sec::ModuleCoversId(project.moduleRecords, h.id)) {
                manifest.entry.subprogram = h.name;
                break;
            }
        }
    }
    if ((manifest.target == sec::CompileTarget::WindowsForm ||
         manifest.target == sec::CompileTarget::UniversalApp) &&
        !entry_window_name.empty()) {
        manifest.entry.window = entry_window_name;
    }

    for (const auto& lib : project.program.libraries) {
        easy_lang::EzLibraryRef lr;
        lr.stem = std::string(ids::stem(lib.file.empty() ? lib.name : lib.file));
        lr.guid = lib.guid;
        if (lib.major > 0 || lib.minor > 0) {
            lr.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
        }
        if (!lr.stem.empty()) manifest.libraries.push_back(std::move(lr));
    }
    if (manifest.libraries.empty()) {
        manifest.libraries.push_back(easy_lang::EzLibraryRef{"ert", edk::abi::kErtLibraryGuid, "1.0", false});
    }

    if (project.compileConditions.present) {
        if (const std::string* act = project.compileConditions.ActiveLabel()) {
            manifest.conditions.active = *act;
        }
        for (size_t i = 0; i < project.compileConditions.labels.size(); ++i) {
            easy_lang::EzConditionProfile cp;
            cp.label = project.compileConditions.labels[i];
            if (i < project.compileConditions.macros.size()) {
                std::string_view ml = project.compileConditions.macros[i];
                size_t pos = 0;
                while (pos < ml.size()) {
                    size_t comma = ml.find(',', pos);
                    if (comma == std::string_view::npos) comma = ml.size();
                    const std::string_view m = trim_sv(ml.substr(pos, comma - pos));
                    if (!m.empty()) cp.macros.emplace_back(m);
                    pos = (comma < ml.size()) ? (comma + 1) : ml.size();
                }
            }
            manifest.conditions.profiles.push_back(std::move(cp));
        }
    }

    for (const auto& mod : project.moduleRecords.modules) {
        easy_lang::EzModuleRef mr;
        mr.path = normalize_slashes(mod.path);
        if (mr.path.empty() && !mod.name.empty()) mr.path = mod.name + ".ec";
        if (!mod.name.empty() && mod.name != mr.path) mr.alias = mod.name;
        mr.re_export = (!mod.legacy && ((mod.flags & 1u) != 0u || mod.hidden));
        if (!mr.path.empty()) manifest.modules.push_back(std::move(mr));
    }

    core::split_program_description_and_remark(
        project.userInfo.programDescription, manifest.metadata.description, manifest.metadata.remark);
    manifest.metadata.author = project.userInfo.author;
    manifest.metadata.email = project.userInfo.email;
    manifest.metadata.homepage = project.userInfo.homepage;
    manifest.metadata.copyright = project.userInfo.copyright;
    manifest.metadata.icon = icon_ref;
    manifest.metadata.debug_args = project.program.debugCommand;

    const std::string manifest_json = easy_lang::write_ez_manifest(manifest, true);
    if (manifest_json.empty()) {
        return std::unexpected("序列化 " + manifest_filename + " 失败。");
    }
    collector.add_text(manifest_filename, manifest_json);

    // 10. Stage everything into temp dir, self-check manifest, and atomically commit.
    fs::path temp_dir;
    if (colocated) {
        temp_dir = root_dir / (L".easy_migrate_tmp_" + std::to_wstring(GetCurrentProcessId()));
    } else {
        temp_dir = clean_out;
        temp_dir += L".tmp." + std::to_wstring(GetCurrentProcessId());
    }
    ec.clear();
    if (fs::exists(temp_dir, ec) || ec) {
        return std::unexpected("临时输出目录已存在：" + utf8(temp_dir));
    }
    if (!CreateDirectoryW(temp_dir.c_str(), nullptr)) {
        return std::unexpected("无法创建临时输出目录：" + utf8(temp_dir));
    }

    struct TempCleanup {
        fs::path dir;
        bool armed = true;
        ~TempCleanup() {
            if (armed) {
                std::error_code ignore;
                fs::remove_all(dir, ignore);
            }
        }
    } cleanup{temp_dir, true};

    const fs::path temp_src = colocated ? (temp_dir / easy_lang::utf8_to_fs_path(src_rel)) : fs::path{};
    if (colocated) {
        ec.clear();
        fs::create_directories(temp_src, ec);
        if (ec) {
            return std::unexpected("无法创建临时源码目录：" + utf8(temp_src));
        }
    }

    std::sort(collector.files.begin(), collector.files.end(),
              [](const EmittedFile& a, const EmittedFile& b) { return a.rel_path < b.rel_path; });
    std::sort(collector.ui_files.begin(), collector.ui_files.end());
    std::sort(collector.sidecar_blobs.begin(), collector.sidecar_blobs.end());
    std::sort(collector.assets.begin(), collector.assets.end());

    for (const auto& f : collector.files) {
        const fs::path dst = temp_dir / easy_lang::utf8_to_fs_path(f.rel_path);
        if (auto r = write_file_bytes(dst, {f.bytes.data(), f.bytes.size()}); !r) {
            return std::unexpected(r.error());
        }
    }

    // Round-trip verify *.eproj before publishing.
    const fs::path temp_manifest = temp_dir / easy_lang::utf8_to_fs_path(manifest_filename);
    easy_lang::EzManifest verified_manifest;
    std::string m_err;
    if (!easy_lang::load_ez_manifest_file(temp_manifest, verified_manifest, &m_err)) {
        return std::unexpected("生成的 " + manifest_filename + " 未通过校验：" + m_err);
    }
    if (verified_manifest.effective_source_dir() != collector.src_dir ||
        verified_manifest.effective_forms_dir() != collector.forms_dir ||
        verified_manifest.effective_assets_dir() != collector.assets_dir) {
        return std::unexpected("生成的 " + manifest_filename + " 目录配置校验不一致。");
    }

    if (colocated) {
        std::error_code chk_ec;
        if (!fs::is_directory(temp_src, chk_ec) || chk_ec ||
            !fs::is_regular_file(temp_manifest, chk_ec) || chk_ec) {
            return std::unexpected("临时输出校验失败，缺少工程文件或源码目录。");
        }
        if (!MoveFileW(temp_src.c_str(), final_src_dir.c_str())) {
            return std::unexpected("无法提交源码目录，已有路径不会被覆盖：" + utf8(final_src_dir));
        }
        if (!MoveFileW(temp_manifest.c_str(), manifest_path.c_str())) {
            if (!MoveFileW(final_src_dir.c_str(), temp_src.c_str())) {
                std::error_code rb_ec;
                fs::remove_all(final_src_dir, rb_ec);
            }
            return std::unexpected("无法提交工程文件，已有路径不会被覆盖：" + utf8(manifest_path));
        }
        std::error_code rm_ec;
        fs::remove_all(temp_dir, rm_ec);
        cleanup.armed = false;
    } else {
        if (!MoveFileW(temp_dir.c_str(), clean_out.c_str())) {
            return std::unexpected("无法提交输出目录，已有路径不会被覆盖：" + utf8(clean_out));
        }
        cleanup.armed = false;
    }

    EzExportSummary summary;
    summary.manifest_path = manifest_path;
    summary.files.reserve(collector.files.size());
    for (const auto& f : collector.files) summary.files.push_back(f.rel_path);
    summary.ui_files = std::move(collector.ui_files);
    summary.sidecar_blobs = std::move(collector.sidecar_blobs);
    summary.assets = std::move(collector.assets);

    if (report) {
        mut_obj_set_str(report->doc.get(), report->root, "output", easy_lang::fs_path_to_utf8(summary.manifest_path));
        report->put(report->root, "projectFormat", "e26");
        yyjson_mut_obj_add_bool(report->doc.get(), report->root, "upgradedFromLegacy", opts.upgraded_from_legacy);
        report->put(report->root, "fileCount", summary.files.size());
        report->put(report->root, "uiFileCount", summary.ui_files.size());
        report->put(report->root, "sidecarBlobCount", summary.sidecar_blobs.size());
        report->put(report->root, "assetCount", summary.assets.size());
        auto add_str_array = [&](const char* key, const std::vector<std::string>& list) {
            auto* arr = report->array(key);
            for (const auto& s : list) {
                yyjson_mut_arr_add_strncpy(report->doc.get(), arr, s.data(), s.size());
            }
        };
        add_str_array("files", summary.files);
        add_str_array("uiFiles", summary.ui_files);
        add_str_array("sidecarBlobs", summary.sidecar_blobs);
        add_str_array("assets", summary.assets);
    }

    return summary;
}

} // namespace migrate
