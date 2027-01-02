#include "ide_ez_project_io_internal.hpp"

#include "ide_text_utils.hpp"
#include "ide_window_types.hpp"

#include <easy_lang/ui_dsl.hpp>
#include <edk/form_layout.hpp>
#include <edk/runtime_identity.hpp>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace easycore_ide::core {

using namespace ez_io_detail;

namespace {

namespace fs = std::filesystem;

std::string resolve_win32_unit_dsl_type_name(const SdkMetadataIndex& sdk,
                                             uint32_t data_type,
                                             std::vector<std::string>* out_using_libs) {
    if (const SdkTypeMeta* tm = sdk.find_type_by_id(data_type); tm && !tm->name.empty()) {
        if (const SdkLibraryInfo* linfo = sdk.find_library_info(tm->library_slot)) {
            const std::string stem = normalize_lib_stem(linfo->file_stem);
            if (!stem.empty() && stem != "win32" && stem != "ert" && stem != "krnln" && stem != "algui") {
                if (out_using_libs &&
                    std::find(out_using_libs->begin(), out_using_libs->end(), stem) == out_using_libs->end()) {
                    out_using_libs->push_back(stem);
                }
                return stem + "::" + tm->name;
            }
        }
        return tm->name;
    }
    std::string tname = sdk.resolve_type_name(data_type);
    if (!tname.empty()) return tname;
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "组件_%08X", data_type);
    return buf;
}

uint32_t remap_sdk_type_to_project_slot(const eobjparse::Project& proj,
                                        const SdkMetadataIndex& sdk,
                                        const SdkTypeMeta& t) noexcept {
    const uint32_t type_low = t.type_id & 0xFFFFu;
    if (type_low == 0u) return t.type_id;
    if (const SdkLibraryInfo* linfo = sdk.find_library_info(t.library_slot)) {
        const std::string want_stem = normalize_lib_stem(linfo->file_stem);
        for (size_t li = 0; li < proj.program.libraries.size(); ++li) {
            const auto& pl = proj.program.libraries[li];
            if ((!linfo->guid.empty() && !pl.guid.empty() && edk::runtime::same_id(linfo->guid, pl.guid)) ||
                (!want_stem.empty() && normalize_lib_stem(pl.file) == want_stem)) {
                return (static_cast<uint32_t>(li + 1u) << 16u) | type_low;
            }
        }
    }
    return t.type_id;
}

std::string escape_dsl_str(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\r') out += "\\r";
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

std::string json_scalar_to_fne_str(yyjson_val* v) {
    if (!v) return {};
    if (yyjson_is_str(v)) return yyjson_get_str(v);
    if (yyjson_is_bool(v)) return yyjson_get_bool(v) ? "真" : "假";
    if (yyjson_is_sint(v)) return std::to_string(yyjson_get_sint(v));
    if (yyjson_is_uint(v)) return std::to_string(yyjson_get_uint(v));
    if (yyjson_is_real(v)) {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "%.12g", yyjson_get_real(v));
        return buf;
    }
    return {};
}

void collect_fne_props_from_json(yyjson_val* obj, Win32UnitPropList& out) {
    if (!yyjson_is_obj(obj)) return;
    size_t idx = 0, max = 0;
    yyjson_val *k = nullptr, *v = nullptr;
    yyjson_obj_foreach(obj, idx, max, k, v) {
        if (!yyjson_is_str(k) || !v) continue;
        const std::string_view key = yyjson_get_str(k);
        if (key == "type" || key == "name" || key == "rect" ||
            key == "left" || key == "top" || key == "width" || key == "height" ||
            key == "children" || key == "dataType" || key == "legacyBlob" ||
            key == "opaqueBlob" || key == "tabIndex" || key == "tabPage" ||
            key == "remark" || key == "tabStop" || key == "locked" || key == "cursor") {
            continue;
        }
        if (key == "properties" && yyjson_is_obj(v)) {
            size_t pi = 0, pm = 0;
            yyjson_val *pk = nullptr, *pv = nullptr;
            yyjson_obj_foreach(v, pi, pm, pk, pv) {
                if (!yyjson_is_str(pk) || !pv || yyjson_is_obj(pv) || yyjson_is_arr(pv)) continue;
                out.emplace_back(yyjson_get_str(pk), json_scalar_to_fne_str(pv));
            }
            continue;
        }
        if (yyjson_is_obj(v) || yyjson_is_arr(v) || yyjson_is_null(v)) continue;
        std::string fne_key(key);
        if (key == "title") fne_key = "标题";
        else if (key == "text") fne_key = "内容";
        else if (key == "tag") fne_key = "标记";
        else if (key == "visible") fne_key = "可视";
        else if (key == "disabled") fne_key = "禁止";
        else if (key == "checked") fne_key = "选中";
        out.emplace_back(std::move(fne_key), json_scalar_to_fne_str(v));
    }
}

} // namespace

namespace ez_io_detail {

uint32_t resolve_dsl_type_for_project(const eobjparse::Project& proj,
                                      const SdkMetadataIndex& sdk,
                                      std::string_view type_name) {
    const std::string_view cleaned = trim_sv(type_name);
    if (cleaned.empty()) return 0u;
    const auto target_os = project_target_os(proj);
    if (const size_t sep = cleaned.find("::"); sep != std::string_view::npos) {
        const std::string_view lib_hint = trim_sv(cleaned.substr(0, sep));
        const std::string_view bare = trim_sv(cleaned.substr(sep + 2u));
        if (to_lower_ascii(lib_hint) == "win32" && bare == "窗口") {
            if (const uint32_t root_dt = window_root_type(proj); root_dt != 0u) {
                return root_dt;
            }
        }
        const std::string bare_low = to_lower_ascii(bare);
        for (const auto& t : sdk.types()) {
            if (t.hidden || t.ui_unavailable) continue;
            if (!sdk.matches_library(t.library_slot, lib_hint)) continue;
            if (t.name == bare || (!t.english.empty() && to_lower_ascii(t.english) == bare_low)) {
                if (sdk.type_available(t, target_os)) {
                    return remap_sdk_type_to_project_slot(proj, sdk, t);
                }
            }
        }
        const uint32_t dt = resolve_type_name(proj, sdk, bare);
        if (const SdkTypeMeta* tm = sdk.find_type_by_id(dt)) {
            return remap_sdk_type_to_project_slot(proj, sdk, *tm);
        }
        return dt;
    }
    if (cleaned == "窗口") {
        if (const uint32_t root_dt = window_root_type(proj); root_dt != 0u) {
            return root_dt;
        }
    }
    const uint32_t dt = resolve_type_name(proj, sdk, cleaned);
    if (const SdkTypeMeta* tm = sdk.find_type_by_id(dt)) {
        return remap_sdk_type_to_project_slot(proj, sdk, *tm);
    }
    return dt;
}

// Reconstructs a Win32 form unit tree as a yyjson mutable object for `easy_lang::json_to_eui`.
yyjson_mut_val* build_win32_unit_json(
    yyjson_mut_doc* doc,
    const eobjparse::sections::Form& form,
    size_t unit_idx,
    const std::unordered_map<uint32_t, std::vector<size_t>>& children_by_parent,
    const SdkMetadataIndex& sdk,
    const fs::path& root_dir,
    const std::string& forms_prefix,
    const std::string& form_stem,
    std::unordered_set<std::string>& used_paths,
    std::vector<std::string>& used_ext_libs,
    const std::unordered_map<uint32_t, int32_t>& tab_page_of_unit,
    bool is_root,
    std::string& out_err) {
    const auto& u = form.units[unit_idx];
    yyjson_mut_val* obj = yyjson_mut_obj(doc);
    if (!is_root) {
        const std::string tname = resolve_win32_unit_dsl_type_name(sdk, u.dataType, &used_ext_libs);
        yyjson_mut_obj_add_strcpy(doc, obj, "type", tname.c_str());
        if (!u.name.empty()) {
            yyjson_mut_obj_add_strcpy(doc, obj, "name", u.name.c_str());
        }
    }

    yyjson_mut_val* rect = yyjson_mut_arr(doc);
    yyjson_mut_arr_add_sint(doc, rect, u.left);
    yyjson_mut_arr_add_sint(doc, rect, u.top);
    yyjson_mut_arr_add_sint(doc, rect, u.width);
    yyjson_mut_arr_add_sint(doc, rect, u.height);
    yyjson_mut_obj_add_val(doc, obj, "rect", rect);

    if (!u.tag.empty()) {
        yyjson_mut_obj_add_strcpy(doc, obj, "tag", u.tag.c_str());
    }
    const bool visible = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Visible);
    const bool disabled = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Disabled);
    const bool tab_stop = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::TabStop);
    if (!visible) yyjson_mut_obj_add_bool(doc, obj, "visible", false);
    if (disabled) yyjson_mut_obj_add_bool(doc, obj, "disabled", true);
    if (tab_stop) yyjson_mut_obj_add_bool(doc, obj, "tabStop", true);
    if (u.tabIndex >= 0) yyjson_mut_obj_add_sint(doc, obj, "tabIndex", u.tabIndex);
    // 选择夹子夹索引：必须随 JSON 一起写出，否则 .ui.ez 往返会丢掉「子夹: N」，
    // 重新打开后所有子组件都归到第 1 页。
    if (!is_root) {
        if (auto tp = tab_page_of_unit.find(u.id); tp != tab_page_of_unit.end()) {
            yyjson_mut_obj_add_sint(doc, obj, "tabPage", tp->second);
        }
    }
    if (!u.remark.empty()) yyjson_mut_obj_add_strcpy(doc, obj, "remark", u.remark.c_str());

    if (!u.properties.empty()) {
        const std::string unit_stem = sanitize_filename_stem(
            u.name, is_root ? "window" : ("unit_" + std::to_string(unit_idx)));
        const std::string rel_blob = alloc_unique_rel_path(
            used_paths, forms_prefix, form_stem + "." + unit_stem, ".bin");
        if (!write_bytes_atomic_ez(root_dir / utf8_to_fs_path(rel_blob),
                                   u.properties.data(), u.properties.size(), out_err)) {
            return nullptr;
        }
        const std::string ref = "@file:" + rel_blob;
        yyjson_mut_obj_add_strcpy(doc, obj, "legacyBlob", ref.c_str());
    }

    auto it = children_by_parent.find(u.id);
    if (it != children_by_parent.end() && !it->second.empty()) {
        yyjson_mut_val* ch_arr = yyjson_mut_arr(doc);
        for (size_t child_idx : it->second) {
            yyjson_mut_val* ch_obj = build_win32_unit_json(
                doc, form, child_idx, children_by_parent, sdk, root_dir, forms_prefix, form_stem, used_paths, used_ext_libs, tab_page_of_unit, false, out_err);
            if (!ch_obj) return nullptr;
            yyjson_mut_arr_append(ch_arr, ch_obj);
        }
        yyjson_mut_obj_add_val(doc, obj, "children", ch_arr);
    }
    return obj;
}

yyjson_mut_val* build_win32_menus_json(yyjson_mut_doc* doc,
                                       const std::vector<eobjparse::sections::FormMenu>& menus) {
    yyjson_mut_val* root_arr = yyjson_mut_arr(doc);
    struct StackEntry {
        int32_t level = 0;
        yyjson_mut_val* node = nullptr;
        yyjson_mut_val* children = nullptr;
    };
    std::vector<StackEntry> stack;

    for (const auto& m : menus) {
        yyjson_mut_val* node = yyjson_mut_obj(doc);
        if (!m.name.empty()) yyjson_mut_obj_add_strcpy(doc, node, "name", m.name.c_str());
        yyjson_mut_obj_add_strcpy(doc, node, "caption", m.caption.c_str());
        if (m.hotKey != 0u) yyjson_mut_obj_add_uint(doc, node, "hotKey", m.hotKey);
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Checked)) {
            yyjson_mut_obj_add_bool(doc, node, "checked", true);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Disabled)) {
            yyjson_mut_obj_add_bool(doc, node, "enabled", false);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Hidden)) {
            yyjson_mut_obj_add_bool(doc, node, "visible", false);
        }
        if (!m.remark.empty()) yyjson_mut_obj_add_strcpy(doc, node, "remark", m.remark.c_str());

        while (!stack.empty() && stack.back().level >= m.level) {
            stack.pop_back();
        }
        if (stack.empty()) {
            yyjson_mut_arr_append(root_arr, node);
        } else {
            if (!stack.back().children) {
                stack.back().children = yyjson_mut_arr(doc);
                yyjson_mut_obj_add_val(doc, stack.back().node, "children", stack.back().children);
            }
            yyjson_mut_arr_append(stack.back().children, node);
        }
        stack.push_back(StackEntry{m.level, node, nullptr});
    }
    return root_arr;
}

} // namespace ez_io_detail

bool format_win32_form_to_ui_dsl(
    const eobjparse::sections::Form& form,
    const SdkMetadataIndex& sdk,
    std::string& out_dsl,
    std::string& out_err,
    const std::vector<Win32UnitPropList>* live_fne_props) {
    out_dsl.clear();
    out_err.clear();

    std::unordered_map<uint32_t, std::vector<size_t>> children_by_parent;
    std::unordered_map<uint32_t, int32_t> child_tab_page;
    if (!form.units.empty()) {
        const uint32_t root_id = form.units.front().id;
        std::unordered_map<uint32_t, size_t> id_to_idx;
        id_to_idx.reserve(form.units.size());
        for (size_t ui = 0; ui < form.units.size(); ++ui) {
            id_to_idx[form.units[ui].id] = ui;
        }
        std::vector<bool> attached(form.units.size(), false);
        attached[0] = true;
        for (size_t ui = 0; ui < form.units.size(); ++ui) {
            const auto& u = form.units[ui];
            if (u.childIds.empty()) continue;
            const bool has_tab_seps =
                std::find(u.childIds.begin(), u.childIds.end(), 0u) != u.childIds.end();
            int32_t tab_page = 0;
            for (uint32_t cid : u.childIds) {
                if (cid == 0u) {
                    ++tab_page;
                    continue;
                }
                auto it = id_to_idx.find(cid);
                if (it == id_to_idx.end() || it->second == 0 || it->second == ui || attached[it->second]) {
                    continue;
                }
                attached[it->second] = true;
                children_by_parent[u.id].push_back(it->second);
                if (has_tab_seps) {
                    child_tab_page[cid] = tab_page;
                }
            }
        }
        for (size_t ui = 1; ui < form.units.size(); ++ui) {
            if (attached[ui]) continue;
            uint32_t pid = form.units[ui].parent;
            if (pid == 0u || !id_to_idx.count(pid)) pid = root_id;
            attached[ui] = true;
            children_by_parent[pid].push_back(ui);
        }
    }

    auto indent_str = [](int depth) {
        return std::string(static_cast<size_t>(depth) * 4u, ' ');
    };

    std::vector<std::string> used_ext_libs;
    std::string body_dsl;
    if (form.units.empty()) {
        out_dsl = "@后端: win32\n\n窗口 " + (form.name.empty() ? std::string("_启动窗口") : form.name) + " {\n}\n";
        return true;
    }

    auto emit_unit = [&](auto&& self, size_t ui, int depth, bool is_root) -> void {
        const auto& u = form.units[ui];
        const std::string ind = indent_str(depth);
        const std::string body_ind = indent_str(depth + 1);
        if (is_root) {
            body_dsl += ind + "窗口 " + (form.name.empty() ? u.name : form.name) + " {\n";
        } else {
            const std::string tname = resolve_win32_unit_dsl_type_name(sdk, u.dataType, &used_ext_libs);
            body_dsl += ind + tname + (u.name.empty() ? std::string{} : (" " + u.name)) + " {\n";
        }

        // 与属性面板/支持库一致的属性名：左边 / 顶边 / 宽度 / 高度
        body_dsl += body_ind + "左边: " + std::to_string(u.left) +
                    ", 顶边: " + std::to_string(u.top) +
                    ", 宽度: " + std::to_string(u.width) +
                    ", 高度: " + std::to_string(u.height) + "\n";

        if (live_fne_props && ui < live_fne_props->size()) {
            for (const auto& [pk, pv] : (*live_fne_props)[ui]) {
                if (pk.empty()) continue;
                if (pv == "真" || pv == "假") {
                    body_dsl += body_ind + pk + ": " + pv + "\n";
                } else {
                    body_dsl += body_ind + pk + ": " + escape_dsl_str(pv) + "\n";
                }
            }
        }

        const bool visible  = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Visible);
        const bool disabled = edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Disabled);
        if (!visible) body_dsl += body_ind + "可视: 假\n";
        if (disabled) body_dsl += body_ind + "禁止: 真\n";
        if (!u.tag.empty()) body_dsl += body_ind + "标记: " + escape_dsl_str(u.tag) + "\n";
        if (!is_root) {
            if (auto tpit = child_tab_page.find(u.id); tpit != child_tab_page.end()) {
                body_dsl += body_ind + "子夹: " + std::to_string(tpit->second) + "\n";
            }
        }
        if (!is_root && u.tabIndex >= 0) body_dsl += body_ind + "停留顺序: " + std::to_string(u.tabIndex) + "\n";
        const std::string& rmk = is_root ? (form.remark.empty() ? u.remark : form.remark) : u.remark;
        if (!rmk.empty()) body_dsl += body_ind + "备注: " + escape_dsl_str(rmk) + "\n";

        if (auto it = children_by_parent.find(u.id); it != children_by_parent.end() && !it->second.empty()) {
            body_dsl += "\n";
            for (size_t ci : it->second) {
                self(self, ci, depth + 1, false);
            }
        }
        body_dsl += ind + "}\n";
    };

    emit_unit(emit_unit, 0, 0, true);
    out_dsl = "@后端: win32\n";
    if (!used_ext_libs.empty()) {
        out_dsl += "@使用 ";
        for (size_t i = 0; i < used_ext_libs.size(); ++i) {
            if (i > 0) out_dsl += ", ";
            out_dsl += used_ext_libs[i];
        }
        out_dsl += "\n";
    }
    out_dsl += "\n" + body_dsl;
    return true;
}

bool apply_win32_form_ui_dsl(
    IdeProjectDoc& doc,
    size_t form_index,
    std::string_view dsl_utf8,
    const SdkMetadataIndex& sdk,
    std::string& out_err,
    std::vector<std::pair<std::string, Win32UnitPropList>>* out_fne_props) {
    out_err.clear();
    if (out_fne_props) out_fne_props->clear();
    if (!doc.loaded || form_index >= doc.raw.resource.forms.size()) {
        out_err = "当前没有可编辑的 Win32 窗口";
        return false;
    }

    easy_lang::UiConvertOptions uopts;
    uopts.default_backend = "win32";
    const auto conv = easy_lang::eui_to_json(dsl_utf8, uopts);
    if (!conv.ok) {
        out_err = (conv.error_line > 0 ? ("第 " + std::to_string(conv.error_line) + " 行: ") : std::string{}) + conv.error;
        return false;
    }

    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> jdoc(
        yyjson_read(conv.output.data(), conv.output.size(), kJsoncFlags), yyjson_doc_free);
    if (!jdoc) {
        out_err = "界面 DSL 转换后的 JSON 无法解析";
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(jdoc.get());
    yyjson_val* win_obj = yyjson_obj_get(root, "window");
    if (!yyjson_is_obj(win_obj)) {
        out_err = "界面 DSL 缺少 窗口 节点";
        return false;
    }

    auto& form = doc.raw.resource.forms[form_index];
    if (form.units.empty()) {
        out_err = "当前窗体没有根窗口单元";
        return false;
    }

    // 记录旧控件，按名称匹配以无损保留原来的 Win32 属性二进制块（字体/标题/颜色等）及选择夹分页结构
    std::unordered_map<std::string, eobjparse::sections::FormUnit> old_by_name;
    std::unordered_map<uint32_t, std::unordered_map<uint32_t, int32_t>> old_tab_pages_by_parent;
    std::unordered_map<uint32_t, int32_t> old_tab_page_count;
    uint32_t max_uid = 0x16010001u;
    for (size_t i = 0; i < form.units.size(); ++i) {
        max_uid = std::max(max_uid, form.units[i].id);
        if (i > 0 && !form.units[i].name.empty()) {
            old_by_name[form.units[i].name] = form.units[i];
        }
        const auto& cids = form.units[i].childIds;
        if (std::find(cids.begin(), cids.end(), 0u) != cids.end()) {
            int32_t page = 0;
            auto& pmap = old_tab_pages_by_parent[form.units[i].id];
            for (uint32_t cid : cids) {
                if (cid == 0u) {
                    ++page;
                } else {
                    pmap[cid] = page;
                }
            }
            old_tab_page_count[form.units[i].id] = page + 1;
        }
    }

    auto apply_common = [](eobjparse::sections::FormUnit& u, yyjson_val* obj) {
        if (yyjson_val* r = yyjson_obj_get(obj, "rect"); yyjson_is_arr(r) && yyjson_arr_size(r) >= 4) {
            u.left   = static_cast<int32_t>(yyjson_get_sint(yyjson_arr_get(r, 0)));
            u.top    = static_cast<int32_t>(yyjson_get_sint(yyjson_arr_get(r, 1)));
            u.width  = std::max<int32_t>(4, static_cast<int32_t>(yyjson_get_sint(yyjson_arr_get(r, 2))));
            u.height = std::max<int32_t>(4, static_cast<int32_t>(yyjson_get_sint(yyjson_arr_get(r, 3))));
        }
        if (yyjson_val* v = yyjson_obj_get(obj, "left"); yyjson_is_int(v)) u.left = static_cast<int32_t>(yyjson_get_sint(v));
        if (yyjson_val* v = yyjson_obj_get(obj, "top"); yyjson_is_int(v)) u.top = static_cast<int32_t>(yyjson_get_sint(v));
        if (yyjson_val* v = yyjson_obj_get(obj, "width"); yyjson_is_int(v)) u.width = std::max<int32_t>(4, static_cast<int32_t>(yyjson_get_sint(v)));
        if (yyjson_val* v = yyjson_obj_get(obj, "height"); yyjson_is_int(v)) u.height = std::max<int32_t>(4, static_cast<int32_t>(yyjson_get_sint(v)));
        if (yyjson_val* v = yyjson_obj_get(obj, "tag"); yyjson_is_str(v)) u.tag = yyjson_get_str(v);
        if (yyjson_val* v = yyjson_obj_get(obj, "remark"); yyjson_is_str(v)) u.remark = yyjson_get_str(v);
        if (yyjson_val* v = yyjson_obj_get(obj, "tabIndex"); yyjson_is_int(v)) {
            u.tabIndex = static_cast<int32_t>(yyjson_get_sint(v));
        }
        auto set_flag = [&](edk::form::UnitFlag f, bool on) {
            const uint32_t bit = static_cast<uint32_t>(f);
            if (on) u.flags |= bit;
            else u.flags &= ~bit;
        };
        const bool vis = yyjson_obj_get(obj, "visible") ? yyjson_get_bool(yyjson_obj_get(obj, "visible")) : true;
        const bool dis = yyjson_obj_get(obj, "disabled") ? yyjson_get_bool(yyjson_obj_get(obj, "disabled")) : false;
        const bool tab = yyjson_obj_get(obj, "tabStop") ? yyjson_get_bool(yyjson_obj_get(obj, "tabStop")) : false;
        set_flag(edk::form::UnitFlag::Visible, vis);
        set_flag(edk::form::UnitFlag::Disabled, dis);
        set_flag(edk::form::UnitFlag::TabStop, tab);
    };

    std::vector<eobjparse::sections::FormUnit> new_units;
    eobjparse::sections::FormUnit root_u = form.units.front();
    if (const uint32_t live_root_dt = window_root_type(doc.raw); live_root_dt != 0u) {
        root_u.dataType = live_root_dt;
    }
    apply_common(root_u, win_obj);
    root_u.width  = std::max<int32_t>(120, root_u.width);
    root_u.height = std::max<int32_t>(80, root_u.height);
    if (yyjson_val* nm = yyjson_obj_get(root, "name"); yyjson_is_str(nm)) {
        const std::string new_name = yyjson_get_str(nm);
        if (!new_name.empty()) {
            form.name = new_name;
            root_u.name = new_name;
        }
    }
    if (out_fne_props) {
        Win32UnitPropList rp;
        collect_fne_props_from_json(win_obj, rp);
        if (!rp.empty()) out_fne_props->emplace_back(root_u.name, std::move(rp));
    }
    const uint32_t root_id = root_u.id;
    new_units.push_back(std::move(root_u));

    std::unordered_set<std::string> used_names;
    std::unordered_map<uint32_t, int32_t> explicit_tab_page;
    auto walk_children = [&](auto&& self, yyjson_val* arr, uint32_t parent_id) -> bool {
        if (!yyjson_is_arr(arr)) return true;
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(arr, idx, max, item) {
            if (!yyjson_is_obj(item)) continue;
            const char* nm_c = yyjson_is_str(yyjson_obj_get(item, "name")) ? yyjson_get_str(yyjson_obj_get(item, "name")) : "";
            const char* ty_c = yyjson_is_str(yyjson_obj_get(item, "type")) ? yyjson_get_str(yyjson_obj_get(item, "type")) : "";
            const std::string uname = nm_c ? nm_c : "";
            const std::string utype = ty_c ? ty_c : "";
            if (uname.empty()) {
                out_err = "存在没有名称的组件节点";
                return false;
            }
            if (!used_names.insert(uname).second) {
                out_err = "组件名称重复：" + uname;
                return false;
            }

            eobjparse::sections::FormUnit u{};
            const bool is_placeholder_type = utype.empty() || utype.starts_with("组件_");
            if (auto it = old_by_name.find(uname); it != old_by_name.end()) {
                u = it->second;
                if (!is_placeholder_type) {
                    const uint32_t resolved_dt = resolve_dsl_type_for_project(doc.raw, sdk, utype);
                    if (resolved_dt == 0u) {
                        out_err = "找不到组件类型「" + utype + "」（组件 " + uname + "），请确认工程已引用对应支持库";
                        return false;
                    }
                    u.dataType = resolved_dt;
                }
            } else {
                uint32_t dt = 0u;
                if (!is_placeholder_type) {
                    dt = resolve_dsl_type_for_project(doc.raw, sdk, utype);
                }
                if (dt == 0u && is_placeholder_type) {
                    if (yyjson_val* dtv = yyjson_obj_get(item, "dataType"); yyjson_is_uint(dtv)) {
                        const uint32_t cand = static_cast<uint32_t>(yyjson_get_uint(dtv));
                        const uint32_t slot_1b = cand >> 16u;
                        if (slot_1b >= 1u && static_cast<size_t>(slot_1b) <= doc.raw.program.libraries.size()) {
                            dt = cand;
                        }
                    }
                }
                if (dt == 0u) {
                    out_err = "找不到组件类型「" + utype + "」（组件 " + uname + "），请确认工程已引用对应支持库";
                    return false;
                }
                u.id = ++max_uid;
                u.name = uname;
                u.dataType = dt;
                u.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
                u.cursorData.resize(4u);
            }
            u.parent = parent_id;
            u.childIds.clear();
            apply_common(u, item);
            if (yyjson_val* tpv = yyjson_obj_get(item, "tabPage"); tpv && yyjson_is_num(tpv)) {
                explicit_tab_page[u.id] = std::max<int32_t>(0, static_cast<int32_t>(yyjson_get_num(tpv)));
            }
            if (out_fne_props) {
                Win32UnitPropList up;
                collect_fne_props_from_json(item, up);
                if (!up.empty()) out_fne_props->emplace_back(u.name, std::move(up));
            }
            const uint32_t my_id = u.id;
            new_units.push_back(std::move(u));

            if (yyjson_val* ch = yyjson_obj_get(item, "children"); yyjson_is_arr(ch)) {
                if (!self(self, ch, my_id)) return false;
            }
        }
        return true;
    };

    if (!walk_children(walk_children, yyjson_obj_get(win_obj, "children"), root_id)) {
        return false;
    }

    // 重建每个父节点的 childIds 列表（保留/重建选择夹 0 分页分隔符）
    std::unordered_map<uint32_t, size_t> idx_by_id;
    std::vector<std::vector<uint32_t>> flat_kids(new_units.size());
    for (size_t i = 0; i < new_units.size(); ++i) {
        new_units[i].childIds.clear();
        idx_by_id[new_units[i].id] = i;
    }
    for (size_t i = 1; i < new_units.size(); ++i) {
        auto pit = idx_by_id.find(new_units[i].parent);
        if (pit != idx_by_id.end()) {
            flat_kids[pit->second].push_back(new_units[i].id);
        }
    }
    for (size_t i = 0; i < new_units.size(); ++i) {
        const uint32_t pid = new_units[i].id;
        const auto& kids = flat_kids[i];
        bool has_explicit = false;
        for (uint32_t cid : kids) {
            if (explicit_tab_page.count(cid) > 0) {
                has_explicit = true;
                break;
            }
        }
        int32_t old_pages = 0;
        if (auto oit = old_tab_page_count.find(pid); oit != old_tab_page_count.end()) {
            old_pages = oit->second;
        }
        if (has_explicit || old_pages >= 2) {
            const auto* old_map = old_tab_pages_by_parent.count(pid) ? &old_tab_pages_by_parent[pid] : nullptr;
            std::vector<std::pair<uint32_t, int32_t>> paged;
            paged.reserve(kids.size());
            int32_t total_pages = std::max<int32_t>(1, old_pages);
            for (uint32_t cid : kids) {
                int32_t p = 0;
                if (auto eit = explicit_tab_page.find(cid); eit != explicit_tab_page.end()) {
                    p = eit->second;
                } else if (old_map) {
                    if (auto mit = old_map->find(cid); mit != old_map->end()) p = mit->second;
                }
                if (p + 1 > total_pages) total_pages = p + 1;
                paged.emplace_back(cid, p);
            }
            for (int32_t p = 0; p < total_pages; ++p) {
                if (p > 0) new_units[i].childIds.push_back(0u);
                for (const auto& [cid, cp] : paged) {
                    if (cp == p) new_units[i].childIds.push_back(cid);
                }
            }
        } else {
            for (uint32_t cid : kids) {
                new_units[i].childIds.push_back(cid);
            }
        }
    }

    form.units = std::move(new_units);
    form.itemOrder.clear();
    for (size_t i = 0; i < form.units.size(); ++i) {
        form.itemOrder.push_back(eobjparse::sections::FormItemRef{false, i});
    }
    for (size_t i = 0; i < form.menus.size(); ++i) {
        form.itemOrder.push_back(eobjparse::sections::FormItemRef{true, i});
    }
    doc.dirty = true;
    return true;
}

} // namespace easycore_ide::core
