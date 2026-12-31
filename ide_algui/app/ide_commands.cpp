#include "ide_ai_panel.hpp"
#include "ide_app.hpp"
#include "ide_core/ide_text_utils.hpp"

namespace easycore_ide {

void reload_open_constants_tab(IdeApp& app);
void reload_open_resources_tab(IdeApp& app);
uint32_t resolve_resource_id_at_row(IdeApp& app, alg_widget ed, int32_t row);


// ---- 原版易语言 / MFC & VS 2026 IDE 级快捷键命令实现 --------------------------

bool append_decl_row_in_editor(IdeApp& app,
                               alg_widget ed,
                               const std::string& decl_block_utf8,
                               int32_t focus_decl_kind,
                               bool start_edit_name) {
    if (app.debug_readonly) return false;
    if (!ed) return false;
    std::string src = export_code_editor_source_utf8(ed);
    if (!src.empty() && src.back() != '\n') src.push_back('\n');
    src += decl_block_utf8;
    if (!src.empty() && src.back() != '\n') src.push_back('\n');

    int32_t err_ln = 0;
    if (!algui_code_editor_replace_source_undoable(ed, src.c_str(), &err_ln)) {
        log_out(app, ALG_CONSOLE_WARN, "插入声明行失败（语法行 " + std::to_string(err_ln) + "）");
        return false;
    }
    mark_code_editor_unsaved(app, ed);

    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t target_row = rc - 1;
    if (focus_decl_kind != ALGUI_CODE_DECL_NONE) {
        for (int32_t r = rc - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) == focus_decl_kind) {
                target_row = r;
                break;
            }
        }
    }
    if (target_row >= 0 && target_row < rc) {
        algui_code_editor_scroll_to_row(ed, target_row);
        algui_code_editor_focus_cell(ed, target_row, 0, start_edit_name ? 1 : 0);
    }
    refresh_locate_toolbar(app);
    return true;
}


std::string next_unique_decl_name(std::string_view src, const char* prefix) {
    for (int i = 1; i < 1000; ++i) {
        std::string cand = std::string(prefix) + std::to_string(i);
        if (src.find(cand) == std::string_view::npos) return cand;
    }
    return std::string(prefix) + "_新";
}


void insert_global_var_cmd(IdeApp& app) {
    if (app.debug_readonly) return;
    open_doc_by_key(app, "code:globals");
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    const std::string cur_src = export_code_editor_source_utf8(ed);
    const std::string nm = next_unique_decl_name(cur_src, "全局变量");
    const std::string decl = app.general_settings.decl_insert_with_defaults
        ? (".全局变量 " + nm + ", 整数型\n")
        : (".全局变量 " + nm + "\n");
    if (append_decl_row_in_editor(app, ed, decl, ALGUI_CODE_DECL_GLOBAL, true)) {
        log_out(app, ALG_CONSOLE_INFO, "已插入新全局变量: " + nm);
        sync_status_and_title(app, ("已插入新全局变量: " + nm).c_str());
    }
}


void insert_constant_cmd(IdeApp& app) {
    if (app.debug_readonly) return;
    open_doc_by_key(app, "code:constants");
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    const std::string cur = export_code_editor_source_utf8(ed);
    const std::string nm = next_unique_decl_name(cur, "常量");
    const std::string decl = app.general_settings.decl_insert_with_defaults
        ? (".常量 " + nm + ", \"\"\n")
        : (".常量 " + nm + "\n");
    if (append_decl_row_in_editor(app, ed, decl, ALGUI_CODE_DECL_CONSTANT, true)) {
        log_out(app, ALG_CONSOLE_INFO, "已插入新常量: " + nm);
        sync_status_and_title(app, ("已插入新常量: " + nm).c_str());
    }
}


void insert_long_text_constant_cmd(IdeApp& app) {
    if (app.debug_readonly) return;
    open_doc_by_key(app, "code:constants");
    if (!ensure_project_doc_ready(app)) return;
    (void)sync_all_code_editors_to_doc(app);
    auto& raw_proj = app.project_doc.raw;
    const std::string cname = core::generate_unique_res_name(
        raw_proj, edk::ids::ResourceKind::Constant, "常量");
    uint32_t max_serial = raw_proj.program.allocatedId;
    for (const auto& existing_c : raw_proj.resource.constants) {
        const uint32_t low = existing_c.id & 0x00FFFFFFu;
        if (low >= max_serial) max_serial = low + 1u;
    }
    if (max_serial == 0u) max_serial = 1u;
    eobjparse::sections::ResourceConstant rc;
    rc.id = edk::ids::SetLow24((1u << 28u) | edk::ids::kKindResource, max_serial);
    raw_proj.program.allocatedId = max_serial + 1u;
    rc.kind = edk::ids::ResourceKind::Constant;
    rc.type = eobjparse::sections::kConstantLongTextFlag;
    rc.hidden = false;
    rc.name = cname;
    rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
    rc.decodedValue.text.clear();
    rc.decodedValue.textHasNul = true;
    rc.decodedValue.textLengthZero = false;
    rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, raw_proj.Charset());
    rc.complete = true;
    raw_proj.resource.constants.push_back(std::move(rc));
    raw_proj.resource.rawConstantCollection.clear();
    raw_proj.resource.present = true;
    app.project_doc.dirty = true;
    populate_program_tree(app);
    reload_open_constants_tab(app);
    if (alg_widget ed = app.active_code_editor()) {
        const int32_t rc_n = algui_code_editor_row_count(ed);
        for (int32_t r = rc_n - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_CONSTANT) continue;
            const char* n0 = algui_code_editor_cell_text(ed, r, 0);
            if (n0 && core::trim_ascii_sv(n0) == cname) {
                algui_code_editor_scroll_to_row(ed, r);
                algui_code_editor_focus_cell(ed, r, 1, 0);
                break;
            }
        }
    }
    const std::string msg = "已新建长文本常量「" + cname + "」(双击常量值编辑文本)";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


void insert_binary_resource_cmd(IdeApp& app, edk::ids::ResourceKind kind, int32_t after_row) {
    if (app.debug_readonly || app.safe_view_only) return;
    if (kind != edk::ids::ResourceKind::Picture && kind != edk::ids::ResourceKind::Sound) return;
    open_doc_by_key(app, "code:resources");
    if (!ensure_project_doc_ready(app)) return;
    uint32_t anchor_id = 0u;
    if (after_row >= 0) {
        if (alg_widget ed = app.active_code_editor()) {
            anchor_id = resolve_resource_id_at_row(app, ed, after_row);
        }
    }
    (void)sync_all_code_editors_to_doc(app);
    auto& raw_proj = app.project_doc.raw;
    const bool is_sound = (kind == edk::ids::ResourceKind::Sound);
    const std::string rname = core::generate_unique_res_name(raw_proj, kind, "资源_");
    uint32_t max_serial = raw_proj.program.allocatedId;
    for (const auto& existing_c : raw_proj.resource.constants) {
        const uint32_t low = existing_c.id & 0x00FFFFFFu;
        if (low >= max_serial) max_serial = low + 1u;
    }
    if (max_serial == 0u) max_serial = 1u;
    eobjparse::sections::ResourceConstant rc;
    const uint32_t hi = is_sound ? ((3u << 28u) | edk::ids::kKindResource)
                                 : ((2u << 28u) | edk::ids::kKindResource);
    rc.id = edk::ids::SetLow24(hi, max_serial);
    raw_proj.program.allocatedId = max_serial + 1u;
    rc.kind = kind;
    rc.type = 0;
    rc.hidden = false;
    rc.name = rname;
    rc.decodedValue = eobjparse::sections::ConstantValue{};
    rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
    rc.decodedValue.binary.clear();
    rc.rawValue = eobjparse::sections::EncodeConstantValue(rc.decodedValue, raw_proj.Charset());
    rc.rawBody.clear();
    rc.complete = true;
    bool inserted_after_anchor = false;
    if (anchor_id != 0u) {
        auto& vec = raw_proj.resource.constants;
        for (auto it = vec.begin(); it != vec.end(); ++it) {
            if (it->id == anchor_id) {
                vec.insert(std::next(it), std::move(rc));
                inserted_after_anchor = true;
                break;
            }
        }
    }
    if (!inserted_after_anchor) raw_proj.resource.constants.push_back(std::move(rc));
    raw_proj.resource.rawConstantCollection.clear();
    raw_proj.resource.present = true;
    app.project_doc.dirty = true;
    populate_program_tree(app);
    reload_open_resources_tab(app);
    if (alg_widget ed = app.active_code_editor()) {
        const int32_t rc_n = algui_code_editor_row_count(ed);
        for (int32_t r = rc_n - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_RESOURCE) continue;
            const char* n0 = algui_code_editor_cell_text(ed, r, 0);
            if (n0 && core::trim_ascii_sv(n0) == rname) {
                algui_code_editor_scroll_to_row(ed, r);
                algui_code_editor_focus_cell(ed, r, 1, 0);
                break;
            }
        }
    }
    const std::string msg = std::string("已新建资源「") + rname + "」(双击内容导入/编辑)";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}

void insert_datatype_cmd(IdeApp& app) {
    if (app.debug_readonly) return;
    open_doc_by_key(app, "code:datatypes");
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    const std::string cur = export_code_editor_source_utf8(ed);
    const std::string nm = next_unique_decl_name(cur, "数据类型");
    const std::string decl = app.general_settings.decl_insert_with_defaults
        ? ("\n.数据类型 " + nm + "\n    .成员 成员1, 整数型\n")
        : ("\n.数据类型 " + nm + "\n");
    if (append_decl_row_in_editor(app, ed, decl, ALGUI_CODE_DECL_DATA_TYPE, true)) {
        log_out(app, ALG_CONSOLE_INFO, "已插入新数据类型: " + nm);
        sync_status_and_title(app, ("已插入新数据类型: " + nm).c_str());
    }
}


void insert_dll_cmd(IdeApp& app) {
    if (app.debug_readonly) return;
    open_doc_by_key(app, "code:dll");
    alg_widget ed = app.active_code_editor();
    if (!ed) return;
    const std::string cur = export_code_editor_source_utf8(ed);
    const std::string nm = next_unique_decl_name(cur, "动态库命令");
    if (append_decl_row_in_editor(
            app, ed, "\n.DLL命令 " + nm + "\n.DLL库 \n.DLL入口 \n",
            ALGUI_CODE_DECL_DLL_CMD, true)) {
        log_out(app, ALG_CONSOLE_INFO, "已插入新动态库命令: " + nm);
        sync_status_and_title(app, ("已插入新动态库命令: " + nm).c_str());
    }
}


void insert_current_unit_cmd(IdeApp& app) {
    if (app.debug_readonly) return;
    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    std::string key;
    bool is_form = false;
    if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size()) {
        key = app.doc_list[static_cast<size_t>(sel)].key;
        is_form = (app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form);
    }
    if (key == "code:globals") {
        insert_global_var_cmd(app);
        return;
    }
    if (key == "code:datatypes") {
        insert_datatype_cmd(app);
        return;
    }
    if (key == "code:constants") {
        insert_constant_cmd(app);
        return;
    }
    if (key == "code:resources") {
        insert_binary_resource_cmd(app, edk::ids::ResourceKind::Picture);
        return;
    }
    if (key == "code:dll") {
        insert_dll_cmd(app);
        return;
    }

    // 程序集代码页或窗体页：插入新子程序
    if (is_form) {
        select_doc_tab(app, std::clamp(app.last_code_tab_index, 1,
            std::max<int32_t>(1, static_cast<int32_t>(app.doc_list.size()) - 1)));
    }
    if (app.has_loaded_project) {
        insert_subprogram_cmd(app);
    } else if (alg_widget ed = app.active_code_editor()) {
        const std::string cur = export_code_editor_source_utf8(ed);
        const std::string nm = next_unique_decl_name(cur, "子程序");
        if (append_decl_row_in_editor(app, ed,
                "\n.子程序 " + nm + "\n\n返回 ()\n",
                ALGUI_CODE_DECL_SUB, true)) {
            log_out(app, ALG_CONSOLE_INFO, "已插入新子程序: " + nm);
            sync_status_and_title(app, ("已插入新子程序: " + nm).c_str());
        }
    }
}


void toggle_breakpoint_cmd(IdeApp& app, alg_widget ed) {
    if (!ed) ed = app.active_code_editor();
    if (!ed) return;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (rc <= 0) return;
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    if (r < 0 || r >= rc) r = 0;
    const uint32_t cur = algui_code_editor_row_flags(ed, r);
    const bool already_set = (cur & ALGUI_CODE_ROW_BREAKPOINT) != 0;
    if (!already_set) {
        const bool is_stmt = algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_NONE;
        const char* cell0 = algui_code_editor_cell_text(ed, r, 0);
        std::string_view sv = cell0 ? std::string_view(cell0) : std::string_view{};
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
        if (!is_stmt || sv.empty() || sv.front() == '\'') {
            sync_status_and_title(app, "只能在可执行语句行设置断点");
            return;
        }
    }
    const uint32_t next = cur ^ ALGUI_CODE_ROW_BREAKPOINT;
    algui_code_editor_set_row_flags(ed, r, next);
    const bool set = (next & ALGUI_CODE_ROW_BREAKPOINT) != 0;
    sync_live_breakpoint_for_row(app, ed, r, set);
    const std::string msg = std::string(set ? "已设置断点: 第 " : "已移除断点: 第 ") +
                            std::to_string(r + 1) + " 行";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


void clear_all_breakpoints_cmd(IdeApp& app, alg_widget ed) {
    int32_t cleared = 0;
    auto clear_ed = [&](alg_widget w) {
        if (!w) return;
        const int32_t rc = algui_code_editor_row_count(w);
        for (int32_t r = 0; r < rc; ++r) {
            const uint32_t fl = algui_code_editor_row_flags(w, r);
            if (fl & ALGUI_CODE_ROW_BREAKPOINT) {
                algui_code_editor_set_row_flags(w, r, fl & ~ALGUI_CODE_ROW_BREAKPOINT);
                sync_live_breakpoint_for_row(app, w, r, false);
                ++cleared;
            }
        }
    };
    bool hit_ed = false;
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.editor) {
            clear_ed(d.editor);
            if (d.editor == ed) hit_ed = true;
        }
    }
    if (ed && !hit_ed) clear_ed(ed);
    app.debug_cond_bps.clear();
    app.debug_session.clear_breakpoint_conditions();
    const std::string msg = "已清除全部代码页断点（共 " + std::to_string(cleared) + " 处）";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


void toggle_bookmark_cmd(IdeApp& app, alg_widget ed) {
    if (!ed) ed = app.active_code_editor();
    if (!ed) return;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (rc <= 0) return;
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    if (r < 0 || r >= rc) r = 0;
    const uint32_t next = algui_code_editor_row_flags(ed, r) ^ ALGUI_CODE_ROW_BOOKMARK;
    algui_code_editor_set_row_flags(ed, r, next);
    const bool set = (next & ALGUI_CODE_ROW_BOOKMARK) != 0;
    const std::string msg = std::string(set ? "已设置书签: 第 " : "已取消书签: 第 ") +
                            std::to_string(r + 1) + " 行";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


core::IdeNavLocation capture_current_nav_location(const IdeApp& app) {
    core::IdeNavLocation loc{};
    if (!app.doc_tabs || app.doc_list.empty()) return loc;
    const int32_t sel = algui_tab_selected(app.doc_tabs);
    if (sel < 0 || static_cast<size_t>(sel) >= app.doc_list.size()) return loc;
    const auto& tab = app.doc_list[static_cast<size_t>(sel)];
    loc.tab_key = tab.key;
    loc.asm_index = tab.asm_index;
    if (tab.kind == DocTabInfo::Kind::Form) {
        loc.form_index = tab.form_index >= 0 ? tab.form_index : std::max<int32_t>(0, app.active_form_index);
        const auto& units = active_designer(app).units(app);
        if (app.selected_live_unit < units.size()) {
            loc.unit_id = units[app.selected_live_unit].id;
        }
    } else {
        loc.form_index = -1;
        alg_widget ce = tab.editor ? tab.editor : app.code_editor;
        if (ce) {
            int32_t r = -1, c = 0;
            if (algui_code_editor_active_cell(ce, &r, &c) && r >= 0) {
                loc.row = r;
                loc.col = std::max(0, c);
            } else if (app.last_caret_row >= 0) {
                loc.row = app.last_caret_row;
                loc.col = std::max(0, app.last_caret_col);
            } else {
                loc.row = 0;
                loc.col = 0;
            }
        }
    }
    return loc;
}


void bind_active_locate_bar(IdeApp& app, int32_t tab_idx) {
    if (tab_idx < 0 && app.doc_tabs) tab_idx = algui_tab_selected(app.doc_tabs);
    if (tab_idx >= 0 && static_cast<size_t>(tab_idx) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(tab_idx)].nav_obj_cb != 0 &&
        app.doc_list[static_cast<size_t>(tab_idx)].nav_sub_cb != 0) {
        app.locate_obj_cb = app.doc_list[static_cast<size_t>(tab_idx)].nav_obj_cb;
        app.locate_sub_cb = app.doc_list[static_cast<size_t>(tab_idx)].nav_sub_cb;
        return;
    }
    for (const auto& d : app.doc_list) {
        if (d.nav_obj_cb != 0 && d.nav_sub_cb != 0) {
            app.locate_obj_cb = d.nav_obj_cb;
            app.locate_sub_cb = d.nav_sub_cb;
            return;
        }
    }
    app.locate_obj_cb = 0;
    app.locate_sub_cb = 0;
}


void mount_doc_nav_bar(IdeApp& app, alg_widget page, DocTabInfo& info) {
    if (!page || !app.engine) return;
    alg_widget host = algui::column(algui::Ui(page)).gap(0.0f).handle();
    algui::layout_item(host).height(20.0f);
    auto doc = std::make_shared<algui::DeclDoc>(mount_decl_panel(app.engine, host, kLocateBarJson));
    // 头栏底部 1px 细线：用 algui.row（自定义绘制背景）而不是空 label（Label 不画背景且空文本直接返回）
    alg_widget bline = algui::row(algui::Ui(page)).handle();
    alg_widget_set_style_number(bline, ALG_STYLE_PADDING_X, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bline, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bline, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(bline, ALG_STYLE_BACKGROUND,
        app.light_theme ? alg_color{184, 184, 198, 255} : alg_color{76, 76, 88, 255});
    alg_widget_set_style_string(bline, ALGUI_STYLE_ALIGN_SELF, "stretch", ALG_STYLE_ANY_STATE);
    algui::layout_item(bline).height(1.0f);
    info.nav_bottom_line = bline;
    if (!doc->ok() || doc->warning_count() > 0) app.decl_zero_diag = false;
    alg_widget obj_cb = doc->find("loc_obj");
    alg_widget sub_cb = doc->find("loc_sub");
    if (obj_cb) {
        algui_combo_box_on_change(obj_cb, [](alg_widget, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.locate_syncing || a.empty_workspace || id < 0 ||
                static_cast<size_t>(id) >= a.locate_obj_keys.size()) return;
            const std::string& key = a.locate_obj_keys[static_cast<size_t>(id)];
            if (key.empty()) return;
            open_doc_by_key(a, key, a.locate_obj_asm_idx[static_cast<size_t>(id)]);
        }, &app);
    }
    if (sub_cb) {
        alg_widget_set_style_number(sub_cb, ALGUI_STYLE_COMBO_POPUP_ITEMS, 12.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(sub_cb, ALGUI_STYLE_COMBO_POPUP_H, 320.0f, ALG_STYLE_ANY_STATE);
        algui_combo_box_on_dropdown(sub_cb, [](alg_widget, void* u) -> int32_t {
            auto& a = *static_cast<IdeApp*>(u);
            if (!a.empty_workspace && a.locate_sub_is_events && is_active_tab_form(a)) {
                refresh_locate_toolbar(a);
            }
            return 0;
        }, &app);
        algui_combo_box_on_change(sub_cb, [](alg_widget w, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.locate_syncing || a.empty_workspace || id < 0) return;
            if (a.locate_sub_is_events) {
                if (id == 0) return;
                const size_t ev_i = static_cast<size_t>(id - 1);
                if (ev_i < a.locate_sub_events.size()) {
                    const auto ev = a.locate_sub_events[ev_i];
                    if (!ev.is_separator) {
                        a.nav_history.push_before_jump(capture_current_nav_location(a));
                        if (a.fne_host.core_loaded() &&
                            a.locate_sub_unit_idx < active_designer(a).units(a).size()) {
                            (void)open_or_create_unit_event(a, a.locate_sub_unit_idx, ev);
                        } else {
                            const std::string fname = a.form_title.empty() ? std::string("_启动窗口") : a.form_title;
                            const std::string hname = core::event_handler_name(fname, ev.name);
                            const std::string blk = core::build_event_handler_sub_source(fname, ev, a.sdk_meta);
                            (void)focus_or_append_event_handler(a, hname, blk);
                        }
                        return;
                    }
                }
                a.locate_syncing = true;
                algui_combo_box_set_selected(w, 0);
                a.locate_syncing = false;
                return;
            }
            if (static_cast<size_t>(id) >= a.locate_sub_rows.size()) return;
            const int32_t target_row = a.locate_sub_rows[static_cast<size_t>(id)];
            a.nav_history.push_before_jump(capture_current_nav_location(a));
            if (target_row < 0) {
                select_doc_tab(a, 1);
                return;
            }
            if (alg_widget ce = a.active_code_editor()) {
                algui_code_editor_scroll_to_row(ce, target_row);
                algui_code_editor_focus_cell(ce, target_row, 0, 0);
                alg_widget_set_focus(ce);
            }
        }, &app);
    }
    info.nav_host = host;
    info.nav_obj_cb = obj_cb;
    info.nav_sub_cb = sub_cb;
    info.nav_doc = std::move(doc);
}


bool apply_nav_location(IdeApp& app, const core::IdeNavLocation& loc) {
    if (!loc.valid()) return false;
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    if (nav_location_is_form(loc)) {
        if (loc.form_index >= 0 && app.has_loaded_project &&
            static_cast<size_t>(loc.form_index) < app.project_doc.raw.resource.forms.size()) {
            open_or_focus_form_tab(app, static_cast<size_t>(loc.form_index));
        } else {
            select_doc_tab(app, 0);
        }
        const auto& designer = active_designer(app);
        if (designer.is_ready(app)) {
            const auto& units = designer.units(app);
            size_t found = 0;
            if (loc.unit_id != 0u) {
                for (size_t i = 0; i < units.size(); ++i) {
                    if (units[i].id == loc.unit_id) { found = i; break; }
                }
            }
            if (found > 0) select_designer_units(app, {found}, found);
            else select_designer_units(app, {}, 0);
        }
        return true;
    }
    if (!loc.tab_key.empty()) {
        open_doc_by_key(app, loc.tab_key, loc.asm_index);
    }
    if (is_active_tab_form(app)) return false;
    if (alg_widget ce = app.active_code_editor()) {
        const int32_t rc = algui_code_editor_row_count(ce);
        if (rc > 0) {
            const int32_t r = std::clamp(loc.row, 0, rc - 1);
            const int32_t c = std::clamp(loc.col, 0, 4);
            algui_code_editor_scroll_to_row(ce, r);
            algui_code_editor_focus_cell(ce, r, c, 0);
            alg_widget_set_focus(ce);
        }
        return true;
    }
    return false;
}


bool nav_go_back_cmd(IdeApp& app) {
    core::IdeNavLocation target;
    if (!app.nav_history.go_back(capture_current_nav_location(app), target)) {
        sync_status_and_title(app, "已到达导航历史起点");
        return false;
    }
    if (apply_nav_location(app, target)) {
        const std::string msg = nav_location_is_form(target)
            ? "已向后导航到设计窗"
            : ("已向后导航: 第 " + std::to_string(target.row + 1) + " 行");
        sync_status_and_title(app, msg.c_str());
        return true;
    }
    return false;
}


bool nav_go_forward_cmd(IdeApp& app) {
    core::IdeNavLocation target;
    if (!app.nav_history.go_forward(capture_current_nav_location(app), target)) {
        sync_status_and_title(app, "已到达导航历史终点");
        return false;
    }
    if (apply_nav_location(app, target)) {
        const std::string msg = nav_location_is_form(target)
            ? "已向前导航到设计窗"
            : ("已向前导航: 第 " + std::to_string(target.row + 1) + " 行");
        sync_status_and_title(app, msg.c_str());
        return true;
    }
    return false;
}


bool jump_to_definition_cmd(IdeApp& app) {
    if (is_active_tab_form(app)) {
        sync_status_and_title(app, "请在代码页中按 Ctrl+B 跳转到符号定义");
        return false;
    }
    alg_widget ce = app.active_code_editor();
    if (!ce) return false;
    int32_t r = -1, c = 0;
    if (!algui_code_editor_active_cell(ce, &r, &c) || r < 0) {
        r = app.last_caret_row;
        c = std::max(0, app.last_caret_col);
    }
    if (r < 0) {
        sync_status_and_title(app, "当前位置没有可跳转的符号");
        return false;
    }
    return jump_to_definition_at_row(app, ce, r, c);
}


bool jump_bookmark_cmd(IdeApp& app, alg_widget ed, bool forward) {
    if (!ed) ed = app.active_code_editor();
    if (!ed) return false;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (rc <= 0) return false;
    int32_t cur = 0, c = 0;
    if (!algui_code_editor_active_cell(ed, &cur, &c) || cur < 0 || cur >= rc) {
        cur = forward ? -1 : 0;
    }
    const int32_t step = forward ? 1 : -1;
    for (int32_t k = 1; k <= rc; ++k) {
        const int32_t r = ((cur + step * k) % rc + rc) % rc;
        if ((algui_code_editor_row_flags(ed, r) & ALGUI_CODE_ROW_BOOKMARK) != 0) {
            if (r != cur) {
                app.nav_history.push_before_jump(capture_current_nav_location(app));
            }
            algui_code_editor_scroll_to_row(ed, r);
            algui_code_editor_focus_cell(ed, r, 0, 0);
            const std::string msg = std::string(forward ? "已跳转到后书签: 第 " : "已跳转到前书签: 第 ") +
                                    std::to_string(r + 1) + " 行";
            log_out(app, ALG_CONSOLE_INFO, msg);
            sync_status_and_title(app, msg.c_str());
            return true;
        }
    }
    sync_status_and_title(app, "当前代码页尚未设置书签 (Ctrl+F2 / Ctrl+F6)");
    return false;
}


void clear_all_bookmarks_cmd(IdeApp& app, alg_widget ed) {
    if (!ed) ed = app.active_code_editor();
    if (!ed) return;
    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t cleared = 0;
    for (int32_t r = 0; r < rc; ++r) {
        const uint32_t fl = algui_code_editor_row_flags(ed, r);
        if (fl & ALGUI_CODE_ROW_BOOKMARK) {
            algui_code_editor_set_row_flags(ed, r, fl & ~ALGUI_CODE_ROW_BOOKMARK);
            ++cleared;
        }
    }
    const std::string msg = "已清除当前代码页全部书签（共 " + std::to_string(cleared) + " 处）";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


std::string format_code_editor_row_summary(alg_widget ed, int32_t row) {
    if (!ed || row < 0 || row >= algui_code_editor_row_count(ed)) return {};
    std::string out;
    for (int32_t col = 0; col < 5; ++col) {
        const char* txt = algui_code_editor_cell_text(ed, row, col);
        if (!txt || !txt[0]) continue;
        std::string_view sv(txt);
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
        if (sv.empty()) continue;
        if (!out.empty()) out += "  ";
        out.append(sv.data(), sv.size());
    }
    return out;
}


std::string suggest_find_seed_text(const IdeApp& app) {
    alg_widget ed = app.active_code_editor();
    if (ed) {
        int32_t r = -1, c = 0;
        if (algui_code_editor_active_cell(ed, &r, &c) && r >= 0) {
            const char* cur_txt = algui_code_editor_cell_text(ed, r, c);
            if (cur_txt && cur_txt[0]) {
                std::string_view sv(cur_txt);
                while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\'')) sv.remove_prefix(1);
                size_t end = 0;
                while (end < sv.size()) {
                    const unsigned char ch = static_cast<unsigned char>(sv[end]);
                    if (ch == ' ' || ch == '\t' || ch == '(' || ch == ')' || ch == ',' ||
                        ch == '=' || ch == '"' || ch == '\r' || ch == '\n') {
                        break;
                    }
                    ++end;
                }
                if (end > 0 && end <= 48) {
                    return std::string(sv.data(), end);
                }
            }
        }
    }
    if (!app.last_find_query.empty()) return app.last_find_query;
    return "信息框";
}


static alg_widget ensure_code_editor_for_find(IdeApp& app, alg_widget ed) {
    if (ed) return ed;
    if (!is_active_tab_form(app)) ed = app.active_code_editor();
    if (ed) return ed;
    if (app.last_code_tab_index >= 0 &&
        static_cast<size_t>(app.last_code_tab_index) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(app.last_code_tab_index)].editor != 0) {
        select_doc_tab(app, app.last_code_tab_index);
        return app.active_code_editor();
    }
    if (app.doc_list.size() > 1 && app.doc_list[1].editor != 0) {
        select_doc_tab(app, 1);
        return app.active_code_editor();
    }
    return app.code_editor;
}


static void mark_editor_modified_for_replace(IdeApp& app, alg_widget ed) {
    mark_code_editor_unsaved(app, ed);
}


static bool is_code_editor_flag_col(int32_t decl_kind, int32_t col) noexcept {
    if (decl_kind == ALGUI_CODE_DECL_NONE || decl_kind == ALGUI_CODE_DECL_ATTRIBUTE ||
        decl_kind == ALGUI_CODE_DECL_DLL_LIB || decl_kind == ALGUI_CODE_DECL_DLL_API) {
        return false;
    }
    if (decl_kind == ALGUI_CODE_DECL_DATA_TYPE) return col == 1;
    if (decl_kind == ALGUI_CODE_DECL_DLL_PARAM) return col == 2 || col == 3;
    return col == 2;
}

static std::vector<CodeSearchMatch> collect_editor_search_matches(
    alg_widget ed, const std::string& query, uint32_t flags) {
    std::vector<CodeSearchMatch> out;
    if (!ed || query.empty()) return out;
    const int32_t rc = algui_code_editor_row_count(ed);
    const uint32_t cell_flags = flags | ALG_FR_DOWN;
    for (int32_t r = 0; r < rc; ++r) {
        const int32_t dk = algui_code_editor_row_decl_kind(ed, r);
        for (int32_t col = 0; col < 12; ++col) {
            const char* txt = algui_code_editor_cell_text(ed, r, col);
            if (!txt) break;
            if (!txt[0] || is_code_editor_flag_col(dk, col)) continue;
            const int32_t len = static_cast<int32_t>(std::strlen(txt));
            int32_t pos = 0;
            while (pos <= len) {
                int32_t s = 0, e = 0;
                if (!algui_find_text_utf8(txt, pos, query.c_str(), cell_flags, &s, &e)) break;
                if (e <= s || e > len) break;
                out.push_back(CodeSearchMatch{r, col, s, e - s});
                pos = e;
            }
        }
    }
    return out;
}

static int compare_match_pos(int32_t r1, int32_t c1, int32_t b1,
                             int32_t r2, int32_t c2, int32_t b2) noexcept {
    if (r1 != r2) return r1 < r2 ? -1 : 1;
    if (c1 != c2) return c1 < c2 ? -1 : 1;
    if (b1 != b2) return b1 < b2 ? -1 : 1;
    return 0;
}

static void sync_find_bar_visuals(IdeApp& app, alg_widget ed, const std::string& query, uint32_t flags) {
    auto& fb = app.find_bar;
    fb.bound_editor = ed;
    fb.zero_hits = (!query.empty() && fb.matches.empty());
    if (query.empty()) {
        fb.count_text.clear();
    } else if (fb.matches.empty()) {
        fb.count_text = "无结果";
    } else {
        const int32_t disp = (fb.cur_index >= 0 && fb.cur_index < static_cast<int32_t>(fb.matches.size()))
            ? (fb.cur_index + 1) : 0;
        fb.count_text = std::to_string(disp) + " / " + std::to_string(fb.matches.size());
    }
    if (fb.count_lbl) {
        alg_widget_set_text(fb.count_lbl, fb.count_text.c_str());
        const bool lt = app.light_theme;
        const alg_color cnt_col = fb.zero_hits
            ? (lt ? alg_color{204, 46, 46, 255} : alg_color{242, 108, 108, 255})
            : (lt ? alg_color{96, 102, 120, 255} : alg_color{166, 170, 184, 255});
        alg_widget_set_style_color_all(fb.count_lbl, ALG_STYLE_TEXT_COLOR, cnt_col);
    }
    if (ed) {
        const int32_t mc = (flags & ALG_FR_MATCHCASE) != 0u ? 1 : 0;
        const int32_t ww = (flags & ALG_FR_WHOLEWORD) != 0u ? 1 : 0;
        if (query.empty()) {
            algui_code_editor_set_search_highlight(ed, "", 0, 0, -1, -1, -1, 0);
        } else if (fb.cur_index >= 0 && fb.cur_index < static_cast<int32_t>(fb.matches.size())) {
            const auto& m = fb.matches[static_cast<size_t>(fb.cur_index)];
            algui_code_editor_set_search_highlight(ed, query.c_str(), mc, ww,
                                                   m.row, m.col, m.byte_start, m.byte_len);
        } else {
            algui_code_editor_set_search_highlight(ed, query.c_str(), mc, ww, -1, -1, -1, 0);
        }
    }
    if (fb.host && fb.visible) alg_widget_invalidate(fb.host);
}

static uint32_t current_find_bar_flags(const IdeApp& app, bool forward) noexcept {
    uint32_t flags = forward ? ALG_FR_DOWN : 0u;
    if (app.find_bar.match_case) flags |= ALG_FR_MATCHCASE;
    if (app.find_bar.whole_word) flags |= ALG_FR_WHOLEWORD;
    return flags;
}

void update_ide_find_bar_query(IdeApp& app, const std::string& query_utf8, bool jump_to_match) {
    auto& fb = app.find_bar;
    if (fb.find_edit) {
        const char* cur_txt = alg_widget_get_text(fb.find_edit);
        if (!cur_txt || query_utf8 != cur_txt) {
            fb.syncing_text = true;
            alg_widget_set_text(fb.find_edit, query_utf8.c_str());
            fb.syncing_text = false;
        }
    }
    alg_widget ed = ensure_code_editor_for_find(app, 0);
    const uint32_t flags = current_find_bar_flags(app, true);
    app.last_find_flags = flags;
    if (!query_utf8.empty()) app.last_find_query = query_utf8;

    if (!ed || query_utf8.empty()) {
        fb.matches.clear();
        fb.cur_index = -1;
        fb.cur_match = {};
        sync_find_bar_visuals(app, ed, "", flags);
        return;
    }

    fb.matches = collect_editor_search_matches(ed, query_utf8, flags);
    if (fb.matches.empty()) {
        fb.cur_index = -1;
        fb.cur_match = {};
        sync_find_bar_visuals(app, ed, query_utf8, flags);
        return;
    }

    int32_t ar = 0, ac = 0;
    if (!algui_code_editor_active_cell(ed, &ar, &ac) || ar < 0) { ar = 0; ac = 0; }
    int32_t ab = (fb.bound_editor == ed && fb.cur_match.row == ar && fb.cur_match.col == ac)
        ? fb.cur_match.byte_start : 0;

    int32_t chosen = 0;
    for (int32_t i = 0; i < static_cast<int32_t>(fb.matches.size()); ++i) {
        const auto& m = fb.matches[static_cast<size_t>(i)];
        if (compare_match_pos(m.row, m.col, m.byte_start, ar, ac, ab) >= 0) {
            chosen = i;
            break;
        }
    }
    fb.cur_index = chosen;
    fb.cur_match = fb.matches[static_cast<size_t>(chosen)];
    sync_find_bar_visuals(app, ed, query_utf8, flags);
    if (jump_to_match) {
        algui_code_editor_select_cell_range(ed, fb.cur_match.row, fb.cur_match.col,
                                            fb.cur_match.byte_start, fb.cur_match.byte_len);
    }
}

void step_ide_find_bar(IdeApp& app, bool forward) {
    auto& fb = app.find_bar;
    const char* raw_q = fb.find_edit ? alg_widget_get_text(fb.find_edit) : nullptr;
    const std::string q = (raw_q && raw_q[0]) ? std::string(raw_q) : app.last_find_query;
    const uint32_t flags = current_find_bar_flags(app, forward);
    if (q.empty()) {
        if (fb.find_edit) algui_edit_box_shake(fb.find_edit);
        return;
    }
    if (!find_in_editor_ex(app, 0, q, flags, /*allow_same_cell=*/false)) {
        if (fb.find_edit) algui_edit_box_shake(fb.find_edit);
    }
}

void replace_current_from_find_bar(IdeApp& app) {
    auto& fb = app.find_bar;
    const char* raw_q = fb.find_edit ? alg_widget_get_text(fb.find_edit) : nullptr;
    const char* raw_r = fb.replace_edit ? alg_widget_get_text(fb.replace_edit) : nullptr;
    const std::string q = raw_q ? std::string(raw_q) : std::string{};
    const std::string rep = raw_r ? std::string(raw_r) : std::string{};
    const uint32_t flags = current_find_bar_flags(app, true);
    if (q.empty() || !replace_current_in_editor(app, 0, q, rep, flags)) {
        if (fb.find_edit) algui_edit_box_shake(fb.find_edit);
    }
}

void replace_all_from_find_bar(IdeApp& app) {
    auto& fb = app.find_bar;
    const char* raw_q = fb.find_edit ? alg_widget_get_text(fb.find_edit) : nullptr;
    const char* raw_r = fb.replace_edit ? alg_widget_get_text(fb.replace_edit) : nullptr;
    const std::string q = raw_q ? std::string(raw_q) : std::string{};
    const std::string rep = raw_r ? std::string(raw_r) : std::string{};
    const uint32_t flags = current_find_bar_flags(app, true);
    if (q.empty() || replace_all_in_editor(app, 0, q, rep, flags) <= 0) {
        if (fb.find_edit) algui_edit_box_shake(fb.find_edit);
    }
}

bool find_in_editor_ex(IdeApp& app, alg_widget ed, const std::string& query,
                       uint32_t flags, bool allow_same_cell) {
    ed = ensure_code_editor_for_find(app, ed);
    if (!ed || query.empty()) return false;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (rc <= 0) return false;

    auto& fb = app.find_bar;
    app.last_find_query = query;
    app.last_find_flags = flags;
    const bool forward = (flags & ALG_FR_DOWN) != 0u;

    fb.matches = collect_editor_search_matches(ed, query, flags);
    if (fb.matches.empty()) {
        fb.cur_index = -1;
        fb.cur_match = {};
        sync_find_bar_visuals(app, ed, query, flags);
        sync_status_and_title(app, ("未找到匹配项: “" + query + "”").c_str());
        return false;
    }

    int32_t cur_r = 0, cur_c = 0;
    if (!algui_code_editor_active_cell(ed, &cur_r, &cur_c) || cur_r < 0 || cur_r >= rc) {
        cur_r = 0;
        cur_c = 0;
    }
    cur_c = std::max(0, cur_c);

    int32_t cur_b = forward ? -1 : INT32_MAX;
    if (fb.bound_editor == ed && fb.cur_match.row == cur_r && fb.cur_match.col == cur_c &&
        fb.cur_match.byte_start >= 0 && (fb.cur_match.byte_len > 0 || allow_same_cell)) {
        cur_b = fb.cur_match.byte_start;
    } else {
        const int32_t live_b = algui_code_editor_active_caret_byte(ed);
        if (live_b >= 0) cur_b = live_b;
        else if (allow_same_cell) cur_b = forward ? 0 : INT32_MAX;
    }

    int32_t chosen = -1;
    const int32_t n = static_cast<int32_t>(fb.matches.size());
    if (forward) {
        for (int32_t i = 0; i < n; ++i) {
            const auto& m = fb.matches[static_cast<size_t>(i)];
            const int cmp = compare_match_pos(m.row, m.col, m.byte_start, cur_r, cur_c, cur_b);
            if (allow_same_cell ? (cmp >= 0) : (cmp > 0)) {
                chosen = i;
                break;
            }
        }
        if (chosen < 0) chosen = 0;
    } else {
        for (int32_t i = n - 1; i >= 0; --i) {
            const auto& m = fb.matches[static_cast<size_t>(i)];
            const int cmp = compare_match_pos(m.row, m.col, m.byte_start, cur_r, cur_c, cur_b);
            if (allow_same_cell ? (cmp <= 0) : (cmp < 0)) {
                chosen = i;
                break;
            }
        }
        if (chosen < 0) chosen = n - 1;
    }

    fb.cur_index = chosen;
    fb.cur_match = fb.matches[static_cast<size_t>(chosen)];
    sync_find_bar_visuals(app, ed, query, flags);
    algui_code_editor_select_cell_range(ed, fb.cur_match.row, fb.cur_match.col,
                                        fb.cur_match.byte_start, fb.cur_match.byte_len);
    const std::string msg = "寻找命中 “" + query + "” (" + std::to_string(chosen + 1) + "/" +
                            std::to_string(n) + "，第 " + std::to_string(fb.cur_match.row + 1) + " 行)";
    sync_status_and_title(app, msg.c_str());
    return true;
}


bool replace_current_in_editor(IdeApp& app, alg_widget ed, const std::string& query,
                               const std::string& replacement, uint32_t flags) {
    if (app.debug_readonly) return false;
    if (query.empty()) return false;
    if (app.safe_view_only) {
        sync_status_and_title(app, "安全查看模式下禁止替换代码内容");
        return false;
    }
    ed = ensure_code_editor_for_find(app, ed);
    if (!ed) return false;
    app.last_find_query = query;
    app.last_replace_text = replacement;
    app.last_find_flags = flags;
    const uint32_t cell_flags = flags | ALG_FR_DOWN;

    auto& fb = app.find_bar;
    int32_t r = -1, col = 0;
    int32_t s = 0, e = 0;
    bool on_match = false;

    // 优先精准命中当前跟踪的同行同列字节位置（避免同行多处命中时错替第一处）
    if (fb.bound_editor == ed && fb.cur_match.row >= 0 && fb.cur_match.byte_len > 0) {
        const char* cur_txt = algui_code_editor_cell_text(ed, fb.cur_match.row, fb.cur_match.col);
        int32_t ms = 0, me = 0;
        if (cur_txt && cur_txt[0] &&
            fb.cur_match.byte_start <= static_cast<int32_t>(std::strlen(cur_txt)) &&
            algui_find_text_utf8(cur_txt, fb.cur_match.byte_start, query.c_str(), cell_flags, &ms, &me) &&
            ms == fb.cur_match.byte_start) {
            r = fb.cur_match.row;
            col = fb.cur_match.col;
            s = ms;
            e = me;
            on_match = true;
        }
    }
    if (!on_match && algui_code_editor_active_cell(ed, &r, &col) && r >= 0 && col >= 0) {
        const char* cur_txt = algui_code_editor_cell_text(ed, r, col);
        if (cur_txt && cur_txt[0] &&
            algui_find_text_utf8(cur_txt, 0, query.c_str(), cell_flags, &s, &e)) {
            on_match = true;
        }
    }
    if (!on_match) {
        if (!find_in_editor_ex(app, ed, query, flags, /*allow_same_cell=*/true)) {
            return false;
        }
        r = fb.cur_match.row;
        col = fb.cur_match.col;
        s = fb.cur_match.byte_start;
        e = fb.cur_match.byte_start + fb.cur_match.byte_len;
        if (r < 0 || e <= s) return false;
    }

    const char* raw_txt = algui_code_editor_cell_text(ed, r, col);
    if (!raw_txt) return false;
    std::string updated(raw_txt);
    if (s < 0 || e < s || static_cast<size_t>(e) > updated.size()) return false;
    updated.replace(static_cast<size_t>(s), static_cast<size_t>(e - s), replacement);

    const alg_widget saved_focus = app.window ? alg_window_focused_widget(app.window) : 0;
    const bool keep_bar_focus = fb.visible && saved_focus != 0 &&
        (saved_focus == fb.find_edit || saved_focus == fb.replace_edit);

    if (!algui_code_editor_focus_cell(ed, r, col, 1)) {
        // 该格为只读表头格，自动跳过并寻找下一处
        if (keep_bar_focus) alg_widget_set_focus(saved_focus);
        return find_in_editor_ex(app, ed, query, flags, /*allow_same_cell=*/false);
    }
    const int32_t next_caret = static_cast<int32_t>(static_cast<size_t>(s) + replacement.size());
    algui_code_editor_set_active_text_ex(ed, updated.c_str(), next_caret);
    algui_code_editor_focus_cell(ed, r, col, 0);
    if (keep_bar_focus) alg_widget_set_focus(saved_focus);
    mark_editor_modified_for_replace(app, ed);

    // 将游标推到新替换文本之后，避免自扩展替换原地死循环，同时不错过同一行后续命中
    fb.bound_editor = ed;
    fb.cur_match = CodeSearchMatch{r, col, next_caret, 0};

    log_out(app, ALG_CONSOLE_INFO,
            "已替换第 " + std::to_string(r + 1) + " 行: “" + query + "” → “" + replacement + "”");
    if (!find_in_editor_ex(app, ed, query, flags, /*allow_same_cell=*/true)) {
        sync_status_and_title(app, ("已完成替换（第 " + std::to_string(r + 1) + " 行），无更多匹配").c_str());
    }
    return true;
}


static int32_t replace_all_in_segment(std::string& seg, const std::string& query,
                                      const std::string& replacement, uint32_t cell_flags) {
    int32_t hits = 0;
    int32_t pos = 0;
    while (pos <= static_cast<int32_t>(seg.size())) {
        int32_t s = 0, e = 0;
        if (!algui_find_text_utf8(seg.c_str(), pos, query.c_str(), cell_flags, &s, &e)) break;
        if (e <= s || static_cast<size_t>(e) > seg.size()) break;
        seg.replace(static_cast<size_t>(s), static_cast<size_t>(e - s), replacement);
        pos = static_cast<int32_t>(static_cast<size_t>(s) + replacement.size());
        ++hits;
    }
    return hits;
}

static int32_t replace_all_in_decl_fields(std::string_view tail, int32_t flag_col_a, int32_t flag_col_b,
                                          const std::string& query, const std::string& replacement,
                                          uint32_t cell_flags, std::string& out_tail) {
    out_tail.clear();
    out_tail.reserve(tail.size());
    int32_t total = 0;
    int32_t field_idx = 0;
    size_t start = 0;
    bool in_ascii_q = false;
    bool in_cn_q = false;
    for (size_t i = 0; i <= tail.size(); ) {
        const bool at_end = (i == tail.size());
        const bool is_comma = (!at_end && !in_ascii_q && !in_cn_q && tail[i] == ',');
        if (at_end || is_comma) {
            std::string seg(tail.substr(start, i - start));
            if (field_idx != flag_col_a && field_idx != flag_col_b) {
                total += replace_all_in_segment(seg, query, replacement, cell_flags);
            }
            out_tail += seg;
            if (is_comma) out_tail.push_back(',');
            ++field_idx;
            start = i + 1;
            ++i;
            continue;
        }
        if (!in_cn_q && tail[i] == '"') {
            in_ascii_q = !in_ascii_q;
            ++i;
        } else if (!in_ascii_q && tail.substr(i).starts_with("“")) {
            in_cn_q = true;
            i += std::string_view("“").size();
        } else if (!in_ascii_q && tail.substr(i).starts_with("”")) {
            in_cn_q = false;
            i += std::string_view("”").size();
        } else {
            ++i;
        }
    }
    return total;
}

int32_t replace_all_in_editor(IdeApp& app, alg_widget ed, const std::string& query,
                              const std::string& replacement, uint32_t flags) {
    if (app.debug_readonly) return 0;
    if (query.empty()) return 0;
    if (app.safe_view_only) {
        sync_status_and_title(app, "安全查看模式下禁止全部替换");
        return 0;
    }
    ed = ensure_code_editor_for_find(app, ed);
    if (!ed) return 0;
    app.last_find_query = query;
    app.last_replace_text = replacement;
    app.last_find_flags = flags;
    const uint32_t cell_flags = flags | ALG_FR_DOWN;

    const std::string orig_src = export_code_editor_utf8(ed);
    if (orig_src.empty()) return 0;

    struct DeclPrefixRule {
        std::string_view kw;
        int32_t flag_a;
        int32_t flag_b;
    };
    static constexpr DeclPrefixRule kDeclRules[] = {
        {".程序集变量", 2, -1},
        {".程序集",     2, -1},
        {".子程序",     2, -1},
        {".参数",       2, -1},
        {".局部变量",   2, -1},
        {".全局变量",   2, -1},
        {".数据类型",   1, -1},
        {".成员",       2, -1},
        {".DLL命令",    2, -1},
        {".DLL库",     -1, -1},
        {".DLL入口",   -1, -1},
        {".DLL参数",    2,  3},
        {".常量",       2, -1},
        {".图片资源",   2, -1},
        {".声音资源",   2, -1},
        {".属性",      -1, -1},
    };

    std::string rebuilt;
    rebuilt.reserve(orig_src.size() + 64u);
    int32_t total_hits = 0;
    int32_t changed_lines = 0;

    size_t pos = 0;
    while (pos < orig_src.size()) {
        const size_t nl = orig_src.find('\n', pos);
        const size_t line_end = (nl == std::string::npos) ? orig_src.size() : (nl + 1);
        const std::string_view full_line(orig_src.data() + pos, line_end - pos);
        pos = line_end;

        size_t eol_len = 0;
        if (full_line.ends_with("\r\n")) eol_len = 2;
        else if (full_line.ends_with("\n")) eol_len = 1;
        const std::string_view content = full_line.substr(0, full_line.size() - eol_len);
        const std::string_view eol = full_line.substr(full_line.size() - eol_len);

        const size_t lead = content.find_first_not_of(" \t");
        if (lead == std::string_view::npos) {
            rebuilt.append(full_line.data(), full_line.size());
            continue;
        }
        const std::string_view indent = content.substr(0, lead);
        const std::string_view body = content.substr(lead);

        if (body.starts_with(".版本") || body.starts_with(".支持库")) {
            rebuilt.append(full_line.data(), full_line.size());
            continue;
        }

        bool matched_decl = false;
        for (const auto& rule : kDeclRules) {
            if (body.starts_with(rule.kw) &&
                (body.size() == rule.kw.size() || body[rule.kw.size()] == ' ' || body[rule.kw.size()] == '\t')) {
                matched_decl = true;
                const size_t after_kw = body.find_first_not_of(" \t", rule.kw.size());
                if (after_kw == std::string_view::npos) {
                    rebuilt.append(full_line.data(), full_line.size());
                } else {
                    std::string replaced_tail;
                    const int32_t hits = replace_all_in_decl_fields(
                        body.substr(after_kw), rule.flag_a, rule.flag_b,
                        query, replacement, cell_flags, replaced_tail);
                    if (hits > 0) {
                        total_hits += hits;
                        ++changed_lines;
                        rebuilt.append(indent.data(), indent.size());
                        rebuilt.append(body.data(), after_kw);
                        rebuilt += replaced_tail;
                        rebuilt.append(eol.data(), eol.size());
                    } else {
                        rebuilt.append(full_line.data(), full_line.size());
                    }
                }
                break;
            }
        }
        if (matched_decl) continue;

        if (body.starts_with('.')) {
            // 流控指令行：保留 `.关键词` 本身，仅替换括号参数与行尾注释部分
            const size_t paren = body.find('(');
            const size_t cmt = body.find('\'');
            const size_t safe_start = (paren != std::string_view::npos)
                ? paren : cmt;
            if (safe_start == std::string_view::npos) {
                rebuilt.append(full_line.data(), full_line.size());
            } else {
                std::string seg(body.substr(safe_start));
                const int32_t hits = replace_all_in_segment(seg, query, replacement, cell_flags);
                if (hits > 0) {
                    total_hits += hits;
                    ++changed_lines;
                    rebuilt.append(indent.data(), indent.size());
                    rebuilt.append(body.data(), safe_start);
                    rebuilt += seg;
                    rebuilt.append(eol.data(), eol.size());
                } else {
                    rebuilt.append(full_line.data(), full_line.size());
                }
            }
            continue;
        }

        // 普通语句行 / 注释行
        std::string stmt(body);
        const int32_t hits = replace_all_in_segment(stmt, query, replacement, cell_flags);
        if (hits > 0) {
            total_hits += hits;
            ++changed_lines;
            rebuilt.append(indent.data(), indent.size());
            rebuilt += stmt;
            rebuilt.append(eol.data(), eol.size());
        } else {
            rebuilt.append(full_line.data(), full_line.size());
        }
    }

    if (total_hits > 0) {
        int32_t err_ln = 0;
        if (!algui_code_editor_replace_source_undoable(ed, rebuilt.c_str(), &err_ln)) {
            const std::string msg = "全部替换失败（第 " + std::to_string(err_ln) + " 行产生无效语法，已回滚）";
            log_out(app, ALG_CONSOLE_WARN, msg);
            sync_status_and_title(app, msg.c_str());
            return 0;
        }
        mark_editor_modified_for_replace(app, ed);
        app.find_bar.matches = collect_editor_search_matches(ed, query, flags);
        app.find_bar.cur_index = app.find_bar.matches.empty() ? -1 : 0;
        app.find_bar.cur_match = app.find_bar.matches.empty() ? CodeSearchMatch{} : app.find_bar.matches.front();
        sync_find_bar_visuals(app, ed, query, flags);
        const std::string toast_msg = "已替换 " + std::to_string(total_hits) + " 处";
        const std::string msg = "全部替换完成：共替换 " + std::to_string(total_hits) +
                                " 处（" + std::to_string(changed_lines) + " 行，Ctrl+Z 可单步撤销）";
        log_out(app, ALG_CONSOLE_INFO, msg);
        sync_status_and_title(app, msg.c_str());
        show_ide_toast(app, toast_msg, 1);
    } else {
        const std::string msg = "全部替换未找到匹配项: “" + query + "”";
        log_out(app, ALG_CONSOLE_WARN, msg);
        sync_status_and_title(app, msg.c_str());
    }
    return total_hits;
}


bool find_in_active_editor_cmd(IdeApp& app, alg_widget ed, bool forward) {
    if (app.find_bar.visible && app.find_bar.find_edit) {
        const char* cur_q = alg_widget_get_text(app.find_bar.find_edit);
        if (cur_q && cur_q[0]) app.last_find_query = cur_q;
    }
    if (app.last_find_query.empty()) {
        app.last_find_query = suggest_find_seed_text(app);
    }
    uint32_t flags = app.find_bar.visible ? current_find_bar_flags(app, forward) : app.last_find_flags;
    if (forward) flags |= ALG_FR_DOWN;
    else flags &= ~ALG_FR_DOWN;
    return find_in_editor_ex(app, ed, app.last_find_query, flags, /*allow_same_cell=*/false);
}


void jump_to_search_hit(IdeApp& app, size_t hit_index) {
    if (hit_index >= app.global_search_hits.size()) return;
    app.nav_history.push_before_jump(capture_current_nav_location(app));
    const SearchHit hit = app.global_search_hits[hit_index];
    if (hit.form_index >= 0) {
        open_or_focus_form_tab(app, static_cast<size_t>(hit.form_index));
        if (hit.unit_id != 0u && app.fne_host.core_loaded()) {
            const auto& units = active_designer(app).units(app);
            for (size_t i = 0; i < units.size(); ++i) {
                if (units[i].id == hit.unit_id) {
                    select_designer_units(app, {i}, i);
                    break;
                }
            }
        }
        sync_status_and_title(app, ("已定位搜寻结果: " + hit.location).c_str());
        return;
    }
    if (!hit.tab_key.empty()) {
        open_doc_by_key(app, hit.tab_key, hit.asm_index);
        if (alg_widget ce = app.active_code_editor()) {
            const int32_t rc = algui_code_editor_row_count(ce);
            int32_t target_r = hit.row;
            int32_t target_c = std::clamp(hit.col, 0, 4);
            if (target_r < 0 || target_r >= rc) {
                // 未打开页签首次定位：按命中内容/关键词在刚载入的编辑器行中精确匹配
                const std::string needle = !app.last_find_query.empty() ? app.last_find_query : hit.line_text;
                int32_t best_r = -1;
                for (int32_t r = 0; r < rc; ++r) {
                    const std::string sum = format_code_editor_row_summary(ce, r);
                    if (!hit.line_text.empty() && sum.find(hit.line_text) != std::string::npos) {
                        best_r = r;
                        break;
                    }
                    if (best_r < 0 && !needle.empty()) {
                        for (int32_t col = 0; col < 5; ++col) {
                            const char* txt = algui_code_editor_cell_text(ce, r, col);
                            int32_t s = 0, e = 0;
                            if (txt && txt[0] &&
                                algui_find_text_utf8(txt, 0, needle.c_str(), ALG_FR_DOWN, &s, &e)) {
                                best_r = r;
                                target_c = col;
                                break;
                            }
                        }
                    }
                }
                target_r = best_r >= 0 ? best_r : 0;
            }
            if (target_r >= 0 && target_r < rc) {
                algui_code_editor_fold_all(ce, 0);
                algui_code_editor_scroll_to_row(ce, target_r);
                algui_code_editor_focus_cell(ce, target_r, target_c, 0);
                alg_widget_set_focus(ce);
            }
        }
        sync_status_and_title(app, ("已定位搜寻结果: " + hit.location).c_str());
    }
}


size_t run_project_global_search(IdeApp& app, const std::string& query, int32_t scope,
                                 bool match_case, bool auto_expand, bool to_out2) {
    app.global_search_hits.clear();
    if (app.sym_list) algui::ListView(app.sym_list).clear_rows();
    if (query.empty()) {
        update_search_results_summary(app);
        return 0u;
    }

    app.last_find_query = query;
    app.last_find_flags = ALG_FR_DOWN | (match_case ? ALG_FR_MATCHCASE : 0u);
    {
        auto it = std::find(app.recent_search_queries.begin(), app.recent_search_queries.end(), query);
        if (it != app.recent_search_queries.end()) app.recent_search_queries.erase(it);
        app.recent_search_queries.insert(app.recent_search_queries.begin(), query);
        if (app.recent_search_queries.size() > 16u) app.recent_search_queries.resize(16u);
    }

    const uint32_t flags = ALG_FR_DOWN | (match_case ? ALG_FR_MATCHCASE : 0u);
    auto text_matches = [&](const std::string& hay) -> bool {
        if (hay.empty()) return false;
        int32_t s = 0, e = 0;
        return algui_find_text_utf8(hay.c_str(), 0, query.c_str(), flags, &s, &e) != 0;
    };

    auto push_hit = [&](SearchHit h) {
        if (app.global_search_hits.size() >= 1000u) return;
        app.global_search_hits.push_back(std::move(h));
    };

    auto scan_open_code_tab = [&](const DocTabInfo& tab, int32_t row_begin, int32_t row_end,
                                  const char* kind_label) {
        if (!tab.editor) return;
        if (auto_expand) algui_code_editor_fold_all(tab.editor, 0);
        const int32_t rc = algui_code_editor_row_count(tab.editor);
        const int32_t r0 = std::max<int32_t>(0, row_begin);
        const int32_t r1 = (row_end < 0 || row_end > rc) ? rc : row_end;
        for (int32_t r = r0; r < r1; ++r) {
            int32_t hit_col = -1;
            for (int32_t col = 0; col < 5; ++col) {
                const char* txt = algui_code_editor_cell_text(tab.editor, r, col);
                int32_t s = 0, e = 0;
                if (txt && txt[0] && algui_find_text_utf8(txt, 0, query.c_str(), flags, &s, &e)) {
                    hit_col = col;
                    break;
                }
            }
            if (hit_col >= 0) {
                SearchHit h;
                h.tab_key = tab.key;
                h.asm_index = tab.asm_index;
                h.row = r;
                h.col = hit_col;
                h.location = tab.title + "(" + std::to_string(r + 1) + ")";
                h.line_text = format_code_editor_row_summary(tab.editor, r);
                h.kind = kind_label;
                push_hit(std::move(h));
            }
        }
    };

    auto scan_formatted_source = [&](const std::string& tab_key, int32_t asm_idx,
                                     const std::string& title, const std::string& src,
                                     const char* kind_label) {
        std::istringstream iss(src);
        std::string line;
        int32_t line_no = 0;
        while (std::getline(iss, line)) {
            ++line_no;
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
            if (!text_matches(line)) continue;
            std::string trimmed = line;
            size_t lead = 0;
            while (lead < trimmed.size() && (trimmed[lead] == ' ' || trimmed[lead] == '\t')) ++lead;
            if (lead > 0) trimmed.erase(0, lead);
            SearchHit h;
            h.tab_key = tab_key;
            h.asm_index = asm_idx;
            h.row = -1;
            h.location = title + "(第 " + std::to_string(line_no) + " 行)";
            h.line_text = std::move(trimmed);
            h.kind = kind_label;
            push_hit(std::move(h));
        }
    };

    auto find_open_tab = [&](const std::string& key) -> const DocTabInfo* {
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.key == key && d.editor != 0) return &d;
        }
        return nullptr;
    };

    // scope: 0=整个程序, 1=仅当前程序集, 2=仅当前子程序, 3=所有窗口与组件属性, 4=全局变量与常量表
    if (scope == 1 || scope == 2) {
        alg_widget ce = ensure_code_editor_for_find(app, 0);
        const DocTabInfo* cur_tab = nullptr;
        for (const auto& d : app.doc_list) {
            if (d.editor == ce) { cur_tab = &d; break; }
        }
        if (cur_tab && cur_tab->editor) {
            int32_t r0 = 0, r1 = -1;
            if (scope == 2) {
                int32_t ar = 0, ac = 0;
                (void)algui_code_editor_active_cell(cur_tab->editor, &ar, &ac);
                const int32_t rc = algui_code_editor_row_count(cur_tab->editor);
                ar = std::clamp(ar, 0, std::max(0, rc - 1));
                int32_t sub_start = 0;
                for (int32_t r = ar; r >= 0; --r) {
                    if (algui_code_editor_row_decl_kind(cur_tab->editor, r) == ALGUI_CODE_DECL_SUB) {
                        sub_start = r;
                        break;
                    }
                }
                int32_t sub_end = rc;
                for (int32_t r = sub_start + 1; r < rc; ++r) {
                    const int32_t dk = algui_code_editor_row_decl_kind(cur_tab->editor, r);
                    if (dk == ALGUI_CODE_DECL_SUB || dk == ALGUI_CODE_DECL_ASSEMBLY || dk == ALGUI_CODE_DECL_CLASS) {
                        sub_end = r;
                        break;
                    }
                }
                r0 = sub_start;
                r1 = sub_end;
            }
            scan_open_code_tab(*cur_tab, r0, r1, scope == 2 ? "当前子程序" : "当前代码页");
        }
    } else {
        if (scope == 0) {
            if (app.has_loaded_project) {
                const auto& asms = app.project_doc.raw.program.assemblies;
                for (size_t i = 0; i < asms.size(); ++i) {
                    const std::string key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
                    const std::string title = asms[i].name.empty() ? ("程序集" + std::to_string(i + 1)) : asms[i].name;
                    if (const auto* tab = find_open_tab(key)) {
                        scan_open_code_tab(*tab, 0, -1, asms[i].IsClass() ? "类模块" : "程序集");
                    } else {
                        const std::string src = ec::core::format_assembly_source(app.project_doc.raw, i, &app.sdk_meta);
                        scan_formatted_source(key, static_cast<int32_t>(i), title, src,
                                              asms[i].IsClass() ? "类模块" : "程序集");
                    }
                }
            } else if (app.doc_list.size() > 1 && app.doc_list[1].editor) {
                scan_open_code_tab(app.doc_list[1], 0, -1, "程序集");
            }
        }
        if ((scope == 0 || scope == 4) && app.has_loaded_project) {
            auto scan_table = [&](const char* key, const char* title, const char* kind_lbl,
                                  const std::string& formatted) {
                if (const auto* tab = find_open_tab(key)) {
                    scan_open_code_tab(*tab, 0, -1, kind_lbl);
                } else if (!formatted.empty()) {
                    scan_formatted_source(key, -1, title, formatted, kind_lbl);
                }
            };
            if (!app.project_doc.raw.program.globals.empty() || find_open_tab("code:globals")) {
                scan_table("code:globals", "全局变量表", "全局变量",
                           ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta));
            }
            if (!app.project_doc.raw.resource.constants.empty() || find_open_tab("code:constants")) {
                const size_t before_hits = app.global_search_hits.size();
                scan_table("code:constants", "常量表", "常量",
                           ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant));
                // 长文本常量以 <文本长度: N> 折叠显示，额外检索其原始多行文本内容
                const auto* open_ctab = find_open_tab("code:constants");
                std::unordered_set<std::string> matched_const_names;
                for (size_t hi = before_hits; hi < app.global_search_hits.size(); ++hi) {
                    if (open_ctab && app.global_search_hits[hi].row >= 0) {
                        if (const char* cn = algui_code_editor_cell_text(open_ctab->editor, app.global_search_hits[hi].row, 0)) {
                            matched_const_names.insert(cn);
                        }
                    }
                }
                int32_t const_row = 0;
                for (const auto& rc : app.project_doc.raw.resource.constants) {
                    if (rc.hidden || rc.kind != edk::ids::ResourceKind::Constant) continue;
                    const int32_t cur_r = const_row++;
                    if (rc.decodedValue.kind != eobjparse::sections::ConstantValue::Kind::Text) continue;
                    const std::string full = ec::core::strip_nul(rc.decodedValue.text);
                    if (!core::constant_text_uses_length_placeholder(full)) continue;
                    if (matched_const_names.count(rc.name) || !text_matches(full)) continue;
                    SearchHit h;
                    h.tab_key = "code:constants";
                    h.asm_index = -1;
                    h.row = open_ctab ? cur_r : -1;
                    h.col = 1;
                    h.location = "常量表(#" + rc.name + ")";
                    h.line_text = ".常量 " + rc.name + ", <文本长度: " + std::to_string(full.size()) + ">";
                    h.kind = "常量";
                    push_hit(std::move(h));
                }
            }
            if (!app.project_doc.raw.program.dataTypes.empty() || find_open_tab("code:datatypes")) {
                scan_table("code:datatypes", "自定义数据类型", "数据类型",
                           ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta));
            }
            if (!app.project_doc.raw.program.dllCommands.empty() || find_open_tab("code:dll")) {
                scan_table("code:dll", "动态库命令表", "动态库命令",
                           ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta));
            }
        }
        if ((scope == 0 || scope == 3) && app.has_loaded_project) {
            (void)sync_all_forms_to_doc(app);
            const auto& forms = app.project_doc.raw.resource.forms;
            for (size_t fi = 0; fi < forms.size(); ++fi) {
                const auto& f = forms[fi];
                const std::string fname = f.name.empty() ? ("窗口" + std::to_string(fi)) : f.name;
                if (text_matches(fname) || text_matches(f.remark)) {
                    SearchHit h;
                    h.form_index = static_cast<int32_t>(fi);
                    h.location = fname + ":1";
                    h.line_text = f.remark.empty() ? ("窗口 " + fname) : (fname + " — " + f.remark);
                    h.kind = "窗口";
                    push_hit(std::move(h));
                }
                for (const auto& u : f.units) {
                    if (text_matches(u.name) || text_matches(u.remark) || text_matches(u.tag)) {
                        SearchHit h;
                        h.form_index = static_cast<int32_t>(fi);
                        h.unit_id = u.id;
                        h.location = fname + "." + u.name;
                        h.line_text = u.name + "  [" + std::to_string(u.left) + "," + std::to_string(u.top) + " " +
                                      std::to_string(u.width) + "×" + std::to_string(u.height) + "]" +
                                      (u.remark.empty() ? "" : ("  " + u.remark));
                        h.kind = "窗口组件";
                        push_hit(std::move(h));
                    }
                }
                for (const auto& m : f.menus) {
                    if (text_matches(m.caption) || text_matches(m.name) || text_matches(m.remark)) {
                        SearchHit h;
                        h.form_index = static_cast<int32_t>(fi);
                        h.location = fname + ".菜单." + (m.name.empty() ? m.caption : m.name);
                        h.line_text = m.caption + (m.name.empty() ? "" : (" (" + m.name + ")"));
                        h.kind = "窗口菜单";
                        push_hit(std::move(h));
                    }
                }
            }
        }
    }

    if (app.sym_list) {
        algui::ListView lv(app.sym_list);
        for (const auto& h : app.global_search_hits) {
            const char* cells[3] = {h.location.c_str(), h.line_text.c_str(), h.kind.c_str()};
            lv.add_row(cells, 3);
        }
        if (!app.global_search_hits.empty()) algui_list_view_set_selected(app.sym_list, 0);
    }
    update_search_results_summary(app);

    const char* bucket = to_out2 ? "搜寻2" : "搜寻1";
    log_out(app, ALG_CONSOLE_INFO,
            std::string("[") + bucket + "] 整体搜寻 “" + query + "”，共找到 " +
                std::to_string(app.global_search_hits.size()) + " 处匹配：");
    const size_t log_cap = std::min<size_t>(app.global_search_hits.size(), 80u);
    for (size_t i = 0; i < log_cap; ++i) {
        const auto& h = app.global_search_hits[i];
        log_out(app, ALG_CONSOLE_INFO, "  [" + h.kind + "] " + h.location + ": " + h.line_text);
    }
    if (app.global_search_hits.size() > log_cap) {
        log_out(app, ALG_CONSOLE_INFO,
                "  ...其余 " + std::to_string(app.global_search_hits.size() - log_cap) +
                    " 处请直接在「查找符号结果」面板查看并双击跳转");
    }

    if (app.dock && app.slot_sym) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_sym, true).select(app.slot_sym);
    }
    sync_status_and_title(app,
        ("整体搜寻 “" + query + "”: 共 " + std::to_string(app.global_search_hits.size()) +
         " 处匹配（双击结果可跳转）").c_str());
    return app.global_search_hits.size();
}


void switch_form_and_code_cmd(IdeApp& app) {
    if (!app.doc_tabs || app.doc_list.empty() || app.empty_workspace) return;
    const int32_t sel = algui_tab_selected(app.doc_tabs);
    const bool on_form = is_active_tab_form(app);
    if (on_form) {
        auto& designer = active_designer(app);
        if (designer.kind() == DesignerKind::Universal && !designer.flush_to_doc(app)) return;
        if (!resolve_active_form_code_editor(app, true))
            sync_status_and_title(app, "当前窗口尚未创建对应窗口程序集（双击窗口或组件即可自动创建）");
    } else {
        if (sel >= 0 && !is_doc_tab_hidden(app, sel)) app.last_code_tab_index = sel;
        if (is_project_windowless(app)) {
            sync_status_and_title(app, "当前非窗口工程不含设计窗体");
            return;
        }
        if (app.project_doc.loaded && sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size()) {
            const int32_t ai = app.doc_list[static_cast<size_t>(sel)].asm_index;
            if (ai >= 0 && static_cast<size_t>(ai) < app.project_doc.raw.program.assemblies.size()) {
                const auto& raw = app.project_doc.raw;
                const auto& assembly = raw.program.assemblies[static_cast<size_t>(ai)];
                if (assembly.IsWindow()) {
                    const auto fi = core::form_index_for_assembly(raw, assembly);
                    if (fi != std::string::npos) open_or_focus_form_tab(app, fi);
                    else sync_status_and_title(app, "当前窗口程序集未关联窗口");
                    return;
                }
            }
        }
        int32_t form_tab = -1;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].kind == DocTabInfo::Kind::Form) {
                form_tab = static_cast<int32_t>(i);
                break;
            }
        }
        if (form_tab >= 0) {
            reveal_and_select_doc_tab(app, form_tab);
        } else {
            sync_status_and_title(app, "当前非窗口工程不含设计窗体");
        }
    }
}


void finalize_after_doc_tab_close(IdeApp& app, const std::string& status_msg) {
    sync_docs_empty_view(app);
    if (count_visible_doc_tabs(app) > 0) {
        int32_t now_sel = algui_tab_selected(app.doc_tabs);
        if (now_sel < 0 || is_doc_tab_hidden(app, now_sel)) {
            const int32_t n = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
            for (int32_t i = 0; i < n; ++i) {
                if (!is_doc_tab_hidden(app, i)) { now_sel = i; break; }
            }
            if (now_sel >= 0) algui_tab_set_selected(app.doc_tabs, now_sel);
        }
        if (now_sel >= 0) sync_context_for_active_tab(app, now_sel);
    } else {
        app.intellisense.hide();
        app.sig_help.hide();
        app.hover_tip.hide();
        // 已浮动成独立窗口的面板不随空工作区隐藏，否则恢复的浮动布局会被关掉。
        const bool toolbox_floating =
            app.slot_toolbox && app.window && alg_widget_window(app.slot_toolbox) != app.window;
        const bool align_tb_floating =
            app.slot_align_tb && app.window && alg_widget_window(app.slot_align_tb) != app.window;
        if (app.dock && app.slot_toolbox && !toolbox_floating) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, false);
        }
        if (app.dock && app.slot_align_tb && !align_tb_floating) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, false);
        }
        if (app.native_host) alg_widget_set_visible(app.native_host, 0);
        if (app.window) alg_window_sync_native_hosts(app.window);
        sync_toolbar_state(app);
        refresh_locate_toolbar(app);
    }
    sync_status_and_title(app, status_msg.c_str());
    persist_ide_workspace_state(app);
}


static bool close_doc_tab_page(IdeApp& app, int32_t idx) {
    const auto& tab = app.doc_list[static_cast<size_t>(idx)];
    const auto& key = tab.key;
    if (tab.kind == DocTabInfo::Kind::Diff) {
        release_diff_tab_state(tab.page);
        app.doc_list.erase(app.doc_list.begin() + idx);
        algui_tab_close_page(app.doc_tabs, idx);
        return true;
    }
    auto& designer = active_designer(app);
    if (designer.kind() == DesignerKind::Universal && key.starts_with("form:")) {
        if (app.doc_list[idx].canvas == app.universal.canvas) {
            if (!designer.flush_to_doc(app)) return false;
            if (key != "form:0") designer.reset(app);
        }
    } else if (using_mobile_native(app) && tab.kind == DocTabInfo::Kind::Form) {
        if (!mobile_designer::flush_to_doc(app)) return false;
        mobile_designer::reset(app);
    } else if (key == "form:0") {
        if (app.project_doc.loaded && !sync_active_form_to_doc(app)) return false;
    } else if (!sync_code_tab_to_doc(app, static_cast<size_t>(idx), CodeSync::Close)) {
        return false;
    }
    // 常驻主宿主页只隐藏。其他页销毁编辑器前必须已把正文写入工程文档。
    if (key == "form:0" || key == "code:main") {
        set_doc_tab_hidden(app, idx, true);
    } else {
        app.doc_list.erase(app.doc_list.begin() + idx);
        algui_tab_close_page(app.doc_tabs, idx);
    }
    return true;
}


bool close_doc_tab_at(IdeApp& app, int32_t idx) {
    if (!app.doc_tabs || app.empty_workspace ||
        idx < 0 || static_cast<size_t>(idx) >= app.doc_list.size() ||
        idx >= algui_tab_count(app.doc_tabs) || is_doc_tab_hidden(app, idx)) {
        return false;
    }
    const std::string title = app.doc_list[static_cast<size_t>(idx)].title;
    if (!close_doc_tab_page(app, idx)) return false;
    finalize_after_doc_tab_close(app, "已关闭文档页签: " + title);
    return true;
}


bool close_current_doc_tab_cmd(IdeApp& app) {
    if (!app.doc_tabs || app.empty_workspace) return false;
    return close_doc_tab_at(app, algui_tab_selected(app.doc_tabs));
}


int32_t close_other_doc_tabs_except(IdeApp& app, int32_t keep_idx) {
    if (!app.doc_tabs || app.empty_workspace) return 0;
    const std::string keep_key = (keep_idx >= 0 && static_cast<size_t>(keep_idx) < app.doc_list.size())
        ? app.doc_list[static_cast<size_t>(keep_idx)].key : std::string{};
    int32_t closed = 0;
    for (int32_t i = static_cast<int32_t>(app.doc_list.size()) - 1; i >= 0; --i) {
        if (is_doc_tab_hidden(app, i)) continue;
        const auto& key = app.doc_list[static_cast<size_t>(i)].key;
        if (key == keep_key) continue;
        if (close_doc_tab_page(app, i)) ++closed;
    }
    if (closed > 0) {
        finalize_after_doc_tab_close(app, "已关闭其他文档页签（共 " + std::to_string(closed) + " 个）");
    } else {
        sync_status_and_title(app, "没有其他可关闭的文档页签");
    }
    return closed;
}


int32_t close_other_doc_tabs_cmd(IdeApp& app) {
    if (!app.doc_tabs || app.empty_workspace) return 0;
    return close_other_doc_tabs_except(app, algui_tab_selected(app.doc_tabs));
}


int32_t close_doc_tabs_to_right_cmd(IdeApp& app, int32_t pivot_idx) {
    if (!app.doc_tabs || app.empty_workspace || pivot_idx < 0 ||
        static_cast<size_t>(pivot_idx) >= app.doc_list.size()) return 0;
    int32_t closed = 0;
    for (int32_t i = static_cast<int32_t>(app.doc_list.size()) - 1; i > pivot_idx; --i) {
        if (is_doc_tab_hidden(app, i)) continue;
        if (close_doc_tab_page(app, i)) ++closed;
    }
    if (closed > 0) {
        finalize_after_doc_tab_close(app, "已关闭右侧文档页签（共 " + std::to_string(closed) + " 个）");
    } else {
        sync_status_and_title(app, "右侧没有可关闭的文档页签");
    }
    return closed;
}


bool locate_doc_tab_in_prog_tree(IdeApp& app, int32_t tab_idx) {
    if (!app.prog_tree || tab_idx < 0 || static_cast<size_t>(tab_idx) >= app.doc_list.size()) return false;
    const auto& tab = app.doc_list[static_cast<size_t>(tab_idx)];
    int32_t matched = -1;
    for (size_t i = 0; i < app.prog_model.nodes.size(); ++i) {
        const auto& nd = app.prog_model.nodes[i];
        if (!tab.key.empty() && nd.doc_key == tab.key) { matched = static_cast<int32_t>(i); break; }
        if (tab.kind == DocTabInfo::Kind::Form && nd.node_kind == TreeNodeKind::Form &&
            tab.form_index >= 0 && nd.form_index == tab.form_index) {
            matched = static_cast<int32_t>(i);
            break;
        }
        if (tab.kind == DocTabInfo::Kind::Code && nd.node_kind == TreeNodeKind::Assembly &&
            tab.asm_index >= 0 && nd.asm_index == tab.asm_index) {
            matched = static_cast<int32_t>(i);
            break;
        }
    }
    if (matched < 0) return false;
    if (app.dock && app.slot_prog) {
        app.dock_work_visible = true;
        algui::DockPane(app.dock).set_pane_visible(app.slot_prog, true).select(app.slot_prog);
    }
    int32_t p = app.prog_model.nodes[static_cast<size_t>(matched)].parent;
    while (p >= 0 && static_cast<size_t>(p) < app.prog_model.nodes.size()) {
        algui_tree_expand(app.prog_tree, p, 1);
        p = app.prog_model.nodes[static_cast<size_t>(p)].parent;
    }
    algui_tree_set_selected(app.prog_tree, matched);
    alg_widget_set_focus(app.prog_tree);
    sync_status_and_title(app, ("已在程序树中定位: " + tab.title).c_str());
    return true;
}


int32_t close_all_closable_doc_tabs_cmd(IdeApp& app) {
    if (!app.doc_tabs || app.empty_workspace) return 0;
    int32_t closed = 0;
    for (int32_t i = static_cast<int32_t>(app.doc_list.size()) - 1; i >= 0; --i) {
        if (is_doc_tab_hidden(app, i)) continue;
        if (close_doc_tab_page(app, i)) ++closed;
    }
    if (closed > 0) {
        finalize_after_doc_tab_close(app, "已关闭全部文档页签（共 " + std::to_string(closed) + " 个）");
    } else {
        sync_status_and_title(app, "当前没有打开的文档页签");
    }
    return closed;
}


bool cycle_doc_tab_cmd(IdeApp& app, int32_t delta) {
    if (!app.doc_tabs || app.empty_workspace) return false;
    const int32_t n = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
    if (n <= 1) return false;
    const int32_t cur = algui_tab_selected(app.doc_tabs);
    const int32_t base = (cur >= 0 && cur < n) ? cur : 0;
    const int32_t step = (delta >= 0) ? 1 : -1;
    for (int32_t k = 1; k < n; ++k) {
        const int32_t cand = ((base + k * step) % n + n) % n;
        if ((algui_tab_page_flags(app.doc_tabs, cand) & ALGUI_TAB_ITEM_HIDDEN) == 0u) {
            select_doc_tab(app, cand);
            return true;
        }
    }
    return false;
}


static bool dock_slot_is_shown(const IdeApp& app, alg_widget slot) {
    if (!app.dock || !slot) return false;
    alg_rect rc{};
    if (algui_dock_pane_rect(app.dock, slot, &rc) != 0) return true;
    const alg_window host_win = alg_widget_window(app.dock);
    const alg_window slot_win = alg_widget_window(slot);
    return slot_win != 0 && host_win != 0 && slot_win != host_win &&
           alg_widget_is_visible(slot) != 0;
}

void sync_view_menu_checks(IdeApp& app) {
    const bool work_shown = dock_slot_is_shown(app, app.slot_lib) ||
                            dock_slot_is_shown(app, app.slot_prog) ||
                            dock_slot_is_shown(app, app.slot_prop) ||
                            dock_slot_is_shown(app, app.slot_git);
    const bool status_shown = dock_slot_is_shown(app, app.slot_hint) ||
                              dock_slot_is_shown(app, app.slot_errors) ||
                              dock_slot_is_shown(app, app.slot_output) ||
                              dock_slot_is_shown(app, app.slot_sym) ||
                              dock_slot_is_shown(app, app.slot_stk) ||
                              dock_slot_is_shown(app, app.slot_var) ||
                              dock_slot_is_shown(app, app.slot_wat) ||
                              dock_slot_is_shown(app, app.slot_telemetry);
    if (app.dock) {
        app.dock_work_visible = work_shown;
        app.dock_status_visible = status_shown;
    }
    if (!app.view_menu) return;
    auto set_chk = [&](int32_t id, bool on) {
        if (id >= 0) algui_menu_set_item_check(app.view_menu, id, on ? 1 : 0);
    };
    set_chk(app.view_menu_checks.std_tb, dock_slot_is_shown(app, app.slot_std_tb));
    set_chk(app.view_menu_checks.build_tb, dock_slot_is_shown(app, app.slot_build_tb));
    set_chk(app.view_menu_checks.align_tb, dock_slot_is_shown(app, app.slot_align_tb));
    set_chk(app.view_menu_checks.statusbar, app.statusbar && alg_widget_is_visible(app.statusbar) != 0);
    set_chk(app.view_menu_checks.work_dock, work_shown);
    set_chk(app.view_menu_checks.status_dock, status_shown);
    set_chk(app.view_menu_checks.work_and_status, work_shown && status_shown);
    set_chk(app.view_menu_checks.toolbox, dock_slot_is_shown(app, app.slot_toolbox));
    set_chk(app.view_menu_checks.ai, dock_slot_is_shown(app, app.slot_ai));
    set_chk(app.view_menu_checks.git, dock_slot_is_shown(app, app.slot_git));
    set_chk(app.view_menu_grid_id, app.show_grid);
    set_chk(app.view_menu_tray_id, app.general_settings.nonvisual_component_tray);
}


void reset_dock_layout_cmd(IdeApp& app) {
    if (!app.dock) return;
    algui::DockPane dk(app.dock);
    const bool on_form = !app.empty_workspace && is_active_tab_form(app);
    // 优先使用启动时捕获的出厂默认停靠快照，真正还原拖乱的位置、分割比例、浮动窗与侧边自动隐藏状态
    if (!app.default_dock_layout_json.empty()) {
        (void)algui_dock_import_layout(app.dock, app.default_dock_layout_json.c_str());
    }
    app.dock_work_visible = true;
    app.dock_status_visible = true;
    app.toolbox_visible_pref = true;
    if (app.statusbar) {
        alg_widget_set_visible(app.statusbar, 1);
        if (app.root_col) algui_layout_apply(app.root_col);
    }
    if (app.slot_std_tb)    dk.set_pane_visible(app.slot_std_tb, true);
    if (app.slot_build_tb)  dk.set_pane_visible(app.slot_build_tb, true);
    if (app.slot_align_tb)  dk.set_pane_visible(app.slot_align_tb, on_form);
    if (app.slot_telemetry) dk.set_pane_visible(app.slot_telemetry, true);
    if (app.slot_wat)       dk.set_pane_visible(app.slot_wat, true);
    if (app.slot_var)       dk.set_pane_visible(app.slot_var, true);
    if (app.slot_stk)       dk.set_pane_visible(app.slot_stk, true);
    if (app.slot_sym)       dk.set_pane_visible(app.slot_sym, true);
    if (app.slot_errors)    dk.set_pane_visible(app.slot_errors, true);
    if (app.slot_output)    dk.set_pane_visible(app.slot_output, true);
    if (app.slot_hint)      dk.set_pane_visible(app.slot_hint, true);
    if (app.slot_prop)      dk.set_pane_visible(app.slot_prop, true);
    if (app.slot_git)       dk.set_pane_visible(app.slot_git, true);
    if (app.slot_lib)       dk.set_pane_visible(app.slot_lib, true);
    if (app.slot_prog)      dk.set_pane_visible(app.slot_prog, true);
    if (app.slot_ai)        dk.set_pane_visible(app.slot_ai, true);
    if (app.slot_toolbox)   dk.set_pane_visible(app.slot_toolbox, on_form);
    if (on_form && app.slot_toolbox) dk.select(app.slot_toolbox);
    else if (app.slot_ai) dk.select(app.slot_ai);
    if (app.slot_prog)      dk.select(app.slot_prog);
    if (on_form && app.slot_hint) dk.select(app.slot_hint);
    else if (!on_form && app.slot_errors) dk.select(app.slot_errors);
    if (!app.suppress_mru_persist) {
        app.general_settings.dock_layout.clear();
        app.general_settings.right_dock_share = 0.165;
        (void)core::save_ide_general_settings(app.general_settings);
    }
    sync_toolbar_state(app);
    sync_view_menu_checks(app);
    log_out(app, ALG_CONSOLE_INFO, "已恢复默认界面布局（停靠位置、分割比例、工具条与状态条均已还原）");
    sync_status_and_title(app, "已恢复默认界面布局");
}


void toggle_design_grid_cmd(IdeApp& app) {
    app.show_grid = !app.show_grid;
    app.general_settings.show_design_grid = app.show_grid;
    if (app.view_menu && app.view_menu_grid_id >= 0) {
        algui_menu_set_item_check(app.view_menu, app.view_menu_grid_id, app.show_grid ? 1 : 0);
    }
    if (app.fne_host.is_bridged() && app.fne_host.core_loaded()) {
        app.fne_host.set_grid_options(app.show_grid, 8, 8);
    }
    sync_native_form(app);
    if (app.designer_canvas) alg_widget_invalidate(app.designer_canvas);
    sync_status_and_title(app, app.show_grid ? "已开启设计窗对齐点阵" : "已隐藏设计窗对齐点阵");
}


void toggle_nonvisual_tray_cmd(IdeApp& app) {
    app.general_settings.nonvisual_component_tray = !app.general_settings.nonvisual_component_tray;
    if (!app.suppress_mru_persist) {
        (void)core::save_ide_general_settings(app.general_settings);
    }
    if (app.view_menu && app.view_menu_tray_id >= 0) {
        algui_menu_set_item_check(app.view_menu, app.view_menu_tray_id,
                                  app.general_settings.nonvisual_component_tray ? 1 : 0);
    }
    refresh_designer_frame(app);
    if (alg_widget c = active_designer_canvas(app)) {
        sync_designer_scrollbars(c);
        alg_widget_invalidate(c);
    }
    sync_status_and_title(app, app.general_settings.nonvisual_component_tray
                                   ? "不可视组件已切入底部独立托盘（类似 WinForms，不影响 .e 坐标）"
                                   : "不可视组件已切回传统窗体画布摆放");
}


void open_project_folder_cmd(IdeApp& app) {
    if (app.empty_workspace) {
        constexpr const char* kMsg = "当前未打开工程";
        sync_status_and_title(app, kMsg);
        show_ide_toast(app, kMsg, 1);
        return;
    }
    if (!app.project_doc.loaded || app.project_doc.path_utf8.empty()) {
        constexpr const char* kMsg = "当前为内存工程，暂未保存到本地磁盘（按 Ctrl+S 保存后可打开目录）";
        log_out(app, ALG_CONSOLE_INFO, kMsg);
        sync_status_and_title(app, kMsg);
        show_ide_toast(app, kMsg, 1);
        return;
    }
    const std::string target = app.project_doc.path_utf8;
    if (ec_open_in_file_manager(target.c_str()) != 0) {
        log_out(app, ALG_CONSOLE_INFO, "已在系统文件管理器中打开: " + target);
        sync_status_and_title(app, ("已打开目录: " + target).c_str());
    } else {
        log_out(app, ALG_CONSOLE_WARN, "无法在文件管理器中打开路径: " + target);
        sync_status_and_title(app, "打开目录失败：目标路径不存在或不可访问");
        show_ide_toast(app, "打开目录失败：目标路径不存在或不可访问", 2);
    }
}


void refresh_welcome_recent_list(IdeApp& app) {
    if (!app.welcome_recent_list) return;
    app.welcome_recent_paths.clear();
    algui::ListView lv(app.welcome_recent_list);
    lv.clear_rows();
    if (app.recent_files.empty()) {
        const char* cells[2] = {"(暂无最近打开的工程)", "点击上方“新建工程”或“打开工程”开始"};
        lv.add_row(cells, 2);
        return;
    }
    const size_t n = std::min<size_t>(app.recent_files.size(), 10u);
    for (size_t i = 0; i < n; ++i) {
        const std::string& path = app.recent_files[i];
        const auto p = core::utf8_to_fs_path(path);
        const std::string fname = core::fs_path_to_utf8(p.filename());
        const std::string& name = fname.empty() ? path : fname;
        const char* cells[2] = {name.c_str(), path.c_str()};
        lv.add_row(cells, 2);
        app.welcome_recent_paths.push_back(path);
    }
}


void exit_empty_workspace(IdeApp& app) {
    if (!app.empty_workspace) return;
    app.empty_workspace = false;
    sync_docs_empty_view(app);
}


bool focus_datatype_decl(IdeApp& app, int32_t data_type_index) {
    if (!app.has_loaded_project) return false;
    const auto& dts = app.project_doc.raw.program.dataTypes;
    if (data_type_index < 0 || static_cast<size_t>(data_type_index) >= dts.size()) return false;
    const auto& dt = dts[static_cast<size_t>(data_type_index)];
    if (dt.flags & 0x02u) return false;
    open_doc_by_key(app, "code:datatypes");
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;
    int32_t visible_ordinal = -1;
    int32_t seen_visible = 0;
    for (size_t i = 0; i < dts.size(); ++i) {
        if (dts[i].flags & 0x02u) continue;
        if (static_cast<int32_t>(i) == data_type_index) { visible_ordinal = seen_visible; break; }
        ++seen_visible;
    }
    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t target_row = -1;
    int32_t row_ordinal = 0;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_DATA_TYPE) continue;
        const char* nm = algui_code_editor_cell_text(ed, r, 0);
        const std::string cell = nm ? std::string(core::trim_ascii_sv(nm)) : std::string();
        if (!dt.name.empty() && cell == dt.name) { target_row = r; break; }
        if (target_row < 0 && row_ordinal == visible_ordinal) target_row = r;
        ++row_ordinal;
    }
    if (target_row < 0) {
        sync_status_and_title(app, ("未在数据类型页找到: " + dt.name).c_str());
        return false;
    }
    algui_code_editor_scroll_to_row(ed, target_row);
    algui_code_editor_focus_cell(ed, target_row, 0, 0);
    algui_code_editor_select_row(ed, target_row);
    sync_status_and_title(app, ("已定位到数据类型: " + dt.name).c_str());
    return true;
}


bool focus_subroutine_decl(IdeApp& app, int32_t asm_index, uint32_t handler_id, const std::string& sub_name) {
    if (!app.has_loaded_project) return false;
    const auto& asms = app.project_doc.raw.program.assemblies;
    if (asm_index < 0 || static_cast<size_t>(asm_index) >= asms.size()) return false;
    const std::string key = (asm_index == 0) ? "code:main" : ("code:asm:" + std::to_string(asm_index));
    open_doc_by_key(app, key, asm_index);
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;

    int32_t expected_ordinal = -1;
    if (handler_id != 0u) {
        const uint32_t asm_id = asms[static_cast<size_t>(asm_index)].id;
        int32_t seen = 0;
        for (const auto& h : app.project_doc.raw.program.handlers) {
            if (h.assembly != asm_id) continue;
            if (h.id == handler_id) { expected_ordinal = seen; break; }
            ++seen;
        }
    }

    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t target_row = -1;
    int32_t row_ordinal = 0;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_SUB) continue;
        const char* nm = algui_code_editor_cell_text(ed, r, 0);
        const std::string cell = nm ? std::string(core::trim_ascii_sv(nm)) : std::string();
        if (!sub_name.empty() && cell == sub_name) { target_row = r; break; }
        if (target_row < 0 && expected_ordinal >= 0 && row_ordinal == expected_ordinal) target_row = r;
        ++row_ordinal;
    }
    if (target_row < 0) {
        sync_status_and_title(app, ("未在当前程序集找到子程序: " + sub_name).c_str());
        return false;
    }
    algui_code_editor_scroll_to_row(ed, target_row);
    algui_code_editor_focus_cell(ed, target_row, 0, 0);
    algui_code_editor_select_row(ed, target_row);
    sync_status_and_title(app, ("已定位到子程序: " + sub_name).c_str());
    return true;
}


bool focus_dll_command_decl(IdeApp& app, int32_t dll_cmd_index) {
    if (!app.has_loaded_project) return false;
    const auto& dlls = app.project_doc.raw.program.dllCommands;
    if (dll_cmd_index < 0 || static_cast<size_t>(dll_cmd_index) >= dlls.size()) return false;
    const auto& d = dlls[static_cast<size_t>(dll_cmd_index)];
    if (d.flags & 0x04u) return false;
    open_doc_by_key(app, "code:dll");
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;

    int32_t visible_ordinal = -1;
    int32_t seen_visible = 0;
    for (size_t i = 0; i < dlls.size(); ++i) {
        if (dlls[i].flags & 0x04u) continue;
        if (static_cast<int32_t>(i) == dll_cmd_index) { visible_ordinal = seen_visible; break; }
        ++seen_visible;
    }
    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t target_row = -1;
    int32_t row_ordinal = 0;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_DLL_CMD) continue;
        const char* nm = algui_code_editor_cell_text(ed, r, 0);
        const std::string cell = nm ? std::string(core::trim_ascii_sv(nm)) : std::string();
        if (!d.name.empty() && cell == d.name) { target_row = r; break; }
        if (target_row < 0 && row_ordinal == visible_ordinal) target_row = r;
        ++row_ordinal;
    }
    if (target_row < 0) {
        sync_status_and_title(app, ("未在动态库命令表找到: " + d.name).c_str());
        return false;
    }
    algui_code_editor_scroll_to_row(ed, target_row);
    algui_code_editor_focus_cell(ed, target_row, 0, 0);
    algui_code_editor_select_row(ed, target_row);
    sync_status_and_title(app, ("已定位到动态库命令: " + d.name).c_str());
    return true;
}


void enter_empty_workspace(IdeApp& app, const char* status_msg) {
    persist_ide_workspace_state(app);
    app.prog_tree_expanded.clear();
    reset_ai_panel_for_project_change(app);
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    stop_running_project(app);
    universal::reset(app);
    mobile_designer::reset(app);

    while (app.doc_tabs && algui_tab_count(app.doc_tabs) > 2) {
        const int32_t last = algui_tab_count(app.doc_tabs) - 1;
        if (static_cast<size_t>(last) < app.doc_list.size()) {
            if (app.doc_list[static_cast<size_t>(last)].kind == DocTabInfo::Kind::Diff) {
                release_diff_tab_state(app.doc_list[static_cast<size_t>(last)].page);
            }
            app.doc_list.erase(app.doc_list.begin() + last);
        }
        algui_tab_close_page(app.doc_tabs, last);
    }

    app.android_signing = {};
    app.project_doc = core::IdeProjectDoc{};
    app.has_loaded_project = false;
    app.safe_view_only = false;
    if (app.code_editor) algui_code_editor_set_readonly(app.code_editor, 0);
    app.empty_workspace = true;
    sync_win32_dsl_panel(app);
    app.active_form_index = -1;
    app.toolbox_drop_seq = 0;
    app.locked_unit_ids.clear();
    app.designer_undo.clear();
    app.nav_history.clear();
    app.selected_live_unit = 0;
    app.selected_live_units.clear();
    app.armed_tool_name.clear();
    app.armed_tool_data_type = 0;
    app.build_diagnostics.clear();
    app.global_search_hits.clear();
    if (app.sym_list) algui::ListView(app.sym_list).clear_rows();
    update_search_results_summary(app);

    stop_async_live_check(app);
    stop_async_desktop_build(app);
    stop_async_probe_libraries(app);
    app.fne_host.destroy_all_forms();
    const bool had_project_lib_dir = !app.fne_host.project_lib_dir_utf8().empty();
    app.fne_host.set_project_library_directory({});
    if (had_project_lib_dir) {
        app.sdk_meta.clear_extra_libraries();
        if (app.fne_host.core_loaded()) {
            (void)app.fne_host.populate_sdk_metadata(app.sdk_meta, eobjparse::text::Charset::Gbk);
        }
        rebuild_toolbox(app);
    }
    populate_library_tree(app);
    if (app.designer_frame_img) {
        alg_image_destroy(app.designer_frame_img);
        app.designer_frame_img = 0;
    }
    if (app.native_host) alg_widget_set_visible(app.native_host, 0);
    if (app.window) alg_window_sync_native_hosts(app.window);

    app.live_props.clear();
    app.prop_target_labels = {"(未打开工程)"};
    if (app.prop_target) {
        app.prop_target_syncing = true;
        const alg_item_model empty_m = make_string_vec_model(&app.prop_target_labels);
        algui_combo_box_set_model(app.prop_target, &empty_m);
        algui_combo_box_set_selected(app.prop_target, 0);
        app.prop_target_syncing = false;
    }
    if (app.prop_grid) algui_prop_grid_clear(app.prop_grid);
    refresh_prop_event_combo(app);

    if (app.code_editor) {
        int32_t err_ln = 0;
        algui_code_editor_load_source(app.code_editor, "", &err_ln);
    }
    for (auto& d : app.doc_list) {
        d.dirty = false;
        d.unsaved = false;
    }
    clear_all_doc_tabs_unsaved(app);

    if (app.doc_tabs) alg_widget_set_visible(app.doc_tabs, 0);
    if (app.no_doc_panel) alg_widget_set_visible(app.no_doc_panel, 0);
    if (app.welcome_panel) alg_widget_set_visible(app.welcome_panel, 1);
    refresh_welcome_recent_list(app);
    const bool toolbox_floating =
        app.slot_toolbox && app.window && alg_widget_window(app.slot_toolbox) != app.window;
    const bool align_tb_floating =
        app.slot_align_tb && app.window && alg_widget_window(app.slot_align_tb) != app.window;
    if (app.dock && app.slot_toolbox && !toolbox_floating) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, false);
    }
    if (app.dock && app.slot_align_tb && !align_tb_floating) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, false);
    }
    if (app.dock && app.slot_prog) {
        algui::DockPane(app.dock).select(app.slot_prog);
    }

    rebuild_error_list(app);
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    sync_toolbar_state(app);
    refresh_git_panel_status(app, true);
    sync_status_and_title(app, status_msg);
    if (app.docs_host) algui_layout_apply(app.docs_host);
    if (app.window) {
        if (auto r = alg_window_root(app.window)) {
            algui_layout_apply(r);
            alg_widget_invalidate(r);
        }
    }
}


void close_current_project_cmd(IdeApp& app) {
    if (app.empty_workspace) {
        sync_status_and_title(app, "当前未打开任何工程");
        return;
    }
    confirm_project_change(app, "关闭工程", [&app]() {
        enter_empty_workspace(app, "已关闭工程");
        log_out(app, ALG_CONSOLE_INFO, "已关闭当前工程并回到空工作区");
    });
}


bool rename_selected_prog_tree_item_cmd(IdeApp& app) {
    if (app.debug_readonly) return false;
    if (!app.prog_tree || !app.has_loaded_project || app.safe_view_only) return false;
    const int32_t node_id = algui_tree_selected(app.prog_tree);
    if (node_id < 0 || static_cast<size_t>(node_id) >= app.prog_model.nodes.size()) return false;
    const auto nd = app.prog_model.nodes[static_cast<size_t>(node_id)];
    if (nd.node_kind == TreeNodeKind::Folder && nd.folder_index != 0u) {
        rename_folder_cmd(app, nd.folder_index);
        return true;
    }
    if (nd.node_kind == TreeNodeKind::Form && nd.form_index >= 0) {
        rename_form_cmd(app, static_cast<size_t>(nd.form_index));
        return true;
    }
    if (nd.node_kind == TreeNodeKind::Assembly && nd.asm_index >= 0 &&
        static_cast<size_t>(nd.asm_index) < app.project_doc.raw.program.assemblies.size()) {
        const size_t ai = static_cast<size_t>(nd.asm_index);
        rename_assembly_cmd(app, ai);
        return true;
    }
    return false;
}


bool delete_selected_prog_tree_item_cmd(IdeApp& app) {
    if (app.debug_readonly) return false;
    if (!app.prog_tree || !app.has_loaded_project || app.safe_view_only) return false;
    const int32_t node_id = algui_tree_selected(app.prog_tree);
    if (node_id < 0 || static_cast<size_t>(node_id) >= app.prog_model.nodes.size()) return false;
    const auto nd = app.prog_model.nodes[static_cast<size_t>(node_id)];
    if (nd.node_kind == TreeNodeKind::Folder && nd.folder_index != 0u) {
        delete_folder_cmd(app, nd.folder_index);
        return true;
    }
    if (nd.node_kind == TreeNodeKind::Form && nd.form_index >= 0) {
        delete_form_cmd(app, static_cast<size_t>(nd.form_index));
        return true;
    }
    if (nd.node_kind == TreeNodeKind::Assembly && nd.asm_index >= 0 &&
        static_cast<size_t>(nd.asm_index) < app.project_doc.raw.program.assemblies.size()) {
        delete_assembly_cmd(app, static_cast<size_t>(nd.asm_index));
        return true;
    }
    if ((nd.node_kind == TreeNodeKind::PicResource || nd.node_kind == TreeNodeKind::SoundResource) &&
        nd.res_id != 0u) {
        delete_binary_resource_cmd(app, nd.res_id, nd.label);
        return true;
    }
    return false;
}


int32_t execute_ide_accel_command(IdeApp& app, uint32_t command_id) {
    // 若当前存在打开的弹出菜单/组合框弹层，拒绝拦截，交给弹层优先处理
    if (algui_popup_top() != 0) return 0;

    app.hover_tip.hide();
    alg_widget active_ed = app.active_code_editor();
    if (app.universal.source && alg_window_focused_widget(app.window) == app.universal.source) {
        if (command_id == IDE_CMD_UNDO) return algui_edit_box_undo(app.universal.source);
        if (command_id == IDE_CMD_REDO) return algui_edit_box_redo(app.universal.source);
    }
    switch (command_id) {
        case IDE_CMD_TOGGLE_BP:
            toggle_breakpoint_cmd(app, active_ed);
            return 1;
        case IDE_CMD_COND_BP:
            app.intellisense.hide();
            app.sig_help.hide();
            open_cond_breakpoint_dialog(app, true);
            return 1;
        case IDE_CMD_EVAL_EXPR:
            app.intellisense.hide();
            app.sig_help.hide();
            open_eval_expr_dialog(app, true);
            return 1;
        case IDE_CMD_CLEAR_ALL_BP:
            clear_all_breakpoints_cmd(app, active_ed);
            return 1;
        case IDE_CMD_TOGGLE_BOOKMARK:
            toggle_bookmark_cmd(app, active_ed);
            return 1;
        case IDE_CMD_F2_SMART:
            if (app.window && app.prog_tree && alg_window_focused_widget(app.window) == app.prog_tree) {
                if (rename_selected_prog_tree_item_cmd(app)) return 1;
            }
            (void)jump_bookmark_cmd(app, active_ed, true);
            return 1;
        case IDE_CMD_NEXT_BOOKMARK:
            (void)jump_bookmark_cmd(app, active_ed, true);
            return 1;
        case IDE_CMD_PREV_BOOKMARK:
            (void)jump_bookmark_cmd(app, active_ed, false);
            return 1;
        case IDE_CMD_FIND_NEXT:
            (void)find_in_active_editor_cmd(app, active_ed, true);
            return 1;
        case IDE_CMD_FIND_PREV:
            (void)find_in_active_editor_cmd(app, active_ed, false);
            return 1;
        case IDE_CMD_FOCUS_PROP:
            if (app.dock && app.slot_prop) {
                app.dock_work_visible = true;
                algui::DockPane(app.dock).set_pane_visible(app.slot_prop, true).select(app.slot_prop);
                if (app.prop_grid) alg_widget_set_focus(app.prop_grid);
                sync_status_and_title(app, "已定位到属性面板 (F4)");
                return 1;
            }
            return 0;
        case IDE_CMD_RUN_START:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)run_current_project(app);
            return 1;
        case IDE_CMD_RUN_STOP:
            stop_running_project(app);
            return 1;
        case IDE_CMD_DEBUG_STEP_OVER:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)debug_step_cmd(app, core::DebugStepMode::Over);
            return 1;
        case IDE_CMD_DEBUG_STEP_INTO:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)debug_step_cmd(app, core::DebugStepMode::Into);
            return 1;
        case IDE_CMD_DEBUG_STEP_OUT:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)debug_step_cmd(app, core::DebugStepMode::Out);
            return 1;
        case IDE_CMD_DEBUG_RUN_TO_CURSOR:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)debug_run_to_cursor_cmd(app);
            return 1;
        case IDE_CMD_BUILD_DYNAMIC:
            app.intellisense.hide();
            app.sig_help.hide();
            prompt_and_build_project(app, core::BuildMode::Dynamic);
            return 1;
        case IDE_CMD_BUILD_STATIC:
            app.intellisense.hide();
            app.sig_help.hide();
            prompt_and_build_project(app, core::BuildMode::Static);
            return 1;
        case IDE_CMD_BUILD_STATIC_X64:
            app.intellisense.hide();
            app.sig_help.hide();
            prompt_and_build_project(app, core::BuildMode::Static, 1);
            return 1;
        case IDE_CMD_BOOKMARK_JUMP_DLG:
            app.intellisense.hide();
            app.sig_help.hide();
            open_bookmark_jump_dialog(app, true);
            return 1;
        case IDE_CMD_GOTO_DEF:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)jump_to_definition_cmd(app);
            return 1;
        case IDE_CMD_CONTEXT_HELP:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)show_context_help_cmd(app);
            return 1;
        case IDE_CMD_NEXT_ERROR:
            (void)jump_adjacent_error_cmd(app, 1);
            return 1;
        case IDE_CMD_PREV_ERROR:
            (void)jump_adjacent_error_cmd(app, -1);
            return 1;
        case IDE_CMD_PANEL_CONTEXT_MENU: {
            const alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0;
            if (!fw) return 0;
            if (fw == app.err_list || fw == app.sym_list || fw == app.wat_list) {
                const alg_rect wb = alg_widget_get_bounds(fw);
                float px = wb.x + 28.0f, py = wb.y + 32.0f;
                const int32_t sel = algui_list_view_selected(fw);
                alg_rect rr{};
                if (sel >= 0 && algui_list_view_row_rect(fw, sel, &rr)) {
                    px = rr.x + 36.0f;
                    py = rr.y + rr.h;
                }
                return (fw == app.err_list) ? show_error_list_context_menu(app, px, py)
                     : (fw == app.sym_list) ? show_search_results_context_menu(app, px, py)
                                            : show_debug_watch_context_menu(app, px, py);
            }
            if (fw == app.out_console) {
                const alg_rect wb = alg_widget_get_bounds(fw);
                float px = wb.x + 28.0f, py = wb.y + 24.0f;
                const int32_t sel = algui_console_selected(fw);
                alg_rect lr{};
                if (sel >= 0 && algui_console_line_rect(fw, sel, &lr)) {
                    px = lr.x + 36.0f;
                    py = lr.y + lr.h;
                }
                return show_output_console_context_menu(app, px, py);
            }
            if (fw == app.hint_memo) {
                const alg_rect wb = alg_widget_get_bounds(fw);
                return show_hint_memo_context_menu(app, wb.x + 28.0f, wb.y + 24.0f);
            }
            return 0;
        }
        case IDE_CMD_PANEL_COPY: {
            const alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0;
            if (fw && fw == app.err_list) return copy_selected_error_diag_cmd(app, false) ? 1 : 0;
            if (fw && fw == app.sym_list) return copy_selected_search_hit_cmd(app, false) ? 1 : 0;
            if (fw && fw == app.out_console) return copy_output_console_cmd(app, false) ? 1 : 0;
            if (fw && (fw == app.stk_list || fw == app.var_list || fw == app.wat_list)) {
                const int32_t sel = algui_list_view_selected(fw);
                if (sel >= 0) {
                    const int32_t cols = (fw == app.var_list) ? 4 : 3;
                    algui_list_view_select_cell_range(fw, sel, 0, sel, cols - 1, 0);
                    const int32_t copied = algui_list_view_copy_cells(fw);
                    algui_list_view_clear_cell_ranges(fw);
                    if (copied > 0) {
                        sync_status_and_title(app, "已复制当前调试表格行（TSV）到剪贴板");
                        return 1;
                    }
                }
            }
            return 0;
        }
        case IDE_CMD_PANEL_SELECT_ALL: {
            const alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0;
            if (fw && fw == app.out_console) {
                algui_console_select_all(app.out_console);
                return 1;
            }
            return 0;
        }
        case IDE_CMD_UNDO:
            if (is_active_tab_form(app)) return designer_undo_cmd(app) ? 1 : 0;
            if (active_ed) return algui_code_editor_undo(active_ed) ? 1 : 0;
            return 0;
        case IDE_CMD_REDO:
            if (is_active_tab_form(app)) return designer_redo_cmd(app) ? 1 : 0;
            if (active_ed) return algui_code_editor_redo(active_ed) ? 1 : 0;
            return 0;
        case IDE_CMD_NAV_BACK:
            (void)nav_go_back_cmd(app);
            return 1;
        case IDE_CMD_NAV_FORWARD:
            (void)nav_go_forward_cmd(app);
            return 1;
        case IDE_CMD_PREV_SUB:
        case IDE_CMD_NEXT_SUB: {
            if (is_active_tab_form(app) || !active_ed) return 0;
            const alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0;
            if (fw != 0 && fw != active_ed && alg_widget_parent(fw) != active_ed) return 0;
            const int32_t act = (command_id == IDE_CMD_PREV_SUB)
                ? ALGUI_CODE_ACT_PREV_SUB : ALGUI_CODE_ACT_NEXT_SUB;
            if (algui_code_editor_can_exec_action(active_ed, act, 0)) {
                app.nav_history.push_before_jump(capture_current_nav_location(app));
                if (algui_code_editor_exec_action(active_ed, act, 0)) {
                    sync_status_and_title(app, command_id == IDE_CMD_PREV_SUB
                        ? "已定位到上一子程序" : "已定位到下一子程序");
                }
            }
            return 1;
        }
        case IDE_CMD_COMMENT_LINES:
        case IDE_CMD_UNCOMMENT_LINES: {
            if (is_active_tab_form(app) || !active_ed) return 0;
            const int32_t act = (command_id == IDE_CMD_COMMENT_LINES)
                ? ALGUI_CODE_ACT_COMMENT_LINES : ALGUI_CODE_ACT_UNCOMMENT_LINES;
            if (algui_code_editor_can_exec_action(active_ed, act, 0) &&
                algui_code_editor_exec_action(active_ed, act, 0)) {
                mark_code_editor_unsaved(app, active_ed);
                sync_status_and_title(app, command_id == IDE_CMD_COMMENT_LINES
                    ? "已屏蔽选中代码行" : "已解除选中代码行屏蔽");
            }
            return 1;
        }
        case IDE_CMD_GOTO_EXEC_ROW:
            if (app.debug_session.is_paused() && app.debug_exec_handler != 0u) {
                app.nav_history.push_before_jump(capture_current_nav_location(app));
                if (app.viewing_other_thread()) {
                    select_debug_thread(app, app.debug_stop_tid);
                } else if (app.debug_view_frame != 0) {
                    select_debug_frame(app, 0);
                } else if (locate_debug_source(app, app.debug_exec_handler, app.debug_exec_source, true)) {
                    sync_status_and_title(app, "已定位到现行执行位置");
                }
                return 1;
            }
            if (!is_active_tab_form(app) && active_ed) {
                if (algui_code_editor_can_exec_action(active_ed, ALGUI_CODE_ACT_GOTO_EXEC_ROW, 0)) {
                    app.nav_history.push_before_jump(capture_current_nav_location(app));
                    if (algui_code_editor_exec_action(active_ed, ALGUI_CODE_ACT_GOTO_EXEC_ROW, 0)) {
                        sync_status_and_title(app, "已定位到现行执行位置");
                    }
                } else {
                    sync_status_and_title(app, "当前代码页未设置现行执行位置");
                }
                return 1;
            }
            return 0;
        case IDE_CMD_INSERT_GLOBAL:
            app.intellisense.hide();
            app.sig_help.hide();
            insert_global_var_cmd(app);
            return 1;
        case IDE_CMD_INSERT_UNIT:
            app.intellisense.hide();
            app.sig_help.hide();
            insert_current_unit_cmd(app);
            return 1;
        case IDE_CMD_FILE_NEW:
            app.intellisense.hide();
            app.sig_help.hide();
            request_new_project_page(app);
            return 1;
        case IDE_CMD_FIND:
            app.intellisense.hide();
            app.sig_help.hide();
            open_ide_find_bar(app, false);
            return 1;
        case IDE_CMD_REPLACE:
            app.intellisense.hide();
            app.sig_help.hide();
            open_ide_find_bar(app, true);
            return 1;
        case IDE_CMD_SWITCH_FORM_CODE:
            switch_form_and_code_cmd(app);
            return 1;
        case IDE_CMD_MENU_EDITOR:
            app.intellisense.hide();
            app.sig_help.hide();
            open_menu_editor_dialog(app, true);
            return 1;
        case IDE_CMD_BRING_TO_FRONT:
            if (!is_active_tab_form(app)) return 0;
            (void)reorder_selected_designer_units_zorder(app, true);
            return 1;
        case IDE_CMD_SEND_TO_BACK:
            if (!is_active_tab_form(app)) return 0;
            (void)reorder_selected_designer_units_zorder(app, false);
            return 1;
        case IDE_CMD_FILE_SAVE:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)save_current_project(app, false);
            return 1;
        case IDE_CMD_FILE_SAVE_AS:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)save_current_project(app, true);
            return 1;
        case IDE_CMD_FILE_OPEN:
            app.intellisense.hide();
            app.sig_help.hide();
            request_open_eproject_dialog(app);
            return 1;
        case IDE_CMD_TAB_CLOSE:
            (void)close_current_doc_tab_cmd(app);
            return 1;
        case IDE_CMD_TAB_NEXT:
            return cycle_doc_tab_cmd(app, 1) ? 1 : 0;
        case IDE_CMD_TAB_PREV:
            return cycle_doc_tab_cmd(app, -1) ? 1 : 0;
        case IDE_CMD_FILE_EXIT:
            app.intellisense.hide();
            app.sig_help.hide();
            request_exit_ide(app);
            return 1;
        case IDE_CMD_SEARCH_LIB_MODULE:
            app.intellisense.hide();
            app.sig_help.hide();
            open_lib_module_search_dialog(app, true);
            return 1;
        case IDE_CMD_SEARCH_GLOBAL:
            app.intellisense.hide();
            app.sig_help.hide();
            open_global_search_dialog(app, true);
            return 1;
        case IDE_CMD_GLOBAL_REPLACE:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)open_global_replace_dialog(app, true);
            return 1;
        case IDE_CMD_MODULE_QUICK_DROPDOWN:
            app.intellisense.hide();
            app.sig_help.hide();
            toggle_module_quick_dropdown(app);
            return 1;
        case IDE_CMD_SCREEN_COLOR_PICK:
            (void)open_screen_color_picker_dialog(app, true);
            return 1;
        case IDE_CMD_TOGGLE_WORK_DOCK:
            if (!app.dock) return 0;
            {
                algui::DockPane dk(app.dock);
                const bool cur_shown = dock_slot_is_shown(app, app.slot_lib) ||
                                       dock_slot_is_shown(app, app.slot_prog) ||
                                       dock_slot_is_shown(app, app.slot_prop) ||
                                       dock_slot_is_shown(app, app.slot_git);
                app.dock_work_visible = !cur_shown;
                if (app.dock_work_visible) {
                    if (app.slot_git)  dk.set_pane_visible(app.slot_git, true);
                    if (app.slot_prop) dk.set_pane_visible(app.slot_prop, true);
                    if (app.slot_lib)  dk.set_pane_visible(app.slot_lib, true);
                    if (app.slot_prog) dk.set_pane_visible(app.slot_prog, true);
                    if (app.slot_prog) dk.select(app.slot_prog);
                } else {
                    if (app.slot_prog) dk.set_pane_visible(app.slot_prog, false);
                    if (app.slot_lib)  dk.set_pane_visible(app.slot_lib, false);
                    if (app.slot_prop) dk.set_pane_visible(app.slot_prop, false);
                    if (app.slot_git)  dk.set_pane_visible(app.slot_git, false);
                }
            }
            sync_toolbar_state(app);
            return 1;
        case IDE_CMD_TOGGLE_STATUS_DOCK:
            if (!app.dock) return 0;
            {
                algui::DockPane dk(app.dock);
                const bool cur_shown = dock_slot_is_shown(app, app.slot_hint) ||
                                       dock_slot_is_shown(app, app.slot_errors) ||
                                       dock_slot_is_shown(app, app.slot_output) ||
                                       dock_slot_is_shown(app, app.slot_sym) ||
                                       dock_slot_is_shown(app, app.slot_stk) ||
                                       dock_slot_is_shown(app, app.slot_var) ||
                                       dock_slot_is_shown(app, app.slot_wat) ||
                                       dock_slot_is_shown(app, app.slot_telemetry);
                app.dock_status_visible = !cur_shown;
                if (app.dock_status_visible) {
                    if (app.slot_telemetry) dk.set_pane_visible(app.slot_telemetry, true);
                    if (app.slot_wat)       dk.set_pane_visible(app.slot_wat, true);
                    if (app.slot_var)       dk.set_pane_visible(app.slot_var, true);
                    if (app.slot_stk)       dk.set_pane_visible(app.slot_stk, true);
                    if (app.slot_sym)       dk.set_pane_visible(app.slot_sym, true);
                    if (app.slot_errors)    dk.set_pane_visible(app.slot_errors, true);
                    if (app.slot_output)    dk.set_pane_visible(app.slot_output, true);
                    if (app.slot_hint)      dk.set_pane_visible(app.slot_hint, true);
                    if (app.slot_hint)      dk.select(app.slot_hint);
                } else {
                    if (app.slot_hint)      dk.set_pane_visible(app.slot_hint, false);
                    if (app.slot_output)    dk.set_pane_visible(app.slot_output, false);
                    if (app.slot_errors)    dk.set_pane_visible(app.slot_errors, false);
                    if (app.slot_sym)       dk.set_pane_visible(app.slot_sym, false);
                    if (app.slot_stk)       dk.set_pane_visible(app.slot_stk, false);
                    if (app.slot_var)       dk.set_pane_visible(app.slot_var, false);
                    if (app.slot_wat)       dk.set_pane_visible(app.slot_wat, false);
                    if (app.slot_telemetry) dk.set_pane_visible(app.slot_telemetry, false);
                }
            }
            sync_toolbar_state(app);
            return 1;
        case IDE_CMD_TOGGLE_WORK_AND_STATUS_DOCK:
            if (!app.dock) return 0;
            {
                sync_view_menu_checks(app);
                const bool show = !app.dock_work_visible || !app.dock_status_visible;
                if (app.dock_work_visible != show) (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_DOCK);
                if (app.dock_status_visible != show) (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_STATUS_DOCK);
            }
            sync_toolbar_state(app);
            return 1;
        case IDE_CMD_TOGGLE_PROP_DOCK:
            if (!app.dock || !app.slot_prop) return 0;
            {
                algui::DockPane dk(app.dock);
                app.dock_work_visible = true;
                dk.set_pane_visible(app.slot_prop, true).select(app.slot_prop);
                if (app.prop_grid) alg_widget_set_focus(app.prop_grid);
            }
            sync_view_menu_checks(app);
            return 1;
        case IDE_CMD_TOGGLE_TOOLBOX_DOCK:
            if (!app.dock) return 0;
            {
                algui::DockPane dk(app.dock);
                app.toolbox_visible_pref = !app.toolbox_visible_pref;
                if (app.slot_toolbox) {
                    dk.set_pane_visible(app.slot_toolbox, is_active_tab_form(app) && app.toolbox_visible_pref);
                }
            }
            sync_view_menu_checks(app);
            return 1;
        case IDE_CMD_VIEW_AI:
            show_ai_panel(app, true);
            sync_view_menu_checks(app);
            return 1;
        case IDE_CMD_VIEW_GIT:
            show_git_panel(app);
            sync_view_menu_checks(app);
            return 1;
        case IDE_CMD_TOOLS_AI_SETTINGS:
            (void)open_ai_settings_dialog(app, true);
            return 1;
        case IDE_CMD_MENU_BAR_0:
        case IDE_CMD_MENU_BAR_1:
        case IDE_CMD_MENU_BAR_2:
        case IDE_CMD_MENU_BAR_3:
        case IDE_CMD_MENU_BAR_4:
        case IDE_CMD_MENU_BAR_5:
        case IDE_CMD_MENU_BAR_6:
        case IDE_CMD_MENU_BAR_7:
        case IDE_CMD_MENU_BAR_8:
        case IDE_CMD_MENU_BAR_9:
            if (app.menu_bar) {
                const int32_t idx = static_cast<int32_t>(command_id - IDE_CMD_MENU_BAR_0);
                if (idx == 2) sync_view_menu_checks(app);
                app.intellisense.hide();
                app.sig_help.hide();
                algui_menu_bar_set_open(app.menu_bar, idx);
                return 1;
            }
            return 0;
        default:
            return 0;
    }
}


void install_ide_accelerators(IdeApp& app) {
    if (!app.window) return;
    static constexpr alg_accel_entry kIdeAccelerators[] = {
        // 功能键 F1：上下文命令/组件/符号完整说明 -> 底部「提示」页
        {IDE_CMD_CONTEXT_HELP,       ALG_KEY_NONE, 0x70, 0u},
        // 功能键 F9：断点与调试
        {IDE_CMD_TOGGLE_BP,          ALG_KEY_NONE, 0x78, 0u},
        {IDE_CMD_COND_BP,            ALG_KEY_NONE, 0x78, ALG_ACCEL_CTRL},
        {IDE_CMD_EVAL_EXPR,          ALG_KEY_NONE, 0x78, ALG_ACCEL_SHIFT},
        {IDE_CMD_CLEAR_ALL_BP,       ALG_KEY_NONE, 0x78, ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        // 功能键 F8：单步跟踪 / 步入 / 返回 / 执行到光标处（Alt+F8 保留给错误列表定位）
        {IDE_CMD_DEBUG_STEP_OVER,    ALG_KEY_NONE, 0x77, 0u},
        {IDE_CMD_DEBUG_STEP_INTO,    ALG_KEY_NONE, 0x77, ALG_ACCEL_SHIFT},
        {IDE_CMD_DEBUG_RUN_TO_CURSOR,ALG_KEY_NONE, 0x77, ALG_ACCEL_CTRL},
        {IDE_CMD_DEBUG_STEP_OUT,     ALG_KEY_NONE, 0x77, ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_NEXT_ERROR,         ALG_KEY_NONE, 0x77, ALG_ACCEL_ALT},
        {IDE_CMD_PREV_ERROR,         ALG_KEY_NONE, 0x77, ALG_ACCEL_ALT | ALG_ACCEL_SHIFT},
        // 底部面板聚焦快捷（仅作用于 err_list / sym_list / out_console / hint_memo 的 FALLBACK）
        {IDE_CMD_PANEL_CONTEXT_MENU, ALG_KEY_NONE, 0x79, ALG_ACCEL_SHIFT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_PANEL_COPY,         ALG_KEY_NONE, 'C',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_PANEL_SELECT_ALL,   ALG_KEY_NONE, 'A',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        // 撤销 / 重做 FALLBACK：确保焦点暂时停留在错误列表/工具栏/停靠标签页时，Ctrl+Z / Ctrl+Y 仍能操作当前代码页/设计器
        {IDE_CMD_UNDO,               ALG_KEY_NONE, 'Z',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_REDO,               ALG_KEY_NONE, 'Y',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_REDO,               ALG_KEY_NONE, 'Z',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT | ALG_ACCEL_FALLBACK},
        // 功能键 F2 / F6：书签切换与前后跳转（F2 走智能 FALLBACK：属性框就地编辑 > 程序树重命名 > 跳转后书签）
        {IDE_CMD_TOGGLE_BOOKMARK,    ALG_KEY_NONE, 0x71, ALG_ACCEL_CTRL},
        {IDE_CMD_TOGGLE_BOOKMARK,    ALG_KEY_NONE, 0x75, ALG_ACCEL_CTRL},
        {IDE_CMD_F2_SMART,           ALG_KEY_NONE, 0x71, ALG_ACCEL_FALLBACK},
        {IDE_CMD_NEXT_BOOKMARK,      ALG_KEY_NONE, 0x75, ALG_ACCEL_FALLBACK},
        {IDE_CMD_PREV_BOOKMARK,      ALG_KEY_NONE, 0x71, ALG_ACCEL_SHIFT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_PREV_BOOKMARK,      ALG_KEY_NONE, 0x75, ALG_ACCEL_SHIFT | ALG_ACCEL_FALLBACK},
        // 功能键 F3 / F4 / F5 / F7
        {IDE_CMD_FIND_NEXT,          ALG_KEY_NONE, 0x72, 0u},
        {IDE_CMD_FIND_PREV,          ALG_KEY_NONE, 0x72, ALG_ACCEL_SHIFT},
        {IDE_CMD_FOCUS_PROP,         ALG_KEY_NONE, 0x73, 0u},
        {IDE_CMD_RUN_START,          ALG_KEY_NONE, 0x74, 0u},
        {IDE_CMD_RUN_STOP,           ALG_KEY_NONE, 0x74, ALG_ACCEL_CTRL},
        {IDE_CMD_BUILD_DYNAMIC,      ALG_KEY_NONE, 0x76, 0u},
        {IDE_CMD_BUILD_STATIC,       ALG_KEY_NONE, 0x76, ALG_ACCEL_SHIFT},
        {IDE_CMD_BUILD_STATIC_X64,   ALG_KEY_NONE, 0x76, ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_BOOKMARK_JUMP_DLG,  ALG_KEY_NONE, 0x76, ALG_ACCEL_CTRL},
        // 跨页符号跳转、导航历史栈与代码段快捷操作（严格对齐原版易语言：Ctrl+J 跳回先前位置，Alt+←/→ 留给代码编辑器折叠/参数展开）
        {IDE_CMD_GOTO_DEF,           ALG_KEY_NONE,  'B',  ALG_ACCEL_CTRL},
        {IDE_CMD_NAV_BACK,           ALG_KEY_NONE,  'J',  ALG_ACCEL_CTRL},
        {IDE_CMD_NAV_FORWARD,        ALG_KEY_NONE,  'J',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_PREV_SUB,           ALG_KEY_UP,    0,    ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_NEXT_SUB,           ALG_KEY_DOWN,  0,    ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_COMMENT_LINES,      ALG_KEY_NONE,  'K',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_UNCOMMENT_LINES,    ALG_KEY_NONE,  'M',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_GOTO_EXEC_ROW,      ALG_KEY_NONE,  0xBE, ALG_ACCEL_CTRL}, // Win32 VK_OEM_PERIOD
        {IDE_CMD_GOTO_EXEC_ROW,      ALG_KEY_NONE,  '.',  ALG_ACCEL_CTRL}, // X11 XK_period
        // Ctrl+<Letter> / Ctrl+Tab 全局 IDE 快捷键
        {IDE_CMD_INSERT_GLOBAL,      ALG_KEY_NONE, 'G',  ALG_ACCEL_CTRL},
        {IDE_CMD_INSERT_UNIT,        ALG_KEY_NONE, 'N',  ALG_ACCEL_CTRL},
        {IDE_CMD_FILE_NEW,           ALG_KEY_NONE, 'N',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_FIND,               ALG_KEY_NONE, 'F',  ALG_ACCEL_CTRL},
        {IDE_CMD_REPLACE,            ALG_KEY_NONE, 'H',  ALG_ACCEL_CTRL},
        {IDE_CMD_SWITCH_FORM_CODE,   ALG_KEY_NONE, 'U',  ALG_ACCEL_CTRL},
        {IDE_CMD_MENU_EDITOR,        ALG_KEY_NONE, 'E',  ALG_ACCEL_CTRL},
        {IDE_CMD_BRING_TO_FRONT,     ALG_KEY_NONE, 'T',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_FILE_SAVE,          ALG_KEY_NONE, 'S',  ALG_ACCEL_CTRL},
        {IDE_CMD_FILE_SAVE_AS,       ALG_KEY_NONE, 'S',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_FILE_OPEN,          ALG_KEY_NONE, 'O',  ALG_ACCEL_CTRL},
        {IDE_CMD_TAB_CLOSE,          ALG_KEY_NONE, 'W',  ALG_ACCEL_CTRL},
        {IDE_CMD_TAB_NEXT,           ALG_KEY_TAB,  0,    ALG_ACCEL_CTRL},
        {IDE_CMD_TAB_PREV,           ALG_KEY_TAB,  0,    ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_FILE_EXIT,          ALG_KEY_NONE, 0x73, ALG_ACCEL_ALT},
        {IDE_CMD_SEARCH_LIB_MODULE,  ALG_KEY_NONE, 'F',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_SEARCH_GLOBAL,      ALG_KEY_NONE, 'F',  ALG_ACCEL_CTRL | ALG_ACCEL_ALT},
        {IDE_CMD_GLOBAL_REPLACE,        ALG_KEY_NONE, 'H',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_MODULE_QUICK_DROPDOWN, ALG_KEY_NONE, 'M',  ALG_ACCEL_ALT},
        {IDE_CMD_SCREEN_COLOR_PICK,  ALG_KEY_NONE, 'C',  ALG_ACCEL_CTRL | ALG_ACCEL_ALT},
        // Alt+1 / Alt+2 / Alt+3 / Alt+4：切换工作夹 / 状态夹 / 工作夹与状态夹 / 窗口组件箱
        {IDE_CMD_TOGGLE_WORK_DOCK,            ALG_KEY_NONE, '1',  ALG_ACCEL_ALT},
        {IDE_CMD_TOGGLE_STATUS_DOCK,          ALG_KEY_NONE, '2',  ALG_ACCEL_ALT},
        {IDE_CMD_TOGGLE_WORK_AND_STATUS_DOCK, ALG_KEY_NONE, '3',  ALG_ACCEL_ALT},
        {IDE_CMD_TOGGLE_TOOLBOX_DOCK,         ALG_KEY_NONE, '4',  ALG_ACCEL_ALT},
        {IDE_CMD_VIEW_AI,            ALG_KEY_NONE, 'A',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_VIEW_GIT,           ALG_KEY_NONE, 'G',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        // Alt+F/E/V/I/R/C/T/W/H：顶部菜单栏标准助记键展开
        {IDE_CMD_MENU_BAR_0,         ALG_KEY_NONE, 'F',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_1,         ALG_KEY_NONE, 'E',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_2,         ALG_KEY_NONE, 'V',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_3,         ALG_KEY_NONE, 'I',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_4,         ALG_KEY_NONE, 'R',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_5,         ALG_KEY_NONE, 'C',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_6,         ALG_KEY_NONE, 'T',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_7,         ALG_KEY_NONE, 'W',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_8,         ALG_KEY_NONE, 'H',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
    };
    alg_window_set_accelerators(app.window, kIdeAccelerators,
                                static_cast<int32_t>(std::size(kIdeAccelerators)));
    alg_window_on_command(app.window, [](alg_window, uint32_t cmd_id, void* u) -> int32_t {
        return execute_ide_accel_command(*static_cast<IdeApp*>(u), cmd_id);
    }, &app);
}


void default_size_for_component(const char* comp_name_utf8, int32_t& w, int32_t& h) {
    w = 96; h = 28;
    if (!comp_name_utf8) return;
    const std::string nm(comp_name_utf8);
    if (nm == "按钮") { w = 88; h = 30; }
    else if (nm == "编辑框" || nm == "组合框") { w = 140; h = 26; }
    else if (nm == "标签" || nm == "透明标签" || nm == "选择框" || nm == "单选框") { w = 96; h = 24; }
    else if (nm == "选择夹") { w = 220; h = 120; }
    else if (nm == "超级列表框" || nm == "树型框") { w = 180; h = 120; }
    else if (nm == "工具条" || nm == "状态条") { w = 220; h = 28; }
    else if (nm == "分组框" || nm == "图片框" || nm == "画板" || nm == "列表框" || nm == "选择列表框") { w = 156; h = 96; }
    else if (nm == "进度条" || nm == "滑块条" || nm == "横向滚动条") { w = 150; h = 22; }
    else if (nm == "纵向滚动条") { w = 22; h = 110; }
}


void disarm_toolbox_tool(IdeApp& app, bool quiet) {
    app.armed_tool_name.clear();
    app.armed_tool_data_type = 0;
    if (app.tb_list && !app.visible_toolbox_indices.empty()) {
        const int32_t first_idx = app.visible_toolbox_indices.front();
        if (first_idx >= 0 && static_cast<size_t>(first_idx) < app.toolbox_items.size() &&
            app.toolbox_items[static_cast<size_t>(first_idx)].name == "指针") {
            algui_list_view_set_selected(app.tb_list, 0);
        }
    }
    if (!quiet) sync_status_and_title(app, "设计模式: 指针选择");
}


bool is_designer_unit_locked(const IdeApp& app, size_t unit_index) {
    if (app.debug_readonly) return true;
    const auto& units = active_designer(app).units(app);
    if (unit_index == 0 || unit_index >= units.size()) return false;
    return app.locked_unit_ids.count(units[unit_index].id) != 0;
}


bool is_active_tab_form(const IdeApp& app) {
    if (is_project_windowless(app) || !app.doc_tabs || count_visible_doc_tabs(app) == 0) return false;
    const int32_t sel = algui_tab_selected(app.doc_tabs);
    if (sel < 0 || is_doc_tab_hidden(app, sel)) return false;
    if (static_cast<size_t>(sel) < app.doc_list.size()) {
        return app.doc_list[static_cast<size_t>(sel)].kind == DocTabInfo::Kind::Form;
    }
    return sel == 0;
}


uint32_t active_designer_form_id(const IdeApp& app) {
    if (app.project_doc.loaded && app.active_form_index >= 0 &&
        static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size()) {
        const auto& f = app.project_doc.raw.resource.forms[static_cast<size_t>(app.active_form_index)];
        return f.id ? f.id : (0x52010001u + static_cast<uint32_t>(app.active_form_index));
    }
    return app.fne_host.active_form_id() ? app.fne_host.active_form_id() : 0x52010001u;
}


bool capture_current_designer_state(IdeApp& app, const char* label, core::DesignerFormState& out) {
    return active_designer(app).capture_undo(app, label, out);
}


void push_captured_designer_undo(IdeApp& app, core::DesignerFormState before) {
    if (before.units.empty() && before.layout_json.empty()) return;
    app.designer_undo[active_designer_form_id(app)].push_before(std::move(before));
}


void push_designer_undo_snapshot(IdeApp& app, const char* action_label) {
    core::DesignerFormState st;
    if (capture_current_designer_state(app, action_label, st)) {
        push_captured_designer_undo(app, std::move(st));
    }
}


bool restore_designer_form_state(IdeApp& app, const core::DesignerFormState& st) {
    return active_designer(app).restore_undo(app, st);
}


bool designer_undo_cmd(IdeApp& app) {
    if (app.debug_readonly) return false;
    if (!active_designer(app).is_ready(app)) return false;
    const uint32_t fid = active_designer_form_id(app);
    auto it = app.designer_undo.find(fid);
    if (it == app.designer_undo.end() || !it->second.can_undo()) {
        sync_status_and_title(app, "当前设计窗没有可撤销的操作");
        return false;
    }
    core::DesignerFormState current;
    if (!capture_current_designer_state(app, "", current)) return false;
    core::DesignerFormState target;
    if (!it->second.undo(current, target)) return false;
    if (!restore_designer_form_state(app, target)) return false;
    const std::string msg = target.action_label.empty()
        ? std::string("已撤销设计窗操作")
        : ("已撤销设计窗操作: " + target.action_label);
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}


bool designer_redo_cmd(IdeApp& app) {
    if (app.debug_readonly) return false;
    if (!active_designer(app).is_ready(app)) return false;
    const uint32_t fid = active_designer_form_id(app);
    auto it = app.designer_undo.find(fid);
    if (it == app.designer_undo.end() || !it->second.can_redo()) {
        sync_status_and_title(app, "当前设计窗没有可重做的操作");
        return false;
    }
    core::DesignerFormState current;
    if (!capture_current_designer_state(app, "", current)) return false;
    core::DesignerFormState target;
    if (!it->second.redo(current, target)) return false;
    if (!restore_designer_form_state(app, target)) return false;
    const std::string msg = target.action_label.empty()
        ? std::string("已重做设计窗操作")
        : ("已重做设计窗操作: " + target.action_label);
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    return true;
}


size_t find_container_unit_at_form_point(const IdeApp& app, int32_t form_x, int32_t form_y) {
    const auto& designer = active_designer(app);
    const auto& units = designer.units(app);
    if (units.size() <= 1) return 0;
    const DesignerClientSize cli = designer.client_size(app);
    const float fw = static_cast<float>(std::max<int32_t>(1, cli.width > 0 ? cli.width : app.form_w));
    const float fh = static_cast<float>(std::max<int32_t>(1, cli.height > 0 ? cli.height : app.form_h));
    const alg_rect form_client{0.0f, 0.0f, fw, fh};
    const float px = static_cast<float>(form_x);
    const float py = static_cast<float>(form_y);
    size_t best_idx = 0;
    int best_depth = -1;
    uint32_t best_z = UINT32_MAX;
    for (size_t i = 1; i < units.size(); ++i) {
        if (!units[i].design_visible) continue;
        if (!app.fne_host.is_unit_type_container(units[i].data_type)) continue;
        const alg_rect ur = unit_rect_in_canvas_coord(units, i, form_client);
        const alg_rect clip = unit_parent_clip_in_canvas(units, i, form_client);
        const alg_rect vis = intersect_rects(ur, clip);
        if (vis.w > 0.0f && vis.h > 0.0f &&
            px >= vis.x && px <= vis.x + vis.w && py >= vis.y && py <= vis.y + vis.h) {
            const int d = unit_ancestor_depth(units, i);
            if (d > best_depth || (d == best_depth && units[i].z_order < best_z)) {
                best_depth = d;
                best_z = units[i].z_order;
                best_idx = i;
            }
        }
    }
    return best_idx;
}


void place_component_at_rect(IdeApp& app, const char* comp_name_utf8, uint32_t explicit_data_type,
                             int32_t x, int32_t y, int32_t w, int32_t h, bool use_default_size,
                             uint32_t explicit_parent_id) {
    if (app.debug_readonly || app.safe_view_only) return;
    if (!comp_name_utf8 || std::strcmp(comp_name_utf8, "指针") == 0) {
        disarm_toolbox_tool(app);
        return;
    }
    (void)active_designer(app).place_unit(
        app, comp_name_utf8, explicit_data_type, x, y, w, h, use_default_size, explicit_parent_id);
}


void place_component_from_toolbox(IdeApp& app, const char* comp_name_utf8,
                                  uint32_t explicit_data_type) {
    if (app.debug_readonly || app.safe_view_only) return;
    if (!comp_name_utf8 || std::strcmp(comp_name_utf8, "指针") == 0) {
        disarm_toolbox_tool(app);
        return;
    }
    auto& designer = active_designer(app);
    int32_t w = 96, h = 28;
    default_size_for_component(comp_name_utf8, w, h);
    const int32_t step = app.toolbox_drop_seq++;
    const uint32_t dt = explicit_data_type != 0u
        ? explicit_data_type
        : app.fne_host.find_unit_type_by_name(comp_name_utf8);
    if (dt != 0u && app.fne_host.is_unit_type_function_provider(dt)) {
        w = 32;
        h = 32;
    }
    // 若当前单选了一个容器组件（如分组框/选择夹），双击组件箱直接放入该容器内部（对齐 MFC）
    if (dt != 0u && !app.fne_host.is_unit_type_function_provider(dt)) {
        const auto& units = designer.units(app);
        const size_t sel_cnt = app.selected_live_units.empty()
            ? (app.selected_live_unit > 0 && app.selected_live_unit < units.size() ? 1u : 0u)
            : app.selected_live_units.size();
        const size_t sel_u = !app.selected_live_units.empty() ? app.selected_live_units.front() : app.selected_live_unit;
        if (sel_cnt == 1u && sel_u > 0u && sel_u < units.size() &&
            units[sel_u].design_visible &&
            app.fne_host.is_unit_type_container(units[sel_u].data_type)) {
            const int32_t cw = std::max<int32_t>(32, units[sel_u].width);
            const int32_t ch = std::max<int32_t>(32, units[sel_u].height);
            const int32_t min_cy = app.fne_host.is_unit_type_tab(units[sel_u].data_type) ? 30 : 20;
            const int32_t max_cx = std::max<int32_t>(12, cw - w - 8);
            const int32_t max_cy = std::max<int32_t>(min_cy, ch - h - 8);
            const int32_t cx = 12 + ((step * 16) % std::max<int32_t>(1, max_cx - 12));
            const int32_t cy = min_cy + ((step * 16) % std::max<int32_t>(1, max_cy - min_cy));
            place_component_at_rect(app, comp_name_utf8, dt, cx, cy, w, h, /*use_default_size=*/false, units[sel_u].id);
            return;
        }
    }
    const DesignerClientSize cli = designer.client_size(app);
    const int32_t cli_w = (cli.width > 0) ? cli.width : std::max<int32_t>(120, app.form_w - 16);
    const int32_t cli_h = (cli.height > 0) ? cli.height : std::max<int32_t>(80, app.form_h - 39);
    const int32_t max_x = std::max<int32_t>(20, cli_w - w - 8);
    const int32_t max_y = std::max<int32_t>(20, cli_h - h - 8);
    const int32_t x = 16 + ((step * 24) % std::max<int32_t>(1, max_x - 16));
    const int32_t y = 16 + ((step * 20) % std::max<int32_t>(1, max_y - 16));
    place_component_at_rect(app, comp_name_utf8, explicit_data_type, x, y, w, h, /*use_default_size=*/false);
}


} // namespace easycore_ide
