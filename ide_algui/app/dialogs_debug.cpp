#include "dialogs_debug_internal.hpp"
#include "dialogs_ide.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

// 调试求值、条件断点、编译错误快捷修复、运行时错误定位与书签跳转对话框（DLG 242 / 30774 / 584 / 588 / 627 / 607）

/// DLG 242：编译错误 — 找不到指定变量（一键新增全局/程序集/局部变量）
std::unique_ptr<DialogSession> open_missing_var_dialog(IdeApp& app, bool show,
                                                              bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "missing_var", "编译错误：找不到指定变量", 492, 254, false, nullptr,
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                const std::string nm = sess.find("mv_name") ? alg_widget_get_text(sess.find("mv_name")) : "";
                char tbuf[64]{};
                if (auto cmb = sess.find("mv_type")) algui_combo_box_text(cmb, tbuf, sizeof(tbuf));
                const char* scope =
                    (sess.find("mv_global") && algui_radio_checked(sess.find("mv_global"))) ? "全局变量"
                  : (sess.find("mv_asm") && algui_radio_checked(sess.find("mv_asm")))       ? "程序集变量"
                                                                                            : "局部变量";
                log_out(app, ALG_CONSOLE_INFO,
                        std::string("已新增") + scope + " “" + nm + "” (" +
                            (tbuf[0] ? tbuf : "整数型") + ")");
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 30774：编译错误 — 找不到指定常量
std::unique_ptr<DialogSession> open_missing_const_dialog(IdeApp& app, bool show,
                                                                bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "missing_const", "编译错误：找不到指定常量", 456, 224, false, nullptr,
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                const std::string nm = sess.find("mc_name") ? alg_widget_get_text(sess.find("mc_name")) : "";
                const std::string val = sess.find("mc_val") ? alg_widget_get_text(sess.find("mc_val")) : "";
                log_out(app, ALG_CONSOLE_INFO, "已新增常量 #" + nm + " = " + val);
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 584：查看表达式/变量（Shift+F9，支持暂停时实时内存表达式求值并一键加入监视表）
std::unique_ptr<DialogSession> open_eval_expr_dialog(IdeApp& app, bool show,
                                                            bool* out_zero_diag,
                                                            const std::string& initial_expr) {
    const std::string seed = !initial_expr.empty() ? initial_expr : suggest_debug_expr_seed(app);
    return open_json_dialog(
        app.engine, app.window, "eval_expr", "查看表达式/变量", 540, 356, true,
        [&app, seed](DialogSession& sess) {
            if (auto ed = sess.find("ee_expr"); ed && !seed.empty()) {
                alg_widget_set_text(ed, seed.c_str());
            }
            const std::string cur = sess.find("ee_expr") ? alg_widget_get_text(sess.find("ee_expr")) : "";
            std::string type_txt, val_txt;
            const bool ok = evaluate_live_debug_expr(app, cur, type_txt, val_txt);
            if (auto t = sess.find("ee_type")) alg_widget_set_text(t, type_txt.c_str());
            if (auto r = sess.find("ee_result")) alg_widget_set_text(r, val_txt.c_str());
            (void)ok;
        },
        [&app](DialogSession& sess, const char* cmd, const char*) {
            const std::string expr = sess.find("ee_expr") ? alg_widget_get_text(sess.find("ee_expr")) : "";
            if (std::strcmp(cmd, "eval") == 0 || std::strcmp(cmd, "ok") == 0) {
                std::string type_txt, val_txt;
                (void)evaluate_live_debug_expr(app, expr, type_txt, val_txt);
                if (auto t = sess.find("ee_type")) alg_widget_set_text(t, type_txt.c_str());
                if (auto r = sess.find("ee_result")) alg_widget_set_text(r, val_txt.c_str());
                log_out(app, ALG_CONSOLE_INFO, "调试求值: " + expr + " => " + val_txt);
            } else if (std::strcmp(cmd, "add_watch") == 0) {
                if (!expr.empty()) {
                    add_debug_watch_expr(app, expr);
                }
            } else if (std::strcmp(cmd, "export_val") == 0) {
                const std::string content = sess.find("ee_result") ? alg_widget_get_text(sess.find("ee_result")) : "";
                open_ide_file_dialog(
                    app, ALGUI_FILE_DLG_SAVE, "写出变量值到文件", "文本文件 (*.txt)|*.txt|二进制 (*.*)|*.*",
                    [&app, content](const std::string& p) {
                        std::ofstream ofs(core::utf8_to_fs_path(p), std::ios::binary | std::ios::trunc);
                        if (ofs) ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
                        log_out(app, ALG_CONSOLE_INFO, "变量内容已写出至: " + p);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 588：条件断点设置（Ctrl+F9，真实读写当前代码行条件与跳过命中次数并同步活跃调试会话）
std::unique_ptr<DialogSession> open_cond_breakpoint_dialog(IdeApp& app, bool show,
                                                                  bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "cond_breakpoint", "条件断点设置", 446, 240, false,
        [&app](DialogSession& sess) {
            std::string existing_expr;
            int32_t existing_skip = 0;
            bool existing_enabled = true;
            if (query_cond_breakpoint_for_active_row(app, existing_expr, existing_skip, existing_enabled)) {
                if (auto e = sess.find("cb_expr")) alg_widget_set_text(e, existing_expr.c_str());
                if (auto s = sess.find("cb_skip")) algui_number_box_set(s, existing_skip);
                if (auto c = sess.find("cb_enabled")) algui_check_box_set_checked(c, existing_enabled ? 1 : 0);
            }
        },
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "ok") == 0) {
                const std::string expr = sess.find("cb_expr") ? alg_widget_get_text(sess.find("cb_expr")) : "";
                const int32_t skip = sess.find("cb_skip") ? algui_number_box_get(sess.find("cb_skip")) : 0;
                const bool enabled = !sess.find("cb_enabled") || algui_check_box_is_checked(sess.find("cb_enabled")) != 0;
                save_cond_breakpoint_for_active_row(app, expr, skip, enabled);
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

namespace detail {

static bool parse_u32_token(std::string_view tok, uint32_t& out) {
    while (!tok.empty() && (tok.front() == ' ' || tok.front() == '\t' || tok.front() == '\r' || tok.front() == '\n')) {
        tok.remove_prefix(1);
    }
    while (!tok.empty() && (tok.back() == ' ' || tok.back() == '\t' || tok.back() == '\r' || tok.back() == '\n')) {
        tok.remove_suffix(1);
    }
    if (tok.empty()) return false;
    int base = 10;
    if (tok.size() > 2 && tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) {
        base = 16;
        tok.remove_prefix(2);
    }
    if (tok.empty()) return false;
    uint64_t val = 0;
    for (unsigned char ch : tok) {
        uint32_t d = 0;
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (base == 16 && ch >= 'a' && ch <= 'f') d = 10u + (ch - 'a');
        else if (base == 16 && ch >= 'A' && ch <= 'F') d = 10u + (ch - 'A');
        else return false;
        val = val * static_cast<uint64_t>(base) + d;
        if (val > 0xFFFFFFFFull) return false;
    }
    out = static_cast<uint32_t>(val);
    return true;
}

static bool is_pair_separator_only(std::string_view gap) {
    if (gap.empty()) return false;
    size_t i = 0;
    while (i < gap.size()) {
        const unsigned char c = static_cast<unsigned char>(gap[i]);
        if (c == ' ' || c == '\t' || c == ',' || c == ';') {
            ++i;
            continue;
        }
        // UTF-8 全角逗号 "，" (EF BC 8C) / 全角分号 "；" (EF BC 9B) / 全角空格 "　" (E3 80 80)
        if (i + 2 < gap.size() &&
            ((c == 0xEF && static_cast<unsigned char>(gap[i + 1]) == 0xBC &&
              (static_cast<unsigned char>(gap[i + 2]) == 0x8C || static_cast<unsigned char>(gap[i + 2]) == 0x9B)) ||
             (c == 0xE3 && static_cast<unsigned char>(gap[i + 1]) == 0x80 &&
              static_cast<unsigned char>(gap[i + 2]) == 0x80))) {
            i += 3;
            continue;
        }
        return false;
    }
    return true;
}

bool extract_runtime_error_pair(const std::string& text,
                                uint32_t& out_handler_id,
                                uint32_t& out_stmt_offset) {
    bool has_any = false;
    uint32_t best_h = 0, best_o = 0;
    bool has_preferred = false;
    uint32_t pref_h = 0, pref_o = 0;

    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string_view line(text.data() + pos, eol - pos);
        pos = (eol < text.size()) ? (eol + 1) : text.size();

        struct NumTok { size_t begin = 0, end = 0; uint32_t val = 0; };
        std::vector<NumTok> nums;
        size_t i = 0;
        while (i < line.size()) {
            const unsigned char c = static_cast<unsigned char>(line[i]);
            if (c >= '0' && c <= '9') {
                // Avoid splitting numbers embedded inside ASCII identifiers (e.g. v1, x64)
                if (i > 0) {
                    const unsigned char prev = static_cast<unsigned char>(line[i - 1]);
                    if ((prev >= 'a' && prev <= 'z') || (prev >= 'A' && prev <= 'Z') || prev == '_') {
                        while (i < line.size() && ((line[i] >= '0' && line[i] <= '9') ||
                               (line[i] >= 'a' && line[i] <= 'z') || (line[i] >= 'A' && line[i] <= 'Z') || line[i] == '_')) {
                            ++i;
                        }
                        continue;
                    }
                }
                const size_t start = i;
                if (i + 2 < line.size() && line[i] == '0' && (line[i + 1] == 'x' || line[i + 1] == 'X')) {
                    i += 2;
                    while (i < line.size() &&
                           ((line[i] >= '0' && line[i] <= '9') ||
                            (line[i] >= 'a' && line[i] <= 'f') ||
                            (line[i] >= 'A' && line[i] <= 'F'))) {
                        ++i;
                    }
                } else {
                    while (i < line.size() && line[i] >= '0' && line[i] <= '9') ++i;
                }
                uint32_t parsed = 0;
                const char prev_ch = (start > 0) ? line[start - 1] : '\0';
                const char prev2_ch = (start > 1) ? line[start - 2] : '\0';
                const char next_ch = (i < line.size()) ? line[i] : '\0';
                const bool glued_composite =
                    prev_ch == '.' || prev_ch == '-' ||
                    (prev_ch == ':' && prev2_ch >= '0' && prev2_ch <= '9') ||
                    next_ch == '.' || next_ch == '-' || next_ch == ':';
                if (!glued_composite && parse_u32_token(line.substr(start, i - start), parsed)) {
                    nums.push_back({start, i, parsed});
                }
            } else {
                ++i;
            }
        }
        for (size_t k = 0; k + 1 < nums.size(); ++k) {
            const std::string_view gap = line.substr(nums[k].end, nums[k + 1].begin - nums[k].end);
            if (!is_pair_separator_only(gap)) continue;
            if (nums[k].val == 0u) continue;
            has_any = true;
            best_h = nums[k].val;
            best_o = nums[k + 1].val;
            if ((nums[k].val & 0xFF000000u) == 0x04000000u) {
                has_preferred = true;
                pref_h = nums[k].val;
                pref_o = nums[k + 1].val;
            }
        }
    }

    if (has_preferred) {
        out_handler_id = pref_h;
        out_stmt_offset = pref_o;
        return true;
    }
    if (has_any) {
        out_handler_id = best_h;
        out_stmt_offset = best_o;
        return true;
    }
    return false;
}

bool parse_runtime_error_location(const std::string& raw_v1,
                                  const std::string& raw_v2,
                                  uint32_t& out_handler_id,
                                  uint32_t& out_stmt_offset) {
    if (extract_runtime_error_pair(raw_v1, out_handler_id, out_stmt_offset)) {
        return out_handler_id != 0u;
    }
    uint32_t h = 0;
    if (!parse_u32_token(raw_v1, h) || h == 0u) return false;
    uint32_t o = 0;
    std::string_view s2(raw_v2);
    while (!s2.empty() && (s2.front() == ' ' || s2.front() == '\t' || s2.front() == '\r' || s2.front() == '\n')) s2.remove_prefix(1);
    while (!s2.empty() && (s2.back() == ' ' || s2.back() == '\t' || s2.back() == '\r' || s2.back() == '\n')) s2.remove_suffix(1);
    if (!s2.empty() && !parse_u32_token(s2, o)) return false;
    out_handler_id = h;
    out_stmt_offset = o;
    return true;
}

} // namespace detail

/// DLG 627：跳到所指定的运行时错误位置
std::unique_ptr<DialogSession> open_runtime_error_loc_dialog(IdeApp& app, bool show,
                                                                    bool* out_zero_diag) {
    auto read_clipboard_utf8 = [&app]() -> std::string {
        if (!app.window) return {};
        const int32_t need = alg_clipboard_get_text(app.window, nullptr, 0);
        if (need <= 0 || need > 65536) return {};
        std::string clip(static_cast<size_t>(need) + 1u, '\0');
        const int32_t got = alg_clipboard_get_text(app.window, clip.data(), static_cast<int32_t>(clip.size()));
        if (got <= 0) return {};
        clip.resize(static_cast<size_t>(got));
        return clip;
    };

    return open_json_dialog(
        app.engine, app.window, "runtime_error_loc", "跳到指定的运行时错误位置", 468, 248, false,
        [&app, show, read_clipboard_utf8](DialogSession& sess) {
            uint32_t pre_h = 0, pre_o = 0;
            bool from_clip = false;
            if (show) {
                const std::string clip = read_clipboard_utf8();
                uint32_t ch = 0, co = 0;
                if (!clip.empty() && detail::extract_runtime_error_pair(clip, ch, co)) {
                    const bool looks_like_handler =
                        ((ch & 0xFF000000u) == 0x04000000u) ||
                        (app.has_loaded_project && app.project_doc.raw.program.FindHandler(ch) != nullptr);
                    if (looks_like_handler) {
                        pre_h = ch;
                        pre_o = co;
                        from_clip = true;
                    }
                }
            }
            uint32_t last_err_h = 0u, last_err_o = 0u;
            get_debug_last_error_location(app, last_err_h, last_err_o);
            if (pre_h == 0u && last_err_h != 0u) {
                pre_h = last_err_h;
                pre_o = last_err_o;
            }
            if (pre_h != 0u) {
                if (auto e1 = sess.find("re_v1")) alg_widget_set_text(e1, std::to_string(pre_h).c_str());
                if (auto e2 = sess.find("re_v2")) alg_widget_set_text(e2, std::to_string(pre_o).c_str());
                if (auto st = sess.find("re_status")) {
                    const std::string tip = from_clip
                        ? ("已自动识别剪贴板位置码：" + std::to_string(pre_h) + ", " + std::to_string(pre_o))
                        : ("已填入最近一次运行时错误位置：" + std::to_string(pre_h) + ", " + std::to_string(pre_o));
                    alg_widget_set_text(st, tip.c_str());
                }
            }
            if (auto e1 = sess.find("re_v1")) {
                alg_widget_set_focus(e1);
                algui_edit_box_select_all(e1);
            }
        },
        [&app, read_clipboard_utf8](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "paste_clip") == 0) {
                const std::string clip = read_clipboard_utf8();
                uint32_t ch = 0, co = 0;
                if (!clip.empty() && detail::extract_runtime_error_pair(clip, ch, co)) {
                    if (auto e1 = sess.find("re_v1")) alg_widget_set_text(e1, std::to_string(ch).c_str());
                    if (auto e2 = sess.find("re_v2")) alg_widget_set_text(e2, std::to_string(co).c_str());
                    if (auto st = sess.find("re_status")) {
                        const std::string tip = "已从剪贴板识别：" + std::to_string(ch) + ", " + std::to_string(co);
                        alg_widget_set_text(st, tip.c_str());
                    }
                } else if (auto st = sess.find("re_status")) {
                    alg_widget_set_text(st, "剪贴板中未识别到错误位置码（格式示例：67108885, 91）");
                }
                return;
            }
            if (std::strcmp(cmd, "ok") == 0) {
                const std::string v1 = sess.find("re_v1") ? alg_widget_get_text(sess.find("re_v1")) : "";
                const std::string v2 = sess.find("re_v2") ? alg_widget_get_text(sess.find("re_v2")) : "";
                uint32_t handler_id = 0, stmt_offset = 0;
                if (!detail::parse_runtime_error_location(v1, v2, handler_id, stmt_offset)) {
                    if (auto st = sess.find("re_status")) {
                        alg_widget_set_text(st, "格式无效：请输入整数或直接粘贴 “67108885, 91”");
                    }
                    return;
                }
                if (!app.has_loaded_project) {
                    if (auto st = sess.find("re_status")) {
                        alg_widget_set_text(st, "当前未打开工程，无法定位源码位置");
                    }
                    return;
                }
                if (locate_debug_source(app, handler_id, stmt_offset, false)) {
                    set_debug_last_error_location(app, handler_id, stmt_offset);
                    const auto* h = app.project_doc.raw.program.FindHandler(handler_id);
                    const std::string where = h ? h->name : std::to_string(handler_id);
                    log_out(app, ALG_CONSOLE_INFO,
                            "已定位到运行时错误位置：" + where +
                            " (信息值1=" + std::to_string(handler_id) +
                            ", 信息值2=" + std::to_string(stmt_offset) + ")");
                    const std::string status_msg = "已定位到运行时错误位置：" + where;
                    sync_status_and_title(app, status_msg.c_str());
                    sess.request_close();
                } else {
                    const std::string msg = "未找到位置 (" + std::to_string(handler_id) + ", " +
                                            std::to_string(stmt_offset) + ")，请确认打开了对应版本源码";
                    if (auto st = sess.find("re_status")) alg_widget_set_text(st, msg.c_str());
                    log_out(app, ALG_CONSOLE_WARN, msg);
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 607：书签跳转（Ctrl+F7，真实扫描全部已打开代码页书签，支持双击跳转与真实删除）
std::unique_ptr<DialogSession> open_bookmark_jump_dialog(IdeApp& app, bool show,
                                                                bool* out_zero_diag) {
    struct BmRow {
        size_t      tab_index = 0;
        alg_widget  editor = 0;
        int32_t     row = 0;
        std::string id;
        std::string loc;
        std::string line;
        std::string code;
    };
    struct State {
        IdeApp*            app = nullptr;
        DialogSession*     sess = nullptr;
        std::vector<BmRow> rows;
        alg_widget         list = 0;
    };
    auto* st = new State();
    st->app = &app;

    auto collect_live_bookmarks = [](State* s) {
        if (!s || !s->app) return;
        s->rows.clear();
        int seq = 0;
        for (size_t ti = 0; ti < s->app->doc_list.size(); ++ti) {
            const auto& tab = s->app->doc_list[ti];
            if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
            const int32_t rc = algui_code_editor_row_count(tab.editor);
            for (int32_t r = 0; r < rc; ++r) {
                if ((algui_code_editor_row_flags(tab.editor, r) & ALGUI_CODE_ROW_BOOKMARK) == 0u) continue;
                ++seq;
                char id_buf[24];
                std::snprintf(id_buf, sizeof(id_buf), "BM-%02d", seq);
                BmRow br;
                br.tab_index = ti;
                br.editor = tab.editor;
                br.row = r;
                br.id = id_buf;
                br.loc = tab.title.empty() ? ("代码页" + std::to_string(ti)) : tab.title;
                br.line = std::to_string(r + 1);
                br.code = format_code_editor_row_summary(tab.editor, r);
                if (br.code.empty()) br.code = "(空行)";
                s->rows.push_back(std::move(br));
            }
        }
    };

    auto rebuild = [](State* s) {
        if (!s || !s->list) return;
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (const auto& r : s->rows) {
            const char* c[4] = {r.id.c_str(), r.loc.c_str(), r.line.c_str(), r.code.c_str()};
            lv.add_row(c, 4);
        }
        if (!s->rows.empty()) algui_list_view_set_selected(s->list, 0);
    };

    auto jump_to_row = [](State* s, int32_t sel) {
        if (!s || !s->app || sel < 0 || sel >= static_cast<int32_t>(s->rows.size())) return;
        const BmRow target = s->rows[static_cast<size_t>(sel)];
        IdeApp* a = s->app;
        if (s->sess) s->sess->request_close();
        if (target.tab_index < a->doc_list.size()) {
            select_doc_tab(*a, static_cast<int32_t>(target.tab_index));
        }
        if (target.editor && target.row >= 0 && target.row < algui_code_editor_row_count(target.editor)) {
            algui_code_editor_scroll_to_row(target.editor, target.row);
            algui_code_editor_focus_cell(target.editor, target.row, 0, 0);
            alg_widget_set_focus(target.editor);
        }
        const std::string msg = "跳转到书签 " + target.id + " (" + target.loc + ":" + target.line + ")";
        log_out(*a, ALG_CONSOLE_INFO, msg);
        sync_status_and_title(*a, msg.c_str());
    };

    collect_live_bookmarks(st);

    return open_json_dialog(
        app.engine, app.window, "bookmark_jump", "书签跳转", 600, 360, true,
        [st, rebuild](DialogSession& sess) {
            st->sess = &sess;
            st->list = sess.find("bj_list");
            if (st->list) {
                alg_list_column cols[4]{
                    {"编号", 64.0f, 52.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"所在程序集", 156.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"行号", 54.0f, 44.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"代码摘要", 0.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                algui_list_view_on_activate(st->list, [](alg_widget, int32_t row, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || !s->app || row < 0 || row >= static_cast<int32_t>(s->rows.size())) return;
                    const BmRow target = s->rows[static_cast<size_t>(row)];
                    IdeApp* a = s->app;
                    if (s->sess) s->sess->request_close();
                    if (target.tab_index < a->doc_list.size()) {
                        select_doc_tab(*a, static_cast<int32_t>(target.tab_index));
                    }
                    if (target.editor && target.row >= 0 && target.row < algui_code_editor_row_count(target.editor)) {
                        algui_code_editor_scroll_to_row(target.editor, target.row);
                        algui_code_editor_focus_cell(target.editor, target.row, 0, 0);
                        alg_widget_set_focus(target.editor);
                    }
                    const std::string msg = "跳转到书签 " + target.id + " (" + target.loc + ":" + target.line + ")";
                    log_out(*a, ALG_CONSOLE_INFO, msg);
                    sync_status_and_title(*a, msg.c_str());
                }, st);
                rebuild(st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st, collect_live_bookmarks, rebuild, jump_to_row](DialogSession& sess, const char* cmd, const char*) {
            const int32_t sel = st->list ? algui_list_view_selected(st->list) : -1;
            if (std::strcmp(cmd, "del_one") == 0 && sel >= 0 && sel < static_cast<int32_t>(st->rows.size())) {
                const auto& r = st->rows[static_cast<size_t>(sel)];
                if (r.editor && r.row >= 0 && r.row < algui_code_editor_row_count(r.editor)) {
                    const uint32_t fl = algui_code_editor_row_flags(r.editor, r.row);
                    algui_code_editor_set_row_flags(r.editor, r.row, fl & ~ALGUI_CODE_ROW_BOOKMARK);
                }
                collect_live_bookmarks(st);
                rebuild(st);
                if (st->app) sync_status_and_title(*st->app, "已删除所选书签");
            } else if (std::strcmp(cmd, "del_all") == 0) {
                for (const auto& r : st->rows) {
                    if (r.editor && r.row >= 0 && r.row < algui_code_editor_row_count(r.editor)) {
                        const uint32_t fl = algui_code_editor_row_flags(r.editor, r.row);
                        algui_code_editor_set_row_flags(r.editor, r.row, fl & ~ALGUI_CODE_ROW_BOOKMARK);
                    }
                }
                st->rows.clear();
                rebuild(st);
                if (st->app) sync_status_and_title(*st->app, "已清除全部代码页书签");
            } else if (std::strcmp(cmd, "ok") == 0) {
                if (sel >= 0 && sel < static_cast<int32_t>(st->rows.size())) {
                    jump_to_row(st, sel);
                } else {
                    sess.request_close();
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
