#include "ide_project_io_internal.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_table_commit.hpp"

namespace easycore_ide {

void insert_subprogram_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    if (!ensure_project_doc_ready(app) || app.safe_view_only) return;
    if (app.project_doc.raw.program.assemblies.empty()) {
        sync_status_and_title(app, "当前工程尚未创建程序集，请先双击窗口/组件或通过「插入」添加程序集");
        return;
    }

    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    int32_t target_tab_i = -1;
    if (sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(sel)].asm_index >= 0) {
        target_tab_i = sel;
    } else if (app.last_code_tab_index >= 0 &&
               static_cast<size_t>(app.last_code_tab_index) < app.doc_list.size() &&
               app.doc_list[static_cast<size_t>(app.last_code_tab_index)].asm_index >= 0) {
        target_tab_i = app.last_code_tab_index;
    } else {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].asm_index >= 0) {
                target_tab_i = static_cast<int32_t>(i);
                break;
            }
        }
    }

    size_t target_asm = 0;
    if (target_tab_i >= 0 && static_cast<size_t>(target_tab_i) < app.doc_list.size()) {
        target_asm = static_cast<size_t>(app.doc_list[static_cast<size_t>(target_tab_i)].asm_index);
    }
    if (target_asm >= app.project_doc.raw.program.assemblies.size()) return;

    // 按原版 CMainFrame::InsertSubroutine 语义，当前页有未写完错误语句也不阻塞新建子程序，直接插在当前子程序后。
    if (target_tab_i >= 0 && static_cast<size_t>(target_tab_i) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(target_tab_i)].editor) {
        const size_t target_tab = static_cast<size_t>(target_tab_i);
        alg_widget ed = app.doc_list[target_tab].editor;
        std::string src = export_code_editor_utf8(ed);

        std::unordered_set<std::string> used_names;
        for (const auto& h : app.project_doc.raw.program.handlers) {
            if (!h.name.empty()) used_names.insert(h.name);
        }
        const int32_t rc_before = algui_code_editor_row_count(ed);
        for (int32_t r = 0; r < rc_before; ++r) {
            if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
                const char* t = algui_code_editor_cell_text(ed, r, 0);
                if (t && t[0]) used_names.insert(t);
            }
        }
        std::string nm;
        for (int n = 1; n < 10000; ++n) {
            std::string cand = "子程序" + std::to_string(n);
            if (used_names.find(cand) == used_names.end() && src.find(cand) == std::string::npos) {
                nm = std::move(cand);
                break;
            }
        }
        if (nm.empty()) nm = "子程序_新";

        // 定位当前光标所在子程序序号，紧接其后插入（与原版 MFC 一致）；若光标在首个子程序之前或未定位则追加到页尾。
        int32_t cur_r = -1, cur_c = -1;
        algui_code_editor_active_cell(ed, &cur_r, &cur_c);
        int subs_at_or_before = 0;
        if (cur_r >= 0) {
            for (int32_t r = 0; r <= std::min(cur_r, rc_before - 1); ++r) {
                if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
                    ++subs_at_or_before;
                }
            }
        }

        std::vector<size_t> sub_line_offsets;
        {
            size_t pos = (src.size() >= 3 && src[0] == '\xef' && src[1] == '\xbb' && src[2] == '\xbf') ? 3 : 0;
            while (pos < src.size()) {
                const size_t nl = src.find('\n', pos);
                const size_t end = (nl == std::string::npos) ? src.size() : nl;
                size_t trim = pos;
                while (trim < end && (src[trim] == ' ' || src[trim] == '\t')) ++trim;
                const std::string_view sv(src.data() + trim, end - trim);
                if (sv.starts_with(".子程序")) {
                    const size_t kw_len = std::string_view(".子程序").size();
                    if (sv.size() == kw_len || sv[kw_len] == ' ' || sv[kw_len] == '\t' || sv[kw_len] == ',') {
                        sub_line_offsets.push_back(pos);
                    }
                }
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
        }

        const std::string eol = (src.find("\r\n") != std::string::npos) ? "\r\n" : "\n";
        std::string next_src = src;
        if (subs_at_or_before > 0 && static_cast<size_t>(subs_at_or_before) < sub_line_offsets.size()) {
            const size_t ins_at = sub_line_offsets[static_cast<size_t>(subs_at_or_before)];
            const std::string block = ".子程序 " + nm + eol + eol + eol;
            next_src.insert(ins_at, block);
        } else {
            if (!next_src.empty() && next_src.back() != '\n') next_src += eol;
            next_src += eol + ".子程序 " + nm + eol + eol;
        }

        int32_t err_ln = 0;
        if (!algui_code_editor_replace_source_undoable(ed, next_src.c_str(), &err_ln)) {
            log_out(app, ALG_CONSOLE_WARN, "插入新子程序失败（代码页结构行 " + std::to_string(err_ln) + "）");
            return;
        }
        mark_code_editor_unsaved(app, ed);
        select_doc_tab(app, static_cast<int32_t>(target_tab));

        const int32_t rc_after = algui_code_editor_row_count(ed);
        int32_t new_sub_row = -1;
        for (int32_t r = rc_after - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
                const char* t = algui_code_editor_cell_text(ed, r, 0);
                if (t && nm == t) {
                    new_sub_row = r;
                    break;
                }
            }
        }
        if (new_sub_row >= 0) {
            algui_code_editor_scroll_to_row(ed, new_sub_row);
            algui_code_editor_focus_cell(ed, new_sub_row, 0, 1);
        }

        // 当前页无语法错误时静默同步以刷新程序树，有错误则不弹窗拦截。
        if (app.project_doc.loaded && target_asm < app.project_doc.raw.program.assemblies.size()) {
            core::CodeCommitResult silent_res;
            if (core::commit_assembly_source(app.project_doc.raw, target_asm, next_src, app.sdk_meta, silent_res) &&
                silent_res.ok) {
                app.doc_list[target_tab].dirty = false;
                populate_program_tree(app);
            }
        }
        refresh_locate_toolbar(app);
        log_out(app, ALG_CONSOLE_INFO, "已插入新子程序: " + nm);
        sync_status_and_title(app, ("已插入新子程序: " + nm).c_str());
        return;
    }

    const uint32_t new_id = core::insert_new_subprogram(app.project_doc.raw, target_asm, "子程序");
    if (new_id == 0u) return;
    app.project_doc.dirty = true;
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    log_out(app, ALG_CONSOLE_INFO, "已插入新子程序");
    sync_status_and_title(app, "已插入新子程序");
}


void insert_assembly_cmd(IdeApp& app, bool is_class) {
    if (is_debug_readonly(app)) return;
    if (!ensure_project_doc_ready(app) || app.safe_view_only) return;
    if (!sync_all_code_editors_to_doc(app)) return;
    const size_t new_idx = core::insert_new_assembly(app.project_doc.raw, is_class);
    app.project_doc.dirty = true;
    populate_program_tree(app);
    const std::string key = (new_idx == 0) ? "code:main" : ("code:asm:" + std::to_string(new_idx));
    open_doc_by_key(app, key, static_cast<int32_t>(new_idx));
    refresh_locate_toolbar(app);
    const std::string kind_s = is_class ? "类模块" : "程序集";
    log_out(app, ALG_CONSOLE_INFO, "已插入新" + kind_s + ": " + app.project_doc.raw.program.assemblies[new_idx].name);
    sync_status_and_title(app, ("已插入新" + kind_s).c_str());
}

bool apply_rename_assembly(IdeApp& app, size_t asm_idx, const std::string& new_name_utf8,
                           std::string* out_err) {
    if (is_debug_readonly(app)) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法重命名程序集");
    }
    auto& raw = app.project_doc.raw;
    if (asm_idx >= raw.program.assemblies.size()) {
        return fail("程序集索引无效");
    }
    if (!sync_all_code_editors_to_doc(app)) {
        return fail("当前代码页存在未修复语法错误，请先修复后再重命名");
    }

    std::string err;
    if (!core::rename_assembly(raw, asm_idx, new_name_utf8, err)) {
        return fail(err);
    }
    const std::string applied_name = raw.program.assemblies[asm_idx].name;
    app.project_doc.dirty = true;

    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        auto& tab = app.doc_list[ti];
        if (tab.kind == DocTabInfo::Kind::Code && tab.asm_index == static_cast<int32_t>(asm_idx)) {
            tab.title = applied_name;
            tab.unsaved = true;
            sync_doc_tab_dirty_ui(app, ti);
            if (tab.editor) {
                const std::string src = ec::core::format_assembly_source(raw, asm_idx, &app.sdk_meta);
                int32_t err_ln = 0;
                algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
                update_condition_rows(app, tab.editor);
                tab.dirty = false;
            }
        }
    }

    populate_program_tree(app);
    refresh_locate_toolbar(app);
    log_out(app, ALG_CONSOLE_INFO, "已重命名程序集为: " + applied_name);
    sync_status_and_title(app, ("已重命名程序集: " + applied_name).c_str());
    return true;
}


bool apply_delete_assembly(IdeApp& app, size_t asm_idx, std::string* out_err) {
    if (is_debug_readonly(app)) return false;
    auto fail = [&](const std::string& msg) -> bool {
        if (out_err) *out_err = msg;
        return false;
    };
    if (!app.project_doc.loaded || app.safe_view_only) {
        return fail("当前工程处于只读/安全查看模式或未就绪，无法删除程序集");
    }
    auto& raw = app.project_doc.raw;
    if (asm_idx >= raw.program.assemblies.size()) {
        return fail("程序集索引无效");
    }
    if (!sync_all_code_editors_to_doc(app)) {
        return fail("当前代码页存在未修复语法错误，请先修复后再删除");
    }

    const std::string del_name = raw.program.assemblies[asm_idx].name;
    const uint32_t del_asm_id = raw.program.assemblies[asm_idx].id;
    std::vector<uint32_t> tab_asm_ids(app.doc_list.size(), 0u);
    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        const auto& tab = app.doc_list[ti];
        if (tab.kind == DocTabInfo::Kind::Code && tab.asm_index >= 0 &&
            static_cast<size_t>(tab.asm_index) < raw.program.assemblies.size()) {
            tab_asm_ids[ti] = raw.program.assemblies[static_cast<size_t>(tab.asm_index)].id;
        }
    }

    std::string err;
    if (!core::delete_assembly(raw, asm_idx, err)) {
        return fail(err);
    }
    remove_member_from_all_folders(raw, del_asm_id);
    app.project_doc.dirty = true;

    auto find_asm_idx_by_id = [&](uint32_t aid) -> int32_t {
        if (aid == 0u) return -1;
        for (size_t i = 0; i < raw.program.assemblies.size(); ++i) {
            if (raw.program.assemblies[i].id == aid) return static_cast<int32_t>(i);
        }
        return -1;
    };

    for (size_t ti = app.doc_list.size(); ti-- > 0;) {
        auto& tab = app.doc_list[ti];
        if (tab.editor == app.code_editor || tab.page == app.form_page) continue;
        if (tab.kind == DocTabInfo::Kind::Code && tab_asm_ids[ti] != 0u) {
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

    int32_t perm_code_tab = 1;
    for (size_t ti = 0; ti < app.doc_list.size(); ++ti) {
        auto& tab = app.doc_list[ti];
        if (tab.editor == app.code_editor) {
            perm_code_tab = static_cast<int32_t>(ti);
            if (!raw.program.assemblies.empty()) {
                const auto& a0 = raw.program.assemblies.front();
                const bool slot1_changed = (ti < tab_asm_ids.size() && tab_asm_ids[ti] != a0.id);
                tab.key = "code:main";
                tab.title = a0.name.empty() ? "程序集1" : a0.name;
                tab.asm_index = 0;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), tab.title.c_str());
                if (slot1_changed && tab.editor) {
                    const std::string src = ec::core::format_assembly_source(raw, 0, &app.sdk_meta);
                    int32_t err_ln = 0;
                    algui_code_editor_load_source(tab.editor, src.c_str(), &err_ln);
                    update_condition_rows(app, tab.editor);
                    tab.dirty = false;
                }
            } else {
                tab.key = "code:main";
                tab.title.clear();
                tab.asm_index = -1;
                tab.dirty = false;
                tab.unsaved = false;
                if (app.doc_tabs) algui_tab_set_page_title(app.doc_tabs, static_cast<int32_t>(ti), "");
                if (tab.editor) {
                    int32_t err_ln = 0;
                    algui_code_editor_load_source(tab.editor, "", &err_ln);
                }
                set_doc_tab_hidden(app, static_cast<int32_t>(ti), true);
            }
            break;
        }
    }

    sync_docs_empty_view(app);
    const int32_t cur_sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : perm_code_tab;
    int32_t safe_sel = (cur_sel >= 0 && static_cast<size_t>(cur_sel) < app.doc_list.size() &&
                        !is_doc_tab_hidden(app, cur_sel))
                           ? cur_sel
                           : -1;
    if (safe_sel < 0) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (!is_doc_tab_hidden(app, static_cast<int32_t>(i))) {
                safe_sel = static_cast<int32_t>(i);
                break;
            }
        }
    }
    if (safe_sel >= 0) select_doc_tab(app, safe_sel);
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    log_out(app, ALG_CONSOLE_INFO, "已删除程序集: " + del_name);
    sync_status_and_title(app, ("已删除程序集: " + del_name).c_str());
    return true;
}

void rename_assembly_cmd(IdeApp& app, size_t asm_idx) {
    if (is_debug_readonly(app)) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法重命名程序集");
        return;
    }
    const auto& asms = app.project_doc.raw.program.assemblies;
    if (asm_idx >= asms.size()) return;
    const auto& a = asms[asm_idx];
    if (a.IsWindow()) {
        const auto fi = core::form_index_for_assembly(app.project_doc.raw, a);
        if (fi != std::string::npos) {
            rename_form_cmd(app, fi);
            return;
        }
        open_ide_message_dialog(app, "提示", "窗口程序集不能单独重命名",
                                "请通过对应窗口节点的「重命名窗口...」来同步重命名窗口与窗口程序集。",
                                nullptr, ALG_MDLG_BUTTON_OK, nullptr);
        return;
    }
    const std::string kind_s = a.IsClass() ? "类模块" : "程序集";
    const std::string title = "重命名" + kind_s;
    const std::string prompt = "请输入新的" + kind_s + "名称：";
    open_ide_text_input_dialog(
        app, title.c_str(), prompt.c_str(), a.name,
        [&app, asm_idx, kind_s](const std::string& entered) {
            std::string err;
            if (!apply_rename_assembly(app, asm_idx, entered, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "重命名" + kind_s + "失败: " + err);
                open_ide_message_dialog(app, ("重命名" + kind_s + "失败").c_str(),
                                        ("无法重命名" + kind_s).c_str(), err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


void delete_assembly_cmd(IdeApp& app, size_t asm_idx) {
    if (is_debug_readonly(app)) return;
    if (!app.project_doc.loaded || app.safe_view_only) {
        log_out(app, ALG_CONSOLE_WARN, "当前工程未加载或处于只读模式，无法删除程序集");
        return;
    }
    const auto& asms = app.project_doc.raw.program.assemblies;
    if (asm_idx >= asms.size()) return;
    const auto& a = asms[asm_idx];
    if (a.IsWindow()) {
        const auto fi = core::form_index_for_assembly(app.project_doc.raw, a);
        if (fi != std::string::npos) {
            delete_form_cmd(app, fi);
            return;
        }
        open_ide_message_dialog(app, "提示", "窗口程序集不能单独删除",
                                "请通过对应窗口节点的「删除窗口」来删除窗口及其关联程序集。",
                                nullptr, ALG_MDLG_BUTTON_OK, nullptr);
        return;
    }
    const std::string kind_s = a.IsClass() ? "类模块" : "程序集";
    const std::string instr = "确定要删除" + kind_s + "「" + a.name + "」吗？";
    const std::string body = "删除该" + kind_s + "将同时移除其中的全部子程序与变量声明。";
    open_ide_message_dialog(
        app, ("确认删除" + kind_s).c_str(), instr.c_str(), body.c_str(), nullptr,
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [&app, asm_idx, kind_s](int32_t btn, bool) {
            if (btn != ALG_MDLG_BUTTON_YES) return;
            std::string err;
            if (!apply_delete_assembly(app, asm_idx, &err)) {
                log_out(app, ALG_CONSOLE_WARN, "删除" + kind_s + "失败: " + err);
                open_ide_message_dialog(app, ("删除" + kind_s + "失败").c_str(),
                                        ("无法删除" + kind_s).c_str(), err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            }
        },
        true);
}


void delete_binary_resource_cmd(IdeApp& app, uint32_t res_id, const std::string& label) {
    if (is_debug_readonly(app)) return;
    if (!app.project_doc.loaded || app.safe_view_only || res_id == 0u) return;
    const std::string instr = "确定要删除资源「" + label + "」吗？";
    open_ide_message_dialog(
        app, "确认删除资源", instr.c_str(), "删除后该图片或声音二进制数据将从当前工程资源表中移除。",
        nullptr, ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [&app, res_id, label](int32_t btn, bool) {
            if (btn != ALG_MDLG_BUTTON_YES) return;
            std::string err;
            if (!core::delete_binary_resource(app.project_doc.raw, res_id, err)) {
                log_out(app, ALG_CONSOLE_WARN, "删除资源失败: " + err);
                open_ide_message_dialog(app, "删除资源失败", "无法删除资源", err.c_str(),
                                        nullptr, ALG_MDLG_BUTTON_OK, nullptr);
                return;
            }
            remove_member_from_all_folders(app.project_doc.raw, res_id);
            app.project_doc.dirty = true;
            populate_program_tree(app);
            reload_open_resources_tab(app);
            log_out(app, ALG_CONSOLE_INFO, "已删除二进制资源: " + label);
            sync_status_and_title(app, ("已删除资源: " + label).c_str());
        },
        true);
}

} // namespace easycore_ide
