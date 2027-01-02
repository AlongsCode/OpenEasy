#include "ide_app.hpp"
#include "dialogs_assets.h"
#include "dialogs_debug.h"
#include "dialogs_ide.h"
#include "ide_core/ide_text_utils.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide {

// 通用内联模态对话框宿主（跨模块复用，供生产力与 Git 云端对话框调用）
std::unique_ptr<DialogSession> open_inline_decl_dialog(
    IdeApp& app,
    const char* title,
    int32_t width,
    int32_t height,
    bool resizable,
    const char* layout_json,
    std::function<void(DialogSession&)> on_setup,
    std::function<void(DialogSession&, const char*, const char*)> on_command,
    bool show) {
    auto sess = create_modal_dialog_shell(app.engine, app.window, title, width, height, resizable);
    if (!sess) return nullptr;

    alg_widget root = alg_window_root(sess->win);
    sess->decl_doc = mount_decl_panel(app.engine, root, layout_json, current_theme_css());
    if (!sess->decl_doc.ok()) return nullptr;

    sess->on_command = std::move(on_command);
    DialogSession* raw_ptr = sess.get();
    alg_decl_bind_commands(
        sess->decl_doc.handle(),
        [](alg_widget, const char* cmd, const char* id, void* u) {
            auto* s = static_cast<DialogSession*>(u);
            if (!s || !cmd) return;
            if (s->on_command) {
                s->on_command(*s, cmd, id ? id : "");
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                s->request_close();
            }
        },
        raw_ptr);

    alg_widget_on_key(
        root,
        [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
            auto* s = static_cast<DialogSession*>(u);
            if (!s || s->closing) return 0;
            if (algui_popup_top() != 0) return 0;
            if (key == ALG_KEY_ESCAPE) {
                if (s->on_command) s->on_command(*s, "cancel", "");
                else s->request_close();
                return 1;
            }
            if (key == ALG_KEY_ENTER) {
                alg_widget foc = alg_window_focused_widget(s->win);
                if (foc != 0) {
                    const int32_t k = alg_widget_kind_of(foc);
                    if (k == ALG_WIDGET_BUTTON) return 0;
                    if (k == ALG_WIDGET_EDIT_BOX &&
                        alg_widget_style_number(foc, ALGUI_STYLE_MULTILINE, 0.0f, ALG_STYLE_ANY_STATE) > 0.5f) {
                        return 0;
                    }
                }
                if (s->on_command) {
                    s->on_command(*s, "ok", "");
                    return 1;
                }
            }
            return 0;
        },
        raw_ptr);

    attach_edit_box_context_menus_recursive(app, root);
    if (on_setup) on_setup(*sess);

    if (show) {
        finalize_and_show_dialog(std::move(sess), true);
        return nullptr;
    }
    return sess;
}

namespace {

void reload_open_assembly_tab(IdeApp& app, size_t asm_index) {
    if (asm_index >= app.project_doc.raw.program.assemblies.size()) return;
    const std::string fresh = ec::core::format_assembly_source(app.project_doc.raw, asm_index, &app.sdk_meta);
    for (auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.asm_index == static_cast<int32_t>(asm_index) && d.editor != 0) {
            int32_t err_line = 0;
            if (!algui_code_editor_replace_source_undoable(d.editor, fresh.c_str(), &err_line)) {
                algui::CodeEditor(d.editor).load_source(fresh.c_str());
            }
        }
    }
}

} // namespace

//  1) 一键更新 / 重载易模块引用

void reload_project_module_cmd(IdeApp& app, size_t mod_index, const std::string& password, int attempt) {
    if (is_debug_readonly(app) || app.safe_view_only || !app.has_loaded_project) return;
    const auto& recs = app.project_doc.raw.moduleRecords.modules;
    if (mod_index >= recs.size()) return;
    const std::string ec_path = recs[mod_index].path;

    core::ModuleRefreshResult rres;
    std::string err;
    const bool ok = core::refresh_module_reference(
        app.project_doc, mod_index, password, rres, err, app.general_settings.module_dirs);
    if (!ok && (rres.needs_password || rres.wrong_password)) {
        if (attempt >= 3) {
            const std::string msg = "更新加密易模块失败：密码错误次数已达上限 (" + ec_path + ")";
            log_out(app, ALG_CONSOLE_ERROR, msg);
            sync_status_and_title(app, msg.c_str());
            return;
        }
        const std::string hint = detail::format_ec_password_prompt(ec_path, rres.summary, attempt);
        open_password_input_dialog(
            app, true, nullptr, hint,
            [&app, mod_index, attempt](const std::string& pw, bool) {
                if (pw.empty()) {
                    sync_status_and_title(app, "已取消输入模块访问密码");
                    return;
                }
                reload_project_module_cmd(app, mod_index, pw, attempt + 1);
            });
        return;
    }
    if (!ok) {
        const std::string msg = "更新易模块引用失败：" + err;
        log_out(app, ALG_CONSOLE_ERROR, msg);
        sync_status_and_title(app, msg.c_str());
        show_ide_toast(app, msg, 2);
        return;
    }
    populate_program_tree(app);
    refresh_all_code_editor_syntax_words(app);
    const std::string disp = !rres.summary.name.empty() ? rres.summary.name : ec_path;
    const std::string msg = rres.changed
        ? ("已更新易模块引用「" + disp + "」（检测到磁盘变更并已同步元数据）")
        : ("易模块「" + disp + "」已是最新版本，与磁盘一致");
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    show_ide_toast(app, msg);
}

void reload_all_project_modules_cmd(IdeApp& app) {
    if (is_debug_readonly(app) || app.safe_view_only || !app.has_loaded_project) return;
    const size_t n = app.project_doc.raw.moduleRecords.modules.size();
    if (n == 0) {
        show_ide_toast(app, "当前工程尚未引用任何易模块 (.ec)");
        return;
    }
    int32_t updated = 0, unchanged = 0, need_pw = 0, failed = 0;
    size_t first_pw_idx = n;
    for (size_t i = 0; i < n; ++i) {
        core::ModuleRefreshResult rres;
        std::string err;
        if (core::refresh_module_reference(
                app.project_doc, i, {}, rres, err, app.general_settings.module_dirs)) {
            if (rres.changed) ++updated;
            else ++unchanged;
        } else if (rres.needs_password || rres.wrong_password) {
            if (first_pw_idx == n) first_pw_idx = i;
            ++need_pw;
        } else {
            ++failed;
            log_out(app, ALG_CONSOLE_WARN, "模块更新跳过 [" + app.project_doc.raw.moduleRecords.modules[i].path + "]: " + err);
        }
    }
    populate_program_tree(app);
    refresh_all_code_editor_syntax_words(app);
    const std::string msg = "批量更新模块完成：更新 " + std::to_string(updated) +
                            " 个，无变化 " + std::to_string(unchanged) +
                            " 个，需密码 " + std::to_string(need_pw) +
                            " 个，失败 " + std::to_string(failed) + " 个";
    log_out(app, failed > 0 ? ALG_CONSOLE_WARN : ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    show_ide_toast(app, msg);
    if (first_pw_idx < n) {
        reload_project_module_cmd(app, first_pw_idx);
    }
}

//  2) 类成员一键生成访问方法（取XXX / 置XXX）

std::string extract_class_member_name_at_row(alg_widget ce, int32_t row) {
    if (!ce || row < 0) return {};
    if (algui_code_editor_row_decl_kind(ce, row) != ALGUI_CODE_DECL_ASSEMBLY_VAR) return {};
    const char* name = algui_code_editor_cell_text(ce, row, 0);
    if (!name || !*name) return {};
    std::string out(name);
    while (!out.empty() && (out.front() == ' ' || out.front() == '\t')) out.erase(out.begin());
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back();
    return out;
}

void generate_class_accessors_cmd(IdeApp& app, size_t asm_index, const std::string& member_name,
                                  bool gen_getter, bool gen_setter) {
    if (is_debug_readonly(app) || app.safe_view_only || !app.has_loaded_project) return;
    if (!sync_all_code_editors_to_doc(app)) {
        show_ide_toast(app, "当前代码存在语法错误，请修正后再生成访问方法", 2);
        return;
    }
    core::ClassAccessorGenResult res;
    if (!core::generate_class_accessors(app.project_doc.raw, asm_index, app.sdk_meta,
                                        member_name, gen_getter, gen_setter, res)) {
        const std::string msg = "生成类成员访问方法失败：" + res.error;
        log_out(app, ALG_CONSOLE_WARN, msg);
        show_ide_toast(app, msg, 2);
        return;
    }
    const int32_t added = res.getters_added + res.setters_added;
    if (added == 0) {
        show_ide_toast(app, "对应 取/置 访问方法已全部存在，无需重复生成");
        return;
    }
    app.project_doc.dirty = true;
    reload_open_assembly_tab(app, asm_index);
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    const std::string msg = "已为类模块生成 " + std::to_string(res.getters_added) + " 个取方法、" +
                            std::to_string(res.setters_added) + " 个置方法" +
                            (res.skipped_existing > 0
                                 ? ("（跳过已存在 " + std::to_string(res.skipped_existing) + " 个）")
                                 : "");
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
    show_ide_toast(app, msg);
}

//  3) 批量导入资源对话框

std::unique_ptr<DialogSession> open_batch_import_resources_dialog(IdeApp& app, bool show) {
    return open_resource_dialog(app, show, nullptr, 0u, true);
}

//  4) 整体搜索替换对话框（Ctrl+Shift+H）

std::unique_ptr<DialogSession> open_global_replace_dialog(IdeApp& app, bool show) {
    if (!ensure_project_doc_ready(app)) return nullptr;
    if (is_debug_readonly(app) || app.safe_view_only || !sync_all_code_editors_to_doc(app)) return nullptr;

    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "查找内容：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "gr_find", "class": "dlg-input", "style": { "flex": "1", "placeholder": "输入要查找的标识符或文本..." } },
            { "type": "label", "class": "dlg-label", "text": "范围：", "style": { "width": "44px" } },
            { "type": "combo_box", "id": "gr_scope", "class": "dlg-combo", "items": ["全部程序集", "仅窗口程序集", "仅普通/类程序集"], "selected": 0, "style": { "width": "136px" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "替换为：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "gr_replace", "class": "dlg-input", "style": { "flex": "1", "placeholder": "输入替换后的新文本（可留空）" } },
            { "type": "check_box", "id": "gr_case", "class": "dlg-check", "text": "区分大小写", "style": { "width": "92px" } },
            { "type": "check_box", "id": "gr_word", "class": "dlg-check", "text": "全词匹配", "style": { "width": "78px" } },
            { "type": "button", "id": "gr_preview", "class": "dlg-btn", "text": "预览匹配", "command": "preview", "style": { "width": "84px" } }
          ]
        },
        { "type": "list_view", "id": "gr_list", "class": "dlg-list", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "gr_summary", "class": "dlg-hint", "text": "输入查找与替换内容后点击「预览匹配」查看逐行差异", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "全选", "command": "check_all", "style": { "width": "56px" } },
            { "type": "button", "class": "dlg-btn", "text": "全不选", "command": "uncheck_all", "style": { "width": "64px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "执行替换", "command": "apply", "style": { "width": "88px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "64px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_widget find_edit = 0;
        alg_widget repl_edit = 0;
        alg_widget scope_cmb = 0;
        alg_widget case_chk = 0;
        alg_widget word_chk = 0;
        alg_widget summary_lbl = 0;
        CheckedListModel model;
        core::GlobalReplaceQuery last_query;
        std::vector<core::GlobalReplaceHit> hits;

        core::GlobalReplaceQuery read_query() const {
            core::GlobalReplaceQuery q;
            if (find_edit) q.find_text = alg_widget_get_text(find_edit);
            if (repl_edit) q.replace_text = alg_widget_get_text(repl_edit);
            if (scope_cmb) q.scope = std::max(0, algui_combo_box_selected(scope_cmb));
            q.match_case = case_chk && algui_check_box_is_checked(case_chk) != 0;
            q.whole_word = word_chk && algui_check_box_is_checked(word_chk) != 0;
            return q;
        }

        void run_preview() {
            if (!app) return;
            last_query = read_query();
            hits = core::collect_global_replace_hits(app->project_doc.raw, app->sdk_meta, last_query);
            model.all_items.clear();
            model.all_items.reserve(hits.size());
            for (const auto& h : hits) {
                CheckedListItem it;
                it.checked = h.checked;
                it.col1 = h.asm_name + ":" + std::to_string(h.line_number);
                it.col2 = std::to_string(h.match_count) + " 处";
                it.col3 = h.before_line;
                it.col4 = h.after_line;
                model.all_items.push_back(std::move(it));
            }
            model.rebuild_filter("");
            sync_summary();
        }

        void sync_summary() {
            if (!summary_lbl) return;
            const std::string s = "已勾选 " + std::to_string(model.checked_count()) + " / " +
                                  std::to_string(hits.size()) + " 行待替换";
            alg_widget_set_text(summary_lbl, s.c_str());
        }
    };
    auto* st = new State{&app};

    return open_inline_decl_dialog(
        app, "整体搜寻替换（跨程序集预览）", 820, 520, true, kJson,
        [st](DialogSession& sess) {
            st->find_edit = sess.find("gr_find");
            st->repl_edit = sess.find("gr_replace");
            st->scope_cmb = sess.find("gr_scope");
            st->case_chk = sess.find("gr_case");
            st->word_chk = sess.find("gr_word");
            st->summary_lbl = sess.find("gr_summary");
            if (st->scope_cmb) algui_combo_box_set_selected(st->scope_cmb, 0);
            if (st->find_edit && st->app) {
                const std::string seed = suggest_find_seed_text(*st->app);
                if (!seed.empty()) alg_widget_set_text(st->find_edit, seed.c_str());
                alg_widget_set_focus(st->find_edit);
            }
            if (st->repl_edit && st->app && !st->app->last_replace_text.empty()) {
                alg_widget_set_text(st->repl_edit, st->app->last_replace_text.c_str());
            }
            st->model.on_changed = [st]() { st->sync_summary(); };
            if (alg_widget lv = sess.find("gr_list")) {
                alg_list_column cols[5]{
                    {"替换", 44.0f, 40.0f, ALG_ALIGN_CENTER, 0, ALG_LIST_CELL_CHECKBOX},
                    {"程序集:行号", 148.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"命中", 54.0f, 44.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"原行内容", 248.0f, 140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"替换后预览", 0.0f, 160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                st->model.bind(lv, cols, 5);
            }
            sess.cleanup = [st] {
                st->model.unbind();
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "preview") == 0 || std::strcmp(cmd, "ok") == 0) {
                st->run_preview();
            } else if (std::strcmp(cmd, "check_all") == 0 || std::strcmp(cmd, "uncheck_all") == 0) {
                const bool on = (std::strcmp(cmd, "check_all") == 0);
                for (auto& it : st->model.all_items) it.checked = on;
                if (st->model.list) algui_list_view_notify(st->model.list, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                st->sync_summary();
            } else if (std::strcmp(cmd, "apply") == 0 && st->app) {
                if (st->hits.empty() || st->read_query() != st->last_query) {
                    st->run_preview();
                    show_ide_toast(*st->app, st->hits.empty() ? "未找到可替换的匹配项" : "请核对最新预览，再应用替换");
                    return;
                }
                for (size_t i = 0; i < st->hits.size() && i < st->model.all_items.size(); ++i) {
                    st->hits[i].checked = st->model.all_items[i].checked;
                }
                st->app->last_find_query = st->last_query.find_text;
                st->app->last_replace_text = st->last_query.replace_text;
                core::GlobalReplaceApplyResult res;
                if (core::apply_global_replace_hits(st->app->project_doc.raw, st->app->sdk_meta, st->last_query, st->hits, res)) {
                    st->app->project_doc.dirty = true;
                    for (size_t ai : res.modified_asm_indices) {
                        reload_open_assembly_tab(*st->app, ai);
                    }
                    populate_program_tree(*st->app);
                    refresh_locate_toolbar(*st->app);
                    const std::string msg = "整体替换完成：已更新 " + std::to_string(res.assemblies_modified) +
                                            " 个程序集、" + std::to_string(res.lines_modified) + " 行（共 " +
                                            std::to_string(res.occurrences_replaced) + " 处）";
                    log_out(*st->app, ALG_CONSOLE_INFO, msg);
                    sync_status_and_title(*st->app, msg.c_str());
                    show_ide_toast(*st->app, msg);
                    sess.request_close();
                } else {
                    const std::string msg = res.errors.empty() ? "未勾选待替换行或无实际变更" : res.errors.front();
                    show_ide_toast(*st->app, msg, 2);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

//  5) 函数参数 Tab 槽位跳转

bool try_jump_param_slot_in_editor(IdeApp& app, alg_widget ed, bool backwards) {
    if (!ed || !app.general_settings.auto_fill_param_placeholders) return false;
    int32_t row = -1, col = -1;
    if (!algui_code_editor_active_cell(ed, &row, &col) || row < 0 || col != 0) return false;
    if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) return false;
    const char* draft = algui_code_editor_active_text(ed);
    if (!draft || !*draft) return false;
    const int32_t caret = algui_code_editor_active_caret_byte(ed);
    int32_t s = 0, e = 0;
    if (!core::find_next_param_slot(draft, caret, backwards, s, e)) return false;
    algui_code_editor_select_cell_range(ed, row, col, s, std::max<int32_t>(0, e - s));
    return true;
}

//  6) 鼠标手势指令（代码/工作区右键拖拽 >=36px，不干扰常规右键菜单）

void execute_mouse_gesture_action(IdeApp& app, const core::MouseGestureResult& res) {
    using A = core::MouseGestureAction;
    if (res.action == A::None) return;
    switch (res.action) {
        case A::NavigateBack:
            (void)execute_ide_accel_command(app, IDE_CMD_NAV_BACK);
            break;
        case A::NavigateForward:
            (void)execute_ide_accel_command(app, IDE_CMD_NAV_FORWARD);
            break;
        case A::ToggleDesignCode:
            (void)execute_ide_accel_command(app, IDE_CMD_SWITCH_FORM_CODE);
            break;
        case A::RunDebug:
            (void)execute_ide_accel_command(app, IDE_CMD_RUN_START);
            break;
        case A::CloseActiveTab:
            (void)execute_ide_accel_command(app, IDE_CMD_TAB_CLOSE);
            break;
        case A::PrevTab:
            (void)execute_ide_accel_command(app, IDE_CMD_TAB_PREV);
            break;
        case A::NextTab:
            (void)execute_ide_accel_command(app, IDE_CMD_TAB_NEXT);
            break;
        default:
            return;
    }
    const std::string msg = "鼠标手势执行：" + res.display_name;
    sync_status_and_title(app, msg.c_str());
    show_ide_toast(app, msg);
}

namespace {

#ifdef _WIN32
HHOOK   g_gesture_mouse_hook = nullptr;
IdeApp* g_gesture_app = nullptr;

void cancel_gesture_sampling_timer(IdeApp& app) {
    if (app.gesture_timer && app.engine) {
        alg_timer_cancel(app.engine, app.gesture_timer);
        app.gesture_timer = 0;
    }
    app.gesture_tracking = false;
    app.gesture_rbtn_was_down = false;
    app.gesture_recognizer.reset();
}

void start_gesture_sampling_timer(IdeApp& app) {
    if (!app.engine || !app.window || app.gesture_timer != 0) return;
    app.gesture_timer = alg_timer_start(
        app.engine, 20, 20,
        [](alg_engine, alg_timer, void* u) {
            auto* a = static_cast<IdeApp*>(u);
            if (!a || !a->window || !a->general_settings.mouse_gestures_enabled) {
                if (a) cancel_gesture_sampling_timer(*a);
                return;
            }
            HWND ide_hwnd = reinterpret_cast<HWND>(alg_window_native_handle(a->window));
            if (!ide_hwnd || ::GetForegroundWindow() != ide_hwnd) {
                cancel_gesture_sampling_timer(*a);
                return;
            }
            const bool rdown = (::GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
            POINT pt{};
            if (!::GetCursorPos(&pt)) {
                if (!rdown) cancel_gesture_sampling_timer(*a);
                return;
            }
            POINT cl = pt;
            ::ScreenToClient(ide_hwnd, &cl);
            const float px = static_cast<float>(cl.x);
            const float py = static_cast<float>(cl.y);

            if (rdown && a->gesture_tracking) {
                a->gesture_recognizer.add_point(px, py);
                if (a->gesture_recognizer.exceeded_threshold()) {
                    // 拖拽超过 36px 确认进入手势模式：关闭右键按下时可能弹出的菜单并实时提示手势含义
                    if (alg_widget top = algui_popup_top()) algui_popup_close(top);
                    const auto cur = a->gesture_recognizer.evaluate();
                    if (!cur.display_name.empty()) {
                        const std::string tip = "鼠标手势：" + cur.display_name + "（松开右键执行）";
                        sync_status_and_title(*a, tip.c_str());
                    }
                }
            } else if (!rdown) {
                const bool exceeded = a->gesture_tracking && a->gesture_recognizer.exceeded_threshold();
                const core::MouseGestureResult res = exceeded ? a->gesture_recognizer.evaluate()
                                                              : core::MouseGestureResult{};
                cancel_gesture_sampling_timer(*a);
                if (exceeded) {
                    if (alg_widget top = algui_popup_top()) algui_popup_close(top);
                    execute_mouse_gesture_action(*a, res);
                }
            } else {
                cancel_gesture_sampling_timer(*a);
            }
        },
        &app);
}

LRESULT CALLBACK gesture_mouse_hook_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && wParam == WM_RBUTTONDOWN && lParam != 0) {
        IdeApp* a = g_gesture_app;
        if (a && a->engine && a->window && a->docs_host &&
            a->general_settings.mouse_gestures_enabled && !a->gesture_tracking) {
            HWND ide_hwnd = reinterpret_cast<HWND>(alg_window_native_handle(a->window));
            const auto* mhs = reinterpret_cast<const MOUSEHOOKSTRUCT*>(lParam);
            if (ide_hwnd && ::GetForegroundWindow() == ide_hwnd && mhs &&
                (mhs->hwnd == ide_hwnd || ::IsChild(ide_hwnd, mhs->hwnd))) {
                POINT cl = mhs->pt;
                ::ScreenToClient(ide_hwnd, &cl);
                const float px = static_cast<float>(cl.x);
                const float py = static_cast<float>(cl.y);
                const alg_rect dr = alg_widget_get_bounds(a->docs_host);
                if (px >= dr.x && px <= dr.x + dr.w && py >= dr.y && py <= dr.y + dr.h) {
                    a->gesture_rbtn_was_down = true;
                    a->gesture_tracking = true;
                    a->gesture_recognizer.begin(px, py);
                    start_gesture_sampling_timer(*a);
                }
            }
        }
    }
    return ::CallNextHookEx(g_gesture_mouse_hook, nCode, wParam, lParam);
}
#endif

} // namespace

void stop_mouse_gesture_timer(IdeApp& app) {
#ifdef _WIN32
    cancel_gesture_sampling_timer(app);
    if (g_gesture_app == &app) {
        if (g_gesture_mouse_hook != nullptr) {
            ::UnhookWindowsHookEx(g_gesture_mouse_hook);
            g_gesture_mouse_hook = nullptr;
        }
        g_gesture_app = nullptr;
    }
#else
    if (app.gesture_timer && app.engine) {
        alg_timer_cancel(app.engine, app.gesture_timer);
        app.gesture_timer = 0;
    }
    app.gesture_tracking = false;
    app.gesture_rbtn_was_down = false;
    app.gesture_recognizer.reset();
#endif
}

void sync_mouse_gesture_timer(IdeApp& app) {
#ifndef _WIN32
    (void)app;
#else
    if (!app.engine || !app.window) return;
    if (!app.general_settings.mouse_gestures_enabled) {
        stop_mouse_gesture_timer(app);
        return;
    }
    // 仅挂本线程 WH_MOUSE 钩子监听 docs_host 内右键按下；平时零定时器、零轮询 CPU，
    // 仅在实际右键拖拽手势期间按需开启 20ms 采样定时器并在松开/失焦时立即注销。
    if (g_gesture_mouse_hook != nullptr && g_gesture_app == &app) return;
    if (g_gesture_mouse_hook != nullptr) {
        ::UnhookWindowsHookEx(g_gesture_mouse_hook);
        g_gesture_mouse_hook = nullptr;
    }
    g_gesture_app = &app;
    g_gesture_mouse_hook = ::SetWindowsHookExW(
        WH_MOUSE, &gesture_mouse_hook_proc, nullptr, ::GetCurrentThreadId());
#endif
}

} // namespace easycore_ide
