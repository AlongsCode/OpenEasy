#include "ide_context_menu_internal.hpp"
#include "dialogs_config.h"
#include "dialogs_debug.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

bool open_code_tab_by_title_and_line(IdeApp& app, std::string_view title, int32_t one_based_line,
                                     bool push_nav, bool focus_editor) {
    if (title.empty()) return false;
    const core::IdeNavLocation origin = capture_current_nav_location(app);

    int32_t matched_tab = -1;
    std::string open_key;
    int32_t open_asm = -1;

    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind == DocTabInfo::Kind::Code && app.doc_list[i].title == title) {
            matched_tab = static_cast<int32_t>(i);
            break;
        }
    }
    if (matched_tab < 0) {
        if (title == "全局变量表") open_key = "code:globals";
        else if (title == "常量表") open_key = "code:constants";
        else if (title == "自定义数据类型") open_key = "code:datatypes";
        else if (title == "动态库命令表" || title == "DLL 命令表" || title == "DLL命令表") open_key = "code:dll";
        else if (app.has_loaded_project) {
            const auto& asms = app.project_doc.raw.program.assemblies;
            for (size_t i = 0; i < asms.size(); ++i) {
                const std::string aname = asms[i].name.empty()
                    ? ("程序集" + std::to_string(i + 1)) : asms[i].name;
                if (aname == title) {
                    open_key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
                    open_asm = static_cast<int32_t>(i);
                    break;
                }
            }
        }
        if (open_key.empty() && title.rfind("窗口程序集", 0) == 0 && app.doc_list.size() > 1u &&
            app.doc_list[1].kind == DocTabInfo::Kind::Code) {
            matched_tab = 1;
        }
    }

    if (matched_tab < 0 && open_key.empty()) return false;
    if (push_nav) app.nav_history.push_before_jump(origin);

    if (matched_tab >= 0) {
        select_doc_tab(app, matched_tab);
    } else {
        open_doc_by_key(app, open_key, open_asm);
    }

    if (alg_widget ce = app.active_code_editor()) {
        algui_code_editor_fold_all(ce, 0);
        const int32_t rc = algui_code_editor_row_count(ce);
        if (one_based_line > 0 && rc > 0) {
            const int32_t target_r = std::clamp<int32_t>(one_based_line - 1, 0, rc - 1);
            algui_code_editor_scroll_to_row(ce, target_r);
            algui_code_editor_focus_cell(ce, target_r, 0, 0);
        }
        if (focus_editor) alg_widget_set_focus(ce);
        sync_statusbar_context_only(app);
        return true;
    }
    return false;
}


bool jump_to_error_diag(IdeApp& app, size_t visible_row, bool focus_editor) {
    if (visible_row >= app.visible_diag_indices.size()) return false;
    const size_t di = app.visible_diag_indices[visible_row];
    if (di >= app.build_diagnostics.size()) return false;
    const core::BuildDiagnostic diag = app.build_diagnostics[di];

    if (app.err_list) {
        const bool prev_sup = app.suppress_err_select_jump;
        app.suppress_err_select_jump = true;
        algui_list_view_set_selected(app.err_list, static_cast<int32_t>(visible_row));
        algui_list_view_scroll_to_row(app.err_list, static_cast<int32_t>(visible_row));
        app.suppress_err_select_jump = prev_sup;
    }

    const core::IdeNavLocation origin = capture_current_nav_location(app);
    bool jumped = false;

    auto finish_jump_on_active_tab = [&]() -> bool {
        const int32_t sel_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
        if (sel_tab < 0 || static_cast<size_t>(sel_tab) >= app.doc_list.size()) return false;
        const auto& tab = app.doc_list[static_cast<size_t>(sel_tab)];
        if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return false;
        const alg_widget ce = tab.editor;
        algui_code_editor_fold_all(ce, 0);
        int32_t target_r = resolve_diagnostic_editor_row(app, tab, diag);
        const int32_t rc = algui_code_editor_row_count(ce);
        if (target_r < 0 && diag.line > 0 && rc > 0) {
            target_r = std::clamp<int32_t>(diag.line - 1, 0, rc - 1);
        }
        if (target_r >= 0 && target_r < rc) {
            algui_code_editor_scroll_to_row(ce, target_r);
            algui_code_editor_focus_cell(ce, target_r, 0, 0);
        }
        if (focus_editor) alg_widget_set_focus(ce);
        sync_statusbar_context_only(app);
        return true;
    };

    // 1) easycl 结构化定位（全局变量 / 数据类型成员 / DLL 参数 / 程序集变量 / 子程序 / 参数 / 局部变量 / 语句）
    using TK = core::BuildDiagTargetKind;
    if (app.has_loaded_project) {
        const auto& prog = app.project_doc.raw.program;
        if (diag.target_kind == TK::GlobalVariable) {
            app.nav_history.push_before_jump(origin);
            open_doc_by_key(app, "code:globals");
            jumped = finish_jump_on_active_tab();
        } else if (diag.target_kind == TK::DataType || diag.target_kind == TK::DataTypeMember) {
            app.nav_history.push_before_jump(origin);
            open_doc_by_key(app, "code:datatypes");
            jumped = finish_jump_on_active_tab();
        } else if (diag.target_kind == TK::DllParameter) {
            app.nav_history.push_before_jump(origin);
            open_doc_by_key(app, "code:dll");
            jumped = finish_jump_on_active_tab();
        } else if (diag.target_kind == TK::AssemblyVariable && diag.owner_id != 0) {
            for (size_t i = 0; i < prog.assemblies.size(); ++i) {
                if (prog.assemblies[i].id == diag.owner_id) {
                    app.nav_history.push_before_jump(origin);
                    const std::string key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
                    open_doc_by_key(app, key, static_cast<int32_t>(i));
                    jumped = finish_jump_on_active_tab();
                    break;
                }
            }
        } else if (diag.handler_id != 0) {
            if (const auto* h = prog.FindHandler(diag.handler_id)) {
                for (size_t i = 0; i < prog.assemblies.size(); ++i) {
                    if (prog.assemblies[i].id == h->assembly) {
                        app.nav_history.push_before_jump(origin);
                        const std::string key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
                        open_doc_by_key(app, key, static_cast<int32_t>(i));
                        jumped = finish_jump_on_active_tab();
                        break;
                    }
                }
            }
        }
    }

    // 2) 代码页实时语法诊断按 file（标签名）+ 1 基行号精准跳转
    if (!jumped && !diag.file.empty()) {
        jumped = open_code_tab_by_title_and_line(app, diag.file, diag.line,
                                                 /*push_nav=*/true, focus_editor);
    }

    // 3) 默认回退定位到主代码页对应行
    if (!jumped && app.doc_list.size() > 1u) {
        app.nav_history.push_before_jump(origin);
        select_doc_tab(app, 1);
        jumped = finish_jump_on_active_tab();
    }

    if (jumped) {
        // 仅错误列表跳转到的这一行显示错误/警告背景高亮，其余行只保留波浪线
        alg_widget active_ce = app.active_code_editor();
        int32_t focus_r = -1;
        if (active_ce) {
            for (const auto& tab : app.doc_list) {
                if (tab.kind != DocTabInfo::Kind::Code || tab.editor != active_ce) continue;
                focus_r = resolve_diagnostic_editor_row(app, tab, diag);
                const int32_t rc = algui_code_editor_row_count(active_ce);
                if (focus_r < 0 && diag.line > 0 && rc > 0) {
                    focus_r = std::clamp<int32_t>(diag.line - 1, 0, rc - 1);
                }
                if (focus_r >= rc) focus_r = rc > 0 ? rc - 1 : -1;
                break;
            }
        }
        for (const auto& tab : app.doc_list) {
            if (tab.kind == DocTabInfo::Kind::Code && tab.editor) {
                algui_code_editor_set_diag_focus(tab.editor, tab.editor == active_ce ? focus_r : -1);
            }
        }
        const std::string tag = diag.code.empty() ? "诊断" : diag.code;
        sync_status_and_title(app, ("已定位 [" + tag + "]: " + diag.message).c_str());
    }
    return jumped;
}


bool jump_adjacent_error_cmd(IdeApp& app, int32_t delta) {
    if (app.visible_diag_indices.empty()) {
        sync_status_and_title(app, app.build_diagnostics.empty()
            ? "错误列表为空"
            : "当前筛选条件下无可见诊断（可检查错误列表范围或筛选按钮）");
        return false;
    }
    const int32_t n = static_cast<int32_t>(app.visible_diag_indices.size());
    const int32_t sel = app.err_list ? algui_list_view_selected(app.err_list) : -1;
    int32_t next = 0;
    if (sel < 0 || sel >= n) {
        next = (delta >= 0) ? 0 : (n - 1);
    } else {
        next = (sel + (delta >= 0 ? 1 : -1) + n) % n;
    }
    return jump_to_error_diag(app, static_cast<size_t>(next));
}


std::string format_error_diag_line(const core::BuildDiagnostic& d) {
    const char* kstr = (d.kind == 0) ? "错误" : (d.kind == 1 ? "警告" : "消息");
    std::string out = std::string("[") + kstr + "] ";
    if (!d.code.empty()) out += d.code + ": ";
    out += d.message;
    if (!d.file.empty()) {
        out += " (" + d.file;
        if (d.line > 0) out += ":" + std::to_string(d.line);
        out += ")";
    }
    return out;
}


bool copy_selected_error_diag_cmd(IdeApp& app, bool copy_all) {
    if (!app.window || app.visible_diag_indices.empty()) {
        sync_status_and_title(app, "错误列表没有可复制的条目");
        return false;
    }
    std::string out;
    if (copy_all) {
        for (size_t idx : app.visible_diag_indices) {
            if (idx >= app.build_diagnostics.size()) continue;
            if (!out.empty()) out.push_back('\n');
            out += format_error_diag_line(app.build_diagnostics[idx]);
        }
    } else {
        int32_t sel = app.err_list ? algui_list_view_selected(app.err_list) : -1;
        if (sel < 0 || static_cast<size_t>(sel) >= app.visible_diag_indices.size()) sel = 0;
        const size_t di = app.visible_diag_indices[static_cast<size_t>(sel)];
        if (di < app.build_diagnostics.size()) {
            out = format_error_diag_line(app.build_diagnostics[di]);
        }
    }
    if (out.empty()) return false;
    alg_clipboard_set_text(app.window, out.c_str());
    sync_status_and_title(app, copy_all ? "已复制全部可见诊断到剪贴板" : "已复制选中诊断到剪贴板");
    return true;
}


namespace {

std::string error_diag_source_line(IdeApp& app, const core::BuildDiagnostic& d) {
    if (d.line <= 0) return {};
    // 1) 已打开的代码页：直接取编辑器单元格（与跳转/实时校验一致）
    for (const auto& tab : app.doc_list) {
        if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
        if (tab.title != d.file && tab.key != d.file) continue;
        const int32_t rc = algui_code_editor_row_count(tab.editor);
        int32_t row = resolve_diagnostic_editor_row(app, tab, d);
        if (row < 0) row = d.line - 1;
        if (row < 0 || row >= rc) continue;
        if (const char* cell = algui_code_editor_cell_text(tab.editor, row, 0); cell && cell[0] != '\0') {
            return cell;
        }
    }
    // 2) 未打开的源码文件：按工程目录解析相对路径后读对应行
    if (app.project_doc.path_utf8.empty() || d.file.empty()) return {};
    const auto proj_dir = core::utf8_to_fs_path(app.project_doc.path_utf8).parent_path();
    std::vector<std::filesystem::path> cands;
    const auto direct = core::utf8_to_fs_path(d.file);
    if (direct.is_absolute()) cands.push_back(direct);
    cands.push_back(proj_dir / direct);
    cands.push_back(proj_dir / direct.filename());
    for (const auto& path : cands) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) continue;
        std::ifstream in(path, std::ios::binary);
        if (!in) continue;
        std::string line;
        for (int32_t ln = 1; ln <= d.line && std::getline(in, line); ++ln) {
            if (ln == d.line) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                return line;
            }
        }
    }
    return {};
}

} // namespace

bool copy_error_code_line_cmd(IdeApp& app, bool copy_all) {
    if (!app.window || app.visible_diag_indices.empty()) {
        sync_status_and_title(app, "错误列表没有可复制的条目");
        return false;
    }
    std::string out;
    auto append_one = [&](size_t idx) {
        if (idx >= app.build_diagnostics.size()) return;
        const std::string line = error_diag_source_line(app, app.build_diagnostics[idx]);
        if (line.empty()) return;
        if (!out.empty()) out.push_back('\n');
        out += line;
    };
    if (copy_all) {
        for (size_t idx : app.visible_diag_indices) append_one(idx);
    } else {
        int32_t sel = app.err_list ? algui_list_view_selected(app.err_list) : -1;
        if (sel < 0 || static_cast<size_t>(sel) >= app.visible_diag_indices.size()) sel = 0;
        append_one(app.visible_diag_indices[static_cast<size_t>(sel)]);
    }
    if (out.empty()) {
        sync_status_and_title(app, "未找到对应的错误代码行");
        return false;
    }
    alg_clipboard_set_text(app.window, out.c_str());
    sync_status_and_title(app, "已复制错误代码行到剪贴板");
    return true;
}


void clear_error_list_cmd(IdeApp& app) {
    app.build_diagnostics.clear();
    rebuild_error_list(app);
    sync_status_and_title(app, "已清空错误列表");
}


int32_t show_error_list_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;
    const int32_t sel = app.err_list ? algui_list_view_selected(app.err_list) : -1;
    const bool has_rows = !app.visible_diag_indices.empty();
    const bool has_sel = (sel >= 0 && static_cast<size_t>(sel) < app.visible_diag_indices.size());

    ctx_menu_add(app, -1, "转到该错误位置", "Enter", has_sel ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, sel]() { (void)jump_to_error_diag(app, static_cast<size_t>(sel)); });
    ctx_menu_add(app, -1, "下一条错误", "Alt+F8", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)jump_adjacent_error_cmd(app, 1); });
    ctx_menu_add(app, -1, "上一条错误", "Alt+Shift+F8", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)jump_adjacent_error_cmd(app, -1); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "复制错误代码行", "", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_error_code_line_cmd(app, false); });
    ctx_menu_add(app, -1, "复制错误信息", "Ctrl+C", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_error_diag_cmd(app, false); });
    ctx_menu_add(app, -1, "复制全部可见诊断", "", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_error_diag_cmd(app, true); });
    algui_menu_add_separator(m, -1);
    const int32_t sc_id = ctx_menu_add(app, -1, "仅显示当前文档", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        app.err_scope_mode = (app.err_scope_mode == 1) ? 0 : 1;
        if (app.err_scope_cb) algui_combo_box_set_selected(app.err_scope_cb, app.err_scope_mode);
        rebuild_error_list(app);
    });
    if (sc_id >= 0) algui_menu_set_item_check(m, sc_id, app.err_scope_mode == 1 ? 1 : 0);
    ctx_menu_add(app, -1, "清空全部", "", app.build_diagnostics.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { clear_error_list_cmd(app); });
    return algui_menu_popup(m, wx, wy);
}


void update_search_results_summary(IdeApp& app) {
    if (!app.sym_summary_lbl) return;
    if (app.global_search_hits.empty()) {
        alg_widget_set_text(app.sym_summary_lbl, "查找结果: 0 处");
    } else {
        const std::string msg = app.last_find_query.empty()
            ? ("查找结果: 共 " + std::to_string(app.global_search_hits.size()) + " 处")
            : ("查找 “" + app.last_find_query + "”: 共 " + std::to_string(app.global_search_hits.size()) + " 处");
        alg_widget_set_text(app.sym_summary_lbl, msg.c_str());
    }
}


bool jump_adjacent_search_hit_cmd(IdeApp& app, int32_t delta) {
    if (app.global_search_hits.empty()) {
        sync_status_and_title(app, "当前没有整体搜寻结果");
        return false;
    }
    const int32_t n = static_cast<int32_t>(app.global_search_hits.size());
    const int32_t sel = app.sym_list ? algui_list_view_selected(app.sym_list) : -1;
    int32_t next = 0;
    if (sel < 0 || sel >= n) {
        next = (delta >= 0) ? 0 : (n - 1);
    } else {
        next = (sel + (delta >= 0 ? 1 : -1) + n) % n;
    }
    if (app.sym_list) {
        algui_list_view_set_selected(app.sym_list, next);
        algui_list_view_scroll_to_row(app.sym_list, next);
    }
    jump_to_search_hit(app, static_cast<size_t>(next));
    return true;
}


bool copy_selected_search_hit_cmd(IdeApp& app, bool copy_all) {
    if (!app.window || app.global_search_hits.empty()) {
        sync_status_and_title(app, "查找符号结果为空");
        return false;
    }
    auto fmt_hit = [](const SearchHit& h) {
        return "[" + h.kind + "] " + h.location + ": " + h.line_text;
    };
    std::string out;
    if (copy_all) {
        for (const auto& h : app.global_search_hits) {
            if (!out.empty()) out.push_back('\n');
            out += fmt_hit(h);
        }
    } else {
        int32_t sel = app.sym_list ? algui_list_view_selected(app.sym_list) : -1;
        if (sel < 0 || static_cast<size_t>(sel) >= app.global_search_hits.size()) sel = 0;
        out = fmt_hit(app.global_search_hits[static_cast<size_t>(sel)]);
    }
    if (out.empty()) return false;
    alg_clipboard_set_text(app.window, out.c_str());
    sync_status_and_title(app, copy_all ? "已复制全部查找结果到剪贴板" : "已复制选中查找结果到剪贴板");
    return true;
}


void clear_search_results_cmd(IdeApp& app) {
    app.global_search_hits.clear();
    if (app.sym_list) algui::ListView(app.sym_list).clear_rows();
    update_search_results_summary(app);
    sync_status_and_title(app, "已清空查找符号结果");
}


int32_t show_search_results_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;
    const int32_t sel = app.sym_list ? algui_list_view_selected(app.sym_list) : -1;
    const bool has_hits = !app.global_search_hits.empty();
    const bool has_sel = (sel >= 0 && static_cast<size_t>(sel) < app.global_search_hits.size());

    ctx_menu_add(app, -1, "转到匹配位置", "Enter", has_sel ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, sel]() { jump_to_search_hit(app, static_cast<size_t>(sel)); });
    ctx_menu_add(app, -1, "上一条结果", "", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)jump_adjacent_search_hit_cmd(app, -1); });
    ctx_menu_add(app, -1, "下一条结果", "", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)jump_adjacent_search_hit_cmd(app, 1); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "复制当前结果", "Ctrl+C", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_search_hit_cmd(app, false); });
    ctx_menu_add(app, -1, "复制全部结果", "", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_search_hit_cmd(app, true); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "重新整体搜寻...", "Ctrl+Alt+F", 0,
        [&app]() { open_global_search_dialog(app, true); });
    ctx_menu_add(app, -1, "清空查找结果", "", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { clear_search_results_cmd(app); });
    return algui_menu_popup(m, wx, wy);
}


std::string read_console_line_utf8(alg_widget console, int32_t idx) {
    if (!console || idx < 0) return {};
    const int32_t need = algui_console_line_text(console, idx, nullptr, 0);
    if (need <= 0) return {};
    std::string buf(static_cast<size_t>(need) + 2u, '\0');
    if (algui_console_line_text(console, idx, buf.data(), static_cast<int32_t>(buf.size())) < 0) return {};
    buf.resize(std::strlen(buf.c_str()));
    return buf;
}


bool parse_output_line_location(std::string_view line, std::string& out_title, int32_t& out_line) {
    out_title.clear();
    out_line = 0;
    auto parse_pos_int = [](std::string_view s) -> int32_t {
        if (s.empty()) return 0;
        int32_t val = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return 0;
            if (val > 10000000) return 0;
            val = val * 10 + (c - '0');
        }
        return val;
    };

    // 模式 1：(<标题>:<行号>)，例如 "代码编译错误 (窗口程序集_启动窗口:12): ..."
    size_t pos = 0;
    while (pos < line.size()) {
        const size_t lp = line.find('(', pos);
        if (lp == std::string_view::npos) break;
        const size_t rp = line.find(')', lp + 1);
        if (rp == std::string_view::npos) break;
        const std::string_view inner = line.substr(lp + 1, rp - lp - 1);
        if (const size_t colon = inner.rfind(':'); colon != std::string_view::npos && colon > 0) {
            const int32_t ln = parse_pos_int(inner.substr(colon + 1));
            if (ln > 0) {
                std::string_view t = inner.substr(0, colon);
                while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.remove_prefix(1);
                while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.remove_suffix(1);
                if (!t.empty()) {
                    out_title = std::string(t);
                    out_line = ln;
                    return true;
                }
            }
        }
        // 模式 2：<标题>(<行号>) 或 <标题>(第 <行号> 行)，例如搜寻输出 "[程序集] 窗口程序集_启动窗口(12): ..."
        int32_t ln = parse_pos_int(inner);
        if (ln <= 0 && inner.rfind("第 ", 0) == 0 && inner.size() > 6 &&
            inner.substr(inner.size() - 4) == " 行") {
            ln = parse_pos_int(inner.substr(4, inner.size() - 8));
        }
        if (ln > 0 && lp > 0) {
            size_t t_end = lp;
            size_t t_beg = t_end;
            while (t_beg > 0) {
                const char c = line[t_beg - 1];
                if (c == ' ' || c == '\t' || c == ']' || c == ':' || c == '(') break;
                --t_beg;
            }
            if (t_end > t_beg) {
                out_title = std::string(line.substr(t_beg, t_end - t_beg));
                out_line = ln;
                return true;
            }
        }
        pos = rp + 1;
    }
    return false;
}


bool copy_output_console_cmd(IdeApp& app, bool all_lines) {
    if (!app.out_console || !app.window) return false;
    if (!all_lines) {
        if (algui_console_copy(app.out_console) > 0) {
            sync_status_and_title(app, "已复制选中的输出行到剪贴板");
            return true;
        }
        const int32_t sel = algui_console_selected(app.out_console);
        if (sel >= 0) {
            const std::string txt = read_console_line_utf8(app.out_console, sel);
            if (!txt.empty()) {
                alg_clipboard_set_text(app.window, txt.c_str());
                sync_status_and_title(app, "已复制选中输出行到剪贴板");
                return true;
            }
        }
    }
    const int32_t need = algui_console_text(app.out_console, nullptr, 0);
    if (need <= 0) {
        sync_status_and_title(app, "输出控制台为空");
        return false;
    }
    std::string buf(static_cast<size_t>(need) + 2u, '\0');
    if (algui_console_text(app.out_console, buf.data(), static_cast<int32_t>(buf.size())) < 0) return false;
    buf.resize(std::strlen(buf.c_str()));
    if (buf.empty()) return false;
    alg_clipboard_set_text(app.window, buf.c_str());
    sync_status_and_title(app, "已复制全部输出内容到剪贴板");
    return true;
}


bool jump_to_output_line_cmd(IdeApp& app, int32_t line_idx) {
    if (!app.out_console || line_idx < 0) return false;
    const std::string line = read_console_line_utf8(app.out_console, line_idx);
    if (line.empty()) return false;
    std::string title;
    int32_t line_no = 0;
    if (!parse_output_line_location(line, title, line_no)) return false;
    if (open_code_tab_by_title_and_line(app, title, line_no, /*push_nav=*/true)) {
        sync_status_and_title(app, ("已从输出定位: " + title + " 第 " + std::to_string(line_no) + " 行").c_str());
        return true;
    }
    return false;
}


int32_t show_output_console_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;
    const int32_t cnt = app.out_console ? algui_console_line_count(app.out_console) : 0;
    const int32_t sel = app.out_console ? algui_console_selected(app.out_console) : -1;
    std::string parsed_t;
    int32_t parsed_ln = 0;
    const bool can_jump = (sel >= 0 && parse_output_line_location(read_console_line_utf8(app.out_console, sel),
                                                                  parsed_t, parsed_ln));

    ctx_menu_add(app, -1, "定位到该行源码位置", "Enter", can_jump ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, sel]() { (void)jump_to_output_line_cmd(app, sel); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "复制选中行", "Ctrl+C", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_output_console_cmd(app, false); });
    ctx_menu_add(app, -1, "复制全部输出", "", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_output_console_cmd(app, true); });
    ctx_menu_add(app, -1, "全选", "Ctrl+A", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.out_console) algui_console_select_all(app.out_console);
    });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "滚动到底部", "", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.out_console) algui_console_scroll_to_bottom(app.out_console);
    });
    ctx_menu_add(app, -1, "清空输出", "", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.out_console) algui::Console(app.out_console).clear();
        sync_status_and_title(app, "已清空输出控制台");
    });
    return algui_menu_popup(m, wx, wy);
}


int32_t show_hint_panel_context_menu(IdeApp& app, float wx, float wy) {
    if (!app.hint_memo && !app.hint_table_view) return 0;
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;
    const bool table_mode = hint_table_mode_active(app);
    int32_t s0 = 0, s1 = 0;
    bool has_sel = false;
    if (app.hint_memo && !table_mode) {
        algui_edit_box_selection(app.hint_memo, &s0, &s1);
        has_sel = (s0 != s1);
    }
    std::string all_txt = app.hint_raw_text;
    if (all_txt.empty() && app.hint_memo) {
        const char* t = alg_widget_get_text(app.hint_memo);
        if (t) all_txt = t;
    }
    const bool has_txt = !all_txt.empty();

    // 文本显示 / 表格显示切换（单选打勾）
    const int32_t text_id = ctx_menu_add(app, -1, "文本显示", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        apply_hint_view_mode(app, false, /*persist=*/true);
    });
    const int32_t table_id = ctx_menu_add(app, -1, "表格显示", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        apply_hint_view_mode(app, true, /*persist=*/true);
    });
    if (text_id >= 0) algui_menu_set_item_check(m, text_id, table_mode ? 0 : 1);
    if (table_id >= 0) algui_menu_set_item_check(m, table_id, table_mode ? 1 : 0);
    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "复制选中文本", "Ctrl+C", has_sel ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.hint_memo) (void)algui_edit_box_copy(app.hint_memo);
    });
    ctx_menu_add(app, -1, "复制全部提示", "", has_txt ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (!app.window) return;
        std::string t = app.hint_raw_text;
        if (t.empty() && app.hint_memo) {
            const char* raw = alg_widget_get_text(app.hint_memo);
            if (raw) t = raw;
        }
        if (!t.empty()) {
            alg_clipboard_set_text(app.window, t.c_str());
            sync_status_and_title(app, "已复制全部提示说明到剪贴板");
        }
    });
    ctx_menu_add(app, -1, "全选", "Ctrl+A", (has_txt && !table_mode) ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.hint_memo) (void)algui_edit_box_select_all(app.hint_memo);
    });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "在模块及支持库中查找...", "Ctrl+Shift+F", 0, [&app]() {
        open_lib_module_search_dialog(app, true);
    });
    return algui_menu_popup(m, wx, wy);
}

int32_t show_hint_memo_context_menu(IdeApp& app, float wx, float wy) {
    return show_hint_panel_context_menu(app, wx, wy);
}

} // namespace easycore_ide
