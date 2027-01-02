#include "ez_compiler_internal.hpp"

#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "edk/form_layout.hpp"
#include "eobjparse/archive/loader.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/universal_controls.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_set>

namespace easy_lang::ez_detail {

namespace {

void flatten_win32_menus_from_json(yyjson_val* arr,
                                   int32_t level,
                                   uint32_t menu_dt,
                                   std::vector<eobjparse::sections::FormMenu>& out,
                                   const std::function<uint32_t(uint32_t)>& alloc_id) {
    if (!arr || !yyjson_is_arr(arr)) return;
    size_t idx = 0, max = 0;
    yyjson_val* item = nullptr;
    yyjson_arr_foreach(arr, idx, max, item) {
        if (!yyjson_is_obj(item)) continue;
        eobjparse::sections::FormMenu m;
        m.id = alloc_id(edk::ids::kKindFormMenu);
        m.dataType = menu_dt ? menu_dt : edk::ids::kFormMenuDataType;
        m.name = get_json_str(item, "name");
        m.caption = get_json_str(item, "caption");
        m.remark = get_json_str(item, "remark");
        m.hotKey = static_cast<uint32_t>(std::max<int32_t>(0, get_json_i32(item, "hotKey", 0)));
        m.level = level;
        if (get_json_bool(item, "checked", false)) {
            m.flags |= static_cast<uint32_t>(edk::form::MenuFlag::Checked);
        }
        bool disabled = get_json_bool(item, "disabled", false);
        if (yyjson_val* ev = yyjson_obj_get(item, "enabled"); ev && yyjson_is_bool(ev)) {
            disabled = !yyjson_get_bool(ev);
        }
        if (disabled) {
            m.flags |= static_cast<uint32_t>(edk::form::MenuFlag::Disabled);
        }
        if (!get_json_bool(item, "visible", true)) {
            m.flags |= static_cast<uint32_t>(edk::form::MenuFlag::Hidden);
        }
        m.complete = true;
        out.push_back(std::move(m));
        if (yyjson_val* children = yyjson_obj_get(item, "children")) {
            flatten_win32_menus_from_json(children, level + 1, menu_dt, out, alloc_id);
        }
    }
}

void collect_algui_units_from_json(yyjson_val* arr,
                                   size_t parent_idx,
                                   std::vector<eobjparse::sections::FormUnit>& units,
                                   std::unordered_set<std::string>& seen_names,
                                   const std::function<uint32_t(uint32_t)>& alloc_id,
                                   const std::function<uint32_t(std::string_view)>& resolve_ext_type,
                                   unsigned depth = 0) {
    if (!arr || !yyjson_is_arr(arr) || depth > 64 || parent_idx >= units.size()) return;
    size_t idx = 0, max = 0;
    yyjson_val* node = nullptr;
    yyjson_arr_foreach(arr, idx, max, node) {
        if (!yyjson_is_obj(node)) continue;
        std::string name = get_json_str(node, "name");
        if (name.empty()) name = get_json_str(node, "id");
        size_t next_parent_idx = parent_idx;
        if (!name.empty() && seen_names.insert(name).second) {
            eobjparse::sections::FormUnit u;
            u.id = alloc_id(edk::ids::kKindFormUnit);
            u.name = std::move(name);
            u.parent = units[parent_idx].id;
            u.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
            if (yyjson_val* rect = yyjson_obj_get(node, "rect");
                rect && yyjson_is_arr(rect) && yyjson_arr_size(rect) == 4) {
                auto arr_i32 = [&](size_t ri) -> int32_t {
                    yyjson_val* v = yyjson_arr_get(rect, ri);
                    return (v && yyjson_is_num(v)) ? static_cast<int32_t>(yyjson_get_num(v)) : 0;
                };
                u.left = arr_i32(0);
                u.top = arr_i32(1);
                u.width = arr_i32(2);
                u.height = arr_i32(3);
            }
            if (resolve_ext_type) {
                const std::string tag = get_json_str(node, "type");
                if (!tag.empty()) {
                    const std::string_view canon = eobjparse::universal::canonical_tag(tag);
                    u.dataType = resolve_ext_type(canon);
                    if (u.dataType == 0u && canon != tag) {
                        u.dataType = resolve_ext_type(tag);
                    }
                }
            }
            u.cursorData.resize(4u);
            u.complete = true;
            const uint32_t uid = u.id;
            next_parent_idx = units.size();
            units.push_back(std::move(u));
            units[parent_idx].childIds.push_back(uid);
        }
        if (yyjson_val* children = yyjson_obj_get(node, "children")) {
            collect_algui_units_from_json(children, next_parent_idx, units, seen_names, alloc_id, resolve_ext_type, depth + 1);
        }
        if (yyjson_val* pages = yyjson_obj_get(node, "pages")) {
            collect_algui_units_from_json(pages, next_parent_idx, units, seen_names, alloc_id, resolve_ext_type, depth + 1);
        }
    }
}

void populate_win32_unit_from_json(yyjson_val* node,
                                   bool is_root,
                                   uint32_t parent_id,
                                   const std::string& form_name,
                                   uint32_t win32_root_dt,
                                   size_t project_lib_count,
                                   bool lenient_unknown_types,
                                   const std::filesystem::path& root_dir,
                                   std::vector<eobjparse::sections::FormUnit>& units,
                                   const std::function<uint32_t(uint32_t)>& alloc_id,
                                   const std::function<uint32_t(std::string_view)>& resolve_ext_type,
                                   const std::string& ui_rel,
                                   bool strict_win32_blobs,
                                   std::vector<EzDiagnostic>& diags,
                                   bool& ok,
                                   unsigned depth = 0) {
    if (!node || !yyjson_is_obj(node) || depth > 64) return;
    const size_t my_idx = units.size();
    eobjparse::sections::FormUnit u;
    u.id = alloc_id(is_root ? edk::ids::kKindUnit : edk::ids::kKindFormUnit);
    u.name = get_json_str(node, "name");
    if (u.name.empty()) {
        u.name = is_root ? form_name : ("组件" + std::to_string(my_idx));
    }
    u.remark = get_json_str(node, "remark");
    u.tag = get_json_str(node, "tag");
    u.parent = parent_id;
    u.tabIndex = get_json_i32(node, "tabIndex", is_root ? -1 : 0);
    if (yyjson_val* rect = yyjson_obj_get(node, "rect"); rect && yyjson_is_arr(rect) && yyjson_arr_size(rect) == 4) {
        auto arr_i32 = [&](size_t ri, int32_t def) -> int32_t {
            yyjson_val* v = yyjson_arr_get(rect, ri);
            if (!v || !yyjson_is_num(v)) return def;
            return static_cast<int32_t>(yyjson_get_num(v));
        };
        u.left = arr_i32(0, 0);
        u.top = arr_i32(1, 0);
        u.width = arr_i32(2, is_root ? 380 : 80);
        u.height = arr_i32(3, is_root ? 250 : 32);
    } else {
        u.left = get_json_i32(node, "left", is_root ? 50 : 0);
        u.top = get_json_i32(node, "top", is_root ? 50 : 0);
        u.width = get_json_i32(node, "width", is_root ? 380 : 80);
        u.height = get_json_i32(node, "height", is_root ? 250 : 32);
    }
    if (get_json_bool(node, "visible", true)) {
        u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::Visible);
    }
    bool disabled = get_json_bool(node, "disabled", false);
    if (yyjson_val* ev = yyjson_obj_get(node, "enabled"); ev && yyjson_is_bool(ev)) {
        disabled = !yyjson_get_bool(ev);
    }
    if (disabled) {
        u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::Disabled);
    }
    if (get_json_bool(node, "tabStop", false)) {
        u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::TabStop);
    }
    // Load optional @file: external binary blob into FormUnit::properties
    std::string blob_ref = get_json_str(node, "legacyBlob");
    if (blob_ref.empty()) blob_ref = get_json_str(node, "opaqueBlob");
    if (blob_ref.starts_with("@file:")) {
        const std::string rel_blob = normalize_posix_path(blob_ref.substr(6));
        if (!is_safe_project_rel_path(rel_blob)) {
            if (strict_win32_blobs) ok = false;
            diags.push_back(EzDiagnostic{
                SourceLocation{ui_rel, 1, 1},
                strict_win32_blobs ? "E2203" : "W2001",
                "不安全的窗体二进制属性路径: " + rel_blob,
                strict_win32_blobs,
            });
        } else {
            std::string berr;
            if (!read_binary_file(root_dir / utf8_to_fs_path(rel_blob), u.properties, &berr)) {
                if (strict_win32_blobs) ok = false;
                diags.push_back(EzDiagnostic{
                    SourceLocation{ui_rel, 1, 1},
                    strict_win32_blobs ? "E2203" : "W2001",
                    berr,
                    strict_win32_blobs,
                });
            }
        }
    }
    const std::string type_name = get_json_str(node, "type");
    const bool is_placeholder_type = type_name.empty() || type_name.starts_with("组件_");
    // 纯文本类型优先：按当前工程实际支持库槽位动态解析，彻底避免旧 dataType 固定槽位号随支持库增删漂移。
    if (is_root) {
        u.dataType = win32_root_dt;
    } else if (!is_placeholder_type && resolve_ext_type) {
        u.dataType = resolve_ext_type(type_name);
    }
    if (u.dataType == 0u && is_placeholder_type) {
        uint32_t legacy_dt = 0u;
        if (yyjson_val* dt_v = yyjson_obj_get(node, "dataType")) {
            if (yyjson_is_uint(dt_v)) {
                legacy_dt = static_cast<uint32_t>(yyjson_get_uint(dt_v));
            } else if (yyjson_is_sint(dt_v) && yyjson_get_sint(dt_v) > 0) {
                legacy_dt = static_cast<uint32_t>(yyjson_get_sint(dt_v));
            }
        }
        const uint32_t slot_1b = legacy_dt >> 16u;
        if (legacy_dt != 0u && slot_1b >= 1u && static_cast<size_t>(slot_1b) <= project_lib_count) {
            u.dataType = legacy_dt;
        }
    }
    if (u.dataType == 0u) {
        if (!lenient_unknown_types) ok = false;
        diags.push_back(EzDiagnostic{
            SourceLocation{ui_rel, 1, 1},
            "E2205",
            "找不到组件类型「" + (type_name.empty() ? std::string("窗口") : type_name) +
                "」（组件 " + u.name + "），请确认工程已引用对应支持库",
            !lenient_unknown_types,
        });
    }
    if (u.cursorData.empty()) {
        u.cursorData.resize(4u);
    }
    u.complete = true;
    const uint32_t my_id = u.id;
    units.push_back(std::move(u));

    if (yyjson_val* children = yyjson_obj_get(node, "children"); children && yyjson_is_arr(children)) {
        struct ChildEntry {
            uint32_t id = 0;
            int32_t tab_page = 0;
        };
        std::vector<ChildEntry> child_entries;
        bool has_tab_pages = false;
        int32_t max_tab_page = 0;
        size_t i = 0, max = 0;
        yyjson_val* child = nullptr;
        yyjson_arr_foreach(children, i, max, child) {
            const size_t child_idx = units.size();
            populate_win32_unit_from_json(
                child, false, my_id, form_name, win32_root_dt, project_lib_count, lenient_unknown_types,
                root_dir, units, alloc_id, resolve_ext_type, ui_rel, strict_win32_blobs, diags, ok, depth + 1);
            if (child_idx < units.size()) {
                int32_t tp = 0;
                if (yyjson_val* tpv = yyjson_obj_get(child, "tabPage"); tpv && yyjson_is_num(tpv)) {
                    tp = std::max<int32_t>(0, static_cast<int32_t>(yyjson_get_num(tpv)));
                    has_tab_pages = true;
                    if (tp > max_tab_page) max_tab_page = tp;
                }
                child_entries.push_back(ChildEntry{units[child_idx].id, tp});
            }
        }
        if (has_tab_pages) {
            for (int32_t p = 0; p <= max_tab_page; ++p) {
                if (p > 0) units[my_idx].childIds.push_back(0u);
                for (const auto& ce : child_entries) {
                    if (ce.tab_page == p) units[my_idx].childIds.push_back(ce.id);
                }
            }
        } else {
            for (const auto& ce : child_entries) {
                units[my_idx].childIds.push_back(ce.id);
            }
        }
    }
}


} // namespace

// ----------------------------------------------------------------------------
// Stage 2: Decode *.ui.ez / *.ui.json -> Auto-Inject UI Providers -> Build Forms
// ----------------------------------------------------------------------------

void decode_and_build_ui_forms(EzLoadContext& ctx) {
    auto& out = ctx.out;
    auto& proj = out.project;
    auto& smap = out.source_map;

    std::vector<size_t> ordered_ui(ctx.ui_inputs.size());
    for (size_t i = 0; i < ctx.ui_inputs.size(); ++i) ordered_ui[i] = i;
    std::sort(ordered_ui.begin(), ordered_ui.end(), [&](size_t a, size_t b) {
        // Prefer *.ui.ez before *.ui.json if both share the same stem
        const auto pa = normalize_posix_path(ctx.ui_inputs[a].rel_path);
        const auto pb = normalize_posix_path(ctx.ui_inputs[b].rel_path);
        return pa < pb;
    });

    struct DecodedUiForm {
        std::string rel;
        std::string stem;
        std::string fname;
        std::string asm_hint;
        std::string decoded_json;
        bool is_algui = false;
        bool is_page = false;
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> jdoc{nullptr, yyjson_doc_free};
    };
    std::vector<DecodedUiForm> decoded_forms;
    std::unordered_set<std::string> seen_form_names;
    bool saw_algui_ui = false;
    bool saw_win32_ui = false;
    std::vector<std::string> ui_referenced_libs;
    std::unordered_set<std::string> ui_referenced_libs_seen;

    auto record_ui_lib = [&](std::string_view raw_stem) {
        const std::string stem = to_lower_ascii(strip_lib_stem(trim_sv(raw_stem)));
        if (stem.empty() || stem == "ert" || stem == "krnln" || stem == "win32" || stem == "algui") return;
        if (ui_referenced_libs_seen.insert(stem).second) {
            ui_referenced_libs.push_back(stem);
        }
    };
    auto collect_qualified_unit_libs = [&](auto&& self, yyjson_val* node, unsigned depth) -> void {
        if (!node || !yyjson_is_obj(node) || depth > 64u) return;
        const std::string t = get_json_str(node, "type");
        if (const size_t sep = t.find("::"); sep != std::string::npos && sep > 0u) {
            record_ui_lib(std::string_view(t).substr(0, sep));
        }
        if (yyjson_val* ch = yyjson_obj_get(node, "children"); ch && yyjson_is_arr(ch)) {
            size_t ci = 0, cm = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(ch, ci, cm, item) {
                self(self, item, depth + 1u);
            }
        }
    };

    // Mobile native projects (`AndroidApp` / `HarmonyApp`) compile declarative `@后端: mobile`
    // `*.ui.ez` pages directly via `openeasy-mobilec` and do not emit desktop Win32/AlGUI forms.
    const bool is_mobile_native = eobjparse::sections::IsMobileNativeTarget(out.manifest.target);
    for (const size_t idx : ordered_ui) {
        if (is_mobile_native) break;
        const auto& ui = ctx.ui_inputs[idx];
        const std::string rel = normalize_posix_path(ui.rel_path);
        const std::string default_name = ui.stem.empty() ? ez_file_stem(rel) : ui.stem;

        UiConvertOptions conv_opts;
        conv_opts.pretty = false;
        conv_opts.default_backend =
            (out.manifest.target == eobjparse::sections::CompileTarget::UniversalApp) ? "algui" : "win32";
        const UiConvertResult conv =
            (ui.kind == EzFileKind::UiDsl) ? eui_to_json(ui.content, conv_opts)
                                           : canonicalize_ui_json(ui.content, conv_opts);
        if (!conv.ok) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{rel, conv.error_line ? conv.error_line : 1u, conv.error_col ? conv.error_col : 1u},
                "E2201",
                "UI 文件解析失败: " + conv.error,
                true,
            });
            continue;
        }

        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> jdoc(
            yyjson_read_opts(const_cast<char*>(conv.output.data()), conv.output.size(),
                             kJsoncReadFlags, nullptr, nullptr),
            yyjson_doc_free);
        if (!jdoc) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{rel, 1, 1}, "E2202", "UI JSON 内部解析失败", true});
            continue;
        }
        yyjson_val* jroot = yyjson_doc_get_root(jdoc.get());
        const std::string fname = get_json_str(jroot, "name", default_name);
        if (!seen_form_names.insert(fname).second) {
            continue;
        }
        const std::string backend = to_lower_ascii(get_json_str(jroot, "backend", conv_opts.default_backend));
        const std::string kind = to_lower_ascii(get_json_str(jroot, "kind"));
        const std::string asm_hint = get_json_str(jroot, "assembly");
        const bool is_algui = (backend == "algui" || kind == "algui_window" || kind == "algui_page");
        const bool is_page = (kind == "algui_page");

        if (is_algui) saw_algui_ui = true;
        else saw_win32_ui = true;

        if (yyjson_val* us = yyjson_obj_get(jroot, "using"); us && yyjson_is_arr(us)) {
            size_t ui_i = 0, ui_m = 0;
            yyjson_val* uval = nullptr;
            yyjson_arr_foreach(us, ui_i, ui_m, uval) {
                if (yyjson_is_str(uval)) {
                    record_ui_lib(std::string_view(yyjson_get_str(uval), yyjson_get_len(uval)));
                }
            }
        }
        collect_qualified_unit_libs(collect_qualified_unit_libs, yyjson_obj_get(jroot, "window"), 0u);

        DecodedUiForm df;
        df.rel = rel;
        df.stem = default_name;
        df.fname = fname;
        df.asm_hint = asm_hint;
        df.decoded_json = conv.output;
        df.is_algui = is_algui;
        df.is_page = is_page;
        df.jdoc = std::move(jdoc);
        decoded_forms.push_back(std::move(df));
    }

    if (ctx.opts.auto_inject_ui_providers) {
        bool injected = false;
        if (saw_algui_ui && !ctx.has_lib_stem("algui") && !ctx.has_lib_guid(edk::abi::kAlGuiLibraryGuid)) {
            eobjparse::sections::LibraryDescriptor dep;
            dep.file = "algui";
            dep.guid = edk::abi::kAlGuiLibraryGuid;
            dep.name = "AlGUI 全平台界面支持库";
            dep.major = 1;
            dep.minor = 0;
            ctx.finalize_and_push_lib(std::move(dep));
            injected = true;
        }
        if (saw_win32_ui && !ctx.has_lib_stem("win32") && !ctx.has_lib_guid(edk::abi::kWin32LibraryGuid)) {
            eobjparse::sections::LibraryDescriptor dep;
            dep.file = "win32";
            dep.guid = edk::abi::kWin32LibraryGuid;
            dep.name = "Win32 传统窗口支持库";
            dep.major = 1;
            dep.minor = 0;
            ctx.finalize_and_push_lib(std::move(dep));
            injected = true;
        }
        for (const std::string& lib_stem : ui_referenced_libs) {
            if (!ctx.has_lib_stem(lib_stem)) {
                eobjparse::sections::LibraryDescriptor dep;
                dep.file = lib_stem;
                dep.name = lib_stem;
                ctx.finalize_and_push_lib(std::move(dep));
                injected = true;
            }
        }
        if (injected) {
            ctx.sync_lib_reqs();
        }
    }

    auto alloc_cb = [&](uint32_t prefix) { return ctx.alloc_id(prefix); };
    auto resolve_ext_cb = [&](std::string_view tname) { return ctx.resolve_ext_type(tname); };

    for (auto& df : decoded_forms) {
        yyjson_val* jroot = yyjson_doc_get_root(df.jdoc.get());

        eobjparse::sections::Form form;
        form.id = ctx.alloc_id(edk::ids::kKindForm);
        form.name = df.fname;
        proj.resource.present = true;

        if (df.is_algui) {
            yyjson_val* win_obj = yyjson_obj_get(jroot, "window");
            const bool has_win_obj = (win_obj && yyjson_is_obj(win_obj));

            eobjparse::sections::FormUnit root_unit;
            root_unit.id = ctx.alloc_id(edk::ids::kKindUnit);
            root_unit.dataType = form.id;
            root_unit.name = df.fname;
            root_unit.left = 50;
            root_unit.top = 50;
            root_unit.width = has_win_obj ? get_json_i32(win_obj, "width", 400) : 400;
            root_unit.height = has_win_obj ? get_json_i32(win_obj, "height", 280) : 280;
            root_unit.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
            root_unit.tabIndex = -1;
            root_unit.cursorData.resize(4u);
            root_unit.complete = true;
            form.units.push_back(std::move(root_unit));

            // Canonical `<win>布局` JSON (`{"version": ..., "window": ...}`)
            std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> ldoc(
                yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
            std::string layout_json = df.decoded_json;
            if (ldoc) {
                yyjson_mut_val* lroot = yyjson_mut_obj(ldoc.get());
                yyjson_mut_doc_set_root(ldoc.get(), lroot);
                const int32_t ver = std::max<int32_t>(1, get_json_i32(jroot, "version", 1));
                yyjson_mut_obj_add_sint(ldoc.get(), lroot, "version", ver);
                if (has_win_obj) {
                    yyjson_mut_obj_add_val(ldoc.get(), lroot, "window", yyjson_val_mut_copy(ldoc.get(), win_obj));
                } else {
                    yyjson_mut_val* dw = yyjson_mut_obj(ldoc.get());
                    add_str_field(ldoc.get(), dw, "title", df.fname);
                    yyjson_mut_obj_add_sint(ldoc.get(), dw, "width", 400);
                    yyjson_mut_obj_add_sint(ldoc.get(), dw, "height", 280);
                    yyjson_mut_obj_add_val(ldoc.get(), dw, "children", yyjson_mut_arr(ldoc.get()));
                    yyjson_mut_obj_add_val(ldoc.get(), lroot, "window", dw);
                }
                layout_json = serialize_mut_doc(ldoc.get(), true);
            }

            eobjparse::sections::ResourceConstant layout_const;
            layout_const.id = ctx.alloc_id(edk::ids::kScopeVariable | edk::ids::kKindResource);
            layout_const.kind = edk::ids::ResourceKind::Constant;
            layout_const.type = eobjparse::sections::kConstantLongTextFlag;
            layout_const.hidden = false;
            layout_const.name = df.fname + "布局";
            layout_const.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
            layout_const.decodedValue.text = std::move(layout_json);
            layout_const.rawValue = eobjparse::sections::EncodeConstantValue(
                layout_const.decodedValue, eobjparse::text::Charset::Utf8);
            layout_const.complete = true;
            const uint32_t layout_id = layout_const.id;
            proj.resource.constants.push_back(std::move(layout_const));

            // Style CSS constant (supports string, line array, and @file: external file)
            std::string css_text;
            if (yyjson_val* sc = yyjson_obj_get(jroot, "styleCss")) {
                if (yyjson_is_str(sc)) {
                    css_text.assign(yyjson_get_str(sc), yyjson_get_len(sc));
                } else if (yyjson_is_arr(sc)) {
                    size_t si = 0, smax = 0;
                    yyjson_val* sv = nullptr;
                    yyjson_arr_foreach(sc, si, smax, sv) {
                        if (yyjson_is_str(sv)) {
                            if (!css_text.empty()) css_text.push_back('\n');
                            css_text.append(yyjson_get_str(sv), yyjson_get_len(sv));
                        }
                    }
                }
            }
            if (css_text.starts_with("@file:")) {
                const std::string css_rel = normalize_posix_path(css_text.substr(6));
                if (!is_safe_project_rel_path(css_rel)) {
                    if (ctx.opts.strict_assets) out.ok = false;
                    out.diagnostics.push_back(EzDiagnostic{
                        SourceLocation{df.rel, 1, 1},
                        ctx.opts.strict_assets ? "E2204" : "W2002",
                        "不安全的样式文件路径: " + css_rel,
                        ctx.opts.strict_assets,
                    });
                } else {
                    std::string loaded_css;
                    std::string css_err;
                    if (read_text_file(ctx.root_dir / utf8_to_fs_path(css_rel), loaded_css, &css_err)) {
                        css_text = std::string(strip_bom(loaded_css));
                    } else {
                        if (ctx.opts.strict_assets) out.ok = false;
                        out.diagnostics.push_back(EzDiagnostic{
                            SourceLocation{df.rel, 1, 1},
                            ctx.opts.strict_assets ? "E2204" : "W2002",
                            css_err,
                            ctx.opts.strict_assets,
                        });
                    }
                }
            }
            eobjparse::sections::ResourceConstant style_const;
            style_const.id = ctx.alloc_id(edk::ids::kScopeVariable | edk::ids::kKindResource);
            style_const.kind = edk::ids::ResourceKind::Constant;
            style_const.type = eobjparse::sections::kConstantLongTextFlag;
            style_const.hidden = false;
            style_const.name = df.fname + "样式";
            style_const.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
            style_const.decodedValue.text = std::move(css_text);
            style_const.rawValue = eobjparse::sections::EncodeConstantValue(
                style_const.decodedValue, eobjparse::text::Charset::Utf8);
            style_const.complete = true;
            const uint32_t style_id = style_const.id;
            proj.resource.constants.push_back(std::move(style_const));

            eobjparse::universal::set_resources(form, layout_id, style_id, df.is_page);

            if (has_win_obj) {
                std::unordered_set<std::string> seen_unit_names{df.fname};
                collect_algui_units_from_json(
                    yyjson_obj_get(win_obj, "children"), 0u, form.units,
                    seen_unit_names, alloc_cb, resolve_ext_cb);
            }
            for (size_t u_idx = 0; u_idx < form.units.size(); ++u_idx) {
                form.itemOrder.push_back(eobjparse::sections::FormItemRef{false, u_idx});
            }
        } else {
            // Win32 form
            uint32_t win32_root_dt = ctx.resolve_ext_type("win32::窗口");
            if (win32_root_dt == 0u) win32_root_dt = ctx.resolve_ext_type("窗口");
            if (win32_root_dt == 0u) {
                win32_root_dt = 0x00010001u;
                for (size_t li = 0; li < proj.program.libraries.size(); ++li) {
                    const auto& lib = proj.program.libraries[li];
                    if (to_lower_ascii(strip_lib_stem(lib.file)) == "win32" ||
                        same_guid(lib.guid, edk::abi::kWin32LibraryGuid)) {
                        win32_root_dt = (static_cast<uint32_t>(li + 1u) << 16u) | 1u;
                        break;
                    }
                }
            }
            const uint32_t win32_menu_dt =
                (win32_root_dt & 0xFFFF0000u) ? ((win32_root_dt & 0xFFFF0000u) | 3u) : edk::ids::kFormMenuDataType;
            if (yyjson_val* win_obj = yyjson_obj_get(jroot, "window"); win_obj && yyjson_is_obj(win_obj)) {
                populate_win32_unit_from_json(
                    win_obj, true, 0u, df.fname, win32_root_dt, proj.program.libraries.size(),
                    ctx.opts.lenient_unknown_types, ctx.root_dir, form.units,
                    alloc_cb, resolve_ext_cb, df.rel, ctx.opts.strict_win32_blobs, out.diagnostics, out.ok);
            } else {
                eobjparse::sections::FormUnit ru;
                ru.id = ctx.alloc_id(edk::ids::kKindUnit);
                ru.dataType = win32_root_dt;
                ru.name = df.fname;
                ru.left = 50;
                ru.top = 50;
                ru.width = 380;
                ru.height = 250;
                ru.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
                ru.tabIndex = -1;
                ru.cursorData.resize(4u);
                ru.complete = true;
                form.units.push_back(std::move(ru));
            }
            if (yyjson_val* menus_arr = yyjson_obj_get(jroot, "menus")) {
                flatten_win32_menus_from_json(menus_arr, 0, win32_menu_dt, form.menus, alloc_cb);
            }
            for (size_t u_idx = 0; u_idx < form.units.size(); ++u_idx) {
                form.itemOrder.push_back(eobjparse::sections::FormItemRef{false, u_idx});
            }
            for (size_t m_idx = 0; m_idx < form.menus.size(); ++m_idx) {
                form.itemOrder.push_back(eobjparse::sections::FormItemRef{true, m_idx});
            }
        }

        const uint32_t fid = form.id;
        const size_t fidx = proj.resource.forms.size();
        ctx.form_index_by_name[df.fname] = fidx;
        ctx.form_index_by_stem_lower[to_lower_ascii(df.stem)] = fidx;
        if (!df.asm_hint.empty()) ctx.form_index_by_asm[df.asm_hint] = fidx;
        proj.resource.forms.push_back(std::move(form));
        out.decoded_ui_json_by_form_id[fid] = std::move(df.decoded_json);
        out.form_rel_paths[fid] = df.rel;

        const SourceLocation loc{df.rel, 1, 1};
        smap.add_symbol(fid, loc);
        smap.add_declaration("form:" + df.fname, loc);
    }
}


} // namespace easy_lang::ez_detail
