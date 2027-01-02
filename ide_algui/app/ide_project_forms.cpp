#include "ide_project_io_internal.hpp"
#include "dialogs_ide.h"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_universal_symbols.hpp"

namespace easycore_ide {

void insert_new_form_cmd(IdeApp& app, bool page) {
    if (is_debug_readonly(app)) return;
    if (using_mobile_native(app)) {
        if (!page) {
            log_out(app, ALG_CONSOLE_WARN, "安卓/鸿蒙原生工程请使用「插入 -> P.新建页面」");
            sync_status_and_title(app, "安卓/鸿蒙原生工程不支持插入桌面窗口，请使用「P.新建页面」");
            return;
        }
        if (!ensure_project_doc_ready(app) || app.safe_view_only) return;
        if (!sync_all_forms_to_doc(app)) return;
        if (!sync_all_code_editors_to_doc(app)) return;
        std::string page_name;
        size_t form_idx = 0;
        size_t asm_idx = 0;
        if (!core::insert_new_mobile_page(app.project_doc, page_name, form_idx, asm_idx)) {
            log_out(app, ALG_CONSOLE_ERROR, "新建移动原生页面失败");
            return;
        }
        populate_program_tree(app);
        open_or_focus_form_tab(app, form_idx);
        refresh_locate_toolbar(app);
        const std::string message = "已新建移动原生页面 " + page_name + "（已生成 " + page_name + ".ui.ez）";
        log_out(app, ALG_CONSOLE_INFO, message);
        sync_status_and_title(app, message.c_str());
        return;
    }
    if (page && !using_universal(app)) return;
#ifndef _WIN32
    if (!using_universal(app)) {
        sync_status_and_title(app, "Linux 平台仅全平台项目支持插入窗口");
        return;
    }
#endif
    if (!ensure_project_doc_ready(app) || app.safe_view_only) return;
    if (win32_design_inactive(app)) {
        log_out(app, ALG_CONSOLE_WARN, "请先切换到 Windows 目标，再插入 Windows 窗口");
        sync_status_and_title(app, "Linux 目标下暂不显示 Windows 窗口");
        return;
    }
    if (!sync_all_forms_to_doc(app)) return;
    if (!sync_all_code_editors_to_doc(app)) return;

    std::string form_name;
    size_t form_idx = 0;
    size_t asm_idx = 0;
    // A console or DLL project may not have needed its window provider until now.
    if (app.project_doc.raw.resource.forms.empty() && !using_universal(app)) {
        std::string error;
        if (!ensure_project_ui_provider(app, "win32", error)) {
            log_out(app, ALG_CONSOLE_ERROR, error);
            sync_status_and_title(app, error.c_str());
            return;
        }
        rebuild_toolbox(app);
        populate_library_tree(app);
        refresh_all_code_editor_syntax_words(app);
    }
    if (!core::insert_new_form(app.project_doc.raw, form_name, form_idx, asm_idx, page)) {
        log_out(app, ALG_CONSOLE_ERROR, page ? "新建页面失败" : "插入新窗口失败");
        return;
    }
    app.project_doc.dirty = true;
    if (using_universal(app)) {
        universal::refresh_constants(app);
    } else if (form_idx == 0 && !app.project_doc.raw.resource.forms.empty()) {
        const auto& f0 = app.project_doc.raw.resource.forms.front();
        app.form_title = form_name;
        app.form_w = !f0.units.empty() ? std::clamp(f0.units.front().width > 0 ? f0.units.front().width : 380, 140, 4096) : 380;
        app.form_h = !f0.units.empty() ? std::clamp(f0.units.front().height > 0 ? f0.units.front().height : 250, 100, 4096) : 250;
        set_form0_tab_visible(app, true);
    }
    populate_program_tree(app);
    open_or_focus_form_tab(app, form_idx);
    refresh_locate_toolbar(app);
    const auto message = (page ? "已新建页面 " : "已插入新窗口 ") + form_name;
    log_out(app, ALG_CONSOLE_INFO, message);
    sync_status_and_title(app, message.c_str());
}


bool apply_rename_form(IdeApp& app, size_t form_idx, const std::string& new_name_utf8,
                       std::string* out_err) {
    if (is_debug_readonly(app)) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法重命名窗口");
    }
    auto& raw = app.project_doc.raw;
    if (form_idx >= raw.resource.forms.size()) {
        return fail("窗口索引无效");
    }
    if (!sync_all_forms_to_doc(app)) return fail("同步窗体失败，已取消重命名窗口");
    if (!sync_all_code_editors_to_doc(app)) {
        return fail("当前代码页存在未修复语法错误，请先修复后再重命名窗口");
    }

    const uint32_t form_id = raw.resource.forms[form_idx].id
                                 ? raw.resource.forms[form_idx].id
                                 : (0x52010001u + static_cast<uint32_t>(form_idx));
    const auto linked_asm_idx = core::assembly_index_for_form(raw, raw.resource.forms[form_idx]);
    // 用改名前后的工程源码比较，避免刷新无关代码页而丢失编辑位置及撤销记录。
    std::vector<std::string> previous(app.doc_list.size());
    if (using_universal(app)) {
        for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
            const auto& tab = app.doc_list[ti];
            if (tab.kind != DocTabInfo::Kind::Code || !tab.editor || tab.asm_index < 0) continue;
            const auto ai = static_cast<size_t>(tab.asm_index);
            if (ai != linked_asm_idx && ai < raw.program.assemblies.size())
                previous[ti] = ec::core::format_assembly_source(raw, ai, &app.sdk_meta);
        }
    }

    const std::string prev_form_name = raw.resource.forms[form_idx].name;
    std::string err;
    if (!core::rename_form(raw, form_idx, new_name_utf8, err)) {
        return fail(err);
    }
    const std::string applied_name = raw.resource.forms[form_idx].name;
    if (using_mobile_native(app) && prev_form_name != applied_name) {
        if (auto it = app.project_doc.mobile_page_uis.find(prev_form_name);
            it != app.project_doc.mobile_page_uis.end()) {
            std::string ui_src = std::move(it->second);
            app.project_doc.mobile_page_uis.erase(it);
            app.project_doc.mobile_page_uis[applied_name] = std::move(ui_src);
        }
        mobile_designer::on_page_renamed(app, prev_form_name, applied_name);
    }
    app.project_doc.dirty = true;

    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        auto& tab = app.doc_list[ti];
        if (tab.kind == DocTabInfo::Kind::Form && tab.form_index == static_cast<int32_t>(form_idx)) {
            tab.title = applied_name + (using_mobile_native(app) ? ":设计" : ":1");
            tab.unsaved = true;
            sync_doc_tab_dirty_ui(app, ti);
        } else if (tab.kind == DocTabInfo::Kind::Code && tab.asm_index >= 0) {
            const auto ai = static_cast<size_t>(tab.asm_index);
            if (ai >= raw.program.assemblies.size() || (ai != linked_asm_idx && previous[ti].empty())) continue;
            const auto src = ec::core::format_assembly_source(raw, ai, &app.sdk_meta);
            if (ai != linked_asm_idx && previous[ti] == src) continue;
            tab.title = raw.program.assemblies[ai].name;
            tab.unsaved = true;
            sync_doc_tab_dirty_ui(app, ti);
            if (tab.editor) {
                int32_t err_ln = 0;
                algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
                update_condition_rows(app, tab.editor);
                tab.dirty = false;
            }
        }
    }

    const bool active = static_cast<int32_t>(form_idx) == app.active_form_index;
    if (active) app.form_title = applied_name;
    const bool page = eobjparse::universal::is_page(raw.resource.forms[form_idx]) || using_mobile_native(app);
    if (using_mobile_native(app)) {
        if (active) mobile_designer::activate(app, app.doc_tabs ? algui_tab_selected(app.doc_tabs) : 0);
    } else if (using_universal(app)) {
        universal::refresh_constants(app);
        if (active || page) {
            universal::sync(app);
            refresh_prop_target_combo(app, app.selected_live_unit);
        }
    } else if (active) {
        if (app.fne_host.core_loaded() && !app.fne_host.live_units().empty()) {
            (void)app.fne_host.set_unit_property(0, -1, applied_name, ALGUI_PROP_COLOR_UNSET);
            sync_native_form(app);
            refresh_prop_target_combo(app, app.selected_live_unit);
        }
    } else if (app.fne_host.core_loaded() && app.fne_host.is_bridged() && app.fne_host.has_form(form_id)) {
        const uint32_t orig_fid = app.fne_host.active_form_id();
        if (app.fne_host.set_active_form(form_id)) {
            if (!app.fne_host.live_units().empty()) {
                (void)app.fne_host.set_unit_property(0, -1, applied_name, ALGUI_PROP_COLOR_UNSET);
            }
            if (orig_fid != 0u && app.fne_host.has_form(orig_fid)) {
                (void)app.fne_host.set_active_form(orig_fid);
            }
        }
    }

    populate_program_tree(app);
    refresh_locate_toolbar(app);
    const auto message = (page ? "页面已重命名为 " : "窗口已重命名为 ") + applied_name;
    log_out(app, ALG_CONSOLE_INFO, message);
    sync_status_and_title(app, message.c_str());
    return true;
}


bool apply_delete_form(IdeApp& app, size_t form_idx, std::string* out_err) {
    if (is_debug_readonly(app)) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法删除窗口");
    }
    auto& raw = app.project_doc.raw;
    if (form_idx >= raw.resource.forms.size()) {
        return fail("窗口索引无效");
    }
    if (!sync_all_forms_to_doc(app)) return fail("同步窗体失败，已取消删除窗口");
    if (!sync_all_code_editors_to_doc(app)) {
        return fail("当前代码页存在未修复语法错误，请先修复后再删除窗口");
    }

    const std::string del_name = raw.resource.forms[form_idx].name;
    const bool page = eobjparse::universal::is_page(raw.resource.forms[form_idx]);
    const uint32_t del_form_raw_id = raw.resource.forms[form_idx].id;
    uint32_t del_win_asm_id = 0u;
    for (const auto& a : raw.program.assemblies) {
        if (a.IsWindow() && core::form_index_for_assembly(raw, a) == form_idx) {
            del_win_asm_id = a.id;
            break;
        }
    }
    const uint32_t del_form_id = raw.resource.forms[form_idx].id
                                     ? raw.resource.forms[form_idx].id
                                     : (0x52010001u + static_cast<uint32_t>(form_idx));

    std::vector<uint32_t> deleted_locks;
    for (const auto& unit : raw.resource.forms[form_idx].units)
        if (app.locked_unit_ids.contains(unit.id)) deleted_locks.push_back(unit.id);

    std::vector<uint32_t> tab_form_ids(app.doc_list.size(), 0u);
    std::vector<uint32_t> tab_asm_ids(app.doc_list.size(), 0u);
    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        const auto& tab = app.doc_list[ti];
        if (tab.kind == DocTabInfo::Kind::Form && tab.form_index >= 0 &&
            static_cast<size_t>(tab.form_index) < raw.resource.forms.size()) {
            tab_form_ids[ti] = raw.resource.forms[static_cast<size_t>(tab.form_index)].id;
        } else if (tab.kind == DocTabInfo::Kind::Code && tab.asm_index >= 0 &&
                   static_cast<size_t>(tab.asm_index) < raw.program.assemblies.size()) {
            tab_asm_ids[ti] = raw.program.assemblies[static_cast<size_t>(tab.asm_index)].id;
        }
    }

    std::string err;
    if (!core::delete_form(raw, form_idx, err)) {
        return fail(err);
    }
    const bool is_mobile = using_mobile_native(app);
    if (is_mobile) {
        app.project_doc.mobile_page_uis.erase(del_name);
        mobile_designer::reset(app);
    }
    remove_member_from_all_folders(raw, del_form_raw_id);
    remove_member_from_all_folders(raw, del_win_asm_id);
    app.designer_undo.erase(del_form_id);
    for (const auto id : deleted_locks) app.locked_unit_ids.erase(id);
    app.project_doc.dirty = true;
    if (using_universal(app)) {
        // 先释放画布中的渲染文档及定时器，再关闭其宿主页。
        if (app.active_form_index == static_cast<int32_t>(form_idx)) universal::reset(app);
        universal::refresh_constants(app);
    }

    auto find_form_idx_by_id = [&](uint32_t fid) -> int32_t {
        if (fid == 0u) return -1;
        for (size_t i = 0; i < raw.resource.forms.size(); ++i) {
            if (raw.resource.forms[i].id == fid) return static_cast<int32_t>(i);
        }
        return -1;
    };
    auto find_asm_idx_by_id = [&](uint32_t aid) -> int32_t {
        if (aid == 0u) return -1;
        for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
            if (raw.program.assemblies[i].id == aid) return static_cast<int32_t>(i);
        }
        return -1;
    };

    // 1) 关闭已删除窗口/关联程序集的附加页签，并重映射剩余附加页签的 form_index / asm_index
    for (size_t ti = app.doc_list.size(); ti-- > 0;) {
        auto& tab = app.doc_list[ti];
        const bool is_perm_form = (tab.page == app.form_page);
        const bool is_perm_code = (tab.editor == app.code_editor);
        if (is_perm_form || is_perm_code) continue;

        if (tab.kind == DocTabInfo::Kind::Form) {
            const int32_t new_fi = find_form_idx_by_id(tab_form_ids[ti]);
            if (new_fi <= 0) {
                if (app.doc_tabs) algui_tab_close_page(app.doc_tabs, static_cast<int32_t>(ti));
                app.doc_list.erase(app.doc_list.begin() + static_cast<ptrdiff_t>(ti));
            } else {
                const auto& fm = raw.resource.forms[static_cast<size_t>(new_fi)];
                tab.form_index = new_fi;
                tab.key = "form:" + std::to_string(new_fi);
                tab.form_id = fm.id ? fm.id : (0x52010001u + static_cast<uint32_t>(new_fi));
                tab.title = (fm.name.empty() ? ("窗口" + std::to_string(new_fi + 1)) : fm.name) +
                            (is_mobile ? ":设计" : ":1");
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), tab.title.c_str());
            }
        } else if (tab.kind == DocTabInfo::Kind::Code && tab_asm_ids[ti] != 0u) {
            const int32_t new_ai = find_asm_idx_by_id(tab_asm_ids[ti]);
            if (new_ai <= 0) {
                if (app.doc_tabs) algui_tab_close_page(app.doc_tabs, static_cast<int32_t>(ti));
                app.doc_list.erase(app.doc_list.begin() + static_cast<ptrdiff_t>(ti));
            } else {
                tab.asm_index = new_ai;
                tab.key = "code:asm:" + std::to_string(new_ai);
            }
        }
    }

    // 2) 刷新常驻主设计页与主代码页元数据
    int32_t perm_form_tab = 0;
    int32_t perm_code_tab = 1;
    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        auto& tab = app.doc_list[ti];
        if (tab.page == app.form_page) {
            perm_form_tab = static_cast<int32_t>(ti);
            if (!raw.resource.forms.empty()) {
                const auto& f0 = raw.resource.forms.front();
                const std::string fn0 = f0.name.empty() ? (is_mobile ? "主页面" : "_启动窗口") : f0.name;
                tab.key = "form:0";
                tab.title = fn0 + (is_mobile ? ":设计" : ":1");
                tab.form_index = 0;
                tab.form_id = f0.id ? f0.id : 0x52010001u;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), tab.title.c_str());
                set_form0_tab_visible(app, true);
            } else {
                tab.key = "form:0";
                tab.title.clear();
                tab.form_index = -1;
                tab.form_id = 0u;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), "");
                set_form0_tab_visible(app, false);
            }
        } else if (tab.editor == app.code_editor) {
            perm_code_tab = static_cast<int32_t>(ti);
            if (!raw.program.assemblies.empty()) {
                const auto& a0 = raw.program.assemblies.front();
                tab.key = "code:main";
                tab.title = a0.name.empty() ? "程序集1" : a0.name;
                tab.asm_index = 0;
                if (tab.editor) {
                    const std::string src = ec::core::format_assembly_source(raw, 0, &app.sdk_meta);
                    int32_t err_ln = 0;
                    algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
                    update_condition_rows(app, tab.editor);
                    tab.dirty = false;
                }
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), tab.title.c_str());
            } else {
                tab.key = "code:main";
                tab.title.clear();
                tab.asm_index = -1;
                tab.dirty = false;
                tab.unsaved = false;
                if (tab.editor) {
                    int32_t err_ln = 0;
                    algui_code_editor_load_source(tab.editor, "", &err_ln);
                }
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), "");
                set_doc_tab_hidden(app, static_cast<int32_t>(ti), true);
            }
        }
    }

    // 3) 返回剩余的首个设计页，使用该项目对应的设计器。
    app.selected_live_unit = 0;
    app.selected_live_units.clear();
    if (!using_universal(app) && !is_mobile) app.fne_host.destroy_all_forms();
    if (is_mobile && !raw.resource.forms.empty()) {
        app.active_form_index = 0;
        const auto& f0 = raw.resource.forms.front();
        app.form_title = f0.name.empty() ? "主页面" : f0.name;
        select_doc_tab(app, perm_form_tab);
        const int32_t active_tab_idx = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : perm_form_tab;
        if (active_tab_idx >= 0 && static_cast<size_t>(active_tab_idx) < app.doc_list.size() &&
            app.doc_list[static_cast<size_t>(active_tab_idx)].kind == DocTabInfo::Kind::Form) {
            mobile_designer::activate(app, active_tab_idx);
        } else {
            mobile_designer::activate(app, perm_form_tab);
        }
    } else if (using_universal(app) && !raw.resource.forms.empty()) {
        select_doc_tab(app, perm_form_tab);
        if (page) {
            universal::sync(app);
            refresh_prop_target_combo(app, app.selected_live_unit);
        }
    } else if (!raw.resource.forms.empty()) {
        app.active_form_index = 0;
        const auto& f0 = raw.resource.forms.front();
        app.form_title = f0.name.empty() ? "_启动窗口" : f0.name;
        if (!f0.units.empty()) {
            app.form_w = std::clamp(f0.units.front().width > 0 ? f0.units.front().width : 380, 140, 4096);
            app.form_h = std::clamp(f0.units.front().height > 0 ? f0.units.front().height : 250, 100, 4096);
        } else {
            app.form_w = 380;
            app.form_h = 250;
        }
        if (app.fne_host.core_loaded() && (app.fne_host.is_bridged() || app.native_host)) {
            std::string ferr;
            app.fne_host.set_grid_options(app.show_grid, 8, 8);
            const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
            if (app.fne_host.load_form_from_project(nh, f0, ferr)) {
                sync_native_form(app);
                refresh_prop_target_combo(app, 0);
            } else {
                log_out(app, ALG_CONSOLE_WARN, "删除窗口后重新载入设计窗体失败: " + ferr);
            }
        }
        select_doc_tab(app, perm_form_tab);
    } else {
        app.active_form_index = -1;
        if (app.designer_frame_img) {
            alg_image_destroy(app.designer_frame_img);
            app.designer_frame_img = 0;
        }
        app.live_props.clear();
        app.prop_target_labels = {"(当前工程无窗口组件)"};
        if (app.prop_target) {
            app.prop_target_syncing = true;
            const alg_item_model empty_m = make_string_vec_model(&app.prop_target_labels);
            algui_combo_box_set_model(app.prop_target, &empty_m);
            algui_combo_box_set_selected(app.prop_target, 0);
            app.prop_target_syncing = false;
        }
        if (app.prop_grid) algui_prop_grid_clear(app.prop_grid);
        refresh_prop_event_combo(app);
        sync_native_form(app);
        select_doc_tab(app, perm_code_tab);
    }

    populate_program_tree(app);
    refresh_locate_toolbar(app);
    const auto message = ((page || is_mobile) ? "已删除页面 " : "已删除窗口 ") + del_name;
    log_out(app, ALG_CONSOLE_INFO, message);
    sync_status_and_title(app, message.c_str());
    return true;
}

void rename_form_cmd(IdeApp& app, size_t form_idx) {
    if (is_debug_readonly(app)) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法重命名窗口");
        return;
    }
    if (form_idx >= app.project_doc.raw.resource.forms.size()) return;
    if (form_idx == 0 && using_universal(app)) {
        sync_status_and_title(app, "全平台程序的主界面不能重命名或删除");
        return;
    }
    const std::string cur_name = app.project_doc.raw.resource.forms[form_idx].name;
    const bool page = eobjparse::universal::is_page(app.project_doc.raw.resource.forms[form_idx]);
    open_ide_text_input_dialog(
        app, page ? "重命名页面" : "重命名窗口",
        page ? "请输入新的页面名称，将同步更新初始页面和事件引用。" : "请输入新的窗口名称。", cur_name,
        [&app, form_idx](const std::string& entered) {
            std::string err;
            if (!apply_rename_form(app, form_idx, entered, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "重命名失败 " + err);
                open_ide_message_dialog(app, "重命名失败", "无法重命名", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


void delete_form_cmd(IdeApp& app, size_t form_idx) {
    if (is_debug_readonly(app)) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法删除窗口");
        return;
    }
    if (form_idx >= app.project_doc.raw.resource.forms.size()) return;
    if (form_idx == 0 && using_universal(app)) {
        sync_status_and_title(app, "全平台程序的主界面不能重命名或删除");
        return;
    }
    const std::string fname = app.project_doc.raw.resource.forms[form_idx].name;
    const bool page = eobjparse::universal::is_page(app.project_doc.raw.resource.forms[form_idx]);
    const std::string instr = (page ? "确定要删除页面「" : "确定要删除窗口「") + fname + "」吗？";
    const std::string body = page ?
        "将移除关联程序集和全部事件，并清除指向本页的初始页面设置。请检查代码中的导航调用。\n此操作无法撤销。" :
        "将移除关联的窗口程序集以及该程序集下的全部事件子程序。\n此操作无法撤销。";
    open_ide_message_dialog(
        app, page ? "确认删除页面" : "确认删除窗口", instr.c_str(), body.c_str(), nullptr,
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [&app, form_idx](int32_t btn, bool) {
            if (btn != ALG_MDLG_BUTTON_YES) return;
            std::string err;
            if (!apply_delete_form(app, form_idx, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "删除失败 " + err);
                open_ide_message_dialog(app, "删除失败", "无法删除", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}

} // namespace easycore_ide
