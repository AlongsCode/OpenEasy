#include "ide_app.hpp"
#include "ide_designer_provider.hpp"
#include "dialogs_ide.h"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

//  Win32DesignerProvider

bool Win32DesignerProvider::is_ready(const IdeApp& app) const {
    return app.fne_host.core_loaded() && !app.fne_host.live_units().empty();
}

bool Win32DesignerProvider::is_editable(const IdeApp& app) const {
    return !is_debug_readonly(app) && !app.safe_view_only && !win32_design_inactive(app) &&
           app.fne_host.is_bridged();
}

bool Win32DesignerProvider::supports_preview(const IdeApp& app) const {
    return app.fne_host.is_bridged();
}

DesignerClientSize Win32DesignerProvider::client_size(const IdeApp& app) const {
    DesignerClientSize out{};
    out.offset_x = app.fne_host.form_client_x();
    out.offset_y = app.fne_host.form_client_y();
    out.width = (app.fne_host.form_client_w() > 0)
        ? app.fne_host.form_client_w()
        : std::max<int32_t>(0, app.form_w - 2 * out.offset_x);
    out.height = (app.fne_host.form_client_h() > 0)
        ? app.fne_host.form_client_h()
        : std::max<int32_t>(0, app.form_h - out.offset_y - out.offset_x);
    return out;
}

void Win32DesignerProvider::reset(IdeApp& app) const {
    app.fne_host.destroy_all_forms();
    if (app.designer_frame_img) {
        alg_image_destroy(app.designer_frame_img);
        app.designer_frame_img = 0;
    }
}

void Win32DesignerProvider::mount(IdeApp& app, int32_t tab_index) const {
    if (app.project_doc.loaded && tab_index >= 0 &&
        static_cast<size_t>(tab_index) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(tab_index)].kind == DocTabInfo::Kind::Form) {
        const auto& tab = app.doc_list[static_cast<size_t>(tab_index)];
        const auto& forms = app.project_doc.raw.resource.forms;
        if (tab.form_index >= 0 && static_cast<size_t>(tab.form_index) < forms.size()) {
            const auto& f = forms[static_cast<size_t>(tab.form_index)];
            const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
            std::string ferr;
            app.fne_host.set_grid_options(app.show_grid,
                                          std::clamp(app.general_settings.grid_width, 2, 64),
                                          std::clamp(app.general_settings.grid_height, 2, 64));
            if (app.fne_host.load_form_from_project(nh, f, ferr)) {
                app.active_form_index = tab.form_index;
                if (!f.units.empty()) {
                    app.form_w = std::max<int32_t>(120, f.units.front().width);
                    app.form_h = std::max<int32_t>(100, f.units.front().height);
                }
                app.form_title = f.name;
                sync(app);
                return;
            }
        }
    }
    attach_native_form(app);
    sync(app);
}

void Win32DesignerProvider::activate(IdeApp& app, int32_t tab_index) const {
    if (app.project_doc.loaded && tab_index >= 0 &&
        static_cast<size_t>(tab_index) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(tab_index)].kind == DocTabInfo::Kind::Form) {
        const auto& tab = app.doc_list[static_cast<size_t>(tab_index)];
        const auto& forms = app.project_doc.raw.resource.forms;
        if (tab.form_index >= 0 && static_cast<size_t>(tab.form_index) < forms.size()) {
            const auto& f = forms[static_cast<size_t>(tab.form_index)];
            const uint32_t fid = f.id ? f.id : (0x52010001u + static_cast<uint32_t>(tab.form_index));
            if (app.fne_host.has_form(fid)) {
                (void)app.fne_host.set_active_form(fid);
                app.active_form_index = tab.form_index;
                if (!app.fne_host.live_units().empty()) {
                    app.form_w = std::max<int32_t>(120, app.fne_host.live_units().front().width);
                    app.form_h = std::max<int32_t>(100, app.fne_host.live_units().front().height);
                    app.form_title = app.fne_host.live_units().front().name;
                }
                sync(app);
                refresh_prop_target_combo(app, 0);
                return;
            }
            mount(app, tab_index);
            refresh_prop_target_combo(app, 0);
            return;
        }
    }
    sync(app);
}

void Win32DesignerProvider::sync(IdeApp& app) const {
    alg_widget canvas = active_designer_canvas(app);
    if (is_project_windowless(app)) {
        if (canvas) sync_designer_scrollbars(canvas);
        if (app.native_host) alg_widget_set_visible(app.native_host, 0);
        if (app.window) alg_window_sync_native_hosts(app.window);
        if (app.designer_frame_img) {
            alg_image_destroy(app.designer_frame_img);
            app.designer_frame_img = 0;
        }
        if (canvas) alg_widget_invalidate(canvas);
        sync_win32_dsl_panel(app);
        return;
    }
    if (!canvas) return;
    sync_designer_scrollbars(canvas);
    if (app.fne_host.is_bridged()) {
        // 桥接模式隐藏 native_host，由共享内存纹理渲染
        if (app.native_host) alg_widget_set_visible(app.native_host, 0);
        if (is_ready(app)) {
            app.fne_host.set_grid_options(app.show_grid,
                                          std::clamp(app.general_settings.grid_width, 2, 64),
                                          std::clamp(app.general_settings.grid_height, 2, 64));
            app.fne_host.sync_form_bounds(alg_native_handle{}, app.form_w, app.form_h, app.form_title);
            const bool hide_nv = app.general_settings.nonvisual_component_tray;
            if (!app.fne_host.is_rendered_frame_fresh(app.designer_frame_img, false, hide_nv)) {
                // refresh_designer_frame() already triggers sync_win32_dsl_panel(app) once.
                refresh_designer_frame(app);
            } else {
                alg_widget_invalidate(canvas);
                sync_win32_dsl_panel(app);
            }
        } else {
            if (app.designer_frame_img) {
                alg_image_destroy(app.designer_frame_img);
                app.designer_frame_img = 0;
            }
            alg_widget_invalidate(canvas);
            sync_win32_dsl_panel(app);
        }
        return;
    }
    if (!app.native_host) return;
    alg_widget_set_visible(app.native_host, 1);
    // AlGUI 控件 bounds 一律采用窗口坐标，需叠加 designer_canvas 的左上原点与滚动偏移
    float sx = 0.0f, sy = 0.0f;
    designer_scroll_offset(canvas, sx, sy);
    const alg_rect cb = alg_widget_get_bounds(canvas);
    const alg_rect host_r{cb.x + static_cast<float>(app.form_x) - sx,
                          cb.y + static_cast<float>(app.form_y) - sy,
                          static_cast<float>(app.form_w),
                          static_cast<float>(app.form_h)};
    alg_widget_set_bounds(app.native_host, &host_r);
    if (app.window) alg_window_sync_native_hosts(app.window);
    if (is_ready(app)) {
        app.fne_host.sync_form_bounds(alg_native_host_handle(app.native_host),
                                      app.form_w, app.form_h, app.form_title);
    } else if (auto* ds = find_designer_subsystem(app); ds && ds->design_form) {
        ec_design_form_desc fd{};
        fd.title_utf8 = app.form_title.c_str();
        fd.width = app.form_w;
        fd.height = app.form_h;
        fd.bg_rgb = ds->form_bg_rgb;
        fd.show_grid = app.show_grid ? 1 : 0;
        ec_design_form_sync(ds->design_form, alg_native_host_handle(app.native_host), &fd);
    }
    alg_widget_invalidate(canvas);
    sync_win32_dsl_panel(app);
}

bool Win32DesignerProvider::flush_to_doc(IdeApp& app) const {
    if (!app.project_doc.loaded) return false;
    const auto& forms = app.project_doc.raw.resource.forms;
    if (app.safe_view_only || is_debug_readonly(app) || forms.empty()) return true;
    const auto& host = app.fne_host;
    const uint32_t fid = host.active_form_id();
    // 未打开设计器时沿用文档中的窗体。已打开的窗体不能因宿主异常而静默丢弃。
    if (host.live_units().empty() && !host.has_form(fid)) return true;
    const auto fi = static_cast<size_t>(app.active_form_index);
    if (!host.core_loaded() || fi >= forms.size() ||
        (host.is_bridged() && fid != (forms[fi].id ? forms[fi].id : 0x52010001u + fi))) {
        log_out(app, ALG_CONSOLE_ERROR, "当前设计窗体与工程不一致，无法同步。");
        return false;
    }
    std::vector<core::FormUnitSnapshot> snaps;
    if (!app.fne_host.export_form_snapshot(snaps) || snaps.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "无法导出设计窗体：" + forms[fi].name);
        return false;
    }
    snaps[0].width = app.form_w;
    snaps[0].height = app.form_h;
    for (auto& s : snaps) {
        s.locked = (s.id != 0u && app.locked_unit_ids.count(s.id) != 0u);
    }
    std::string err;
    if (!core::sync_form_units_to_project(app.project_doc, fi, snaps, err)) {
        log_out(app, ALG_CONSOLE_WARN, "同步设计窗体失败: " + err);
        return false;
    }
    return true;
}

const std::vector<FneLiveUnit>& Win32DesignerProvider::units(const IdeApp& app) const {
    return app.fne_host.live_units();
}

bool Win32DesignerProvider::read_properties(IdeApp& app, size_t unit_index,
                                            std::vector<FnePropertyItem>& out) const {
    return app.fne_host.read_unit_properties(unit_index, out);
}

bool Win32DesignerProvider::apply_property(IdeApp& app, int32_t row, const std::string& v,
                                           uint32_t col) const {
    if (is_debug_readonly(app)) return false;
    const auto* ds = find_designer_subsystem(app);
    if (!ds || row < 0 || static_cast<size_t>(row) >= ds->live_prop_bindings.size()) return false;
    const auto bind = ds->live_prop_bindings[static_cast<size_t>(row)];
    if (bind.targets.empty()) return false;
    const auto& p = bind.item;

    // 宿主鼠标指针（index == 7）选“自定义型”时自动弹 .cur 文件选择框并通过二进制通道写回
    if (p.kind == edk::abi::PropertyKind::Cursor && p.index == 7 && v == "自定义型") {
        open_ide_file_dialog(
            app, ALGUI_FILE_DLG_OPEN, "选择自定义鼠标指针 (.cur / .ani)",
            "光标文件 (*.cur;*.ani)|*.cur;*.ani|所有文件 (*.*)|*.*",
            [&app, row](const std::string& path) {
                std::vector<uint8_t> bytes;
                if (!read_binary_file_bytes(path, bytes) || bytes.empty()) {
                    log_out(app, ALG_CONSOLE_WARN, "读取自定义光标文件失败: " + path);
                    return;
                }
                (void)apply_prop_grid_blob_change(app, row, bytes, "设置光标 ");
            },
            true);
        return true;
    }

    // 根窗口改名走 apply_rename_form，保持窗口/程序集/页签/事件子程序完全联动
    if (p.index == -1 && bind.targets.size() == 1u && bind.targets[0].first == 0u &&
        app.active_form_index >= 0 &&
        static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size()) {
        std::string err;
        if (apply_rename_form(app, static_cast<size_t>(app.active_form_index), v, &err)) {
            refresh_prop_event_combo(app);
            return true;
        }
        if (!err.empty()) {
            log_out(app, ALG_CONSOLE_WARN, "窗口重命名失败: " + err);
            sync_status_and_title(app, err.c_str());
        }
        return false;
    }

    const std::string action_lbl = (bind.targets.size() > 1u ? "批量修改属性 " : "修改属性 ") + p.name;
    core::DesignerFormState before_st;
    const bool has_before = capture_undo(app, action_lbl.c_str(), before_st);

    struct RenamedUnitRec {
        uint32_t    id = 0u;
        std::string old_name;
        std::string new_name;
    };
    std::vector<RenamedUnitRec> renamed_units;

    const bool is_geom_prop = (p.index >= 0 && p.index <= 3);
    size_t applied = 0;
    size_t skipped_locked = 0;
    bool recreated_any = false;
    bool root_touched = false;
    std::string last_tip;

    for (const auto& [uidx, pidx] : bind.targets) {
        if (is_geom_prop && uidx > 0 && is_designer_unit_locked(app, uidx)) {
            ++skipped_locked;
            continue;
        }
        uint32_t prev_id = 0u;
        std::string prev_name;
        if (pidx == -1 && uidx > 0 && uidx < app.fne_host.live_units().size()) {
            prev_id = app.fne_host.live_units()[uidx].id;
            prev_name = app.fne_host.live_units()[uidx].name;
        }
        std::string tip;
        bool rec = false;
        if (app.fne_host.set_unit_property(uidx, pidx, v, col, &tip, &rec)) {
            ++applied;
            if (uidx == 0) root_touched = true;
            recreated_any = recreated_any || rec;
            if (!tip.empty()) last_tip = tip;
            if (pidx == -1 && uidx > 0 && uidx < app.fne_host.live_units().size()) {
                const std::string cur_name = app.fne_host.live_units()[uidx].name;
                if (!prev_name.empty() && !cur_name.empty() && prev_name != cur_name) {
                    renamed_units.push_back({prev_id, std::move(prev_name), cur_name});
                }
            }
        }
    }

    if (applied == 0u) {
        if (skipped_locked > 0u) {
            sync_status_and_title(app, "所选组件已锁定位置/尺寸，请先解锁再修改几何属性");
        } else {
            log_out(app, ALG_CONSOLE_WARN, "属性 [" + p.name + "] 写入被拒绝或格式无效: " + v);
        }
        return false;
    }

    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    mark_active_form_tab_unsaved(app);
    if (root_touched && p.name == "标题") {
        refresh_designer_frame(app);
    } else if (root_touched && (p.index == 2 || p.index == 3)) {
        const auto& root = app.fne_host.live_units().front();
        app.form_w = root.width;
        app.form_h = root.height;
        sync(app);
    } else {
        refresh_designer_frame(app);
    }

    std::string disp_val = format_prop_single_line_preview(v, 80u);
    if (p.kind == edk::abi::PropertyKind::Font) {
        fne_codec::UnitFontSpec fs{};
        if (fne_codec::decode_unit_font_spec(v, fs)) {
            disp_val = fne_codec::format_unit_font_display(fs);
        }
    }
    std::string msg = (applied > 1u ? ("已批量更新 " + std::to_string(applied) + " 个组件属性 [")
                                    : std::string("属性写回 [")) + p.name + "] -> " + disp_val;
    if (recreated_any) msg += " (已重建控件)";
    if (!last_tip.empty()) msg += " 提示: " + last_tip;
    log_out(app, ALG_CONSOLE_INFO, msg);
    if (p.index == -1) {
        if (app.active_form_index >= 0) {
            for (const auto& ru : renamed_units) {
                (void)synchronize_renamed_form_unit(
                    app, static_cast<size_t>(app.active_form_index), ru.id, ru.old_name, ru.new_name);
            }
        }
        refresh_prop_target_combo(app, app.selected_live_unit);
        refresh_prop_event_combo(app);
    } else if (is_geom_prop && !recreated_any && !root_touched) {
        refresh_fne_property_grid_geometry(app);
    } else {
        populate_fne_property_grid(app, app.selected_live_unit);
    }
    sync_status_and_title(app, msg.c_str());
    return true;
}

static std::string collect_active_form_sub_headers_utf8(IdeApp& app) {
    int32_t assembly = -1;
    std::string headers;
    if (alg_widget ed = resolve_active_form_code_editor(app, false, &assembly, false)) {
        const int32_t rows = algui_code_editor_row_count(ed);
        headers.reserve(static_cast<size_t>(std::max<int32_t>(0, rows)) * 8u);
        for (int32_t r = 0; r < rows; ++r) {
            if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_SUB) continue;
            const char* cname = algui_code_editor_cell_text(ed, r, 0);
            if (cname && cname[0] != '\0') {
                headers += ".子程序 ";
                headers += cname;
                headers.push_back('\n');
            }
        }
        return headers;
    }
    if (assembly >= 0 && app.project_doc.loaded &&
        static_cast<size_t>(assembly) < app.project_doc.raw.program.assemblies.size()) {
        const uint32_t asm_id = app.project_doc.raw.program.assemblies[static_cast<size_t>(assembly)].id;
        for (const auto& h : app.project_doc.raw.program.handlers) {
            if (h.assembly == asm_id && !h.name.empty()) {
                headers += ".子程序 ";
                headers += h.name;
                headers.push_back('\n');
            }
        }
        return headers;
    }
    return {};
}

std::vector<core::UnitEventOption> Win32DesignerProvider::unit_events(IdeApp& app,
                                                                      size_t unit_index) const {
    const auto& live = units(app);
    if (!app.fne_host.core_loaded() || unit_index >= live.size()) return {};
    const auto& u = live[unit_index];
    return core::collect_unit_events(app.sdk_meta, u.data_type, u.name,
                                     collect_active_form_sub_headers_utf8(app));
}

bool Win32DesignerProvider::place_unit(IdeApp& app, const char* comp_name_utf8, uint32_t explicit_data_type,
                                       int32_t x, int32_t y, int32_t w, int32_t h,
                                       bool use_default_size, uint32_t explicit_parent_id) const {
    if (is_debug_readonly(app) || !comp_name_utf8) return false;
    if (!is_ready(app)) {
        log_out(app, ALG_CONSOLE_WARN, "当前没有可用的实时设计窗体，无法放置组件");
        return false;
    }
    const uint32_t dt = explicit_data_type != 0u
        ? explicit_data_type
        : app.fne_host.find_unit_type_by_name(comp_name_utf8);
    if (dt == 0u) {
        log_out(app, ALG_CONSOLE_WARN, std::string("当前已加载支持库中未找到组件类型: ") + comp_name_utf8);
        return false;
    }
    if (use_default_size) {
        default_size_for_component(comp_name_utf8, w, h);
    }
    if (app.fne_host.is_unit_type_function_provider(dt)) {
        w = 32;
        h = 32;
    }
    x = std::max<int32_t>(0, x);
    y = std::max<int32_t>(0, y);
    w = std::max<int32_t>(12, w);
    h = std::max<int32_t>(12, h);

    // 落点位于带容器标识（LDT_IS_CONTAINER）组件内时，自动以该容器为父窗口并换算为容器客户区相对坐标
    uint32_t target_parent_id = explicit_parent_id;
    int32_t local_x = x;
    int32_t local_y = y;
    if (target_parent_id == 0u && !app.fne_host.is_unit_type_function_provider(dt)) {
        const size_t cidx = find_container_unit_at_form_point(app, x, y);
        if (cidx > 0u) {
            const auto& live = units(app);
            float ox = 0.0f, oy = 0.0f;
            unit_origin_in_form_client(live, cidx, ox, oy);
            const int32_t c_left = static_cast<int32_t>(std::round(ox)) + live[cidx].left;
            const int32_t c_top  = static_cast<int32_t>(std::round(oy)) + live[cidx].top;
            target_parent_id = live[cidx].id;
            local_x = std::max<int32_t>(0, x - c_left);
            local_y = std::max<int32_t>(0, y - c_top);
        }
    }

    const std::string nm(comp_name_utf8);
    core::DesignerFormState before_st;
    const bool has_before = capture_undo(app, ("放置" + nm).c_str(), before_st);
    std::string err;
    if (!app.fne_host.add_unit_by_type(dt, local_x, local_y, w, h, err, target_parent_id)) {
        log_out(app, ALG_CONSOLE_ERROR, "放置组件失败 [" + nm + "]: " + err);
        return false;
    }
    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    const size_t new_idx = units(app).size() - 1u;
    mark_active_form_tab_unsaved(app);
    select_designer_units(app, {new_idx}, new_idx);
    refresh_designer_frame(app);
    const int32_t cur_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : 0;
    const bool already_on_form = (cur_tab >= 0 && static_cast<size_t>(cur_tab) < app.doc_list.size() &&
                                  app.doc_list[static_cast<size_t>(cur_tab)].kind == DocTabInfo::Kind::Form);
    if (!already_on_form) select_doc_tab(app, 0);
    const auto& added = units(app)[new_idx];
    log_out(app, ALG_CONSOLE_INFO, "已在设计窗放置组件: " + added.name + " (" + added.type_name + ")");
    sync_status_and_title(app, ("已放置组件: " + added.name).c_str());
    return true;
}

bool Win32DesignerProvider::move_unit(IdeApp& app, size_t unit_index,
                                      int32_t x, int32_t y, int32_t w, int32_t h) const {
    return app.fne_host.move_unit(unit_index, x, y, w, h);
}

bool Win32DesignerProvider::move_units_batch(IdeApp& app, const std::vector<UnitMoveReq>& moves) const {
    if (moves.empty()) return false;
    std::vector<EdkFneHost::UnitMoveSpec> specs;
    specs.reserve(moves.size());
    for (const auto& m : moves) {
        specs.push_back(EdkFneHost::UnitMoveSpec{m.unit_index, m.left, m.top, m.width, m.height});
    }
    return app.fne_host.move_units_batch(specs);
}

bool Win32DesignerProvider::set_units_zorder(IdeApp& app, const std::vector<size_t>& unit_indices,
                                             bool bring_to_front) const {
    return app.fne_host.set_units_zorder(unit_indices, bring_to_front);
}

void Win32DesignerProvider::resize_form(IdeApp& app, int32_t w, int32_t h) const {
    app.form_w = w;
    app.form_h = h;
}

bool Win32DesignerProvider::erase_selected(IdeApp& app) const {
    if (is_debug_readonly(app)) return false;
    auto sel = current_designer_child_selection(app);
    if (sel.empty()) return false;
    core::DesignerFormState before_st;
    const bool has_before = capture_undo(app, "删除组件", before_st);
    std::vector<uint32_t> target_ids;
    {
        const auto& live = units(app);
        target_ids.reserve(sel.size());
        for (size_t idx : sel) {
            if (idx > 0 && idx < live.size()) target_ids.push_back(live[idx].id);
        }
    }
    size_t deleted = 0;
    if (app.fne_host.is_bridged() && target_ids.size() > 1u) {
        deleted = app.fne_host.remove_units_batch(target_ids);
    } else {
        for (auto it = target_ids.rbegin(); it != target_ids.rend(); ++it) {
            const auto& live = units(app);
            size_t found_idx = 0;
            for (size_t k = 1; k < live.size(); ++k) {
                if (live[k].id == *it) { found_idx = k; break; }
            }
            if (found_idx > 0 && app.fne_host.remove_unit(found_idx)) ++deleted;
        }
    }
    if (deleted == 0u) return false;
    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    mark_active_form_tab_unsaved(app);
    select_designer_units(app, {}, 0);
    refresh_designer_frame(app);
    const std::string msg = "已从设计窗删除 " + std::to_string(deleted) + " 个组件";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}

bool Win32DesignerProvider::has_clipboard(const IdeApp& app) const {
    const auto* ds = find_designer_subsystem(app);
    return ds && !ds->designer_clipboard.empty();
}

bool Win32DesignerProvider::copy_selected(IdeApp& app, bool cut) const {
    if (cut && is_debug_readonly(app)) return false;
    const auto sel = current_designer_child_selection(app);
    if (sel.empty()) return false;
    std::vector<core::FormUnitSnapshot> snaps;
    if (!app.fne_host.export_form_snapshot(snaps)) return false;

    // 级联收集选中容器的所有后代组件（对齐原版易语言，避免剪切/复制容器丢失子控件）
    std::unordered_set<uint32_t> picked_ids;
    for (size_t idx : sel) {
        if (idx > 0 && idx < snaps.size() && snaps[idx].id != 0u) {
            picked_ids.insert(snaps[idx].id);
        }
    }
    for (bool grew = true; grew;) {
        grew = false;
        for (size_t k = 1; k < snaps.size(); ++k) {
            const auto& s = snaps[k];
            if (s.id != 0u && picked_ids.count(s.id) == 0u &&
                s.parent_id != 0u && picked_ids.count(s.parent_id) != 0u) {
                picked_ids.insert(s.id);
                grew = true;
            }
        }
    }
    std::unordered_map<uint32_t, int32_t> child_tab_page;
    for (const auto& s : snaps) {
        if (!s.has_tab_child_ids || s.child_ids.empty()) continue;
        int32_t page = 0;
        for (uint32_t cid : s.child_ids) {
            if (cid == 0u) ++page;
            else child_tab_page[cid] = page;
        }
    }

    // 父容器优先拓扑序入剪贴板，保证粘贴时先建容器再建子组件
    std::vector<size_t> picked_indices;
    for (size_t k = 1; k < snaps.size(); ++k) {
        if (picked_ids.count(snaps[k].id) != 0u) picked_indices.push_back(k);
    }
    auto& clip = ensure_designer_subsystem(app).designer_clipboard;
    clip.clear();
    std::unordered_set<uint32_t> emitted;
    std::vector<bool> done(picked_indices.size(), false);
    for (size_t pass = 0; pass < picked_indices.size(); ++pass) {
        bool progressed = false;
        const bool force = (pass + 1 == picked_indices.size());
        for (size_t i = 0; i < picked_indices.size(); ++i) {
            if (done[i]) continue;
            const auto& s = snaps[picked_indices[i]];
            const bool parent_in_clip = (s.parent_id != 0u && picked_ids.count(s.parent_id) != 0u);
            if (parent_in_clip && !force && emitted.count(s.parent_id) == 0u) continue;
            done[i] = true;
            progressed = true;
            emitted.insert(s.id);
            DesignerClipUnit cu;
            cu.orig_id = s.id;
            cu.orig_parent_id = s.parent_id;
            cu.data_type = s.data_type;
            cu.name = s.name;
            cu.left = s.left;
            cu.top = s.top;
            cu.width = s.width;
            cu.height = s.height;
            cu.properties = s.properties;
            cu.tag = s.tag;
            cu.visible = s.visible;
            cu.disabled = s.disabled;
            cu.cursor_data = s.cursor_data;
            if (auto pit = child_tab_page.find(s.id); pit != child_tab_page.end()) {
                cu.tab_page = pit->second;
            }
            clip.push_back(std::move(cu));
        }
        if (!progressed && !force) {
            bool any_left = false;
            for (bool d : done) if (!d) { any_left = true; break; }
            if (!any_left) break;
            pass = picked_indices.size() - 2u;
        }
    }
    if (clip.empty()) return false;
    const size_t n = clip.size();
    if (cut) {
        (void)erase_selected(app);
        const std::string msg = "已剪切 " + std::to_string(n) + " 个设计窗组件（保留完整属性）";
        sync_status_and_title(app, msg.c_str());
    } else {
        const std::string msg = "已复制 " + std::to_string(n) + " 个设计窗组件（保留完整属性）";
        log_out(app, ALG_CONSOLE_INFO, msg);
        sync_status_and_title(app, msg.c_str());
    }
    return true;
}

bool Win32DesignerProvider::paste(IdeApp& app) const {
    if (is_debug_readonly(app)) return false;
    auto* ds = find_designer_subsystem(app);
    if (!ds || ds->designer_clipboard.empty() || !is_ready(app)) return false;
    uint32_t paste_parent_id = 0u;
    {
        const auto cur_sel = current_designer_child_selection(app);
        const auto& live = units(app);
        const uint32_t root_id = live.empty() ? 0u : live.front().id;
        if (cur_sel.size() == 1u && cur_sel.front() > 0u && cur_sel.front() < live.size() &&
            app.fne_host.is_unit_type_container(live[cur_sel.front()].data_type)) {
            paste_parent_id = live[cur_sel.front()].id;
        } else if (!cur_sel.empty()) {
            // 若当前选中项同属于某个容器，直接复制粘贴时留在同一容器内（点击窗体空白再粘贴则落到主窗体）
            uint32_t shared_parent = 0u;
            bool same = true;
            for (size_t idx : cur_sel) {
                if (idx == 0u || idx >= live.size()) { same = false; break; }
                const uint32_t pid = live[idx].parent_id;
                if (pid == 0u || pid == root_id) { same = false; break; }
                if (shared_parent == 0u) shared_parent = pid;
                else if (shared_parent != pid) { same = false; break; }
            }
            if (same && shared_parent != 0u) {
                for (size_t k = 1; k < live.size(); ++k) {
                    if (live[k].id == shared_parent &&
                        app.fne_host.is_unit_type_container(live[k].data_type)) {
                        paste_parent_id = shared_parent;
                        break;
                    }
                }
            }
        }
    }
    std::unordered_set<uint32_t> clip_ids;
    for (const auto& cu : ds->designer_clipboard) {
        if (cu.orig_id != 0u) clip_ids.insert(cu.orig_id);
    }
    core::DesignerFormState before_st;
    const bool has_before = capture_undo(app, "粘贴组件", before_st);
    std::unordered_map<uint32_t, uint32_t> old_to_new_id;
    std::vector<size_t> top_added_indices;
    std::vector<size_t> all_added_indices;
    for (auto& cu : ds->designer_clipboard) {
        const bool has_clip_parent =
            (cu.orig_parent_id != 0u && clip_ids.count(cu.orig_parent_id) != 0u);
        if (!has_clip_parent) {
            cu.left += 16;
            cu.top  += 16;
        }
        uint32_t pid = 0u;
        if (!app.fne_host.is_unit_type_function_provider(cu.data_type)) {
            if (has_clip_parent) {
                auto mit = old_to_new_id.find(cu.orig_parent_id);
                pid = (mit != old_to_new_id.end()) ? mit->second : paste_parent_id;
            } else {
                pid = paste_parent_id;
            }
        }
        EdkFneHost::UnitBaseProps bp;
        bp.tag = cu.tag;
        bp.visible = cu.visible;
        bp.disabled = cu.disabled;
        bp.cursor_data = cu.cursor_data;
        bp.tab_page = has_clip_parent ? cu.tab_page : -1;
        std::string err;
        if (app.fne_host.add_unit_with_data(cu.data_type, cu.name, cu.left, cu.top,
                                            std::max<int32_t>(1, cu.width),
                                            std::max<int32_t>(1, cu.height),
                                            cu.properties, err, pid, &bp)) {
            const size_t new_idx = units(app).size() - 1u;
            if (cu.orig_id != 0u) old_to_new_id[cu.orig_id] = units(app)[new_idx].id;
            all_added_indices.push_back(new_idx);
            if (!has_clip_parent) top_added_indices.push_back(new_idx);
        }
    }
    if (all_added_indices.empty()) return false;
    const auto& sel_added = top_added_indices.empty() ? all_added_indices : top_added_indices;
    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    mark_active_form_tab_unsaved(app);
    select_designer_units(app, sel_added, sel_added.front());
    refresh_designer_frame(app);
    const std::string msg = "已粘贴 " + std::to_string(all_added_indices.size()) + " 个组件到设计窗";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}

bool Win32DesignerProvider::capture_undo(const IdeApp& app, const char* label,
                                         core::DesignerFormState& out) const {
    out = {};
    if (!is_ready(app)) return false;
    if (!app.fne_host.export_form_snapshot(out.units) || out.units.empty()) return false;
    out.form_w = std::max<int32_t>(120, app.form_w);
    out.form_h = std::max<int32_t>(100, app.form_h);
    out.units[0].width = out.form_w;
    out.units[0].height = out.form_h;
    for (size_t idx : current_designer_child_selection(app)) {
        if (idx < out.units.size() && out.units[idx].id) out.selected_ids.push_back(out.units[idx].id);
    }
    out.locked_ids.clear();
    for (auto& u : out.units) {
        u.locked = (u.id != 0u && app.locked_unit_ids.count(u.id) != 0u);
        if (u.locked) out.locked_ids.push_back(u.id);
    }
    out.action_label = label ? label : "";
    return true;
}

bool Win32DesignerProvider::restore_undo(IdeApp& app, const core::DesignerFormState& st) const {
    if (is_debug_readonly(app)) return false;
    if (!app.fne_host.core_loaded() || st.units.empty() || app.safe_view_only) return false;
    if (!app.project_doc.loaded && !ensure_project_doc_ready(app)) return false;
    if (app.project_doc.raw.resource.forms.empty()) return false;

    const size_t fi = (app.active_form_index >= 0 &&
                       static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size())
                          ? static_cast<size_t>(app.active_form_index)
                          : 0u;

    for (const auto& u : units(app)) {
        if (u.id != 0u) app.locked_unit_ids.erase(u.id);
    }
    for (const auto& u : app.project_doc.raw.resource.forms[fi].units) {
        if (u.id != 0u) app.locked_unit_ids.erase(u.id);
    }
    std::unordered_set<uint32_t> target_locked(st.locked_ids.begin(), st.locked_ids.end());
    for (uint32_t lid : st.locked_ids) {
        if (lid != 0u) app.locked_unit_ids.insert(lid);
    }

    std::vector<core::FormUnitSnapshot> snaps = st.units;
    snaps[0].width = std::max<int32_t>(120, st.form_w);
    snaps[0].height = std::max<int32_t>(100, st.form_h);
    for (auto& s : snaps) {
        s.locked = (s.id != 0u && target_locked.count(s.id) != 0u);
    }

    std::string err;
    if (!core::sync_form_units_to_project(app.project_doc, fi, snaps, err)) {
        log_out(app, ALG_CONSOLE_WARN, "撤销/重做同步窗体快照失败: " + err);
        return false;
    }

    std::string ferr;
    const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
    app.fne_host.set_grid_options(app.show_grid, app.general_settings.grid_width, app.general_settings.grid_height);
    if (!app.fne_host.load_form_from_project(nh, app.project_doc.raw.resource.forms[fi], ferr)) {
        log_out(app, ALG_CONSOLE_WARN, "撤销/重做重载设计窗体失败: " + ferr);
        return false;
    }

    app.form_w = std::max<int32_t>(120, st.form_w);
    app.form_h = std::max<int32_t>(100, st.form_h);
    if (!units(app).empty()) {
        app.form_title = units(app).front().name;
    }
    app.selected_live_units.clear();
    app.selected_live_unit = 0;
    mark_active_form_tab_unsaved(app);
    sync(app);
    std::vector<size_t> selection;
    const auto& live = units(app);
    for (uint32_t id : st.selected_ids) {
        for (size_t i = 1; i < live.size(); ++i) {
            if (live[i].id == id) { selection.push_back(i); break; }
        }
    }
    select_designer_units(app, std::move(selection));
    if (alg_widget c = active_designer_canvas(app)) alg_widget_invalidate(c);
    return true;
}

//  UniversalDesignerProvider

bool UniversalDesignerProvider::is_ready(const IdeApp& app) const {
    return app.fne_host.core_loaded() && !app.universal.units.empty();
}

bool UniversalDesignerProvider::is_editable(const IdeApp& app) const {
    return using_universal(app) && !app.safe_view_only && !is_debug_readonly(app) && !app.universal.preview;
}

bool UniversalDesignerProvider::supports_preview(const IdeApp&) const {
    return true;
}

DesignerClientSize UniversalDesignerProvider::client_size(const IdeApp& app) const {
    return DesignerClientSize{0, 0, app.form_w, app.form_h};
}

void UniversalDesignerProvider::reset(IdeApp& app) const {
    universal::reset(app);
}

void UniversalDesignerProvider::mount(IdeApp& app, int32_t tab_index) const {
    universal::mount(app, tab_index);
}

void UniversalDesignerProvider::activate(IdeApp& app, int32_t tab_index) const {
    universal::activate(app, tab_index);
}

void UniversalDesignerProvider::sync(IdeApp& app) const {
    universal::sync(app);
}

bool UniversalDesignerProvider::flush_to_doc(IdeApp& app) const {
    if (!app.project_doc.loaded) return false;
    if (app.safe_view_only || is_debug_readonly(app) || app.project_doc.raw.resource.forms.empty()) return true;
    return universal::apply_source(app);
}

const std::vector<FneLiveUnit>& UniversalDesignerProvider::units(const IdeApp& app) const {
    return app.universal.units;
}

bool UniversalDesignerProvider::read_properties(IdeApp& app, size_t unit_index,
                                                std::vector<FnePropertyItem>& out) const {
    return designer_properties(app, unit_index, out);
}

bool UniversalDesignerProvider::apply_property(IdeApp& app, int32_t row, const std::string& value,
                                               uint32_t color_argb) const {
    return universal::apply_property(app, row, value, color_argb);
}

std::vector<core::UnitEventOption> UniversalDesignerProvider::unit_events(IdeApp& app,
                                                                          size_t unit_index) const {
    return universal::unit_events(app, unit_index);
}

bool UniversalDesignerProvider::place_unit(IdeApp& app, const char* comp_name_utf8, uint32_t data_type,
                                           int32_t x, int32_t y, int32_t w, int32_t h,
                                           bool use_default_size, uint32_t) const {
    if (is_debug_readonly(app) || !comp_name_utf8) return false;
    if (use_default_size) default_size_for_component(comp_name_utf8, w, h);
    universal::place(app, data_type, x, y, w, h);
    return true;
}

bool UniversalDesignerProvider::move_unit(IdeApp& app, size_t unit_index,
                                          int32_t x, int32_t y, int32_t w, int32_t h) const {
    return designer_move(app, unit_index, x, y, w, h);
}

bool UniversalDesignerProvider::set_units_zorder(IdeApp& app, const std::vector<size_t>& unit_indices,
                                                 bool bring_to_front) const {
    return universal::set_zorder(app, unit_indices, bring_to_front);
}

void UniversalDesignerProvider::resize_form(IdeApp& app, int32_t w, int32_t h) const {
    universal::resize(app, w, h);
}

bool UniversalDesignerProvider::erase_selected(IdeApp& app) const {
    return universal::erase(app);
}

bool UniversalDesignerProvider::has_clipboard(const IdeApp& app) const {
    return !app.universal.clipboard.empty();
}

bool UniversalDesignerProvider::copy_selected(IdeApp& app, bool cut) const {
    return universal::copy(app, cut);
}

bool UniversalDesignerProvider::paste(IdeApp& app) const {
    return universal::paste(app);
}

bool UniversalDesignerProvider::capture_undo(const IdeApp& app, const char* label,
                                             core::DesignerFormState& out) const {
    out = {};
    if (!is_ready(app)) return false;
    return universal::capture(app, label, out);
}

bool UniversalDesignerProvider::restore_undo(IdeApp& app, const core::DesignerFormState& state) const {
    return universal::restore(app, state);
}

//  MobileNativeDesignerProvider（安卓 Jetpack Compose / 鸿蒙 ArkUI 实时手机画布）

class MobileNativeDesignerProvider final : public IDesignerProvider {
public:
    DesignerKind kind() const noexcept override { return DesignerKind::MobileNative; }
    bool is_ready(const IdeApp& app) const override { return using_mobile_native(app); }
    bool is_editable(const IdeApp& app) const override {
        return using_mobile_native(app) && !is_debug_readonly(app) && !app.safe_view_only;
    }
    bool supports_pages() const noexcept override { return true; }
    bool supports_preview(const IdeApp&) const override { return false; }
    bool supports_layout_modes() const noexcept override { return false; }
    bool supports_touch_sim() const noexcept override { return false; }
    bool supports_presets() const noexcept override { return false; }
    DesignerClientSize client_size(const IdeApp&) const override { return {0, 0, 390, 844}; }

    void reset(IdeApp& app) const override { mobile_designer::reset(app); }
    void mount(IdeApp& app, int32_t tab_index) const override { mobile_designer::mount(app, tab_index); }
    void activate(IdeApp& app, int32_t tab_index) const override { mobile_designer::activate(app, tab_index); }
    void sync(IdeApp& app) const override { mobile_designer::sync(app); }
    bool flush_to_doc(IdeApp& app) const override { return mobile_designer::flush_to_doc(app); }

    const std::vector<FneLiveUnit>& units(const IdeApp& app) const override {
        return mobile_designer::live_units(app);
    }
    bool read_properties(IdeApp& app, size_t unit_index, std::vector<FnePropertyItem>& out) const override {
        app.selected_live_unit = unit_index;
        return mobile_designer::read_selected_properties(app, out);
    }
    bool apply_property(IdeApp& app, int32_t row, const std::string& value, uint32_t) const override {
        const auto* ds = find_designer_subsystem(app);
        if (!ds || row < 0 || static_cast<size_t>(row) >= ds->live_prop_bindings.size()) return false;
        const int32_t pidx = ds->live_prop_bindings[static_cast<size_t>(row)].item.index;
        return mobile_designer::apply_selected_property(app, pidx, value);
    }
    std::vector<core::UnitEventOption> unit_events(IdeApp&, size_t) const override { return {}; }
    bool place_unit(IdeApp& app, const char* comp_name_utf8, uint32_t, int32_t, int32_t, int32_t, int32_t,
                    bool, uint32_t) const override {
        return mobile_designer::insert_widget(app, comp_name_utf8);
    }
    bool move_unit(IdeApp&, size_t, int32_t, int32_t, int32_t, int32_t) const override { return false; }
    void resize_form(IdeApp&, int32_t, int32_t) const override {}
    bool erase_selected(IdeApp& app) const override { return mobile_designer::erase_selected(app); }
    bool has_clipboard(const IdeApp&) const override { return false; }
    bool copy_selected(IdeApp&, bool) const override { return false; }
    bool paste(IdeApp&) const override { return false; }
    bool capture_undo(const IdeApp&, const char*, core::DesignerFormState&) const override { return false; }
    bool restore_undo(IdeApp&, const core::DesignerFormState&) const override { return false; }
};

//  Provider Singletons & Active Dispatch

IDesignerProvider& win32_designer_provider() noexcept {
    static Win32DesignerProvider instance;
    return instance;
}

IDesignerProvider& universal_designer_provider() noexcept {
    static UniversalDesignerProvider instance;
    return instance;
}

IDesignerProvider& mobile_native_designer_provider() noexcept {
    static MobileNativeDesignerProvider instance;
    return instance;
}

IDesignerProvider& active_designer(IdeApp& app) noexcept {
    if (using_mobile_native(app)) return mobile_native_designer_provider();
    return using_universal(app) ? universal_designer_provider() : win32_designer_provider();
}

const IDesignerProvider& active_designer(const IdeApp& app) noexcept {
    if (using_mobile_native(app)) return mobile_native_designer_provider();
    return using_universal(app) ? universal_designer_provider() : win32_designer_provider();
}

} // namespace easycore_ide
