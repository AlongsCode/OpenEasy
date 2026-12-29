#include "ide_app.hpp"
#include "ide_core/ide_resource_utils.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "ide_core/ide_universal_symbols.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace easycore_ide {

void reload_open_constants_tab(IdeApp& app);
void reload_open_resources_tab(IdeApp& app);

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

std::string format_size_human(uint64_t bytes) {
    char buf[48]{};
    if (bytes < 1024u) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024u * 1024u) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
    return buf;
}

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

void insert_text_into_active_editor(IdeApp& app, const std::string& snippet) {
    alg_widget ed = app.active_code_editor();
    if (!ed || snippet.empty()) return;
    const char* active = algui_code_editor_active_text(ed);
    if (active != nullptr) {
        std::string cur(active);
        const int32_t caret = std::clamp<int32_t>(algui_code_editor_active_caret_byte(ed), 0, static_cast<int32_t>(cur.size()));
        cur.insert(static_cast<size_t>(caret), snippet);
        algui_code_editor_set_active_text_ex(ed, cur.c_str(), caret + static_cast<int32_t>(snippet.size()));
    } else if (app.window) {
        alg_clipboard_set_text(app.window, snippet.c_str());
        show_ide_toast(app, "已复制到剪贴板：" + snippet);
    }
}

} // namespace

//  1) 一键更新 / 重载易模块引用

void reload_project_module_cmd(IdeApp& app, size_t mod_index, const std::string& password, int attempt) {
    if (app.debug_readonly || app.safe_view_only || !app.has_loaded_project) return;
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
    if (app.debug_readonly || app.safe_view_only || !app.has_loaded_project) return;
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
    if (app.debug_readonly || app.safe_view_only || !app.has_loaded_project) return;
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
    if (!ensure_project_doc_ready(app)) return nullptr;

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
            { "type": "label", "class": "dlg-label", "text": "来源路径：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "br_path", "class": "dlg-edit", "placeholder": "选择单个文件或整个资源目录...", "style": { "flex": "1" } },
            { "type": "button", "id": "br_pick_dir", "class": "dlg-btn", "text": "选择目录...", "command": "pick_dir", "style": { "width": "88px" } },
            { "type": "button", "id": "br_pick_file", "class": "dlg-btn", "text": "添加文件...", "command": "pick_file", "style": { "width": "88px" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "名称前缀：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "br_prefix", "class": "dlg-edit", "placeholder": "可选，如 图标_", "style": { "width": "160px" } },
            { "type": "check_box", "id": "br_recursive", "class": "dlg-check", "text": "递归扫描子目录" },
            { "type": "box", "style": { "flex": "1" } },
            { "type": "button", "id": "br_scan", "class": "dlg-btn", "text": "重新扫描", "command": "rescan", "style": { "width": "80px" } }
          ]
        },
        { "type": "list_view", "id": "br_list", "class": "dlg-list", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "br_summary", "class": "dlg-hint", "text": "请选择文件或目录，系统将自动识别图片 / 声音 / 文本与字节集常量", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "全选", "command": "check_all", "style": { "width": "58px" } },
            { "type": "button", "class": "dlg-btn", "text": "全不选", "command": "uncheck_all", "style": { "width": "66px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "批量导入", "command": "ok", "style": { "width": "86px" } },
            { "type": "button", "class": "dlg-btn", "text": "取消", "command": "cancel", "style": { "width": "68px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);
        alg_widget path_edit = 0;
        alg_widget prefix_edit = 0;
        alg_widget recursive_chk = 0;
        alg_widget summary_lbl = 0;
        CheckedListModel model;
        std::vector<std::string> source_paths;
        std::vector<core::BatchResourcePlanItem> plan;

        static const char* kind_label(core::BatchResourceKind k) {
            switch (k) {
                case core::BatchResourceKind::Picture: return "图片资源";
                case core::BatchResourceKind::Sound: return "声音资源";
                case core::BatchResourceKind::TextConstant: return "文本常量";
                default: return "字节集常量";
            }
        }

        void rebuild() {
            if (!app) return;
            const std::string prefix = prefix_edit ? alg_widget_get_text(prefix_edit) : "";
            const bool rec = recursive_chk && algui_check_box_is_checked(recursive_chk) != 0;
            plan = core::plan_batch_resource_import(app->project_doc.raw, source_paths, prefix, rec);
            model.all_items.clear();
            model.all_items.reserve(plan.size());
            for (const auto& p : plan) {
                CheckedListItem it;
                it.checked = p.selected;
                it.col1 = p.resource_name;
                it.col2 = kind_label(p.kind);
                it.col3 = format_size_human(p.size_bytes);
                it.col4 = p.source_path_utf8;
                model.all_items.push_back(std::move(it));
            }
            model.rebuild_filter("");
            sync_summary();
        }

        void sync_summary() {
            if (!summary_lbl) return;
            const std::string s = "待导入 " + std::to_string(model.checked_count()) + " / " +
                                  std::to_string(model.all_items.size()) + " 项（自动避开工程重名）";
            alg_widget_set_text(summary_lbl, s.c_str());
        }
    };
    auto* st = new State{&app};

    return open_inline_decl_dialog(
        app, "批量导入资源（图片 / 声音 / 常量）", 740, 480, true, kJson,
        [st](DialogSession& sess) {
            st->path_edit = sess.find("br_path");
            st->prefix_edit = sess.find("br_prefix");
            st->recursive_chk = sess.find("br_recursive");
            st->summary_lbl = sess.find("br_summary");
            st->model.on_changed = [st]() { st->sync_summary(); };
            if (alg_widget lv = sess.find("br_list")) {
                alg_list_column cols[5]{
                    {"导入", 44.0f, 40.0f, ALG_ALIGN_CENTER, 0, ALG_LIST_CELL_CHECKBOX},
                    {"资源名", 168.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"自动分类", 88.0f, 70.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"大小", 82.0f, 64.0f, ALG_ALIGN_RIGHT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"源文件路径", 0.0f, 150.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                st->model.bind(lv, cols, 5);
            }
            sess.cleanup = [st] {
                if (st->alive) *st->alive = false;
                st->model.unbind();
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "pick_dir") == 0 && st->app) {
                auto alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_FOLDER, "选择要批量导入的资源文件夹", nullptr,
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive || p.empty()) return;
                        st->source_paths = {p};
                        if (st->path_edit) alg_widget_set_text(st->path_edit, p.c_str());
                        st->rebuild();
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "pick_file") == 0 && st->app) {
                auto alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "添加待导入资源文件",
                    "所有文件 (*.*)|*.*|常见资源 (*.png;*.jpg;*.bmp;*.ico;*.svg;*.wav;*.mp3;*.json;*.txt)|*.png;*.jpg;*.bmp;*.ico;*.svg;*.wav;*.mp3;*.json;*.txt",
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive || p.empty()) return;
                        if (std::find(st->source_paths.begin(), st->source_paths.end(), p) == st->source_paths.end()) {
                            st->source_paths.push_back(p);
                        }
                        if (st->path_edit) alg_widget_set_text(st->path_edit, p.c_str());
                        st->rebuild();
                    },
                    true, sess.win, nullptr, "*");
            } else if (std::strcmp(cmd, "rescan") == 0) {
                if (st->path_edit) {
                    const std::string manual = alg_widget_get_text(st->path_edit);
                    if (!manual.empty() && st->source_paths.empty()) st->source_paths.push_back(manual);
                }
                st->rebuild();
            } else if (std::strcmp(cmd, "check_all") == 0 || std::strcmp(cmd, "uncheck_all") == 0) {
                const bool on = (std::strcmp(cmd, "check_all") == 0);
                for (auto& it : st->model.all_items) it.checked = on;
                if (st->model.list) algui_list_view_notify(st->model.list, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                st->sync_summary();
            } else if (std::strcmp(cmd, "ok") == 0 && st->app) {
                for (size_t i = 0; i < st->plan.size() && i < st->model.all_items.size(); ++i) {
                    st->plan[i].selected = st->model.all_items[i].checked;
                }
                core::BatchResourceImportSummary sum;
                const bool any = core::execute_batch_resource_import(st->app->project_doc.raw, st->plan, sum);
                if (any) {
                    st->app->project_doc.dirty = true;
                    populate_program_tree(*st->app);
                    reload_open_constants_tab(*st->app);
                    reload_open_resources_tab(*st->app);
                    const std::string msg = "批量导入资源完成：图片 " + std::to_string(sum.pictures_added) +
                                            " 项，声音 " + std::to_string(sum.sounds_added) +
                                            " 项，常量 " + std::to_string(sum.constants_added) + " 项" +
                                            (sum.failed > 0 ? ("，跳过 " + std::to_string(sum.failed) + " 项") : "");
                    log_out(*st->app, ALG_CONSOLE_INFO, msg);
                    sync_status_and_title(*st->app, msg.c_str());
                    show_ide_toast(*st->app, msg);
                    sess.request_close();
                } else {
                    show_ide_toast(*st->app, "请先选择至少一个有效的资源文件", 2);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

//  4) 整体搜索替换对话框（Ctrl+Shift+H）

std::unique_ptr<DialogSession> open_global_replace_dialog(IdeApp& app, bool show) {
    if (!ensure_project_doc_ready(app)) return nullptr;
    if (app.debug_readonly || app.safe_view_only || !sync_all_code_editors_to_doc(app)) return nullptr;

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
            { "type": "edit_box", "id": "gr_find", "class": "dlg-edit", "placeholder": "输入要查找的标识符或文本...", "style": { "flex": "1" } },
            { "type": "label", "class": "dlg-label", "text": "范围：", "style": { "width": "44px" } },
            { "type": "combo_box", "id": "gr_scope", "class": "dlg-combo", "items": ["全部程序集", "仅窗口程序集", "仅普通/类程序集"], "selected": 0, "style": { "width": "136px" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "替换为：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "gr_replace", "class": "dlg-edit", "placeholder": "输入替换后的新文本（可留空）", "style": { "flex": "1" } },
            { "type": "check_box", "id": "gr_case", "class": "dlg-check", "text": "区分大小写" },
            { "type": "check_box", "id": "gr_word", "class": "dlg-check", "text": "全词匹配" },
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

//  5) 自动滚动历史备份（创建 + 恢复界面）

bool maybe_create_rolling_backup(IdeApp& app, std::string_view reason_tag) {
    if (!app.has_loaded_project || app.safe_view_only || app.debug_readonly) return false;
    if (!app.general_settings.auto_backup_enabled && reason_tag != "manual") return false;
    if (reason_tag == "prebuild" && !app.general_settings.auto_backup_on_build) return false;

    std::string out_path, err;
    if (core::create_rolling_project_backup(
            app.project_doc,
            app.general_settings.auto_backup_keep_count, reason_tag, out_path, &err)) {
        log_out(app, ALG_CONSOLE_INFO, "[历史备份] 已创建快照：" + out_path);
        return true;
    } else if (!err.empty()) {
        log_out(app, ALG_CONSOLE_WARN, "[历史备份] " + err);
    }
    return false;
}

std::unique_ptr<DialogSession> open_backup_history_dialog(IdeApp& app, bool show) {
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
            { "type": "label", "id": "bh_dir", "class": "dlg-label", "text": "备份目录：", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "立即备份当前工程", "command": "backup_now", "style": { "width": "128px" } },
            { "type": "button", "class": "dlg-btn", "text": "打开目录", "command": "open_dir", "style": { "width": "78px" } }
          ]
        },
        { "type": "list_view", "id": "bh_list", "class": "dlg-list", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "bh_info", "class": "dlg-hint", "text": "自动保存与编译前会按时间戳滚动备份，支持选中快照对比代码差异或直接恢复", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "对比差异", "command": "diff_snap", "style": { "width": "86px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "打开/恢复选中备份", "command": "restore", "style": { "width": "134px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "66px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_widget dir_lbl = 0;
        alg_widget list = 0;
        alg_widget info_lbl = 0;
        std::vector<core::BackupSnapshotInfo> items;

        static const char* reason_zh(const std::string& r) {
            if (r == "autosave") return "定时自动保存";
            if (r == "prebuild") return "编译前自动快照";
            if (r == "manual") return "手动备份";
            return r.c_str();
        }

        void reload() {
            if (!app) return;
            const std::string dir = core::resolve_project_backup_dir(app->project_doc.path_utf8);
            if (dir_lbl) {
                const std::string txt = "备份目录：" + dir + "（滚动保留最近 " +
                                        std::to_string(app->general_settings.auto_backup_keep_count) + " 份）";
                alg_widget_set_text(dir_lbl, txt.c_str());
            }
            items = core::list_project_backups(app->project_doc.path_utf8);
            if (list) {
                algui::ListView lv(list);
                lv.clear_rows();
                for (const auto& it : items) {
                    const std::string sz = format_size_human(it.size_bytes);
                    const char* cells[4] = {
                        it.timestamp_label.c_str(),
                        reason_zh(it.reason),
                        sz.c_str(),
                        it.file_name.c_str(),
                    };
                    algui_list_view_add_row(list, cells, 4);
                }
                if (!items.empty()) algui_list_view_set_selected(list, 0);
            }
            if (info_lbl) {
                const std::string s = items.empty()
                    ? "当前工程尚无历史备份，点击「立即备份当前工程」可马上创建首份快照。"
                    : ("共找到 " + std::to_string(items.size()) + " 份滚动历史备份（最新在最上方）");
                alg_widget_set_text(info_lbl, s.c_str());
            }
        }
    };
    auto* st = new State{&app};

    return open_inline_decl_dialog(
        app, "工程历史备份恢复", 760, 440, true, kJson,
        [st](DialogSession& sess) {
            st->dir_lbl = sess.find("bh_dir");
            st->list = sess.find("bh_list");
            st->info_lbl = sess.find("bh_info");
            if (st->list) {
                const float widths[4] = {154.0f, 112.0f, 82.0f, 0.0f};
                const char* titles[4] = {"备份时间", "来源", "大小", "快照文件名"};
                algui_list_view_set_columns(st->list, widths, titles, 4);
                algui_list_view_set_column_align(st->list, 1, ALG_ALIGN_CENTER);
                algui_list_view_set_column_align(st->list, 2, ALG_ALIGN_RIGHT);
                algui_list_view_set_view_mode(st->list, ALG_LIST_VIEW_REPORT);
            }
            st->reload();
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "backup_now") == 0 && st->app) {
                if (!sync_all_code_editors_to_doc(*st->app, CodeSync::Save) ||
                    !maybe_create_rolling_backup(*st->app, "manual")) {
                    show_ide_toast(*st->app, "未能创建快照，请检查工程状态和输出", 2);
                    return;
                }
                st->reload();
                show_ide_toast(*st->app, "已创建当前工程历史快照");
            } else if (std::strcmp(cmd, "open_dir") == 0 && st->app) {
                const std::string dir = core::resolve_project_backup_dir(st->app->project_doc.path_utf8);
                std::error_code ec;
                std::filesystem::create_directories(core::utf8_to_fs_path(dir), ec);
#ifdef _WIN32
                const auto wp = core::utf8_to_fs_path(dir).wstring();
                ::ShellExecuteW(nullptr, L"open", wp.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
            } else if (std::strcmp(cmd, "diff_snap") == 0 && st->app && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel < 0 || static_cast<size_t>(sel) >= st->items.size()) {
                    show_ide_toast(*st->app, "请先选择一份历史快照", 1);
                    return;
                }
                IdeApp* a = st->app;
                const auto snap = st->items[static_cast<size_t>(sel)];
                (void)sync_all_code_editors_to_doc(*a, CodeSync::Changes);
                core::IdeProjectDoc bak_doc;
                std::string err;
                if (!core::load_project_from_file(snap.path_utf8, {}, bak_doc, err)) {
                    show_ide_toast(*a, "无法读取历史快照进行对比：" + err, 2);
                    return;
                }
                auto build_project_text = [&](const eobjparse::Project& raw) {
                    std::string out;
                    const std::string g = ec::core::format_globals_source(raw);
                    if (!g.empty()) out += "// === 全局变量 ===\n" + g + "\n";
                    for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
                        out += "// === " + raw.program.assemblies[i].name + " ===\n";
                        out += ec::core::format_assembly_source(raw, i, &a->sdk_meta);
                        if (!out.empty() && out.back() != '\n') out.push_back('\n');
                        out.push_back('\n');
                    }
                    return out;
                };
                DiffTabRequest req;
                req.key = "diff:backup:" + snap.file_name;
                req.tab_title = "备份对比 · " + snap.timestamp_label;
                req.left_label = "历史快照: " + snap.file_name + " (" + snap.timestamp_label + ")";
                req.right_label = "当前工程工作区";
                req.left_text = build_project_text(bak_doc.raw);
                req.right_text = build_project_text(a->project_doc.raw);
                req.side_by_side = true;
                sess.request_close();
                defer_ui_task(*a, [a, req = std::move(req)]() mutable {
                    open_or_update_diff_tab(*a, std::move(req));
                });
            } else if ((std::strcmp(cmd, "restore") == 0 || std::strcmp(cmd, "ok") == 0) && st->app && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && static_cast<size_t>(sel) < st->items.size()) {
                    const std::string snap_path = st->items[static_cast<size_t>(sel)].path_utf8;
                    IdeApp* a = st->app;
                    sess.request_close();
                    defer_ui_task(*a, [a, snap_path] {
                        (void)confirm_project_change(*a, "恢复历史备份", [a, snap_path] {
                            request_open_eproject(*a, snap_path, /*prompt_trust=*/true);
                        });
                    });
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

//  6) 组件模板收藏箱（保存选中组件 + 浏览/一键置入）

std::unique_ptr<DialogSession> open_save_widget_preset_dialog(IdeApp& app, bool show) {
    core::WidgetPresetItem captured;
    std::string err;
    if (!universal::capture_selected_preset(app, captured, err)) {
        show_ide_toast(app, err, 2);
        return nullptr;
    }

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
            { "type": "label", "class": "dlg-label", "text": "模板名称：", "style": { "width": "76px" } },
            { "type": "edit_box", "id": "wp_name", "class": "dlg-edit", "style": { "flex": "1" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "所属分类：", "style": { "width": "76px" } },
            { "type": "edit_box", "id": "wp_cat", "class": "dlg-edit", "style": { "flex": "1" } }
          ]
        },
        { "type": "label", "id": "wp_meta", "class": "dlg-hint", "text": "" },
        { "type": "box", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "class": "dlg-hint", "text": "保存到本地 widget_presets.json，所有全平台工程可复用", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "保存模板", "command": "ok", "style": { "width": "84px" } },
            { "type": "button", "class": "dlg-btn", "text": "取消", "command": "cancel", "style": { "width": "66px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        core::WidgetPresetItem item;
        alg_widget name_edit = 0;
        alg_widget cat_edit = 0;
    };
    auto* st = new State{&app, std::move(captured)};

    return open_inline_decl_dialog(
        app, "收藏组件为可复用模板", 460, 210, false, kJson,
        [st](DialogSession& sess) {
            st->name_edit = sess.find("wp_name");
            st->cat_edit = sess.find("wp_cat");
            if (st->name_edit) {
                alg_widget_set_text(st->name_edit, st->item.name.c_str());
                alg_widget_set_focus(st->name_edit);
            }
            if (st->cat_edit) alg_widget_set_text(st->cat_edit, st->item.category.c_str());
            if (alg_widget meta = sess.find("wp_meta")) {
                const std::string m = "组件类型：" + st->item.widget_type + "   尺寸：" +
                                      std::to_string(st->item.width) + " × " + std::to_string(st->item.height);
                alg_widget_set_text(meta, m.c_str());
            }
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0 && st->app) {
                if (st->name_edit) st->item.name = alg_widget_get_text(st->name_edit);
                if (st->cat_edit) st->item.category = alg_widget_get_text(st->cat_edit);
                if (st->item.name.empty()) {
                    show_ide_toast(*st->app, "模板名称不能为空", 2);
                    return;
                }
                if (st->item.category.empty()) st->item.category = "我的收藏";
                auto presets = core::load_widget_presets();
                st->item.id = "user_" + std::to_string(presets.size() + 1);
                presets.push_back(st->item);
                std::string serr;
                if (core::save_widget_presets(presets, &serr)) {
                    show_ide_toast(*st->app, "已收藏组件模板：" + st->item.name);
                    log_out(*st->app, ALG_CONSOLE_INFO, "已收藏组件模板「" + st->item.name + "」(" + st->item.widget_type + ")");
                    sess.request_close();
                } else {
                    show_ide_toast(*st->app, "保存模板失败：" + serr, 2);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

std::unique_ptr<DialogSession> open_widget_preset_box_dialog(IdeApp& app, bool show) {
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
            { "type": "label", "class": "dlg-label", "text": "筛选模板：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "wb_filter", "class": "dlg-edit", "placeholder": "按名称、分类或组件类型筛选...", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "收藏当前选中组件", "command": "capture_cur", "style": { "width": "128px" } }
          ]
        },
        { "type": "list_view", "id": "wb_list", "class": "dlg-list", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "wb_info", "class": "dlg-hint", "text": "双击或点击「置入当前窗体」一键投放预设组件", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "删除模板", "command": "delete", "style": { "width": "78px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "置入当前窗体", "command": "insert", "style": { "width": "106px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "64px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_widget filter_edit = 0;
        alg_widget list = 0;
        alg_widget info_lbl = 0;
        std::vector<core::WidgetPresetItem> all;
        std::vector<size_t> visible;

        void reload_from_disk() {
            all = core::load_widget_presets();
            apply_filter();
        }

        void apply_filter() {
            const std::string q = filter_edit ? alg_widget_get_text(filter_edit) : "";
            visible.clear();
            if (list) algui::ListView(list).clear_rows();
            for (size_t i = 0; i < all.size(); ++i) {
                const auto& p = all[i];
                if (!q.empty() &&
                    !CheckedListModel::contains_icase(p.name, q) &&
                    !CheckedListModel::contains_icase(p.category, q) &&
                    !CheckedListModel::contains_icase(p.widget_type, q)) {
                    continue;
                }
                visible.push_back(i);
                if (list) {
                    const std::string dim = std::to_string(p.width) + "×" + std::to_string(p.height);
                    const char* cells[4] = {p.name.c_str(), p.category.c_str(), p.widget_type.c_str(), dim.c_str()};
                    algui_list_view_add_row(list, cells, 4);
                }
            }
            if (list && !visible.empty()) algui_list_view_set_selected(list, 0);
            if (info_lbl) {
                const std::string s = "共 " + std::to_string(visible.size()) + " / " + std::to_string(all.size()) +
                                      " 个可复用组件模板（支持全平台窗体设计器一键置入）";
                alg_widget_set_text(info_lbl, s.c_str());
            }
        }
    };
    auto* st = new State{&app};

    return open_inline_decl_dialog(
        app, "组件模板收藏箱 (DIY Component Box)", 680, 440, true, kJson,
        [st](DialogSession& sess) {
            st->filter_edit = sess.find("wb_filter");
            st->list = sess.find("wb_list");
            st->info_lbl = sess.find("wb_info");
            if (st->list) {
                const float widths[4] = {180.0f, 120.0f, 136.0f, 0.0f};
                const char* titles[4] = {"模板名称", "分类", "组件类型", "默认尺寸"};
                algui_list_view_set_columns(st->list, widths, titles, 4);
                algui_list_view_set_column_align(st->list, 3, ALG_ALIGN_CENTER);
                algui_list_view_set_view_mode(st->list, ALG_LIST_VIEW_REPORT);
            }
            if (st->filter_edit) {
                algui::EditBox(st->filter_edit).on_change(
                    [](alg_widget, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->apply_filter();
                    },
                    st);
            }
            st->reload_from_disk();
            sess.cleanup = [st] { delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "capture_cur") == 0 && st->app) {
                IdeApp* a = st->app;
                sess.request_close();
                (void)open_save_widget_preset_dialog(*a, true);
            } else if ((std::strcmp(cmd, "insert") == 0 || std::strcmp(cmd, "ok") == 0) && st->app && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && static_cast<size_t>(sel) < st->visible.size()) {
                    const auto& preset = st->all[st->visible[static_cast<size_t>(sel)]];
                    std::string err;
                    if (universal::insert_preset(*st->app, preset, err)) {
                        show_ide_toast(*st->app, "已置入组件模板：" + preset.name);
                        sess.request_close();
                    } else {
                        show_ide_toast(*st->app, err, 2);
                    }
                }
            } else if (std::strcmp(cmd, "delete") == 0 && st->app && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && static_cast<size_t>(sel) < st->visible.size()) {
                    const size_t real = st->visible[static_cast<size_t>(sel)];
                    const std::string rm = st->all[real].name;
                    st->all.erase(st->all.begin() + static_cast<ptrdiff_t>(real));
                    (void)core::save_widget_presets(st->all);
                    st->apply_filter();
                    show_ide_toast(*st->app, "已删除组件模板：" + rm);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

//  7) 函数参数 Tab 槽位跳转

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

//  8) 屏幕吸管取色器（Ctrl+Alt+C）

std::unique_ptr<DialogSession> open_screen_color_picker_dialog(IdeApp& app, bool show) {
    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "row",
          "class": "dlg-row",
          "style": { "height": "76px", "gap": "12px" },
          "children": [
            { "type": "box", "id": "cp_swatch", "style": { "width": "96px", "height": "74px", "border-radius": "8px", "border-width": "1px", "border-color": "#64748B", "background-color": "#2563EB" } },
            {
              "type": "column",
              "style": { "flex": "1", "gap": "4px" },
              "children": [
                { "type": "label", "id": "cp_status", "class": "dlg-hint", "text": "实时取色中：移动鼠标到屏幕任意位置，按 空格 / 点击「锁定」定格颜色" },
                { "type": "label", "id": "cp_hex", "class": "dlg-label", "text": "HEX: #2563EB   RGB(37, 99, 235)" },
                { "type": "label", "id": "cp_easy", "class": "dlg-label", "text": "易语言: 取颜色值 (37, 99, 235)   整数值: 15426341" }
              ]
            }
          ]
        },
        { "type": "box", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "button", "id": "cp_lock", "class": "dlg-btn", "text": "锁定/继续 (空格)", "command": "toggle_lock", "style": { "width": "126px" } },
            { "type": "button", "class": "dlg-btn", "text": "复制 #HEX", "command": "copy_hex", "style": { "width": "88px" } },
            { "type": "button", "class": "dlg-btn", "text": "复制 取颜色值()", "command": "copy_easy", "style": { "width": "116px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "插入编辑器", "command": "insert_easy", "style": { "width": "92px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "62px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_engine eng = 0;
        alg_timer timer = 0;
        alg_widget swatch = 0;
        alg_widget status_lbl = 0;
        alg_widget hex_lbl = 0;
        alg_widget easy_lbl = 0;
        bool locked = false;
        uint8_t r = 37, g = 99, b = 235;
        int32_t sx = 0, sy = 0;

        std::string hex_str() const {
            return core::format_ide_hex_color(r, g, b);
        }
        std::string easy_expr() const {
            return "取颜色值 (" + std::to_string(r) + ", " + std::to_string(g) + ", " + std::to_string(b) + ")";
        }

        void render_labels() {
            if (swatch) {
                alg_widget_set_style_color_all(swatch, ALG_STYLE_BACKGROUND, alg_color{r, g, b, 255});
                alg_widget_invalidate(swatch);
            }
            if (hex_lbl) {
                const std::string s = "HEX: " + hex_str() + "   RGB(" + std::to_string(r) + ", " +
                                      std::to_string(g) + ", " + std::to_string(b) + ")   坐标(" +
                                      std::to_string(sx) + ", " + std::to_string(sy) + ")";
                alg_widget_set_text(hex_lbl, s.c_str());
            }
            if (easy_lbl) {
                const uint32_t cref = static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8u) | (static_cast<uint32_t>(b) << 16u);
                const std::string s = "易语言: " + easy_expr() + "   整数值: " + std::to_string(cref);
                alg_widget_set_text(easy_lbl, s.c_str());
            }
            if (status_lbl) {
                alg_widget_set_text(status_lbl, locked
                    ? "已锁定当前取色（点击「锁定/继续」或按空格恢复实时吸管）"
                    : "实时取色中：移动鼠标到屏幕任意像素，按空格或点击「锁定」定格颜色");
            }
        }
    };
    auto* st = new State{&app, app.engine};

    return open_inline_decl_dialog(
        app, "屏幕吸管取色器", 548, 174, false, kJson,
        [st, show](DialogSession& sess) {
            st->swatch = sess.find("cp_swatch");
            st->status_lbl = sess.find("cp_status");
            st->hex_lbl = sess.find("cp_hex");
            st->easy_lbl = sess.find("cp_easy");
            st->render_labels();

            alg_widget root = alg_window_root(sess.win);
            alg_widget_on_key(
                root,
                [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
                    auto* s = static_cast<State*>(u);
                    if (!s) return 0;
                    if (key == ALG_KEY_SPACE) {
                        s->locked = !s->locked;
                        s->render_labels();
                        return 1;
                    }
                    return 0;
                },
                st);

#ifdef _WIN32
            if (show && st->eng) {
                st->timer = alg_timer_start(
                    st->eng, 45, 45,
                    [](alg_engine, alg_timer, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || s->locked) return;
                        POINT pt{};
                        if (!::GetCursorPos(&pt)) return;
                        HDC hdc = ::GetDC(nullptr);
                        if (!hdc) return;
                        const COLORREF c = ::GetPixel(hdc, pt.x, pt.y);
                        ::ReleaseDC(nullptr, hdc);
                        if (c == CLR_INVALID) return;
                        const uint8_t nr = static_cast<uint8_t>(GetRValue(c));
                        const uint8_t ng = static_cast<uint8_t>(GetGValue(c));
                        const uint8_t nb = static_cast<uint8_t>(GetBValue(c));
                        if (nr != s->r || ng != s->g || nb != s->b || pt.x != s->sx || pt.y != s->sy) {
                            s->r = nr; s->g = ng; s->b = nb;
                            s->sx = pt.x; s->sy = pt.y;
                            s->render_labels();
                        }
                    },
                    st);
            }
#else
            (void)show;
#endif
            sess.cleanup = [st] {
                if (st->timer && st->eng) {
                    alg_timer_cancel(st->eng, st->timer);
                    st->timer = 0;
                }
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "toggle_lock") == 0) {
                st->locked = !st->locked;
                st->render_labels();
            } else if (std::strcmp(cmd, "copy_hex") == 0 && st->app) {
                const std::string h = st->hex_str();
                alg_clipboard_set_text(sess.win, h.c_str());
                show_ide_toast(*st->app, "已复制颜色值：" + h);
            } else if (std::strcmp(cmd, "copy_easy") == 0 && st->app) {
                const std::string e = st->easy_expr();
                alg_clipboard_set_text(sess.win, e.c_str());
                show_ide_toast(*st->app, "已复制易语言表达式：" + e);
            } else if ((std::strcmp(cmd, "insert_easy") == 0 || std::strcmp(cmd, "ok") == 0) && st->app) {
                const std::string e = st->easy_expr();
                IdeApp* a = st->app;
                sess.request_close();
                insert_text_into_active_editor(*a, e);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}

//  9) 常量多行 / JSON 增强编辑窗口

std::unique_ptr<DialogSession> open_enhanced_constant_editor_dialog(IdeApp& app, alg_widget ce, int32_t row, bool show) {
    if (!ce || row < 0) return nullptr;
    // 若常量表存在未提交的内联改名/新建行，先同步到 project_doc.raw，避免按名查找落空或回写丢失挂起编辑
    if (app.has_loaded_project && !app.debug_readonly && !app.safe_view_only) {
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.key == "code:constants" &&
                d.editor == ce && d.dirty) {
                (void)sync_all_code_editors_to_doc(app);
                break;
            }
        }
    }
    const char* cname_raw = algui_code_editor_cell_text(ce, row, 0);
    const char* cval_raw = algui_code_editor_cell_text(ce, row, 1);
    const std::string const_name = cname_raw ? std::string(core::trim_ascii_sv(cname_raw)) : std::string{};
    std::string init_val;
    bool loaded_from_project = false;
    bool loaded_as_text = true;
    bool was_long_text = false;
    if (!const_name.empty()) {
        for (const auto& c : app.project_doc.raw.resource.constants) {
            if (!c.hidden && c.kind == edk::ids::ResourceKind::Constant && c.name == const_name) {
                loaded_from_project = true;
                was_long_text = (c.type & eobjparse::sections::kConstantLongTextFlag) != 0u;
                using CVK = eobjparse::sections::ConstantValue::Kind;
                if (c.decodedValue.kind == CVK::Text) {
                    init_val = ec::core::strip_nul(c.decodedValue.text);
                    loaded_as_text = true;
                } else if (c.decodedValue.kind == CVK::Empty) {
                    init_val.clear();
                    loaded_as_text = true;
                } else {
                    init_val = ec::core::format_constant_display(c);
                    loaded_as_text = false;
                }
                break;
            }
        }
    }
    bool had_quotes = false;
    if (!loaded_from_project) {
        init_val = cval_raw ? std::string(cval_raw) : std::string{};
        std::string_view sv(init_val);
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
        if (core::is_constant_length_placeholder(sv)) {
            init_val.clear();
            was_long_text = true;
        } else if (sv.size() >= 2 && sv.front() == '"' && sv.back() == '"') {
            had_quotes = true;
            init_val = std::string(sv.substr(1, sv.size() - 2));
        } else if (sv.starts_with("“") && sv.ends_with("”") && sv.size() >= 6) {
            had_quotes = true;
            init_val = std::string(sv.substr(3, sv.size() - 6));
        }
    }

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
            { "type": "label", "id": "ce_header", "class": "dlg-label", "text": "常量增强编辑", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "导入文本(&I)...", "command": "import_txt", "style": { "width": "98px" } },
            { "type": "button", "class": "dlg-btn", "text": "JSON 美化", "command": "json_pretty", "style": { "width": "80px" } },
            { "type": "button", "class": "dlg-btn", "text": "JSON 压缩", "command": "json_minify", "style": { "width": "80px" } },
            { "type": "button", "class": "dlg-btn", "text": "校验 JSON", "command": "json_check", "style": { "width": "80px" } },
            { "type": "button", "class": "dlg-btn", "text": "去首尾空白", "command": "trim", "style": { "width": "84px" } }
          ]
        },
        { "type": "edit_box", "id": "ce_text", "class": "dlg-memo", "style": { "flex": "1" } },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "ce_status", "class": "dlg-hint", "text": "", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "写回常量表", "command": "ok", "style": { "width": "94px" } },
            { "type": "button", "class": "dlg-btn", "text": "取消", "command": "cancel", "style": { "width": "66px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        alg_widget ce = 0;
        int32_t row = -1;
        std::string const_name;
        std::string initial_val;
        bool had_quotes = false;
        bool loaded_as_text = true;
        bool was_long_text = false;
        alg_widget editor = 0;
        alg_widget status_lbl = 0;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        void sync_stats(const std::string& extra = {}) {
            if (!status_lbl || !editor) return;
            const std::string txt = alg_widget_get_text(editor);
            int32_t lines = 1;
            for (char ch : txt) if (ch == '\n') ++lines;
            std::string s = "UTF-8 字节数：" + std::to_string(txt.size()) + "  ·  行数：" + std::to_string(lines);
            if (!extra.empty()) s += "  ·  " + extra;
            alg_widget_set_text(status_lbl, s.c_str());
        }
    };
    auto* st = new State{&app, ce, row, const_name, init_val, had_quotes, loaded_as_text, was_long_text};

    const std::string title = const_name.empty()
        ? "常量多行 / JSON 增强编辑"
        : ("常量多行 / JSON 增强编辑 — #" + const_name);

    return open_inline_decl_dialog(
        app, title.c_str(), 780, 480, true, kJson,
        [st, init_val](DialogSession& sess) {
            st->editor = sess.find("ce_text");
            st->status_lbl = sess.find("ce_status");
            if (alg_widget h = sess.find("ce_header")) {
                const std::string ht = st->const_name.empty()
                    ? "当前常量值（支持导入文本、多行与 JSON）"
                    : ("常量名：#" + st->const_name);
                alg_widget_set_text(h, ht.c_str());
            }
            if (st->editor) {
                alg_widget_set_text(st->editor, init_val.c_str());
                alg_widget_set_focus(st->editor);
                algui::EditBox(st->editor).on_change(
                    [](alg_widget, void* u) {
                        if (auto* s = static_cast<State*>(u)) s->sync_stats();
                    },
                    st);
            }
            st->sync_stats();
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (!st->editor) return;
            if (std::strcmp(cmd, "import_txt") == 0 && st->app) {
                auto alive = st->alive;
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "导入文本文件",
                    "文本文件 (*.txt;*.json;*.md;*.xml;*.ini;*.sql;*.csv)|*.txt;*.json;*.md;*.xml;*.ini;*.sql;*.csv|所有文件 (*.*)|*.*",
                    [st, alive](const std::string& p) {
                        if (!alive || !*alive || p.empty() || !st->editor) return;
                        std::ifstream ifs(core::utf8_to_fs_path(p), std::ios::binary | std::ios::ate);
                        if (!ifs) {
                            st->sync_stats("无法打开文件：" + p);
                            return;
                        }
                        const std::streamoff sz = ifs.tellg();
                        if (sz < 0) {
                            st->sync_stats("无法读取文件大小：" + p);
                            return;
                        }
                        ifs.seekg(0, std::ios::beg);
                        try {
                            std::string raw(static_cast<size_t>(sz), '\0');
                            if (sz > 0) {
                                if (!ifs.read(raw.data(), sz)) {
                                    st->sync_stats("读取文件失败：" + p);
                                    return;
                                }
                                raw.resize(static_cast<size_t>(ifs.gcount()));
                            }
                            std::string detected_enc;
                            std::string content = core::decode_imported_text_file_owned(std::move(raw), &detected_enc);
                            alg_widget_set_text(st->editor, content.c_str());
                            std::string().swap(content);
                            st->was_long_text = true;
                            st->sync_stats("已导入文本文件 (" + detected_enc + ")");
                        } catch (const std::bad_alloc&) {
                            st->sync_stats("内存不足，无法导入该文本文件");
                        } catch (const std::length_error&) {
                            st->sync_stats("文本过长，无法导入该文本文件");
                        }
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "json_pretty") == 0 || std::strcmp(cmd, "json_minify") == 0 ||
                std::strcmp(cmd, "json_check") == 0) {
                const std::string cur = alg_widget_get_text(st->editor);
                std::string formatted, err;
                const bool minify = (std::strcmp(cmd, "json_minify") == 0);
                if (core::format_json_text(cur, minify, formatted, err)) {
                    if (std::strcmp(cmd, "json_check") != 0) {
                        alg_widget_set_text(st->editor, formatted.c_str());
                    }
                    st->sync_stats("JSON 语法校验通过 ✓");
                } else {
                    st->sync_stats(err);
                }
            } else if (std::strcmp(cmd, "trim") == 0) {
                std::string cur = alg_widget_get_text(st->editor);
                while (!cur.empty() && (cur.front() == ' ' || cur.front() == '\t' || cur.front() == '\r' || cur.front() == '\n')) cur.erase(cur.begin());
                while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t' || cur.back() == '\r' || cur.back() == '\n')) cur.pop_back();
                alg_widget_set_text(st->editor, cur.c_str());
                st->sync_stats("已去除首尾空白");
            } else if (std::strcmp(cmd, "ok") == 0 && st->app) {
                if (st->app->debug_readonly || st->app->safe_view_only) {
                    st->sync_stats("当前为只读模式，无法写回常量");
                    return;
                }
                const std::string new_val = alg_widget_get_text(st->editor);
                // 若原常量为数值/逻辑/日期时间且内容未修改，直接关闭避免误转成文本常量
                if (!st->loaded_as_text && new_val == st->initial_val) {
                    sess.request_close();
                    return;
                }
                auto find_const_idx = [&](const eobjparse::Project& proj) -> int64_t {
                    if (st->const_name.empty()) return -1;
                    for (size_t i = 0; i < proj.resource.constants.size(); ++i) {
                        const auto& c = proj.resource.constants[i];
                        if (!c.hidden && c.kind == edk::ids::ResourceKind::Constant && c.name == st->const_name) {
                            return static_cast<int64_t>(i);
                        }
                    }
                    return -1;
                };
                int64_t idx = find_const_idx(st->app->project_doc.raw);
                if (idx < 0 && !st->const_name.empty()) {
                    (void)sync_all_code_editors_to_doc(*st->app);
                    idx = find_const_idx(st->app->project_doc.raw);
                }
                auto& raw = st->app->project_doc.raw;
                if (idx < 0 && ensure_project_doc_ready(*st->app)) {
                    // 未命名或刚插入的常量行：自动补齐唯一名称并创建新常量条目
                    std::string cname = st->const_name;
                    if (cname.empty()) {
                        cname = core::generate_unique_res_name(raw, edk::ids::ResourceKind::Constant, "常量");
                    }
                    uint32_t max_serial = raw.program.allocatedId;
                    for (const auto& existing_c : raw.resource.constants) {
                        const uint32_t low = existing_c.id & 0x00FFFFFFu;
                        if (low >= max_serial) max_serial = low + 1u;
                    }
                    if (max_serial == 0u) max_serial = 1u;
                    eobjparse::sections::ResourceConstant rc;
                    rc.id = edk::ids::SetLow24((1u << 28u) | edk::ids::kKindResource, max_serial);
                    raw.program.allocatedId = max_serial + 1u;
                    rc.kind = edk::ids::ResourceKind::Constant;
                    rc.type = 0u;
                    rc.hidden = false;
                    rc.name = cname;
                    rc.complete = true;
                    st->const_name = cname;
                    raw.resource.constants.push_back(std::move(rc));
                    raw.resource.present = true;
                    idx = static_cast<int64_t>(raw.resource.constants.size() - 1u);
                }
                if (idx >= 0) {
                    auto apply_to = [&](eobjparse::sections::ResourceConstant& c) {
                        const bool is_long =
                            st->was_long_text || core::constant_text_uses_length_placeholder(new_val);
                        if (is_long) c.type |= eobjparse::sections::kConstantLongTextFlag;
                        else c.type &= static_cast<uint16_t>(~eobjparse::sections::kConstantLongTextFlag);
                        c.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
                        c.decodedValue.text = new_val;
                        c.decodedValue.textHasNul = true;
                        c.decodedValue.textLengthZero = false;
                        c.rawBody.clear();
                        c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, raw.Charset());
                    };
                    if (raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp &&
                        !raw.resource.forms.empty()) {
                        eobjparse::Project staged;
                        staged.program.allocatedId = raw.program.allocatedId;
                        staged.resource.forms = raw.resource.forms;
                        staged.resource.constants = raw.resource.constants;
                        apply_to(staged.resource.constants[static_cast<size_t>(idx)]);
                        for (size_t fi = 0; fi < staged.resource.forms.size(); ++fi) {
                            const auto& f = staged.resource.forms[fi];
                            if (!eobjparse::universal::style(staged.resource, f) ||
                                !core::sync_universal_form(staged, fi, st->app->sdk_meta)) {
                                st->sync_stats("校验失败：" + f.name + " 的布局或样式无效，请检查 JSON / CSS");
                                return;
                            }
                        }
                        raw.program.allocatedId = staged.program.allocatedId;
                        raw.resource.forms = std::move(staged.resource.forms);
                        raw.resource.constants = std::move(staged.resource.constants);
                        raw.resource.rawConstantCollection.clear();
                        st->app->project_doc.dirty = true;
                        reload_open_constants_tab(*st->app);
                        universal::sync(*st->app);
                    } else {
                        apply_to(raw.resource.constants[static_cast<size_t>(idx)]);
                        raw.resource.rawConstantCollection.clear();
                        st->app->project_doc.dirty = true;
                        populate_program_tree(*st->app);
                        reload_open_constants_tab(*st->app);
                    }
                    show_ide_toast(*st->app, "已写回常量 #" + st->const_name + "（" + std::to_string(new_val.size()) + " 字节）");
                } else {
                    show_ide_toast(*st->app, "请先保存该常量名称后再使用增强写回", 2);
                }
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show);
}


//  9b) 长文本常量：导入/显示长文本对话框（双击常量值列触发，写回原常量并保留长文本标记）

std::unique_ptr<DialogSession> open_long_text_constant_dialog(
    IdeApp& app, alg_widget ce, int32_t row, bool show) {
    if (!ce || row < 0) return nullptr;
    if (app.has_loaded_project && !app.debug_readonly && !app.safe_view_only) {
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.key == "code:constants" &&
                d.editor == ce && d.dirty) {
                (void)sync_all_code_editors_to_doc(app);
                break;
            }
        }
    }
    const char* cname_raw = algui_code_editor_cell_text(ce, row, 0);
    const std::string const_name = cname_raw ? std::string(core::trim_ascii_sv(cname_raw)) : std::string{};
    std::string init_val;
    bool found_const = false;
    using CVK = eobjparse::sections::ConstantValue::Kind;
    if (!const_name.empty()) {
        for (const auto& c : app.project_doc.raw.resource.constants) {
            if (!c.hidden && c.kind == edk::ids::ResourceKind::Constant && c.name == const_name) {
                found_const = true;
                if (c.decodedValue.kind == CVK::Text) {
                    init_val = ec::core::strip_nul(c.decodedValue.text);
                }
                break;
            }
        }
    }
    if (!found_const) {
        const char* cval_raw = algui_code_editor_cell_text(ce, row, 1);
        std::string_view sv = cval_raw ? core::trim_ascii_sv(cval_raw) : std::string_view{};
        if (!core::is_constant_length_placeholder(sv) && sv.size() >= 2 &&
            sv.front() == '"' && sv.back() == '"') {
            init_val = std::string(sv.substr(1, sv.size() - 2));
        }
    }
    return open_long_text_dialog(
        app, show, nullptr, init_val,
        [&app, const_name](const std::string& new_val) {
            if (app.debug_readonly || app.safe_view_only) return;
            const std::string cname = const_name;
            auto find_idx = [&](const eobjparse::Project& proj) -> int64_t {
                if (cname.empty()) return -1;
                for (size_t i = 0; i < proj.resource.constants.size(); ++i) {
                    const auto& c = proj.resource.constants[i];
                    if (!c.hidden && c.kind == edk::ids::ResourceKind::Constant && c.name == cname) {
                        return static_cast<int64_t>(i);
                    }
                }
                return -1;
            };
            auto& raw = app.project_doc.raw;
            int64_t idx = find_idx(raw);
            if (idx < 0 && !cname.empty()) {
                (void)sync_all_code_editors_to_doc(app);
                idx = find_idx(raw);
            }
            if (idx < 0) {
                show_ide_toast(app, "未找到常量 #" + cname, 2);
                return;
            }
            auto apply_to = [&](eobjparse::sections::ResourceConstant& c) {
                c.type |= eobjparse::sections::kConstantLongTextFlag;
                c.decodedValue.kind = CVK::Text;
                c.decodedValue.text = new_val;
                c.decodedValue.textHasNul = true;
                c.decodedValue.textLengthZero = false;
                c.rawBody.clear();
                c.rawValue = eobjparse::sections::EncodeConstantValue(c.decodedValue, raw.Charset());
                c.complete = true;
            };
            if (raw.systemInfo.target == eobjparse::sections::CompileTarget::UniversalApp &&
                !raw.resource.forms.empty()) {
                eobjparse::Project staged;
                staged.program.allocatedId = raw.program.allocatedId;
                staged.resource.forms = raw.resource.forms;
                staged.resource.constants = raw.resource.constants;
                apply_to(staged.resource.constants[static_cast<size_t>(idx)]);
                for (size_t fi = 0; fi < staged.resource.forms.size(); ++fi) {
                    const auto& f = staged.resource.forms[fi];
                    if (!eobjparse::universal::style(staged.resource, f) ||
                        !core::sync_universal_form(staged, fi, app.sdk_meta)) {
                        show_ide_toast(app, "校验失败：" + f.name + " 的布局或样式无效", 2);
                        log_out(app, ALG_CONSOLE_WARN,
                                "长文本常量 #" + cname + " 写回被拒绝：窗体 " + f.name + " 布局或样式无效");
                        return;
                    }
                }
                raw.program.allocatedId = staged.program.allocatedId;
                raw.resource.forms = std::move(staged.resource.forms);
                raw.resource.constants = std::move(staged.resource.constants);
                raw.resource.rawConstantCollection.clear();
                app.project_doc.dirty = true;
                reload_open_constants_tab(app);
                universal::sync(app);
            } else {
                apply_to(raw.resource.constants[static_cast<size_t>(idx)]);
                raw.resource.rawConstantCollection.clear();
                app.project_doc.dirty = true;
                populate_program_tree(app);
                reload_open_constants_tab(app);
            }
            show_ide_toast(app, "已写回长文本常量 #" + cname + "（" + std::to_string(new_val.size()) + " 字节）");
        },
        "请输入长文本常量");
}

//  10) 鼠标手势指令（代码/工作区右键拖拽 >=36px，不干扰常规右键菜单）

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
