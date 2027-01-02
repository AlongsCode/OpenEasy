#include "ide_universal_designer_internal.hpp"
#include "ide_mobile_designer.hpp"
#include "platform/ec_os_platform.h"

#include <edk/lib_package.hpp>
#include <eobjparse/universal_controls.hpp>
#include <algui/algui_host_api.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <ranges>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide {

bool using_universal(const IdeApp& app) {
    return !app.empty_workspace && app.has_loaded_project && app.project_doc.loaded &&
        app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp;
}

const std::vector<FneLiveUnit>& designer_units(const IdeApp& app) {
    if (using_mobile_native(app)) return mobile_designer::live_units(app);
    return using_universal(app) ? app.universal.units : app.fne_host.live_units();
}

namespace universal {
namespace detail {

bool editable(const IdeApp& app) {
    return using_universal(app) && !app.safe_view_only && !is_debug_readonly(app) && !app.universal.preview;
}

bool fail(IdeApp& app, const std::string& reason) {
    log_out(app, ALG_CONSOLE_WARN, reason);
    sync_status_and_title(app, reason.c_str());
    return false;
}

const core::SdkTypeMeta* component(const IdeApp& app, std::string_view tag) {
    return app.sdk_meta.find_type_by_id(core::universal_types(app.sdk_meta).resolve(tag));
}

alg_rect rect_of_node(Val* node) {
    auto* a = yyjson_mut_obj_get(node, "rect");
    auto get = [a](int i) { return static_cast<float>(yyjson_mut_get_num(yyjson_mut_arr_get(a, i))); };
    return {get(0), get(1), get(2), get(3)};
}

namespace {

void ALG_CALL release_universal_module(void* module) {
    ec_dynlib_close(static_cast<ec_dynlib*>(module));
}

void unique_name(Layout& tree, Val* obj, const std::string& tag, const std::string& label) {
    int n = 1;
    auto exists = [&] {
        const auto suffix = std::to_string(n);
        if (tree.find(tag + suffix)) return true;
        return std::ranges::any_of(tree.nodes(), [&](const Node& x) {
            return prop(x.object, "name") == label + suffix || x.id == label + suffix;
        });
    };
    while (exists()) ++n;
    yyjson_mut_obj_remove_key(obj, "id");
    yyjson_mut_obj_remove_key(obj, "command");
    tree.set(obj, "name", label + std::to_string(n));
}

} // namespace

// 宿主位宽的模块与项目元数据必须对应同一个库。模块至少存活至该引擎的全部控件销毁。
void sync_universal_plugins(IdeApp& app) {
    if (!app.engine) return;
    namespace fs = std::filesystem;
    std::unordered_set<uint16_t> universal_slots;
    for (const auto& t : app.sdk_meta.types()) {
        if (t.is_window_unit && edk::runtime::is_universal_unit(t.state) && !t.hidden && !t.ui_unavailable) {
            universal_slots.insert(t.library_slot);
        }
    }
    if (universal_slots.empty()) return;

    char exe_buf[4096]{};
    const size_t exe_n = ec_executable_dir(exe_buf, sizeof(exe_buf));
    const fs::path exe_dir = exe_n > 0 ? fs::path(std::u8string(reinterpret_cast<const char8_t*>(exe_buf), exe_n)) : fs::path{};

    auto resolve_host_plugin = [&](const core::SdkLibraryInfo& li) -> std::string {
        std::vector<fs::path> cands;
        bool defer_original_p = false;
        fs::path original_p;
        if (!li.file_path.empty()) {
            original_p = edk::pkg::utf8_to_path(li.file_path);
#ifdef _WIN32
            if constexpr (sizeof(void*) == 8) {
                const auto parent = original_p.parent_path();
                if (edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(parent.filename()), "win32")) {
                    const fs::path sibling_win64 = parent.parent_path() / "win64";
                    cands.push_back(sibling_win64 / original_p.filename());
                    const std::string stem = !li.file_stem.empty()
                        ? li.file_stem
                        : edk::pkg::strip_lib_extension(edk::pkg::path_to_utf8(original_p.filename()));
                    if (auto alt = edk::pkg::probe_fne_in_flat_dir(sibling_win64, stem); !alt.empty()) {
                        cands.push_back(std::move(alt));
                    }
                    defer_original_p = true;
                }
            }
#endif
            if (!defer_original_p) {
                cands.push_back(original_p);
            }
        }
        if (!li.file_stem.empty() && !exe_dir.empty()) {
#ifdef _WIN32
            const char* arch = (sizeof(void*) == 8) ? "win64" : "win32";
            if (auto found = edk::pkg::find_fne_in_root(exe_dir, li.file_stem, arch, /*include_posix_so=*/false);
                !found.empty()) {
                cands.push_back(std::move(found));
            }
#else
            if (auto found = edk::pkg::find_fne_in_root(exe_dir, li.file_stem, "linux-x64-glibc", /*include_posix_so=*/true);
                !found.empty()) {
                cands.push_back(std::move(found));
            }
            if (auto found = edk::pkg::find_fne_in_root(exe_dir, li.file_stem, "linux-x64", /*include_posix_so=*/true);
                !found.empty()) {
                cands.push_back(std::move(found));
            }
#endif
        }
        if (defer_original_p && !original_p.empty()) {
            cands.push_back(original_p);
        }
        std::error_code ec;
        for (const auto& c : cands) {
            if (fs::is_regular_file(c, ec) && !ec) {
                ec.clear();
                const auto canon = fs::weakly_canonical(c, ec);
                if (!ec && !canon.empty()) return edk::pkg::path_to_utf8(canon);
                return edk::pkg::path_to_utf8(c);
            }
        }
        return {};
    };

    for (uint16_t slot : universal_slots) {
        const auto* li = app.sdk_meta.find_library_info(slot);
        if (!li || edk::runtime::same_id(li->guid, edk::abi::kAlGuiLibraryGuid)) continue;
        const std::string host_path = resolve_host_plugin(*li);
        if (host_path.empty() || li->guid.empty()) continue;
        std::string guid = li->guid;
        std::erase_if(guid, [](char c) { return c == '{' || c == '}' || c == ' ' || c == '\t'; });
        for (char& c : guid) if (c >= 'A' && c <= 'F') c = static_cast<char>(c + ('a' - 'A'));
        if (!edk::runtime::same_id(li->guid, guid) || guid.empty()) continue;
        auto& plugin_paths = ensure_designer_subsystem(app).universal_plugin_paths;
        if (auto found = plugin_paths.find(guid); found != plugin_paths.end()) {
            if (found->second != host_path)
                log_out(app, ALG_CONSOLE_WARN, "此引擎已加载另一份同 GUID 的界面插件，切换版本请重启 IDE [" + li->name + "]");
            continue;
        }
        char err_buf[256]{};
        ec_dynlib* h = ec_dynlib_open(host_path.c_str(), err_buf, sizeof(err_buf));
        if (!h) {
            log_out(app, ALG_CONSOLE_WARN, "全平台自定义组件插件加载失败 [" + host_path + "]: " + err_buf);
            continue;
        }
        auto get_inf = reinterpret_cast<edk::abi::pfn_get_lib_info_t>(ec_dynlib_sym(h, edk::abi::kFuncNameGetLibInfo));
        const edk::abi::lib_info* info = get_inf ? get_inf() : nullptr;
        if (!info || info->m_dwLibFormatVer != edk::abi::lib_format_ver ||
            !info->m_szGuid || !edk::runtime::same_id(info->m_szGuid, guid) ||
            info->m_nMajorVersion != li->major_ver || info->m_nMinorVersion != li->minor_ver ||
            !info->m_pfnNotify) {
            ec_dynlib_close(h);
            log_out(app, ALG_CONSOLE_WARN, "全平台插件格式、标识或版本与项目支持库不一致 [" + host_path + "]");
            continue;
        }
        const alg_plugin_host_ctx ctx{
            static_cast<uint32_t>(sizeof(alg_plugin_host_ctx)),
            ALG_HOST_API_VERSION,
            app.engine,
            alg_host_api_get()
        };
        if (!alg_engine_on_release(app.engine, release_universal_module, h)) {
            ec_dynlib_close(h);
            log_out(app, ALG_CONSOLE_WARN, "无法登记界面插件释放回调 [" + host_path + "]");
            continue;
        }
        plugin_paths.emplace(guid, host_path);
        const auto reg = info->m_pfnNotify(edk::abi::NotifyLib::RegisterUniversalWidgets,
                                           edk::abi::NotifyPtr(&ctx), 0);
        if (reg == edk::abi::nr_err || !reg) {
            log_out(app, ALG_CONSOLE_WARN, "界面插件注册失败 [" + li->name + "]，请核对控件名称冲突或使用 AlGUI 插件 ABI v" +
                std::to_string(ALG_HOST_API_VERSION) + " 重新编译");
            continue;
        }
        log_out(app, ALG_CONSOLE_INFO,
                "已挂载第三方全平台界面插件 [" + li->name + "]，注册自定义控件 " + std::to_string(reg) + " 个");
    }
}

eobjparse::universal::InitialPages initial_pages(const IdeApp& app) {
    eobjparse::universal::InitialPages graph;
    const auto& resources = app.project_doc.raw.resource;
    for (const auto& form : resources.forms) {
        if (&form == active_form(app) || !eobjparse::universal::is_page(form)) continue;
        auto* value = eobjparse::universal::layout(resources, form);
        if (!value || !value->decodedValue.text.contains("initialPage")) continue;
        Layout tree(value->decodedValue.text);
        if (!tree.valid()) continue;
        for (const auto& node : tree.nodes()) {
            const auto tag = prop(node.object, "type");
            if (tag == "page_host" || tag == "页面容器")
                graph.link(form.name, prop(node.object, "initialPage"));
        }
    }
    return graph;
}

bool commit_layout(IdeApp& app, const std::string& json, const char* description, const std::string* css,
                   const core::DesignerFormState* restored, uint32_t renamed_id,
                   const std::string& new_name) {
    auto& u = app.universal;
    auto* form = active_form(app);
    if (!editable(app) || !form || (!restored && json == u.json && (!css || *css == u.css))) return false;
    if (u.source_dirty) return fail(app, "请先应用或重置源码面板中的修改");
    auto& raw = app.project_doc.raw;
    auto* style = eobjparse::universal::style(raw.resource, *form);
    if (!style || style->decodedValue.text != u.css) return fail(app, "样式常量有未同步的改动");
    auto* layout = eobjparse::universal::layout(raw.resource, *form);
    if (!layout || layout->decodedValue.text != u.json ||
        std::ranges::any_of(app.doc_list, [](const auto& tab) { return tab.key == "code:constants" && tab.dirty; }))
        return fail(app, "布局常量有未同步的改动，请先检查常量表");

    core::DesignerFormState before;
    if (!capture(app, description, before)) return false;
    if (restored) {
        form->units = restored->layout_units;
        form->units.front().name = form->name;
    }
    if (renamed_id) {
        auto it = std::ranges::find(form->units, renamed_id, &eobjparse::sections::FormUnit::id);
        if (it == form->units.end()) return false;
        it->name = new_name;
    }
    const auto serial = raw.program.allocatedId;
    layout->decodedValue.text = json;
    const bool synced = core::sync_universal_form(raw, app.active_form_index, app.sdk_meta);
    if (!synced || !render_form(app, json, css ? *css : u.css, restored != nullptr)) {
        form->units = std::move(before.layout_units);
        raw.program.allocatedId = serial;
        layout->decodedValue.text = std::move(before.layout_json);
        return synced ? false : fail(app, "请检查窗口布局和组件类型");
    }
    if (layout->decodedValue.text != before.layout_json) {
        layout->rawBody.clear();
        layout->rawValue.clear();
    }
    if (style->decodedValue.text != u.css) {
        style->decodedValue.text = u.css;
        style->rawBody.clear();
        style->rawValue.clear();
    }
    if (description) push_captured_designer_undo(app, std::move(before));
    app.project_doc.dirty = true;
    mark_active_form_tab_unsaved(app);
    refresh_constants(app);
    return true;
}

} // namespace detail

void reset(IdeApp& app) {
    auto& u = app.universal;
    u.updating = true;
    if (u.sync_timer != 0 && app.engine != 0) alg_timer_cancel(app.engine, u.sync_timer);
    if (u.ripple_timer != 0 && app.engine != 0) alg_timer_cancel(app.engine, u.ripple_timer);
    if (u.doc) alg_decl_destroy(u.doc);
    if (u.tools) alg_widget_destroy(u.tools);
    if (u.inspector) alg_widget_destroy(u.inspector);
    if (u.touch_layer) alg_widget_destroy(u.touch_layer);
    if (u.chrome) alg_widget_destroy(u.chrome);
    if (u.overlay) alg_widget_destroy(u.overlay);
    if (u.surface) alg_widget_destroy(u.surface);
    u = {};
}

void sync(IdeApp& app) {
    auto& u = app.universal;
    if (!u.surface || u.updating) return;
    auto& raw = app.project_doc.raw;
    const auto* form = active_form(app);
    if (!form) return;
    const auto* layout = eobjparse::universal::layout(raw.resource, *form);
    const auto* style = eobjparse::universal::style(raw.resource, *form);
    if (!layout || !style) { detail::fail(app, "窗口需要布局和样式文本常量"); return; }
    if (u.json != layout->decodedValue.text &&
        !core::sync_universal_form(raw, app.active_form_index, app.sdk_meta)) {
        detail::fail(app, "请检查窗口布局和组件类型");
        return;
    }
    detail::render_form(app, layout->decodedValue.text, style->decodedValue.text);
}

void mount(IdeApp& app, int32_t tab_index) {
    if (tab_index < 0 || static_cast<size_t>(tab_index) >= app.doc_list.size()) return;
    auto& tab = app.doc_list[tab_index];
    const auto& forms = app.project_doc.raw.resource.forms;
    const size_t index = tab_index == 0 ? 0u : static_cast<size_t>(tab.form_index);
    if (index >= forms.size() || !tab.canvas) return;
    app.universal.canvas = tab.canvas;
    app.fne_host.destroy_all_forms();
    if (app.designer_frame_img) alg_image_destroy(app.designer_frame_img);
    app.designer_frame_img = 0;
    if (app.native_host) alg_widget_set_visible(app.native_host, 0);
    app.form_title = forms[index].name;
    app.active_form_index = tab.form_index = static_cast<int32_t>(index);
    tab.form_id = forms[index].id;
    tab.title = app.form_title + ":1";
    algui_tab_set_page_title(app.doc_tabs, tab_index, tab.title.c_str());

    const alg_widget_class surf_cls{sizeof(alg_widget_class), detail::surface_class, 0, 0, ALG_CURSOR_ARROW, detail::draw_page_proc, nullptr};
    alg_widget_class_register(app.engine, &surf_cls);
    const alg_widget_class ch_cls{sizeof(alg_widget_class), detail::chrome_class, sizeof(detail::UniversalWidgetRef), 0, ALG_CURSOR_ARROW, detail::draw_chrome_proc, nullptr};
    alg_widget_class_register(app.engine, &ch_cls);
    const alg_widget_class tc_cls{sizeof(alg_widget_class), detail::touch_class, sizeof(detail::UniversalWidgetRef), ALG_WCF_INTERACTIVE, ALG_CURSOR_HAND, detail::touch_capture_proc, nullptr};
    alg_widget_class_register(app.engine, &tc_cls);

    sync_win32_dsl_panel(app);
    if (tab.page) algui_layout_apply(tab.page);

    auto& u = app.universal;
    auto b = alg_widget_get_bounds(app.universal.canvas);
    u.surface = alg_widget_create_ex(app.universal.canvas, ALGUI_CLASS_SCROLL_VIEW, &b);
    u.overlay = alg_widget_create_ex(app.universal.canvas, "easycore.designer", &b);
    if (auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(u.overlay))) st->app = &app;
    u.chrome = alg_widget_create_ex(app.universal.canvas, detail::chrome_class, &b);
    if (auto* ref = static_cast<detail::UniversalWidgetRef*>(alg_widget_user_data(u.chrome))) ref->app = &app;
    u.touch_layer = alg_widget_create_ex(app.universal.canvas, detail::touch_class, &b);
    if (auto* ref = static_cast<detail::UniversalWidgetRef*>(alg_widget_user_data(u.touch_layer))) ref->app = &app;
    alg_widget_set_visible(u.touch_layer, 0);

    alg_widget_set_clip_children(u.surface, 1);
    create_panel(app);
    if (!index) set_form0_tab_visible(app, true);
    rebuild_toolbox(app);
    sync(app);
}

void activate(IdeApp& app, int32_t tab_index) {
    if (tab_index < 0 || static_cast<size_t>(tab_index) >= app.doc_list.size()) return;
    sync_win32_dsl_panel(app);
    auto& u = app.universal;
    const auto canvas = app.doc_list[tab_index].canvas;
    if (!canvas || u.updating) return;
    if (u.canvas && canvas != u.canvas && !apply_source(app)) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].canvas == u.canvas) {
                select_doc_tab(app, static_cast<int32_t>(i));
                break;
            }
        }
        return;
    }
    for (const auto& tab : app.doc_list)
        if (tab.key == "code:constants" && tab.dirty) {
            if (!sync_all_code_editors_to_doc(app)) return;
            app.designer_undo.clear();
            break;
        }
    if (canvas != u.canvas) {
        if (u.canvas) for (auto& old : app.doc_list) {
            if (old.canvas != u.canvas) continue;
            old.design_selection.clear();
            for (auto i : current_designer_child_selection(app))
                if (i < u.units.size()) old.design_selection.push_back(u.units[i].id);
            break;
        }
        auto clipboard = std::move(u.clipboard);
        const bool auto_sync = u.auto_sync;
        reset(app);
        u.clipboard = std::move(clipboard);
        u.auto_sync = auto_sync;
        app.selected_live_unit = 0;
        app.selected_live_units.clear();
        mount(app, tab_index);
        for (const auto id : app.doc_list[tab_index].design_selection) {
            const auto it = std::ranges::find(u.units, id, &FneLiveUnit::id);
            if (it != u.units.end()) app.selected_live_units.push_back(static_cast<size_t>(it - u.units.begin()));
        }
        if (!app.selected_live_units.empty()) app.selected_live_unit = app.selected_live_units.front();
    } else sync(app);
    if (app.selected_live_unit >= u.units.size()) {
        app.selected_live_unit = 0;
        app.selected_live_units.clear();
    }
    refresh_prop_target_combo(app, app.selected_live_unit);
    if (app.slot_prop && app.dock) algui::DockPane(app.dock).select(app.slot_prop);
}

void refresh_constants(IdeApp& app) {
    for (auto& tab : app.doc_list) {
        if (tab.key != "code:constants" || !tab.editor) continue;
        const auto constants = ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant);
        int32_t row{};
        algui_code_editor_load_source(tab.editor, constants.c_str(), &row);
        tab.dirty = false;
        tab.unsaved = true;
    }
}

bool commit(IdeApp& app, const std::string& json, const char* description, const std::string* css) {
    return detail::commit_layout(app, json, description, css);
}

bool capture(const IdeApp& app, const char* label, core::DesignerFormState& out) {
    const auto* form = active_form(app);
    if (!detail::editable(app) || !form || app.universal.json.empty()) return false;
    out.layout_units = form->units;
    out.layout_json = app.universal.json;
    out.layout_css = app.universal.css;
    if (out.layout_json.contains("initialPage")) {
        for (const auto& f : app.project_doc.raw.resource.forms)
            if (eobjparse::universal::is_page(f) && out.layout_json.contains(f.name))
                out.initial_pages.emplace_back(f.name, f.id);
    }
    out.action_label = label ? label : "";
    for (auto i : current_designer_child_selection(app))
        if (i < app.universal.units.size()) out.selected_ids.push_back(app.universal.units[i].id);
    for (const auto& unit : form->units)
        if (app.locked_unit_ids.contains(unit.id)) out.locked_ids.push_back(unit.id);
    return true;
}

bool restore(IdeApp& app, const core::DesignerFormState& state) {
    if (state.layout_json.empty() || state.layout_units.empty()) return false;
    const auto& forms = app.project_doc.raw.resource.forms;
    std::unordered_map<std::string, std::string> targets;
    for (const auto& [name, id] : state.initial_pages) {
        const auto page = std::ranges::find(forms, id, &eobjparse::sections::Form::id);
        if (page == forms.end()) targets.emplace(name, "");
        else if (name != page->name) targets.emplace(name, page->name);
    }
    std::string updated;
    if (!core::rewrite_initial_pages(state.layout_json, targets, updated)) return false;
    if (!detail::commit_layout(app, updated.empty() ? state.layout_json : updated, nullptr, &state.layout_css, &state))
        return false;
    const auto& units = app.universal.units;
    for (const auto& unit : units) app.locked_unit_ids.erase(unit.id);
    app.locked_unit_ids.insert(state.locked_ids.begin(), state.locked_ids.end());
    std::vector<size_t> selection;
    for (const auto id : state.selected_ids) {
        const auto it = std::ranges::find(units, id, &FneLiveUnit::id);
        if (it != units.end()) selection.push_back(static_cast<size_t>(it - units.begin()));
    }
    select_designer_units(app, std::move(selection));
    return true;
}

void resize(IdeApp& app, int w, int h) {
    Layout tree(app.universal.json);
    if (!tree.valid()) return;
    tree.number(tree.window, "width", w);
    tree.number(tree.window, "height", h);
    commit(app, tree.serialize(), nullptr);
}

void place(IdeApp& app, uint32_t type, int x, int y, int w, int h) {
    if (!detail::editable(app)) return;
    const auto* meta = app.sdk_meta.find_type_by_id(type);
    if (!meta || detail::component(app, meta->english) != meta) return;
    Layout tree(app.universal.json);
    if (!tree.valid()) return;
    auto* node = tree.object();
    const std::string& tag = meta->english;
    tree.set(node, "type", tag);
    detail::unique_name(tree, node, tag, meta->name);
    const std::string nm = prop(node, "name");

    alg_widget_class_meta rmeta{};
    if (lookup_widget_meta(app, tag, rmeta)) {
        if ((w <= 48 && h <= 48) || (w == 96 && h == 32 && (rmeta.default_width > 120.f || rmeta.default_height > 44.f))) {
            w = std::lround(rmeta.default_width);
            h = std::lround(rmeta.default_height);
        } else if (rmeta.default_width > 0.f && rmeta.default_width <= 64.f && w > 96) {
            w = std::lround(rmeta.default_width);
            h = std::lround(rmeta.default_height);
        }
        if (rmeta.flags & ALG_CLASS_META_CONTAINER) {
            tree.set(node, "children", tree.array());
        }
        if (rmeta.props && rmeta.prop_count > 0) {
            for (int32_t i = 0; i < rmeta.prop_count; ++i) {
                const auto& pm = rmeta.props[i];
                if (!pm.key_utf8 || !pm.default_utf8) continue;
                const std::string_view key(pm.key_utf8);
                std::string val(pm.default_utf8);
                if (key == "onClick" || key == "events" || (key == "visible" && val == "1") || (key == "enabled" && val == "1") ||
                    (key == "layout" && val == "free") || (key == "group" && val == "0")) continue;
                for (size_t pos = val.find("$NAME"); pos != std::string::npos; pos = val.find("$NAME", pos + nm.size())) {
                    val.replace(pos, 5, nm);
                }
                if (key.starts_with("style.")) {
                    const std::string css_k(key.substr(6));
                    if (pm.kind == ALG_PROP_BOOL || pm.kind == ALG_PROP_INT || pm.kind == ALG_PROP_DOUBLE) {
                        tree.set_style_num(node, css_k.c_str(), std::strtod(val.c_str(), nullptr));
                    } else if (pm.kind == ALG_PROP_CHOICE) {
                        char* endp = nullptr;
                        const double dn = std::strtod(val.c_str(), &endp);
                        if (endp != val.c_str() && *endp == '\0') tree.set_style_num(node, css_k.c_str(), dn);
                        else tree.set_style_str(node, css_k.c_str(), val);
                    } else {
                        tree.set_style_str(node, css_k.c_str(), val);
                    }
                } else if (pm.kind == ALG_PROP_STRING_LIST && key == "items" && tag == "combo_box") {
                    auto* arr = tree.array();
                    size_t pos = 0;
                    while (pos <= val.size()) {
                        size_t bar = val.find('|', pos);
                        if (bar == std::string::npos) bar = val.size();
                        const auto seg = trim(std::string_view(val).substr(pos, bar - pos));
                        if (!seg.empty()) tree.arr_push_str(arr, seg);
                        if (bar == val.size()) break;
                        pos = bar + 1;
                    }
                    tree.set(node, "items", arr);
                } else if (pm.kind == ALG_PROP_BOOL) {
                    tree.boolean(node, pm.key_utf8, val == "1" || val == "true");
                } else if (pm.kind == ALG_PROP_INT) {
                    tree.number(node, pm.key_utf8, std::atoi(val.c_str()));
                } else if (pm.kind == ALG_PROP_DOUBLE) {
                    tree.real(node, pm.key_utf8, std::strtod(val.c_str(), nullptr));
                } else {
                    tree.set(node, pm.key_utf8, val);
                }
            }
        }
    } else if (edk::abi::HasFlag(static_cast<edk::abi::DataTypeState>(meta->state), edk::abi::DataTypeState::Container)) {
        tree.set(node, "children", tree.array());
    }

    w = std::clamp(w, 16, app.form_w);
    h = std::clamp(h, 16, app.form_h);
    tree.rect(node, {float(std::clamp(x, 0, std::max(0, app.form_w - w))),
                     float(std::clamp(y, 0, std::max(0, app.form_h - h))),
                     float(w), float(h)});

    Val* list = tree.children;
    if (const auto* stack = tree.find("easyLayout")) {
        auto* arr = yyjson_mut_obj_get(stack->object, "children");
        if (yyjson_mut_is_arr(arr)) list = arr;
    }
    yyjson_mut_arr_append(list, node);
    if (commit(app, tree.serialize(), "放置组件")) {
        auto& ids = app.universal.ids;
        const auto index = static_cast<size_t>(std::ranges::find(ids, nm) - ids.begin());
        select_designer_units(app, {index});
    }
}

bool erase(IdeApp& app) {
    if (!detail::editable(app)) return false;
    auto& u = app.universal;
    Layout tree(u.json);
    auto items = current_designer_child_selection(app);
    if (!tree.valid() || items.empty()) return false;
    std::ranges::sort(items, std::greater<>{});
    for (const auto i : items) {
        if (is_designer_unit_locked(app, i)) continue;
        if (const auto* node = tree.find(u.ids[i])) yyjson_mut_arr_remove(node->siblings, node->index);
    }
    if (!commit(app, tree.serialize(), "删除组件")) return false;
    select_designer_units(app, {});
    return true;
}

bool set_zorder(IdeApp& app, const std::vector<size_t>& unit_indices, bool bring_to_front) {
    if (!detail::editable(app) || unit_indices.empty()) return false;
    auto& u = app.universal;
    Layout tree(u.json);
    if (!tree.valid()) return false;

    std::vector<std::string> selected_node_ids;
    std::unordered_map<yyjson_mut_val*, std::vector<std::pair<size_t, yyjson_mut_val*>>> by_siblings;
    for (size_t idx : unit_indices) {
        if (idx == 0 || idx >= u.ids.size() || is_designer_unit_locked(app, idx)) continue;
        const std::string& nid = u.ids[idx];
        if (nid.empty()) continue;
        if (std::find(selected_node_ids.begin(), selected_node_ids.end(), nid) != selected_node_ids.end()) continue;
        if (auto* node = tree.find(nid); node && node->siblings && node->object) {
            selected_node_ids.push_back(nid);
            by_siblings[node->siblings].emplace_back(node->index, node->object);
        }
    }
    if (by_siblings.empty()) return false;

    bool changed = false;
    for (auto& [siblings, group] : by_siblings) {
        const size_t n = yyjson_mut_arr_size(siblings);
        if (n <= 1 || group.size() >= n) continue;
        std::sort(group.begin(), group.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<yyjson_mut_val*> moved;
        moved.reserve(group.size());
        for (const auto& [_, obj] : group) moved.push_back(obj);
        for (auto it = group.rbegin(); it != group.rend(); ++it) {
            (void)yyjson_mut_arr_remove(siblings, it->first);
        }
        if (bring_to_front) {
            for (yyjson_mut_val* obj : moved) (void)yyjson_mut_arr_append(siblings, obj);
        } else {
            for (auto it = moved.rbegin(); it != moved.rend(); ++it) {
                (void)yyjson_mut_arr_prepend(siblings, *it);
            }
        }
        changed = true;
    }
    if (!changed) return true;
    if (!commit(app, tree.serialize(), nullptr)) return false;

    std::vector<size_t> new_sel;
    for (const auto& nid : selected_node_ids) {
        for (size_t i = 1; i < u.ids.size(); ++i) {
            if (u.ids[i] == nid) { new_sel.push_back(i); break; }
        }
    }
    if (!new_sel.empty()) select_designer_units(app, std::move(new_sel));
    return true;
}

bool copy(IdeApp& app, bool cut) {
    auto& u = app.universal;
    auto items = current_designer_child_selection(app);
    if (items.size() != 1) return detail::fail(app, "请单选要复制的组件");
    Layout tree(u.json);
    auto* node = tree.find(u.ids[items.front()]);
    if (!node || yyjson_mut_arr_size(yyjson_mut_obj_get(node->object, "children"))) return false;
    std::unique_ptr<char, decltype(&std::free)> text(yyjson_mut_val_write(node->object, 0, nullptr), std::free);
    if (!text) return false;
    u.clipboard = text.get();
    return !cut || erase(app);
}

bool paste(IdeApp& app) {
    auto& u = app.universal;
    if (!detail::editable(app) || u.clipboard.empty()) return false;
    Layout tree(u.json);
    Layout from("{\"window\":{\"children\":[" + u.clipboard + "]}}");
    if (!tree.valid() || !from.valid() || from.nodes().empty()) return false;
    auto* item = tree.clone(from.nodes().front().object);
    auto tag = prop(item, "type");
    auto* meta = detail::component(app, tag);
    if (!meta) return false;
    const std::string orig_name = prop(item, "name");
    auto name_taken = [&](const std::string& cand) {
        if (cand.empty() || tree.find(cand)) return true;
        return std::ranges::any_of(tree.nodes(), [&](const Node& x) {
            return prop(x.object, "name") == cand || x.id == cand;
        });
    };
    if (!orig_name.empty() && !name_taken(orig_name)) {
        yyjson_mut_obj_remove_key(item, "id");
        yyjson_mut_obj_remove_key(item, "command");
        tree.set(item, "name", orig_name);
    } else {
        std::string base = orig_name;
        while (!base.empty() && base.back() >= '0' && base.back() <= '9') base.pop_back();
        detail::unique_name(tree, item, tag, base.empty() ? meta->name : base);
    }
    auto r = detail::rect_of_node(item);
    r.x += 12; r.y += 12;
    tree.rect(item, r);
    yyjson_mut_arr_append(tree.children, item);
    if (!commit(app, tree.serialize(), "粘贴组件")) return false;
    select_designer_units(app, {u.units.size() - 1});
    return true;
}

bool capture_selected_preset(IdeApp& app, core::WidgetPresetItem& out_preset, std::string& out_error) {
    out_error.clear();
    if (!using_universal(app)) {
        out_error = "请先在全平台窗体设计器中打开窗体并选中组件";
        return false;
    }
    auto& u = app.universal;
    auto items = current_designer_child_selection(app);
    if (items.size() != 1) {
        out_error = "请单选一个要收藏为模板的组件";
        return false;
    }
    Layout tree(u.json);
    auto* node = tree.find(u.ids[items.front()]);
    if (!node || !node->object) {
        out_error = "无法定位选中组件的 JSON 定义";
        return false;
    }
    std::unique_ptr<char, decltype(&std::free)> text(yyjson_mut_val_write(node->object, 0, nullptr), std::free);
    if (!text) {
        out_error = "序列化组件模板 JSON 失败";
        return false;
    }
    const auto tag = prop(node->object, "type");
    const auto r = detail::rect_of_node(node->object);
    out_preset = core::WidgetPresetItem{};
    out_preset.widget_type = tag;
    out_preset.name = u.units[items.front()].name;
    out_preset.category = "我的收藏";
    out_preset.width = std::max<int32_t>(16, static_cast<int32_t>(r.w));
    out_preset.height = std::max<int32_t>(16, static_cast<int32_t>(r.h));
    out_preset.json_snippet = text.get();
    return true;
}

bool insert_preset(IdeApp& app, const core::WidgetPresetItem& preset, std::string& out_error) {
    out_error.clear();
    if (!using_universal(app) || !detail::editable(app)) {
        out_error = "当前未处于可编辑的全平台窗体设计器中";
        return false;
    }
    auto& u = app.universal;
    Layout tree(u.json);
    Layout from("{\"window\":{\"children\":[" + preset.json_snippet + "]}}");
    if (!tree.valid() || !from.valid() || from.nodes().empty()) {
        out_error = "组件模板 JSON 片段无效";
        return false;
    }
    auto* item = tree.clone(from.nodes().front().object);
    const auto tag = prop(item, "type");
    auto* meta = detail::component(app, tag);
    detail::unique_name(tree, item, tag, meta ? meta->name : preset.name);
    auto r = detail::rect_of_node(item);
    if (r.w < 16) r.w = static_cast<float>(std::max<int32_t>(16, preset.width));
    if (r.h < 16) r.h = static_cast<float>(std::max<int32_t>(16, preset.height));
    const int offset = static_cast<int>(u.units.size() % 8) * 14;
    r.x = static_cast<float>(24 + offset);
    r.y = static_cast<float>(24 + offset);
    tree.rect(item, r);
    yyjson_mut_arr_append(tree.children, item);

    const std::string* css_ptr = nullptr;
    std::string merged_css;
    if (!preset.style_css.empty() && u.css.find(preset.style_css) == std::string::npos) {
        merged_css = u.css;
        if (!merged_css.empty() && merged_css.back() != '\n') merged_css.push_back('\n');
        merged_css += preset.style_css;
        css_ptr = &merged_css;
    }
    if (!commit(app, tree.serialize(), "置入收藏组件模板", css_ptr)) {
        out_error = "置入组件模板失败";
        return false;
    }
    select_designer_units(app, {u.units.size() - 1});
    return true;
}

void set_window_layout(IdeApp& app, const std::string& mode) {
    if (!detail::editable(app)) return;
    Layout tree(app.universal.json);
    if (!tree.valid()) return;
    tree.set_layout_mode(tree.window, true, mode);
    if (commit(app, tree.serialize(), "切换布局方式")) {
        populate_fne_property_grid(app, app.selected_live_unit);
    }
}

void arrange(IdeApp& app) {
    if (!detail::editable(app)) return;
    open_universal_designer(app);
    Layout tree(app.universal.json);
    if (!tree.valid()) return;
    const std::string cur = layout_mode_of(tree.window, true);
    std::string next = "column";
    if (cur == "column") next = "row";
    else if (cur == "row") next = "grid";
    else if (cur == "grid") next = "free";
    set_window_layout(app, next);
    show_ide_toast(app, std::string("窗口布局已切换为：") + layout_mode_to_zh(next));
}

} // namespace universal

bool designer_move(IdeApp& app, size_t index, int x, int y, int w, int h) {
    if (!using_universal(app)) return app.fne_host.move_unit(index, x, y, w, h);
    auto& u = app.universal;
    if (!index || index >= u.ids.size()) return false;
    universal::Layout tree(u.json);
    auto* node = tree.find(u.ids[index]);
    if (!node) return false;
    tree.rect(node->object, {float(x), float(y), float(w), float(h)});
    return universal::commit(app, tree.serialize(), nullptr);
}

} // namespace easycore_ide
