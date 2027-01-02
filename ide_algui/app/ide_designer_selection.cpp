#include "ide_designer_provider.hpp"
#include "ide_designer_internal.hpp"
#include "ide_universal_designer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

namespace easycore_ide {

// ---- 窗体设计器键盘快捷键、事件跳转、多选、锁定、微调、对齐、层次与剪贴板分发 ----

int32_t designer_canvas_handle_key_down(const DesignerCanvasCtx& ctx,
                                        const alg_widget_event_info* info) {
    IdeApp& app = ctx.app;
    if (info->key == ALG_KEY_ESCAPE) {
        bool handled = false;
        if (ctx.st->drag_handle >= 0) { designer_cancel_active_drag(ctx); handled = true; }
        if (!app.armed_tool_name.empty()) { disarm_toolbox_tool(app); handled = true; }
        if (!handled && (!app.selected_live_units.empty() || app.selected_live_unit > 0)) {
            select_designer_units(app, {}, 0);
            handled = true;
        }
        if (handled) return 1;
    }
    if (!ctx.designer.is_ready(app)) return 0;
    // Tab / Shift+Tab：按组件创建/Tab 键序循环切换当前可见设计窗子组件焦点（不抢 Ctrl+Tab 文档切页）
    if (info->key == ALG_KEY_TAB && info->ctrl == 0 && info->alt == 0) {
        const auto& live = ctx.designer.units(app);
        std::vector<size_t> vis_kids;
        vis_kids.reserve(live.size());
        for (size_t i = 1; i < live.size(); ++i) {
            if (live[i].design_visible) vis_kids.push_back(i);
        }
        if (!vis_kids.empty()) {
            const size_t cur = app.selected_live_unit;
            auto it = std::find(vis_kids.begin(), vis_kids.end(), cur);
            size_t next = vis_kids.front();
            if (info->shift != 0) {
                if (it != vis_kids.end() && it != vis_kids.begin()) next = *std::prev(it);
                else next = vis_kids.back();
            } else {
                if (it != vis_kids.end() && std::next(it) != vis_kids.end()) next = *std::next(it);
                else next = vis_kids.front();
            }
            select_designer_units(app, {next}, next);
            alg_widget_invalidate(ctx.self);
        } else {
            select_designer_units(app, {}, 0);
        }
        return 1;
    }
    // Enter：快速打开/生成当前选中组件（或主窗体）的默认事件处理子程序
    if (info->key == ALG_KEY_ENTER && info->ctrl == 0 && info->alt == 0 && info->shift == 0) {
        const auto& live = ctx.designer.units(app);
        const size_t target = (app.selected_live_unit < live.size()) ? app.selected_live_unit : 0u;
        return open_default_unit_event(app, target) ? 1 : 0;
    }
    if (info->key == ALG_KEY_DELETE) {
        return delete_selected_designer_units(app) ? 1 : 0;
    }
    const int32_t step = (info->ctrl != 0) ? 8 : 1;
    if (info->key == ALG_KEY_LEFT)  return nudge_selected_designer_units(app, -step, 0, info->shift != 0) ? 1 : 0;
    if (info->key == ALG_KEY_RIGHT) return nudge_selected_designer_units(app,  step, 0, info->shift != 0) ? 1 : 0;
    if (info->key == ALG_KEY_UP)    return nudge_selected_designer_units(app, 0, -step, info->shift != 0) ? 1 : 0;
    if (info->key == ALG_KEY_DOWN)  return nudge_selected_designer_units(app, 0,  step, info->shift != 0) ? 1 : 0;
    if (info->ctrl != 0) {
        const int32_t vk = info->key_code;
        if (vk == 'A' || vk == 'a') {
            const auto& live = ctx.designer.units(app);
            std::vector<size_t> all_kids;
            for (size_t i = 1; i < live.size(); ++i) {
                if (live[i].design_visible) all_kids.push_back(i);
            }
            if (!all_kids.empty()) {
                select_designer_units(app, std::move(all_kids), 1);
                alg_widget_invalidate(ctx.self);
                return 1;
            }
        } else if (vk == 'C' || vk == 'c') {
            return copy_selected_designer_units(app, false) ? 1 : 0;
        } else if (vk == 'X' || vk == 'x') {
            return copy_selected_designer_units(app, true) ? 1 : 0;
        } else if (vk == 'V' || vk == 'v') {
            return paste_designer_units(app) ? 1 : 0;
        } else if (vk == 'Z' || vk == 'z') {
            return (info->shift != 0 ? designer_redo_cmd(app) : designer_undo_cmd(app)) ? 1 : 0;
        } else if (vk == 'Y' || vk == 'y') {
            return designer_redo_cmd(app) ? 1 : 0;
        }
    }
    return 0;
}

alg_widget resolve_active_form_code_editor(IdeApp& app, bool activate_tab,
                                           int32_t* out_asm_idx,
                                           bool create_if_missing) {
    if (out_asm_idx) *out_asm_idx = -1;
    int32_t asm_idx = -1;
    const bool has_valid_form =
        app.project_doc.loaded && app.active_form_index >= 0 &&
        static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size();
    if (app.project_doc.loaded && !has_valid_form) return 0;
    if (has_valid_form) {
        const auto& raw = app.project_doc.raw;
        const auto index = core::assembly_index_for_form(raw, raw.resource.forms[app.active_form_index]);
        if (index != std::string::npos) asm_idx = static_cast<int32_t>(index);
        if (asm_idx < 0) {
            if (!create_if_missing || app.safe_view_only || is_debug_readonly(app)) {
                return 0;
            }
            size_t created_idx = std::string::npos;
            bool created_now = false;
            if (!core::ensure_form_assembly(app.project_doc.raw,
                                            static_cast<size_t>(app.active_form_index),
                                            created_idx, &created_now)) {
                return 0;
            }
            asm_idx = static_cast<int32_t>(created_idx);
            if (created_now) {
                app.project_doc.dirty = true;
                if (created_idx == 0) {
                    (void)sync_code_main_tab_from_project(app);
                }
                populate_program_tree(app);
                if (created_idx < app.project_doc.raw.program.assemblies.size()) {
                    log_out(app, ALG_CONSOLE_INFO,
                            "已自动创建窗口程序集: " +
                                app.project_doc.raw.program.assemblies[created_idx].name);
                }
            }
        }
    }
    if (out_asm_idx) *out_asm_idx = asm_idx;
    const std::string want_key = (asm_idx > 0)
                                     ? ("code:asm:" + std::to_string(asm_idx))
                                     : std::string("code:main");
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind == DocTabInfo::Kind::Code &&
            (app.doc_list[i].key == want_key || (asm_idx >= 0 && app.doc_list[i].asm_index == asm_idx))) {
            if (asm_idx == 0 && app.has_loaded_project && app.doc_list[i].asm_index < 0) {
                (void)sync_code_main_tab_from_project(app);
            }
            if (activate_tab) reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
            return app.doc_list[i].editor;
        }
    }
    if (activate_tab) {
        if (asm_idx > 0) open_doc_by_key(app, want_key, asm_idx);
        else open_doc_by_key(app, "code:main");
        return app.active_code_editor();
    }
    if (has_valid_form && asm_idx >= 0) {
        // 对应窗口程序集尚未打开为文档页签时返回 0，交由 active_form_assembly_source_utf8 按真实程序集格式化
        return 0;
    }
    // 仅在无已加载工程的演示模式下回退到主编辑器
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.editor != 0) return d.editor;
    }
    return app.code_editor;
}

std::string active_form_assembly_source_utf8(IdeApp& app) {
    int32_t assembly = -1;
    if (alg_widget ed = resolve_active_form_code_editor(app, false, &assembly, false)) {
        return export_code_editor_source_utf8(ed);
    }
    if (assembly >= 0)
        return ec::core::format_assembly_source(app.project_doc.raw, assembly, &app.sdk_meta);
    return {};
}

void select_designer_units(IdeApp& app, std::vector<size_t> units, size_t fallback_primary) {
    auto& designer = active_designer(app);
    const auto& live = designer.units(app);
    std::vector<size_t> clean;
    clean.reserve(units.size());
    for (size_t idx : units) {
        if (idx > 0 && idx < live.size() && std::find(clean.begin(), clean.end(), idx) == clean.end()) {
            clean.push_back(idx);
        }
    }
    app.selected_live_units = std::move(clean);
    const size_t primary = !app.selected_live_units.empty()
        ? app.selected_live_units.front()
        : (fallback_primary < live.size() ? fallback_primary : 0u);
    refresh_prop_target_combo(app, primary);
    if (primary < live.size()) {
        show_unit_type_hint(app, live[primary].data_type, live[primary].type_name);
    }
    if (is_active_tab_form(app)) refresh_locate_toolbar(app);
    if (designer.kind() == DesignerKind::Universal) universal::highlight_selected_in_source(app);
    sync_toolbar_state(app);
    sync_statusbar_context_only(app);
    if (auto canvas = active_designer_canvas(app)) alg_widget_invalidate(canvas);
}

int32_t find_sub_first_body_row(alg_widget ed, int32_t sub_row) {
    if (!ed || sub_row < 0) return -1;
    const int32_t rows = algui_code_editor_row_count(ed);
    for (int32_t k = sub_row + 1; k < rows; ++k) {
        const int32_t kind = algui_code_editor_row_decl_kind(ed, k);
        if (kind == ALGUI_CODE_DECL_PARAM || kind == ALGUI_CODE_DECL_LOCAL) continue;
        if (kind == ALGUI_CODE_DECL_NONE) return k;
        break;
    }
    return -1;
}

bool focus_or_append_event_handler(IdeApp& app, const std::string& handler_name, const std::string& decl_block) {
    if (handler_name.empty()) return false;
    int32_t asm_idx = -1;
    alg_widget ed = resolve_active_form_code_editor(app, /*activate_tab=*/true, &asm_idx,
                                                    /*create_if_missing=*/!decl_block.empty());
    if (!ed) return false;

    auto focus_handler_body = [&](int32_t sub_row) {
        int32_t body_r = find_sub_first_body_row(ed, sub_row);
        if (body_r < 0 && !is_debug_readonly(app)) {
            // 若旧子程序缺少可编辑代码行，自动在其参数/局部变量后补一行空白语句
            algui_code_editor_focus_cell(ed, sub_row, 0, 0);
            (void)algui_code_editor_exec_action(ed, ALGUI_CODE_ACT_INSERT_LINE_BELOW, 0);
            body_r = find_sub_first_body_row(ed, sub_row);
        }
        const int32_t focus_r = (body_r >= 0) ? body_r : sub_row;
        algui_code_editor_scroll_to_row(ed, sub_row);
        if (focus_r != sub_row) algui_code_editor_scroll_to_row(ed, focus_r);
        algui_code_editor_focus_cell(ed, focus_r, 0, 1);
    };

    // 1) 若已存在该事件处理子程序，直接滚动并定位到函数体首行进入可输入状态（不重复创建）
    const int32_t rows = algui_code_editor_row_count(ed);
    for (int32_t r = 0; r < rows; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_SUB) continue;
        const char* cname = algui_code_editor_cell_text(ed, r, 0);
        if (cname && handler_name == cname) {
            focus_handler_body(r);
            refresh_locate_toolbar(app);
            refresh_prop_event_combo(app);
            sync_status_and_title(app, ("已转到事件子程序: " + handler_name).c_str());
            return true;
        }
    }

    // 2) 不存在则追加新事件处理子程序，并直接落光标到函数体首行可编辑状态
    if (decl_block.empty() || is_debug_readonly(app)) return false;
    if (!append_decl_row_in_editor(app, ed, decl_block, ALGUI_CODE_DECL_SUB, /*start_edit_name=*/false)) {
        return false;
    }
    const int32_t new_rows = algui_code_editor_row_count(ed);
    for (int32_t r = new_rows - 1; r >= 0; --r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
            const char* cname = algui_code_editor_cell_text(ed, r, 0);
            if (cname && handler_name == cname) {
                focus_handler_body(r);
                break;
            }
        }
    }
    refresh_locate_toolbar(app);
    refresh_prop_event_combo(app);
    log_out(app, ALG_CONSOLE_INFO, "已生成事件处理子程序: " + handler_name);
    sync_status_and_title(app, ("已生成事件子程序: " + handler_name).c_str());
    return true;
}

bool open_or_create_unit_event(IdeApp& app, size_t unit_index, const core::UnitEventOption& ev) {
    if (ev.is_separator || ev.name.empty()) return false;
    auto& designer = active_designer(app);
    const auto& units = designer.units(app);
    const bool portable = (designer.kind() == DesignerKind::Universal);
    if ((!portable && !app.fne_host.core_loaded()) || unit_index >= units.size()) return false;
    if (portable && app.universal.source_dirty) {
        sync_status_and_title(app, "请先应用或重置源码面板中的修改");
        return false;
    }
    const auto& unit = units[unit_index];
    const auto name = core::event_handler_name(unit.name, ev.name);
    auto source = core::build_event_handler_sub_source(unit.name, ev, app.sdk_meta);
    if (portable && unit_index == 0 && ev.return_type == edk::abi::sdt_bool) source += "返回 (真)\n";
    return focus_or_append_event_handler(app, name, source);
}

bool open_default_unit_event(IdeApp& app, size_t unit_index) {
    auto& designer = active_designer(app);
    const auto& units = designer.units(app);
    if (unit_index >= units.size()) return false;
    const bool portable = (designer.kind() == DesignerKind::Universal);
    if (portable && unit_index == 0) {
        const auto options = designer.unit_events(app, 0);
        return !options.empty() && open_or_create_unit_event(app, 0, options.front());
    }
    if (!portable && !app.fne_host.core_loaded()) return false;
    const auto& u = units[unit_index];
    core::UnitEventOption ev;
    if (!core::find_default_unit_event(app.sdk_meta, u.data_type, u.name, ev)) {
        return false;
    }
    return open_or_create_unit_event(app, unit_index, ev);
}

bool open_or_create_menu_click_event(IdeApp& app, const std::string& menu_name) {
    if (menu_name.empty()) return false;
    core::UnitEventOption ev;
    ev.name = "被选择";
    const std::string hname = core::event_handler_name(menu_name, ev.name);
    const std::string block = core::build_event_handler_sub_source(menu_name, ev, app.sdk_meta);
    return focus_or_append_event_handler(app, hname, block);
}

std::vector<size_t> current_designer_child_selection(const IdeApp& app) {
    const auto& units = active_designer(app).units(app);
    std::vector<size_t> sel;
    for (size_t idx : app.selected_live_units) {
        if (idx > 0 && idx < units.size() && std::find(sel.begin(), sel.end(), idx) == sel.end()) {
            sel.push_back(idx);
        }
    }
    if (sel.empty() && app.selected_live_unit > 0 && app.selected_live_unit < units.size()) {
        sel.push_back(app.selected_live_unit);
    }
    return sel;
}

bool delete_selected_designer_units(IdeApp& app) {
    return active_designer(app).erase_selected(app);
}

bool copy_selected_designer_units(IdeApp& app, bool cut) {
    return active_designer(app).copy_selected(app, cut);
}

bool paste_designer_units(IdeApp& app) {
    return active_designer(app).paste(app);
}

void set_selected_units_locked(IdeApp& app, bool lock_state) {
    if (is_debug_readonly(app)) return;
    const auto sel = current_designer_child_selection(app);
    const auto& units = active_designer(app).units(app);
    if (sel.empty()) return;
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, lock_state ? "锁定组件" : "解除锁定", before_st);
    size_t changed = 0;
    for (size_t idx : sel) {
        if (idx == 0 || idx >= units.size()) continue;
        const uint32_t uid = units[idx].id;
        if (lock_state) {
            if (app.locked_unit_ids.insert(uid).second) ++changed;
        } else {
            if (app.locked_unit_ids.erase(uid) > 0) ++changed;
        }
    }
    if (changed > 0) {
        if (has_before) push_captured_designer_undo(app, std::move(before_st));
        mark_active_form_tab_unsaved(app);
    }
    sync_toolbar_state(app);
    if (alg_widget c = active_designer_canvas(app)) alg_widget_invalidate(c);
    sync_status_and_title(app, lock_state ? "已锁定选中的组件（空心手柄，不可拖动/改尺寸）"
                                          : "已解除选中组件的锁定状态");
}

bool nudge_selected_designer_units(IdeApp& app, int32_t dx, int32_t dy, bool resize_mode) {
    if (is_debug_readonly(app)) return false;
    const auto sel = current_designer_child_selection(app);
    if (sel.empty()) return false;
    auto& designer = active_designer(app);
    const auto units = designer.units(app);
    std::vector<IDesignerProvider::UnitMoveReq> batch;
    batch.reserve(sel.size());
    std::vector<uint32_t> moved_ids;
    moved_ids.reserve(sel.size());
    for (size_t idx : sel) {
        if (idx == 0 || idx >= units.size() || is_designer_unit_locked(app, idx)) continue;
        if (!resize_mode && unit_has_ancestor_in_selection(units, idx, sel)) continue;
        const auto& u = units[idx];
        int32_t nl = u.left, nt = u.top, nw = u.width, nh = u.height;
        if (resize_mode) {
            nw = std::max<int32_t>(12, nw + dx);
            nh = std::max<int32_t>(12, nh + dy);
        } else {
            nl = std::max<int32_t>(0, nl + dx);
            nt = std::max<int32_t>(0, nt + dy);
        }
        if (nl == u.left && nt == u.top && nw == u.width && nh == u.height) continue;
        batch.push_back(IDesignerProvider::UnitMoveReq{idx, nl, nt, nw, nh});
        moved_ids.push_back(u.id);
    }
    if (batch.empty()) return false;

    // 连续按住方向键微调（450ms 内同一批组件与模式）合并为单条撤销记录，避免每次按键都触发整窗体 72+ 控件 ExportSnapshot IPC
    auto& nudge = ensure_designer_subsystem(app).nudge_coalesce;
    const uint32_t cur_fid = active_designer_form_id(app);
    const auto now = std::chrono::steady_clock::now();
    bool can_coalesce_undo = false;
    if (cur_fid != 0u && cur_fid == nudge.form_id && resize_mode == nudge.resize_mode &&
        moved_ids == nudge.unit_ids && nudge.timestamp.time_since_epoch().count() != 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - nudge.timestamp).count() <= 450) {
        if (auto it = app.designer_undo.find(cur_fid); it != app.designer_undo.end() && it->second.can_undo()) {
            can_coalesce_undo = true;
        }
    }

    core::DesignerFormState before_st;
    const bool has_before = !can_coalesce_undo &&
        capture_current_designer_state(app, resize_mode ? "调整组件尺寸" : "移动组件", before_st);
    const bool changed = designer.move_units_batch(app, batch);
    if (changed) {
        if (has_before) push_captured_designer_undo(app, std::move(before_st));
        nudge.form_id = cur_fid;
        nudge.resize_mode = resize_mode;
        nudge.unit_ids = std::move(moved_ids);
        nudge.timestamp = now;
        mark_active_form_tab_unsaved(app);
        refresh_designer_frame(app);
        refresh_fne_property_grid_geometry(app);
        sync_status_and_title(app);
    }
    return changed;
}

bool apply_designer_alignment(IdeApp& app, core::DesignerAlignOp op) {
    if (is_debug_readonly(app)) return false;
    const auto raw_sel = current_designer_child_selection(app);
    std::vector<size_t> sel;
    for (size_t idx : raw_sel) {
        if (!is_designer_unit_locked(app, idx)) sel.push_back(idx);
    }
    if (sel.empty()) {
        sync_status_and_title(app, raw_sel.empty() ? "请先在设计窗中选中至少一个子组件"
                                                   : "所选组件已锁定，无法对齐布局");
        return false;
    }
    auto& designer = active_designer(app);
    const auto units = designer.units(app);
    std::vector<core::DesignerRect> rects;
    rects.reserve(units.size());
    for (const auto& u : units) rects.push_back({u.left, u.top, u.width, u.height});

    const DesignerClientSize cli = designer.client_size(app);
    const int32_t client_w = (cli.width > 0) ? cli.width : std::max<int32_t>(60, app.form_w - 16);
    const int32_t client_h = (cli.height > 0) ? cli.height : std::max<int32_t>(40, app.form_h - 39);
    if (!core::compute_designer_alignment(op, client_w, client_h, rects, sel, 8, 8)) {
        sync_status_and_title(app, sel.size() < 2 ? "该对齐/等尺寸操作需要同时选中 2 个以上组件（Ctrl+点选或框选）"
                                                  : "当前组件已对齐，无需调整");
        return false;
    }
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, "对齐布局", before_st);
    std::vector<IDesignerProvider::UnitMoveReq> batch;
    batch.reserve(sel.size());
    for (size_t idx : sel) {
        if (idx == 0 || idx >= rects.size()) continue;
        const auto& r = rects[idx];
        batch.push_back(IDesignerProvider::UnitMoveReq{idx, r.left, r.top, r.width, r.height});
    }
    const bool any = designer.move_units_batch(app, batch);
    if (any) {
        if (has_before) push_captured_designer_undo(app, std::move(before_st));
        mark_active_form_tab_unsaved(app);
        refresh_designer_frame(app);
        refresh_fne_property_grid_geometry(app);
        sync_status_and_title(app, ("已对选中的 " + std::to_string(sel.size()) + " 个组件执行布局对齐").c_str());
    }
    return any;
}

bool reorder_selected_designer_units_zorder(IdeApp& app, bool bring_to_front) {
    if (is_debug_readonly(app) || app.safe_view_only) return false;
    auto& designer = active_designer(app);
    if (!designer.is_ready(app) || !designer.is_editable(app)) return false;
    const auto raw_sel = current_designer_child_selection(app);
    std::vector<size_t> sel;
    sel.reserve(raw_sel.size());
    for (size_t idx : raw_sel) {
        if (!is_designer_unit_locked(app, idx)) sel.push_back(idx);
    }
    if (sel.empty()) {
        sync_status_and_title(app, raw_sel.empty() ? "请先在设计窗中选中至少一个子组件"
                                                   : "所选组件已锁定，无法调整层次");
        return false;
    }
    const char* action_label = bring_to_front ? "移到最顶层" : "移到最底层";
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, action_label, before_st);
    if (!designer.set_units_zorder(app, sel, bring_to_front)) {
        return false;
    }
    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    mark_active_form_tab_unsaved(app);
    if (designer.kind() == DesignerKind::Win32) {
        refresh_designer_frame(app);
    }
    if (alg_widget c = active_designer_canvas(app)) alg_widget_invalidate(c);
    sync_status_and_title(app, bring_to_front ? "已将选中的组件移到最顶层"
                                              : "已将选中的组件移到最底层");
    return true;
}

// 编辑命令只作用于当前可见页。
const DocTabInfo* current_editor_tab(const IdeApp& app) {
    if (app.empty_workspace || !app.doc_tabs) return nullptr;
    const int i = algui_tab_selected(app.doc_tabs);
    if (i < 0 || static_cast<size_t>(i) >= app.doc_list.size() || is_doc_tab_hidden(app, i)) return nullptr;
    const auto& tab = app.doc_list[static_cast<size_t>(i)];
    return tab.kind == DocTabInfo::Kind::Code && tab.editor ? &tab : nullptr;
}

void edit_clipboard_copy(IdeApp& app) {
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            (void)algui_edit_box_copy(focused);
            return;
        }
        if (focused != 0 && focused == app.prop_grid) {
            (void)copy_prop_grid_row_value(app, algui_prop_grid_selected(app.prop_grid));
            return;
        }
    }
    const auto* tab = current_editor_tab(app);
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) { (void)copy_selected_designer_units(app, false); return; }
    const alg_widget ce = tab->editor;
    if (algui_code_editor_copy_selection(ce)) {
        const int32_t nsel = algui_code_editor_selected_row_count(ce);
        if (nsel > 0) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "已复制选中的 %d 行代码到剪贴板", nsel);
            sync_status_and_title(app, buf);
        } else {
            sync_status_and_title(app, "已复制代码文本到剪贴板");
        }
    }
}

void edit_clipboard_cut(IdeApp& app) {
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            (void)algui_edit_box_cut(focused);
            return;
        }
    }
    if (is_debug_readonly(app) || app.safe_view_only) return;
    const auto* tab = current_editor_tab(app);
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) { (void)copy_selected_designer_units(app, true); return; }
    const alg_widget ce = tab->editor;
    const int32_t nsel = algui_code_editor_selected_row_count(ce);
    if (algui_code_editor_cut_selection(ce)) {
        mark_code_editor_unsaved(app, ce);
        if (nsel > 0) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "已剪切选中的 %d 行代码", nsel);
            sync_status_and_title(app, buf);
        } else {
            sync_status_and_title(app, "已剪切代码文本");
        }
    }
}

void edit_clipboard_paste(IdeApp& app) {
    const auto* tab = current_editor_tab(app);
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            bool in_code_editor = false;
            if (tab && tab->editor) {
                for (alg_widget cur = focused; cur != 0; cur = alg_widget_parent(cur)) {
                    if (cur == tab->editor) {
                        in_code_editor = true;
                        break;
                    }
                }
            }
            if (!in_code_editor) {
                (void)algui_edit_box_paste(focused);
                return;
            }
        }
    }
    if (is_debug_readonly(app) || app.safe_view_only) return;
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) { (void)paste_designer_units(app); return; }
    const alg_widget ce = tab->editor;
    if (try_smart_paste_in_editor(app, ce)) return;
    if (algui_code_editor_paste_selection(ce)) {
        mark_code_editor_unsaved(app, ce);
        sync_status_and_title(app, "已粘贴剪贴板代码");
    }
}

void edit_select_all(IdeApp& app) {
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            (void)algui_edit_box_select_all(focused);
            return;
        }
    }
    const auto* tab = current_editor_tab(app);
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) {
        const auto& live = active_designer(app).units(app);
        std::vector<size_t> all_kids;
        for (size_t i = 1; i < live.size(); ++i) {
            if (live[i].design_visible) all_kids.push_back(i);
        }
        if (!all_kids.empty()) {
            select_designer_units(app, std::move(all_kids), 1);
            sync_status_and_title(app, ("已全选设计窗中的 " + std::to_string(app.selected_live_units.size()) + " 个组件").c_str());
        }
        return;
    }
    const alg_widget ce = tab->editor;
    algui_code_editor_select_all(ce);
    const int32_t nsel = algui_code_editor_selected_row_count(ce);
    char buf[96];
    std::snprintf(buf, sizeof(buf), "已全选当前代码页（共 %d 行）", nsel);
    sync_status_and_title(app, buf);
}

void edit_delete_selection(IdeApp& app) {
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            (void)algui_edit_box_delete(focused);
            return;
        }
    }
    if (is_debug_readonly(app) || app.safe_view_only) return;
    const auto* tab = current_editor_tab(app);
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) { (void)delete_selected_designer_units(app); return; }
    const alg_widget ce = tab->editor;
    if (algui_code_editor_delete_selection(ce)) {
        mark_code_editor_unsaved(app, ce);
        sync_status_and_title(app, "已删除选中的代码行");
    }
}

} // namespace easycore_ide
