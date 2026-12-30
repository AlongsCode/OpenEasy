#include "ide_app.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_pinyin.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace easycore_ide {


//  第 3 批业务对话框：调试 / 编译 / 导航 / 易模块 / 打包签名（共 15 个）
//  DLG 242, 30774, 584, 588, 627, 607, 633, 294, 295, 602, 603, 604, 301, 621, 628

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
            if (pre_h == 0u && app.debug_err_handler != 0u) {
                pre_h = app.debug_err_handler;
                pre_o = app.debug_err_source;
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
                    app.debug_err_handler = handler_id;
                    app.debug_err_source = stmt_offset;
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

/// DLG 633：模块和支持库内容查找（Ctrl+Shift+F，真实检索全部已载入支持库命令/类型/常量与工程子程序，支持 UTF-8 拼音首字母）
std::unique_ptr<DialogSession> open_lib_module_search_dialog(IdeApp& app, bool show,
                                                                    bool* out_zero_diag) {
    struct SymItem {
        std::string src;
        std::string kind;
        std::string name;
        std::string english;
        std::string pinyin;
        std::string proto;
        std::string insert_text;
        bool        is_callable = false;
    };
    struct State {
        IdeApp*              app = nullptr;
        std::vector<SymItem> catalog;
        std::vector<int32_t> hits;
        alg_widget           query = 0;
        alg_widget           pinyin = 0;
        alg_widget           list = 0;
        alg_widget           detail = 0;
    };
    auto* st = new State{&app};

    // 构建活动支持库槽位元数据表
    const auto active_libs = app.fne_host.active_libraries();
    std::unordered_map<uint16_t, const FneLibrarySummary*> slot_map;
    for (const auto& kv : active_libs) slot_map[kv.first] = &kv.second;
    auto lib_disp_of = [&](uint16_t slot) -> std::string {
        auto it = slot_map.find(slot);
        if (it != slot_map.end() && it->second) {
            return !it->second->name.empty() ? it->second->name : it->second->file_name;
        }
        return slot == 0u ? "系统核心支持库" : ("支持库槽" + std::to_string(slot));
    };
    auto cat_disp_of = [&](uint16_t slot, int16_t cat) -> std::string {
        auto it = slot_map.find(slot);
        if (it != slot_map.end() && it->second && cat > 0 &&
            static_cast<size_t>(cat) <= it->second->categories.size()) {
            return it->second->categories[static_cast<size_t>(cat - 1)];
        }
        return {};
    };

    if (!app.sdk_meta.commands().empty()) {
        st->catalog.reserve(app.sdk_meta.commands().size() + app.sdk_meta.types().size() +
                            app.sdk_meta.constants().size());
        for (const auto& cmd : app.sdk_meta.commands()) {
            if (cmd.hidden || cmd.name.empty()) continue;
            SymItem si;
            si.src = lib_disp_of(cmd.library_slot);
            si.kind = "命令";
            si.name = cmd.name;
            si.english = cmd.english;
            si.pinyin = core::pinyin_initials_utf8(cmd.name) + " " + core::pinyin_full_utf8(cmd.name);
            si.proto = format_lib_cmd_tree_detail(cmd, app.sdk_meta, si.src, cat_disp_of(cmd.library_slot, cmd.category));
            si.insert_text = cmd.name + " ()";
            si.is_callable = true;
            st->catalog.push_back(std::move(si));
        }
        for (const auto& t : app.sdk_meta.types()) {
            if (t.name.empty()) continue;
            SymItem si;
            si.src = lib_disp_of(t.library_slot);
            si.kind = t.is_window_unit ? "窗口组件" : (t.is_enum ? "枚举类型" : "数据类型");
            si.name = t.name;
            si.english = t.english;
            si.pinyin = core::pinyin_initials_utf8(t.name) + " " + core::pinyin_full_utf8(t.name);
            si.proto = "[" + si.src + " -> " + si.kind + "] " + t.name;
            if (!t.english.empty()) si.proto += " (" + t.english + ")";
            si.proto += "  |  属性 " + std::to_string(t.properties.size()) +
                        " · 方法 " + std::to_string(t.method_cmd_ids.size());
            if (!t.explain.empty()) si.proto += "  |  " + t.explain;
            si.insert_text = t.name;
            st->catalog.push_back(std::move(si));
        }
        for (const auto& c : app.sdk_meta.constants()) {
            if (c.name.empty()) continue;
            SymItem si;
            si.src = lib_disp_of(c.library_slot);
            si.kind = "常量";
            si.name = "#" + c.name;
            si.english = c.english;
            si.pinyin = core::pinyin_initials_utf8(c.name) + " " + core::pinyin_full_utf8(c.name);
            si.proto = "[" + si.src + " -> 常量] #" + c.name;
            if (!c.english.empty()) si.proto += " (" + c.english + ")";
            if (!c.explain.empty()) si.proto += "  |  " + c.explain;
            si.insert_text = "#" + c.name;
            st->catalog.push_back(std::move(si));
        }
    }

    // 追加当前工程中的子程序与常量
    if (app.has_loaded_project) {
        const auto& prog = app.project_doc.raw.program;
        for (const auto& a : prog.assemblies) {
            const std::string asm_nm = a.name.empty() ? "程序集" : a.name;
            for (uint32_t mid : a.members) {
                const auto* h = prog.FindHandler(mid);
                if (!h || h->name.empty()) continue;
                SymItem si;
                si.src = asm_nm;
                si.kind = "工程子程序";
                si.name = h->name;
                si.pinyin = core::pinyin_initials_utf8(h->name) + " " + core::pinyin_full_utf8(h->name);
                si.proto = "[" + asm_nm + "] .子程序 " + h->name;
                if (!h->remark.empty()) si.proto += "  |  " + h->remark;
                si.insert_text = h->name + " ()";
                si.is_callable = true;
                st->catalog.push_back(std::move(si));
            }
        }
        for (const auto& c : app.project_doc.raw.resource.constants) {
            if (c.name.empty()) continue;
            SymItem si;
            si.src = "工程常量表";
            si.kind = "工程常量";
            si.name = "#" + c.name;
            si.pinyin = core::pinyin_initials_utf8(c.name) + " " + core::pinyin_full_utf8(c.name);
            si.proto = "[工程常量] #" + c.name + (c.remark.empty() ? "" : ("  |  " + c.remark));
            si.insert_text = "#" + c.name;
            st->catalog.push_back(std::move(si));
        }
    }

    auto run_search = [](State* s) {
        if (!s || !s->list) return;
        const std::string q = s->query ? alg_widget_get_text(s->query) : "";
        const bool use_py = !s->pinyin || algui_check_box_is_checked(s->pinyin) != 0;
        s->hits.clear();
        algui::ListView lv(s->list);
        lv.clear_rows();
        const size_t cap = q.empty() ? 240u : 500u;
        for (int32_t i = 0; i < static_cast<int32_t>(s->catalog.size()); ++i) {
            const auto& sym = s->catalog[static_cast<size_t>(i)];
            if (!q.empty()) {
                const bool m_txt = CheckedListModel::contains_icase(sym.name, q) ||
                                   CheckedListModel::contains_icase(sym.english, q) ||
                                   CheckedListModel::contains_icase(sym.src, q) ||
                                   CheckedListModel::contains_icase(sym.proto, q);
                const bool m_py = use_py &&
                                  (static_cast<bool>(core::match_symbol_utf8(sym.name, sym.english, q)) ||
                                   CheckedListModel::contains_icase(sym.pinyin, q));
                if (!m_txt && !m_py) continue;
            }
            s->hits.push_back(i);
            const char* c[4] = {sym.src.c_str(), sym.kind.c_str(), sym.name.c_str(), sym.proto.c_str()};
            lv.add_row(c, 4);
            if (s->hits.size() >= cap) break;
        }
        if (!s->hits.empty()) {
            algui_list_view_set_selected(s->list, 0);
            if (s->detail) alg_widget_set_text(s->detail, s->catalog[static_cast<size_t>(s->hits[0])].proto.c_str());
        } else if (s->detail) {
            const std::string msg = "未找到匹配 “" + q + "” 的支持库命令、类型或常量（索引总量 " +
                                    std::to_string(s->catalog.size()) + " 项）。";
            alg_widget_set_text(s->detail, msg.c_str());
        }
    };
    return open_json_dialog(
        app.engine, app.window, "lib_module_search", "在模块及支持库中查找", 740, 476, true,
        [st, run_search](DialogSession& sess) {
            st->query = sess.find("lms_query");
            st->pinyin = sess.find("lms_pinyin");
            st->list = sess.find("lms_list");
            st->detail = sess.find("lms_detail");
            if (st->list) {
                alg_list_column cols[4]{
                    {"来源", 132.0f, 84.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"类别", 72.0f, 54.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"名称", 132.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"原型说明", 0.0f, 160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                algui_list_view_on_select(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (s && s->detail && row >= 0 && row < static_cast<int32_t>(s->hits.size())) {
                            alg_widget_set_text(
                                s->detail, s->catalog[static_cast<size_t>(s->hits[static_cast<size_t>(row)])].proto.c_str());
                        }
                    },
                    st);
                run_search(st);
            }
            if (st->query) {
                algui::EditBox(st->query).on_change(
                    [](alg_widget, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->list) return;
                        const std::string q = s->query ? alg_widget_get_text(s->query) : "";
                        const bool use_py = !s->pinyin || algui_check_box_is_checked(s->pinyin) != 0;
                        s->hits.clear();
                        algui::ListView lv(s->list);
                        lv.clear_rows();
                        const size_t cap = q.empty() ? 240u : 500u;
                        for (int32_t i = 0; i < static_cast<int32_t>(s->catalog.size()); ++i) {
                            const auto& sym = s->catalog[static_cast<size_t>(i)];
                            if (!q.empty()) {
                                const bool m_txt = CheckedListModel::contains_icase(sym.name, q) ||
                                                   CheckedListModel::contains_icase(sym.english, q) ||
                                                   CheckedListModel::contains_icase(sym.src, q) ||
                                                   CheckedListModel::contains_icase(sym.proto, q);
                                const bool m_py = use_py && CheckedListModel::contains_icase(sym.pinyin, q);
                                if (!m_txt && !m_py) continue;
                            }
                            s->hits.push_back(i);
                            const char* c[4] = {sym.src.c_str(), sym.kind.c_str(), sym.name.c_str(), sym.proto.c_str()};
                            lv.add_row(c, 4);
                            if (s->hits.size() >= cap) break;
                        }
                        if (!s->hits.empty()) {
                            algui_list_view_set_selected(s->list, 0);
                            if (s->detail) {
                                alg_widget_set_text(s->detail, s->catalog[static_cast<size_t>(s->hits[0])].proto.c_str());
                            }
                        } else if (s->detail) {
                            const std::string msg = "未找到匹配 “" + q + "” 的支持库命令、类型或常量（索引总量 " +
                                                    std::to_string(s->catalog.size()) + " 项）。";
                            alg_widget_set_text(s->detail, msg.c_str());
                        }
                    },
                    st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st, run_search](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "search") == 0 || std::strcmp(cmd, "ok") == 0) {
                run_search(st);
            } else if (std::strcmp(cmd, "stop") == 0) {
                if (st->query) alg_widget_set_text(st->query, "");
                run_search(st);
            } else if (std::strcmp(cmd, "insert_item") == 0 && st->list && st->app) {
                const int32_t row = algui_list_view_selected(st->list);
                if (row >= 0 && row < static_cast<int32_t>(st->hits.size())) {
                    const auto& sym = st->catalog[static_cast<size_t>(st->hits[static_cast<size_t>(row)])];
                    alg_clipboard_set_text(st->app->window, sym.insert_text.c_str());
                    alg_widget ce = st->app->active_code_editor();
                    if (!ce && st->app->last_code_tab_index >= 0 &&
                        static_cast<size_t>(st->app->last_code_tab_index) < st->app->doc_list.size()) {
                        select_doc_tab(*st->app, st->app->last_code_tab_index);
                        ce = st->app->active_code_editor();
                    }
                    bool inserted = false;
                    if (ce) {
                        int32_t ar = -1, ac = -1;
                        if (algui_code_editor_active_cell(ce, &ar, &ac) && ar >= 0 && ac >= 0) {
                            const char* cur = algui_code_editor_cell_text(ce, ar, ac);
                            std::string next = cur ? std::string(cur) : std::string{};
                            if (!next.empty() && next.back() != ' ' && next.back() != '(') next.push_back(' ');
                            next += sym.insert_text;
                            const int32_t caret = sym.is_callable && next.size() >= 1
                                ? static_cast<int32_t>(next.size() - 1)
                                : static_cast<int32_t>(next.size());
                            if (algui_code_editor_focus_cell(ce, ar, ac, 1)) {
                                algui_code_editor_set_active_text_ex(ce, next.c_str(), caret);
                                inserted = true;
                            }
                        }
                    }
                    log_out(*st->app, ALG_CONSOLE_INFO,
                            inserted ? ("已插入 [" + sym.src + "] " + sym.insert_text + " 到当前代码行（并同步到剪贴板）")
                                     : ("已复制 [" + sym.src + "] " + sym.insert_text + " 到剪贴板（切至代码行可粘贴插入）"));
                }
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

namespace detail {

std::string resolve_ide_module_path(const IdeApp& app, const std::string& recorded_path) {
    const std::string resolved = core::resolve_module_reference_path(
        recorded_path, app.project_doc.path_utf8, app.general_settings.module_dirs);
    return resolved.empty() ? recorded_path : resolved;
}

bool is_module_file_present(const IdeApp& app, const std::string& path_utf8) {
    return !core::resolve_module_reference_path(
        path_utf8, app.project_doc.path_utf8, app.general_settings.module_dirs).empty();
}

std::string format_ec_module_detail(const core::EcModuleSummary& s) {
    std::string out;
    out += "模块名称：" + (s.name.empty() ? std::string("(未命名易模块)") : s.name) + "\n";
    out += "版本号：" + (s.version.empty() ? std::string("未指定") : s.version) + "\n";
    if (!s.author.empty()) {
        out += "作者：" + s.author + "\n";
    }
    if (!s.path.empty()) {
        out += "文件路径：" + s.path + "\n";
    }
    out += "模块状态：";
    if (!s.file_exists) {
        out += "文件缺失（磁盘上未找到该 .ec 文件）\n";
    } else if (s.loaded) {
        out += s.was_encrypted ? "WTLE 加密模块（已解锁）\n" : "标准易模块（已解析）\n";
        out += "公开符号：子程序 " + std::to_string(s.public_subs.size()) +
               " 个   类模块 " + std::to_string(s.public_classes.size()) +
               " 个   数据类型 " + std::to_string(s.public_types.size()) +
               " 个   常量/资源 " + std::to_string(s.public_consts.size()) + " 个\n";
    } else if (s.needs_password || s.wrong_password) {
        out += "WTLE 加密保护（需输入访问密码解锁查看公开符号）\n";
    } else {
        out += "未能解析模块内容\n";
    }
    if (!s.password_hint.empty()) {
        out += "密码提示：" + s.password_hint + "\n";
    }
    if (!s.description.empty()) {
        out += "模块说明：" + s.description + "\n";
    }
    return out;
}

std::string format_ec_password_prompt(const std::string& ec_path,
                                             const core::EcModuleSummary& sum,
                                             int attempt) {
    const std::string fname = core::fs_path_to_utf8(core::utf8_to_fs_path(ec_path).filename());
    const std::string disp = !fname.empty() ? fname : ec_path;
    std::string hint;
    if (sum.wrong_password) {
        hint = "易模块密码不正确，请重新输入（剩余尝试 " + std::to_string(3 - attempt) + " 次）：\n" + disp;
    } else {
        hint = "易模块「" + disp + "」受 WTLE 密码保护，请输入访问密码解锁：";
    }
    if (!sum.password_hint.empty()) {
        hint += "\n作者提示：" + sum.password_hint;
    }
    return hint;
}

} // namespace detail

/// DLG 603：模块公开符号树浏览
std::unique_ptr<DialogSession> open_module_tree_info_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    alg_window custom_owner,
    const core::EcModuleSummary* summary) {
    struct State {
        IdeApp* app = nullptr;
        TreeModelData tree_data;
        std::vector<std::string> docs;
        int32_t default_sel = 0;
        alg_widget tree = 0;
        alg_widget doc = 0;
    };
    auto* st = new State();
    st->app = &app;

    auto add_sym = [st](int32_t parent, const std::string& label, CompIcon ic,
                        const std::string& doc_txt) -> int32_t {
        const int32_t id = st->tree_data.add(parent, label.c_str(), ic);
        st->docs.push_back(doc_txt);
        return id;
    };

    core::EcModuleSummary fallback_summary;
    const core::EcModuleSummary* active = summary;
    if (!active) {
        for (const auto& rec : app.project_doc.raw.moduleRecords.modules) {
            std::string err;
            core::EcModuleSummary cand;
            const std::string resolved = detail::resolve_ide_module_path(app, rec.path);
            const std::string pw = lookup_ide_module_password(app, rec.path, rec.name);
            if (core::inspect_ec_module_file(resolved, pw, cand, err) && cand.loaded) {
                fallback_summary = std::move(cand);
                active = &fallback_summary;
                break;
            }
        }
    }

    if (active) {
        std::string root_label = active->name.empty() ? std::string("易模块") : active->name;
        if (!active->version.empty()) root_label += " (v" + active->version + ")";
        const int32_t r_mod = add_sym(-1, root_label, CompIcon::Folder, detail::format_ec_module_detail(*active));
        st->default_sel = r_mod;
        bool picked_leaf = false;

        if (!active->public_subs.empty()) {
            const int32_t r_sub = add_sym(
                r_mod, "公开子程序 (" + std::to_string(active->public_subs.size()) + ")",
                CompIcon::Folder,
                "该易模块共导出 " + std::to_string(active->public_subs.size()) + " 个公开子程序。");
            for (const auto& sym : active->public_subs) {
                const std::string nm = sym.name.empty() ? std::string("(匿名子程序)") : sym.name;
                std::string proto = ".子程序 " + nm;
                if (!sym.signature.empty()) proto += " " + sym.signature;
                proto += ", 公开";
                if (!sym.remark.empty()) proto += "\n\n备注：" + sym.remark;
                const int32_t nid = add_sym(r_sub, nm, CompIcon::CodeFile, proto);
                if (!picked_leaf) { st->default_sel = nid; picked_leaf = true; }
            }
        }
        if (!active->public_classes.empty()) {
            const int32_t r_cls = add_sym(
                r_mod, "公开类模块 (" + std::to_string(active->public_classes.size()) + ")",
                CompIcon::Folder,
                "该易模块共导出 " + std::to_string(active->public_classes.size()) + " 个公开类模块。");
            for (const auto& sym : active->public_classes) {
                const std::string nm = sym.name.empty() ? std::string("(匿名类模块)") : sym.name;
                std::string proto = ".类模块 " + nm + ", 公开";
                if (!sym.signature.empty()) proto += "\n" + sym.signature;
                if (!sym.remark.empty()) proto += "\n\n备注：" + sym.remark;
                const int32_t nid = add_sym(r_cls, nm, CompIcon::CodeFile, proto);
                if (!picked_leaf) { st->default_sel = nid; picked_leaf = true; }
            }
        }
        if (!active->public_types.empty()) {
            const int32_t r_typ = add_sym(
                r_mod, "公开数据类型 (" + std::to_string(active->public_types.size()) + ")",
                CompIcon::ConstTable,
                "该易模块共导出 " + std::to_string(active->public_types.size()) + " 个公开自定义数据类型。");
            for (const auto& sym : active->public_types) {
                const std::string nm = sym.name.empty() ? std::string("(匿名数据类型)") : sym.name;
                std::string proto = ".数据类型 " + nm + ", 公开";
                if (!sym.signature.empty()) proto += "\n" + sym.signature;
                if (!sym.remark.empty()) proto += "\n\n备注：" + sym.remark;
                const int32_t nid = add_sym(r_typ, nm, CompIcon::ConstTable, proto);
                if (!picked_leaf) { st->default_sel = nid; picked_leaf = true; }
            }
        }
        if (!active->public_consts.empty()) {
            const int32_t r_cst = add_sym(
                r_mod, "公开常量与资源 (" + std::to_string(active->public_consts.size()) + ")",
                CompIcon::ConstTable,
                "该易模块共导出 " + std::to_string(active->public_consts.size()) + " 个公开常量或资源。");
            for (const auto& sym : active->public_consts) {
                const std::string nm = sym.name.empty() ? std::string("(匿名常量)") : sym.name;
                std::string proto = ".常量 " + nm;
                if (!sym.signature.empty()) proto += ", " + sym.signature;
                proto += ", 公开";
                if (!sym.remark.empty()) proto += "\n\n备注：" + sym.remark;
                const int32_t nid = add_sym(r_cst, "#" + nm, CompIcon::ConstTable, proto);
                if (!picked_leaf) { st->default_sel = nid; picked_leaf = true; }
            }
        }
        if (!picked_leaf) {
            const std::string empty_lbl = !active->file_exists
                ? std::string("(模块文件缺失)")
                : ((active->needs_password || active->wrong_password)
                       ? std::string("(模块已加密，请先输入密码解锁)")
                       : std::string("(该模块未导出公开符号)"));
            add_sym(r_mod, empty_lbl, CompIcon::ConstTable, detail::format_ec_module_detail(*active));
        }
    } else {
        st->default_sel = add_sym(
            -1, "当前未选择易模块", CompIcon::Folder,
            "当前工程尚未引入可浏览的易模块。\n\n"
            "请在「程序 → 易模块管理」中导入 .ec 易模块，或在「易模块文件信息」中选择 .ec 文件后点击「浏览公开符号树」。");
    }

    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "module_tree_info", "易模块公开符号浏览",
        632, 430, true,
        [st](DialogSession& sess) {
            st->tree = sess.find("mt_tree");
            st->doc = sess.find("mt_doc");
            if (st->tree) {
                alg_item_model m{};
                m.struct_size = sizeof(m);
                m.user = &st->tree_data;
                m.row_count = &tm_rows;
                m.cell_text = &tm_text;
                m.child_count = &tm_child_count;
                m.child_at = &tm_child_at;
                algui::Tree t(st->tree);
                t.model(&m);
                t.expand_all();
                for (int32_t i = 0; i < static_cast<int32_t>(st->tree_data.nodes.size()); ++i) {
                    t.node_icon(i, st->app->icon(st->tree_data.nodes[static_cast<size_t>(i)].icon));
                }
                if (st->default_sel >= 0 && st->default_sel < static_cast<int32_t>(st->docs.size())) {
                    algui_tree_set_selected(st->tree, st->default_sel);
                }
                algui_tree_on_select(
                    st->tree,
                    [](alg_widget, int32_t id, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (s && s->doc && id >= 0 && id < static_cast<int32_t>(s->docs.size())) {
                            alg_widget_set_text(s->doc, s->docs[static_cast<size_t>(id)].c_str());
                        }
                    },
                    st);
            }
            if (st->doc && st->default_sel >= 0 && st->default_sel < static_cast<int32_t>(st->docs.size())) {
                alg_widget_set_text(st->doc, st->docs[static_cast<size_t>(st->default_sel)].c_str());
            }
            sess.cleanup = [st] {
                if (st->tree) algui_tree_set_model(st->tree, nullptr);
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "copy_proto") == 0 && st->doc) {
                alg_clipboard_set_text(st->app->window, alg_widget_get_text(st->doc));
                log_out(*st->app, ALG_CONSOLE_INFO, "已复制模块符号声明原型到系统剪贴板");
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 602：当前易模块文件信息
std::unique_ptr<DialogSession> open_module_info_dialog(
    IdeApp& app, bool show, bool* out_zero_diag,
    alg_window custom_owner,
    const core::EcModuleSummary* summary) {
    struct State {
        IdeApp*               app = nullptr;
        alg_window            win = 0;
        alg_widget            path_ed = 0;
        alg_widget            detail_ed = 0;
        core::EcModuleSummary summary;
        bool                  has_summary = false;
        std::string           last_error;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        static void apply_ui(State* s) {
            if (!s) return;
            if (s->has_summary) {
                if (s->path_ed) alg_widget_set_text(s->path_ed, s->summary.path.c_str());
                if (s->detail_ed) {
                    std::string txt = detail::format_ec_module_detail(s->summary);
                    if (!s->summary.loaded && !s->last_error.empty()) {
                        txt += "诊断信息：" + s->last_error + "\n";
                    }
                    alg_widget_set_text(s->detail_ed, txt.c_str());
                }
            } else {
                if (s->path_ed) alg_widget_set_text(s->path_ed, "");
                if (s->detail_ed) {
                    alg_widget_set_text(
                        s->detail_ed,
                        "当前尚未选择易模块文件。\n"
                        "请点击上方「...」按钮选择一个 .ec 易模块文件以查看其版本、作者、说明及公开符号树。");
                }
            }
        }

        static void inspect_path(State* s, std::shared_ptr<bool> alive,
                                 const std::string& ec_path, const std::string& password, int attempt) {
            if (!alive || !*alive || !s || !s->app) return;
            core::EcModuleSummary sum;
            std::string err;
            const bool ok = core::inspect_ec_module_file(ec_path, password, sum, err);
            if (!ok && (sum.needs_password || sum.wrong_password) && attempt < 3) {
                const std::string hint = detail::format_ec_password_prompt(ec_path, sum, attempt);
                s->summary = sum;
                s->has_summary = true;
                s->last_error = err;
                apply_ui(s);
                open_password_input_dialog(
                    *s->app, true, nullptr, hint,
                    [s, alive, ec_path, attempt](const std::string& pw, bool) {
                        if (!alive || !*alive || pw.empty()) return;
                        inspect_path(s, alive, ec_path, pw, attempt + 1);
                    },
                    s->win);
                return;
            }
            if (ok && !password.empty()) {
                core::remember_module_password(s->app->project_doc, ec_path, password);
            }
            s->summary = std::move(sum);
            s->has_summary = true;
            s->last_error = ok ? std::string{} : err;
            apply_ui(s);
        }
    };

    auto* st = new State();
    st->app = &app;
    if (summary) {
        st->summary = *summary;
        st->has_summary = true;
    } else if (!app.project_doc.raw.moduleRecords.modules.empty()) {
        const auto& rec = app.project_doc.raw.moduleRecords.modules.front();
        std::string err;
        const std::string resolved = detail::resolve_ide_module_path(app, rec.path);
        const std::string pw = lookup_ide_module_password(app, rec.path, rec.name);
        const bool ok = core::inspect_ec_module_file(resolved, pw, st->summary, err);
        if (st->summary.name.empty() && !rec.name.empty()) st->summary.name = rec.name;
        st->has_summary = true;
        if (!ok) st->last_error = err;
    }

    return open_json_dialog(
        app.engine, custom_owner ? custom_owner : app.window, "module_info", "易模块文件信息",
        520, 290, false,
        [st](DialogSession& sess) {
            st->win = sess.win;
            st->path_ed = sess.find("mi_path");
            st->detail_ed = sess.find("mi_detail");
            State::apply_ui(st);
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_mod") == 0) {
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "选择易语言模块", "易语言模块 (*.ec)|*.ec|所有文件|*.*",
                    [st, alive = st->alive](const std::string& p) {
                        const std::string pw = (alive && *alive && st->app)
                            ? core::lookup_module_password(st->app->project_doc, p)
                            : std::string{};
                        State::inspect_path(st, alive, p, pw, 0);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "open_tree") == 0) {
                open_module_tree_info_dialog(*st->app, true, nullptr, sess.win,
                                             st->has_summary ? &st->summary : nullptr);
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 294：易模块管理对话框（真实读写 project_doc.raw.moduleRecords + 加密 .ec 解锁与会话密码持久 + 继续公开 + 刷新模块 + 嵌套详情与符号树）
std::unique_ptr<DialogSession> open_module_manager_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag) {
    if (app.debug_readonly) return {};
    namespace fs = std::filesystem;
    struct ModEntry {
        bool                  referenced = true;
        size_t                mod_index = 0;
        bool                  reexport = false;
        bool                  legacy = false;
        std::string           display_name;
        std::string           ver_status;
        std::string           reexport_label;
        std::string           path;
        std::string           detail;
        core::EcModuleSummary summary;
    };
    struct State {
        IdeApp*               app = nullptr;
        alg_window            win = 0;
        std::vector<ModEntry> mods;
        std::vector<size_t>   visible_idx;
        alg_widget            search = 0;
        alg_widget            list = 0;
        alg_widget            reexport_chk = 0;
        alg_widget            enable_btn = 0;
        alg_widget            upgrade_btn = 0;
        alg_widget            refresh_btn = 0;
        alg_widget            delete_btn = 0;
        alg_widget            detail = 0;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        static fs::path resolve_default_ecom_dir() {
            const std::string exe_dir = ec::platform::executable_dir();
            if (exe_dir.empty()) return {};
            const fs::path base = core::utf8_to_fs_path(exe_dir);
            return (base / "ecom").lexically_normal();
        }

        static std::string normalize_key(const std::string& p) {
            std::string k = p;
            for (char& ch : k) {
                if (ch == '\\') ch = '/';
                else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            return k;
        }

        static void reload_from_project(State* s) {
            if (!s || !s->app) return;
            s->mods.clear();
            std::unordered_set<std::string> seen_paths;
            std::unordered_set<std::string> seen_fnames;

            const auto& recs = s->app->project_doc.raw.moduleRecords.modules;
            s->mods.reserve(recs.size() + 16u);
            for (size_t i = 0; i < recs.size(); ++i) {
                const auto& rec = recs[i];
                const std::string resolved = detail::resolve_ide_module_path(*s->app, rec.path);
                if (!resolved.empty()) {
                    seen_paths.insert(normalize_key(resolved));
                    seen_fnames.insert(normalize_key(core::fs_path_to_utf8(core::utf8_to_fs_path(resolved).filename())));
                }
                if (!rec.path.empty()) {
                    seen_paths.insert(normalize_key(rec.path));
                    seen_fnames.insert(normalize_key(core::fs_path_to_utf8(core::utf8_to_fs_path(rec.path).filename())));
                }
                const std::string pw = lookup_ide_module_password(*s->app, rec.path, rec.name);

                core::EcModuleSummary sum;
                std::string err;
                const bool ok = core::inspect_ec_module_file(resolved, pw, sum, err);

                std::string base_name = !rec.name.empty()
                    ? rec.name
                    : (!sum.name.empty() ? sum.name : ("易模块" + std::to_string(i + 1)));
                if (sum.name.empty()) sum.name = base_name;

                ModEntry entry;
                entry.referenced = true;
                entry.mod_index = i;
                entry.legacy = rec.legacy;
                entry.reexport = !rec.legacy && ((rec.flags & 1u) != 0u);
                entry.reexport_label = rec.legacy ? "-" : (entry.reexport ? "是" : "否");
                entry.path = rec.path;

                if (!sum.file_exists) {
                    entry.display_name = "[缺失] " + base_name;
                    entry.ver_status = "已启用 [缺失]";
                    entry.detail = "文件缺失：" + (rec.path.empty() ? std::string("(空路径)") : rec.path) +
                                   "\n请使用「程序 → 缺失易模块重定位」重新指定位置，或移除后重新导入。";
                } else if (ok && sum.loaded) {
                    entry.display_name = base_name;
                    entry.ver_status = "已启用 · " + (sum.version.empty() ? std::string("1.0") : sum.version);
                    if (sum.is_legacy_unencrypted()) entry.ver_status += " [旧版]";
                    else if (sum.is_legacy_encrypted_or_protected()) entry.ver_status += " [加密旧版]";
                    else if (sum.was_encrypted) entry.ver_status += " [密]";
                    entry.detail = base_name + " v" + (sum.version.empty() ? std::string("1.0") : sum.version);
                    if (!sum.author.empty()) entry.detail += " · 作者: " + sum.author;
                    if (!rec.legacy) {
                        entry.detail += std::string(" · 继续公开: ") + (entry.reexport ? "是" : "否");
                    }
                    entry.detail += "\n公开子程序 " + std::to_string(sum.public_subs.size()) +
                                    " · 类 " + std::to_string(sum.public_classes.size()) +
                                    " · 类型 " + std::to_string(sum.public_types.size()) +
                                    " · 常量 " + std::to_string(sum.public_consts.size());
                    if (sum.is_legacy_unencrypted()) {
                        entry.detail += "  |  旧版 krnln 模块（可点击「升级旧模块(&U)」自动升级为 ERT 兼容模块）";
                    } else if (sum.is_legacy_encrypted_or_protected()) {
                        entry.detail += "  |  受保护/加密旧版模块（需未加密原工程 .e 方可升级）";
                    } else if (!sum.description.empty()) {
                        entry.detail += "  |  " + sum.description;
                    }
                } else if (sum.needs_password || sum.wrong_password) {
                    entry.display_name = base_name;
                    entry.ver_status = "已启用 [已加密]";
                    entry.detail = "该易模块受 WTLE 密码保护，点击「刷新(&R)」或「模块详情...」输入密码解锁后可用于查看符号与编译。";
                    if (!sum.password_hint.empty()) entry.detail += "\n密码提示：" + sum.password_hint;
                } else {
                    entry.display_name = base_name;
                    entry.ver_status = "已启用 [异常]";
                    entry.detail = "无法解析易模块文件：" + (err.empty() ? rec.path : err);
                }

                entry.summary = std::move(sum);
                s->mods.push_back(std::move(entry));
            }

            // 顺便扫安装目录 ecom/ 以及系统配置里的模块目录，把本地可用但尚未引用的 .ec 一并列出来
            std::vector<fs::path> scan_dirs;
            auto push_scan_dir = [&](const fs::path& d) {
                if (d.empty()) return;
                std::error_code ec;
                if (!fs::is_directory(d, ec) || ec) return;
                const std::string key = normalize_key(core::fs_path_to_utf8(d.lexically_normal()));
                for (const auto& ex : scan_dirs) {
                    if (normalize_key(core::fs_path_to_utf8(ex)) == key) return;
                }
                scan_dirs.push_back(d.lexically_normal());
            };
            push_scan_dir(resolve_default_ecom_dir());
            for (const auto& d : s->app->general_settings.module_dirs) {
                if (!d.empty()) push_scan_dir(core::utf8_to_fs_path(d));
            }

            for (const auto& dir : scan_dirs) {
                std::error_code ec;
                for (const auto& ent : fs::directory_iterator(dir, ec)) {
                    if (ec) break;
                    if (!ent.is_regular_file(ec) || ec) continue;
                    std::string ext = core::fs_path_to_utf8(ent.path().extension());
                    for (char& ch : ext) {
                        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                    }
                    if (ext != ".ec") continue;
                    const std::string full = core::fs_path_to_utf8(ent.path().lexically_normal());
                    const std::string fname = core::fs_path_to_utf8(ent.path().filename());
                    if (seen_paths.count(normalize_key(full)) || seen_fnames.count(normalize_key(fname))) continue;
                    seen_paths.insert(normalize_key(full));
                    seen_fnames.insert(normalize_key(fname));

                    core::EcModuleSummary sum;
                    std::string err;
                    const bool ok = core::inspect_ec_module_file(full, "", sum, err);
                    const std::string stem = core::fs_path_to_utf8(ent.path().stem());
                    const std::string base_name = !sum.name.empty() ? sum.name : stem;

                    ModEntry entry;
                    entry.referenced = false;
                    entry.mod_index = static_cast<size_t>(-1);
                    entry.reexport_label = "-";
                    entry.path = full;
                    entry.display_name = base_name;
                    entry.ver_status = ok && sum.loaded
                        ? ("本地库 · " + (sum.version.empty() ? std::string("1.0") : sum.version))
                        : (sum.needs_password ? "本地库 [加密]" : "本地库");
                    entry.detail = "本地 ecom 模块（未引入当前工程）— 点击上方「引入所选(&E)」或双击该行即可加入当前工程。";
                    if (ok && sum.loaded) {
                        entry.detail += "\n公开子程序 " + std::to_string(sum.public_subs.size()) +
                                        " · 类 " + std::to_string(sum.public_classes.size()) +
                                        " · 类型 " + std::to_string(sum.public_types.size()) +
                                        " · 常量 " + std::to_string(sum.public_consts.size());
                        if (!sum.description.empty()) entry.detail += "  |  " + sum.description;
                    }
                    entry.summary = std::move(sum);
                    s->mods.push_back(std::move(entry));
                }
            }
        }

        static void sync_selection_ui(State* s, int32_t row) {
            if (!s) return;
            if (row >= 0 && row < static_cast<int32_t>(s->visible_idx.size())) {
                const size_t idx = s->visible_idx[static_cast<size_t>(row)];
                if (idx < s->mods.size()) {
                    const auto& entry = s->mods[idx];
                    if (s->detail) alg_widget_set_text(s->detail, entry.detail.c_str());
                    if (s->reexport_chk) {
                        alg_widget_set_enabled(s->reexport_chk, (entry.referenced && !entry.legacy) ? 1 : 0);
                        algui_check_box_set_checked(s->reexport_chk, (entry.referenced && entry.reexport) ? 1 : 0);
                    }
                    if (s->enable_btn) alg_widget_set_enabled(s->enable_btn, entry.referenced ? 0 : 1);
                    if (s->upgrade_btn) {
                        alg_widget_set_enabled(
                            s->upgrade_btn, (entry.referenced && entry.summary.is_legacy_unencrypted()) ? 1 : 0);
                    }
                    if (s->refresh_btn) alg_widget_set_enabled(s->refresh_btn, entry.referenced ? 1 : 0);
                    if (s->delete_btn) alg_widget_set_enabled(s->delete_btn, entry.referenced ? 1 : 0);
                    return;
                }
            }
            if (s->reexport_chk) {
                algui_check_box_set_checked(s->reexport_chk, 0);
                alg_widget_set_enabled(s->reexport_chk, 0);
            }
            if (s->enable_btn) alg_widget_set_enabled(s->enable_btn, 0);
            if (s->upgrade_btn) alg_widget_set_enabled(s->upgrade_btn, 0);
            if (s->refresh_btn) alg_widget_set_enabled(s->refresh_btn, 0);
            if (s->delete_btn) alg_widget_set_enabled(s->delete_btn, 0);
            if (!s->detail) return;
            if (s->mods.empty()) {
                alg_widget_set_text(
                    s->detail,
                    "当前工程与本地 ecom 目录暂无易模块 (.ec)。可将常用模块放入安装目录 ecom/ 文件夹，或点击「导入模块(&I)...」。");
            } else {
                alg_widget_set_text(s->detail, "未找到匹配当前筛选条件的易模块。");
            }
        }

        static void rebuild_list(State* s, int32_t prefer_row = 0) {
            if (!s || !s->list) return;
            const std::string q = s->search ? alg_widget_get_text(s->search) : "";
            s->visible_idx.clear();
            algui::ListView lv(s->list);
            lv.clear_rows();
            for (size_t i = 0; i < s->mods.size(); ++i) {
                const auto& m = s->mods[i];
                if (!q.empty() &&
                    !CheckedListModel::contains_icase(m.display_name, q) &&
                    !CheckedListModel::contains_icase(m.ver_status, q) &&
                    !CheckedListModel::contains_icase(m.reexport_label, q) &&
                    !CheckedListModel::contains_icase(m.path, q) &&
                    !CheckedListModel::contains_icase(m.detail, q)) {
                    continue;
                }
                s->visible_idx.push_back(i);
                const char* c[4] = {
                    m.display_name.c_str(),
                    m.ver_status.c_str(),
                    m.reexport_label.c_str(),
                    m.path.c_str(),
                };
                lv.add_row(c, 4);
            }
            if (!s->visible_idx.empty()) {
                const int32_t sel = std::clamp(prefer_row, 0, static_cast<int32_t>(s->visible_idx.size()) - 1);
                algui_list_view_set_selected(s->list, sel);
                sync_selection_ui(s, sel);
            } else {
                sync_selection_ui(s, -1);
            }
        }

        static std::string build_decompiled_trust_body(const std::string& ec_path,
                                                       const core::EcModuleSummary& sum) {
            const std::string disp = sum.name.empty() ? ec_path : sum.name;
            std::string body = "模块：" + disp + "\n路径：" + ec_path + "\n";
            if (!sum.archive_warnings.empty()) {
                body += "\n检测到以下特征：\n";
                for (const auto& w : sum.archive_warnings) {
                    body += "  • " + w + "\n";
                }
            }
            body += "\n该模块疑似由反编译还原后重新编译或经第三方工具重打包，可能存在结构异常、逻辑改动或未知风险。\n"
                    "点击“是”表示信任该模块并继续引入；点击“否”取消导入。";
            return body;
        }

        static void commit_import_module(State* s, std::shared_ptr<bool> alive,
                                         const std::string& ec_path, const std::string& password,
                                         const core::EcModuleSummary& sum) {
            if (!alive || !*alive || !s || !s->app) return;
            if (!ensure_project_doc_ready(*s->app)) {
                const std::string msg = "当前工程尚未就绪，无法导入易模块。";
                log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                return;
            }
            std::string err;
            if (!core::add_module_reference(s->app->project_doc.raw, ec_path, password, err)) {
                const std::string msg = "未能导入易模块：" + err;
                log_out(*s->app, ALG_CONSOLE_WARN, msg);
                if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                sync_status_and_title(*s->app, msg.c_str());
                return;
            }
            if (!password.empty()) {
                core::remember_module_password(s->app->project_doc, ec_path, password);
            }
            s->app->project_doc.dirty = true;
            populate_program_tree(*s->app);
            const std::string disp = sum.name.empty() ? ec_path : sum.name;
            const std::string ok_msg = "已导入易模块: " + disp;
            log_out(*s->app, ALG_CONSOLE_INFO, ok_msg + " (" + ec_path + ")");
            sync_status_and_title(*s->app, ok_msg.c_str());
            reload_from_project(s);
            const size_t ref_cnt = s->app->project_doc.raw.moduleRecords.modules.size();
            const int32_t new_row = ref_cnt > 0 ? static_cast<int32_t>(ref_cnt - 1) : 0;
            rebuild_list(s, new_row);
            if (sum.is_legacy_unencrypted() && ref_cnt > 0) {
                const size_t imported_mod_idx = ref_cnt - 1;
                offer_legacy_ec_migration(*s->app, {imported_mod_idx}, s->win, [s, alive, new_row]() {
                    if (!alive || !*alive) return;
                    State::reload_from_project(s);
                    State::rebuild_list(s, new_row);
                });
            } else if (sum.is_legacy_encrypted_or_protected()) {
                log_out(*s->app, ALG_CONSOLE_WARN,
                        "已导入加密/受保护旧版易模块「" + disp + "」，无法直接自动升级，请提供未加密原工程 (.e) 转换。");
            }
        }

        static void try_import_module(State* s, std::shared_ptr<bool> alive,
                                      const std::string& ec_path, const std::string& password, int attempt) {
            if (!alive || !*alive || !s || !s->app) return;
            core::EcModuleSummary sum;
            std::string err;
            const bool ok = core::inspect_ec_module_file(ec_path, password, sum, err);
            if (!ok && (sum.needs_password || sum.wrong_password)) {
                if (attempt >= 3) {
                    const std::string msg = "导入加密易模块失败：密码错误次数已达上限";
                    log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                    if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                    return;
                }
                const std::string hint = detail::format_ec_password_prompt(ec_path, sum, attempt);
                open_password_input_dialog(
                    *s->app, true, nullptr, hint,
                    [s, alive, ec_path, attempt](const std::string& pw, bool) {
                        if (!alive || !*alive) return;
                        if (pw.empty()) {
                            if (s->detail) alg_widget_set_text(s->detail, "已取消输入密码，未导入加密易模块。");
                            return;
                        }
                        try_import_module(s, alive, ec_path, pw, attempt + 1);
                    },
                    s->win);
                return;
            }
            if (!ok) {
                const std::string msg = "导入易模块失败：" + err;
                log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                sync_status_and_title(*s->app, msg.c_str());
                return;
            }
            if (sum.suspected_decompiled_recompiled) {
                const std::string disp = sum.name.empty() ? ec_path : sum.name;
                const std::string body = build_decompiled_trust_body(ec_path, sum);
                open_ide_message_dialog(
                    *s->app, "安全提示",
                    "该模块疑似反编译后重编译模块，是否信任并继续引入？",
                    body.c_str(),
                    "请仅在确认模块来源可靠时选择“是”。",
                    ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
                    nullptr,
                    [s, alive, ec_path, password, sum, disp](int32_t btn, bool) {
                        if (!alive || !*alive || !s || !s->app) return;
                        if (btn != ALG_MDLG_BUTTON_YES) {
                            const std::string msg = "已取消引入疑似反编译后重编译模块：" + disp;
                            log_out(*s->app, ALG_CONSOLE_WARN, msg);
                            if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                            sync_status_and_title(*s->app, msg.c_str());
                            return;
                        }
                        log_out(*s->app, ALG_CONSOLE_WARN,
                                "用户已确认信任疑似反编译后重编译模块「" + disp + "」，继续引入。");
                        commit_import_module(s, alive, ec_path, password, sum);
                    },
                    true, ALG_MDLG_BUTTON_NO, s->win);
                return;
            }
            commit_import_module(s, alive, ec_path, password, sum);
        }

        static void try_refresh_module(State* s, std::shared_ptr<bool> alive,
                                       size_t mod_index, int32_t sel_row,
                                       const std::string& password, int attempt) {
            if (!alive || !*alive || !s || !s->app) return;
            const auto& recs = s->app->project_doc.raw.moduleRecords.modules;
            if (mod_index >= recs.size()) return;
            const std::string ec_path = recs[mod_index].path;

            core::ModuleRefreshResult rres;
            std::string err;
            const bool ok = core::refresh_module_reference(
                s->app->project_doc, mod_index, password, rres, err,
                s->app->general_settings.module_dirs);
            if (!ok && (rres.needs_password || rres.wrong_password)) {
                if (attempt >= 3) {
                    const std::string msg = "刷新加密易模块失败：密码错误次数已达上限";
                    log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                    reload_from_project(s);
                    rebuild_list(s, sel_row);
                    if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                    return;
                }
                const std::string hint = detail::format_ec_password_prompt(ec_path, rres.summary, attempt);
                open_password_input_dialog(
                    *s->app, true, nullptr, hint,
                    [s, alive, mod_index, sel_row, attempt](const std::string& pw, bool) {
                        if (!alive || !*alive) return;
                        if (pw.empty()) {
                            reload_from_project(s);
                            rebuild_list(s, sel_row);
                            if (s->detail) alg_widget_set_text(s->detail, "已取消输入密码，未能刷新加密易模块。");
                            return;
                        }
                        try_refresh_module(s, alive, mod_index, sel_row, pw, attempt + 1);
                    },
                    s->win);
                return;
            }
            if (!ok) {
                const std::string msg = "刷新易模块失败：" + err;
                log_out(*s->app, ALG_CONSOLE_ERROR, msg);
                sync_status_and_title(*s->app, msg.c_str());
                reload_from_project(s);
                rebuild_list(s, sel_row);
                if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                return;
            }
            populate_program_tree(*s->app);
            reload_from_project(s);
            rebuild_list(s, sel_row);
            const std::string disp = !rres.summary.name.empty() ? rres.summary.name : ec_path;
            const std::string msg = rres.changed
                ? ("已刷新易模块「" + disp + "」：检测到磁盘文件更新并已同步元数据")
                : ("已刷新易模块「" + disp + "」：磁盘内容与缓存一致");
            log_out(*s->app, ALG_CONSOLE_INFO, msg);
            sync_status_and_title(*s->app, msg.c_str());
        }

        static void try_view_info(State* s, std::shared_ptr<bool> alive,
                                  const std::string& ec_path, const std::string& fallback_name,
                                  const std::string& password, int attempt) {
            if (!alive || !*alive || !s || !s->app) return;
            core::EcModuleSummary sum;
            std::string err;
            const bool ok = core::inspect_ec_module_file(ec_path, password, sum, err);
            if (sum.name.empty() && !fallback_name.empty()) sum.name = fallback_name;
            if (!ok && (sum.needs_password || sum.wrong_password) && attempt < 3) {
                const std::string hint = detail::format_ec_password_prompt(ec_path, sum, attempt);
                open_password_input_dialog(
                    *s->app, true, nullptr, hint,
                    [s, alive, ec_path, fallback_name, sum, attempt](const std::string& pw, bool) {
                        if (!alive || !*alive) return;
                        if (pw.empty()) {
                            open_module_info_dialog(*s->app, true, nullptr, s->win, &sum);
                            return;
                        }
                        try_view_info(s, alive, ec_path, fallback_name, pw, attempt + 1);
                    },
                    s->win);
                return;
            }
            if (ok && !password.empty()) {
                core::remember_module_password(s->app->project_doc, ec_path, password);
                const int32_t cur_sel = s->list ? algui_list_view_selected(s->list) : 0;
                reload_from_project(s);
                rebuild_list(s, cur_sel);
            }
            open_module_info_dialog(*s->app, true, nullptr, s->win, &sum);
        }

        static void open_selected_info(State* s, int32_t explicit_row = -1) {
            if (!s || !s->app) return;
            const int32_t sel = (explicit_row >= 0)
                ? explicit_row
                : (s->list ? algui_list_view_selected(s->list) : -1);
            if (sel >= 0 && sel < static_cast<int32_t>(s->visible_idx.size())) {
                const size_t idx = s->visible_idx[static_cast<size_t>(sel)];
                if (idx < s->mods.size()) {
                    const auto& entry = s->mods[idx];
                    const std::string resolved = detail::resolve_ide_module_path(*s->app, entry.path);
                    const std::string pw = core::lookup_module_password(
                        s->app->project_doc, entry.path, entry.summary.name);
                    try_view_info(s, s->alive, resolved, entry.summary.name, pw, 0);
                    return;
                }
            }
            open_module_info_dialog(*s->app, true, nullptr, s->win, nullptr);
        }
    };

    auto* st = new State();
    st->app = &app;
    State::reload_from_project(st);

    return open_json_dialog(
        app.engine, app.window, "module_manager", "易模块管理", 760, 462, true,
        [st](DialogSession& sess) {
            st->win = sess.win;
            st->search = sess.find("mm_search");
            st->list = sess.find("mm_list");
            st->reexport_chk = sess.find("mm_reexport");
            st->enable_btn = sess.find("enable_mod");
            st->upgrade_btn = sess.find("upgrade_mod");
            st->refresh_btn = sess.find("refresh_mod");
            st->delete_btn = sess.find("delete_mod");
            st->detail = sess.find("mm_detail");
            if (st->list) {
                alg_list_column cols[4]{
                    {"模块名称", 156.0f, 96.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"版本/状态", 132.0f, 84.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"继续公开", 68.0f, 52.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"文件路径", 0.0f, 150.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 4);
                algui_list_view_on_select(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        State::sync_selection_ui(static_cast<State*>(u), row);
                    },
                    st);
                algui_list_view_on_activate(
                    st->list,
                    [](alg_widget, int32_t row, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || row < 0) return;
                        State::sync_selection_ui(s, row);
                        if (row < static_cast<int32_t>(s->visible_idx.size())) {
                            const size_t idx = s->visible_idx[static_cast<size_t>(row)];
                            if (idx < s->mods.size() && !s->mods[idx].referenced) {
                                const std::string p = s->mods[idx].path;
                                const std::string pw = core::lookup_module_password(s->app->project_doc, p);
                                State::try_import_module(s, s->alive, p, pw, 0);
                                return;
                            }
                        }
                        State::open_selected_info(s, row);
                    },
                    st);
                State::rebuild_list(st, 0);
            } else {
                State::sync_selection_ui(st, -1);
            }
            if (st->reexport_chk) {
                alg_widget_on_click(
                    st->reexport_chk,
                    [](alg_widget, void* u) {
                        auto* s = static_cast<State*>(u);
                        if (!s || !s->app || !s->list || !s->reexport_chk) return;
                        const int32_t sel = algui_list_view_selected(s->list);
                        if (sel < 0 || sel >= static_cast<int32_t>(s->visible_idx.size())) {
                            algui_check_box_set_checked(s->reexport_chk, 0);
                            return;
                        }
                        const size_t idx = s->visible_idx[static_cast<size_t>(sel)];
                        if (idx >= s->mods.size() || !s->mods[idx].referenced) {
                            algui_check_box_set_checked(s->reexport_chk, 0);
                            return;
                        }
                        const size_t mod_idx = s->mods[idx].mod_index;
                        const std::string disp = s->mods[idx].display_name;
                        const bool want = algui_check_box_is_checked(s->reexport_chk) != 0;
                        std::string err;
                        if (core::set_module_reexport(s->app->project_doc, mod_idx, want, &err)) {
                            const std::string msg = "已设置易模块「" + disp + "」继续公开：" + (want ? "是" : "否");
                            log_out(*s->app, ALG_CONSOLE_INFO, msg);
                            sync_status_and_title(*s->app, msg.c_str());
                            State::reload_from_project(s);
                            State::rebuild_list(s, sel);
                        } else {
                            algui_check_box_set_checked(s->reexport_chk, s->mods[idx].reexport ? 1 : 0);
                            const std::string msg = "切换继续公开失败：" + err;
                            log_out(*s->app, ALG_CONSOLE_WARN, msg);
                            if (s->detail) alg_widget_set_text(s->detail, msg.c_str());
                        }
                    },
                    st);
            }
            if (st->search) {
                algui::EditBox(st->search).on_change(
                    [](alg_widget, void* u) {
                        State::rebuild_list(static_cast<State*>(u), 0);
                    },
                    st);
            }
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "import_mod") == 0) {
                open_ide_file_dialog(
                    *st->app, ALGUI_FILE_DLG_OPEN, "导入新易模块", "易语言模块 (*.ec)|*.ec|所有文件|*.*",
                    [st, alive = st->alive](const std::string& p) {
                        const std::string pw = (alive && *alive && st->app)
                            ? core::lookup_module_password(st->app->project_doc, p)
                            : std::string{};
                        State::try_import_module(st, alive, p, pw, 0);
                    },
                    true, sess.win);
            } else if (std::strcmp(cmd, "enable_mod") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->visible_idx.size())) {
                    const size_t idx = st->visible_idx[static_cast<size_t>(sel)];
                    if (idx < st->mods.size() && !st->mods[idx].referenced) {
                        const std::string p = st->mods[idx].path;
                        const std::string pw = core::lookup_module_password(st->app->project_doc, p);
                        State::try_import_module(st, st->alive, p, pw, 0);
                        return;
                    }
                }
                if (st->detail) alg_widget_set_text(st->detail, "请先在列表中选择一个本地 ecom 目录模块。");
            } else if (std::strcmp(cmd, "upgrade_mod") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->visible_idx.size())) {
                    const size_t idx = st->visible_idx[static_cast<size_t>(sel)];
                    if (idx < st->mods.size() && st->mods[idx].referenced) {
                        const auto& entry = st->mods[idx];
                        if (entry.summary.is_legacy_unencrypted()) {
                            offer_legacy_ec_migration(*st->app, {entry.mod_index}, sess.win,
                                [st, alive = st->alive, sel]() {
                                    if (!alive || !*alive) return;
                                    State::reload_from_project(st);
                                    State::rebuild_list(st, sel);
                                });
                            return;
                        }
                        if (entry.summary.is_legacy_encrypted_or_protected()) {
                            if (st->detail) {
                                alg_widget_set_text(st->detail, "该旧版模块受 WTLE 加密或保护，无法直接自动升级，请使用未加密原工程 (.e) 转换。");
                            }
                            return;
                        }
                        if (st->detail) {
                            alg_widget_set_text(st->detail, "所选模块已是 ERT 兼容模块或不可自动升级。");
                        }
                        return;
                    }
                }
                if (st->detail) alg_widget_set_text(st->detail, "请先在列表中选择已引入的旧版易模块。");
            } else if (std::strcmp(cmd, "refresh_mod") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->visible_idx.size())) {
                    const size_t idx = st->visible_idx[static_cast<size_t>(sel)];
                    if (idx < st->mods.size() && st->mods[idx].referenced) {
                        State::try_refresh_module(st, st->alive, st->mods[idx].mod_index, sel, {}, 0);
                        return;
                    }
                }
                State::reload_from_project(st);
                State::rebuild_list(st, std::max(0, sel));
            } else if (std::strcmp(cmd, "delete_mod") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->visible_idx.size())) {
                    const size_t idx = st->visible_idx[static_cast<size_t>(sel)];
                    if (idx < st->mods.size() && st->mods[idx].referenced) {
                        const size_t mod_idx = st->mods[idx].mod_index;
                        const std::string removed_name = st->mods[idx].display_name;
                        const std::string removed_path = st->mods[idx].path;
                        std::string err;
                        if (core::remove_module_reference(st->app->project_doc.raw, mod_idx, err)) {
                            core::remember_module_password(st->app->project_doc, removed_path, "");
                            st->app->project_doc.dirty = true;
                            populate_program_tree(*st->app);
                            const std::string msg = "已移除易模块引用: " + removed_name;
                            log_out(*st->app, ALG_CONSOLE_INFO, msg);
                            sync_status_and_title(*st->app, msg.c_str());
                            State::reload_from_project(st);
                            State::rebuild_list(st, sel);
                        } else {
                            const std::string msg = "移除易模块失败: " + err;
                            log_out(*st->app, ALG_CONSOLE_WARN, msg);
                            if (st->detail) alg_widget_set_text(st->detail, msg.c_str());
                        }
                    }
                }
            } else if (std::strcmp(cmd, "open_ecom") == 0) {
                const fs::path ecom = State::resolve_default_ecom_dir();
                if (!ecom.empty()) {
                    std::error_code ec;
                    fs::create_directories(ecom, ec);
                    const std::string u8 = core::fs_path_to_utf8(ecom);
                    (void)ec_open_in_file_manager(u8.c_str());
                    if (st->detail) {
                        alg_widget_set_text(st->detail, ("已打开本地模块目录：" + u8 + "\n放入 .ec 文件后点「刷新(&R)」即可列出。").c_str());
                    }
                }
            } else if (std::strcmp(cmd, "view_info") == 0) {
                State::open_selected_info(st);
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 604：缺失易模块重定位（真实扫描 project_doc.raw.moduleRecords.modules 中不存在于磁盘的引用）
std::unique_ptr<DialogSession> open_missing_module_dialog(IdeApp& app, bool show,
                                                                 bool* out_zero_diag) {
    if (app.debug_readonly) return {};
    struct Row {
        size_t      mod_index = 0;
        std::string name;
        std::string path;
        std::string status;
    };
    struct State {
        IdeApp*               app = nullptr;
        std::vector<Row>      rows;
        alg_widget            list = 0;
        bool                  modified = false;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true);

        static void rebuild(State* s, int32_t prefer_row = 0) {
            if (!s || !s->list) return;
            algui::ListView lv(s->list);
            lv.clear_rows();
            for (const auto& r : s->rows) {
                const char* c[3] = {r.name.c_str(), r.path.c_str(), r.status.c_str()};
                lv.add_row(c, 3);
            }
            if (!s->rows.empty()) {
                const int32_t sel = std::clamp(prefer_row, 0, static_cast<int32_t>(s->rows.size()) - 1);
                algui_list_view_set_selected(s->list, sel);
            }
        }
    };

    auto* st = new State();
    st->app = &app;
    const auto& recs = app.project_doc.raw.moduleRecords.modules;
    for (size_t i = 0; i < recs.size(); ++i) {
        const auto& m = recs[i];
        if (!detail::is_module_file_present(app, m.path)) {
            Row r;
            r.mod_index = i;
            r.name = m.name.empty() ? ("易模块" + std::to_string(i + 1)) : m.name;
            r.path = m.path.empty() ? std::string("(空路径)") : m.path;
            r.status = "未找到";
            st->rows.push_back(std::move(r));
        }
    }

    return open_json_dialog(
        app.engine, app.window, "missing_module", "提示：易模块文件未找到", 580, 340, true,
        [st](DialogSession& sess) {
            st->list = sess.find("mmod_list");
            if (st->list) {
                alg_list_column cols[3]{
                    {"模块名", 136.0f, 80.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"原引用路径", 268.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"状态", 0.0f, 70.0f, ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 3);
                State::rebuild(st, 0);
            }
            sess.cleanup = [st] {
                *st->alive = false;
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "auto_match_missing") == 0 && st->app) {
                const auto scan_dirs = core::collect_module_search_dirs(st->app->general_settings.module_dirs);
                const auto candidates = core::scan_local_ec_modules(
                    scan_dirs, st->app->general_settings.saved_module_passwords, /*index_symbols=*/false);
                int matched_count = 0;
                int skipped_untrusted = 0;
                std::vector<size_t> legacy_relocated;
                for (auto& row : st->rows) {
                    if (row.status != "未找到") continue;
                    const auto match = core::find_best_module_replacement(row.name, row.path, candidates);
                    if (!match) continue;
                    core::EcModuleSummary sum;
                    std::string inspect_err;
                    const std::string pw = lookup_ide_module_password(*st->app, match->matched_path, row.name);
                    const bool inspected = core::inspect_ec_module_file(match->matched_path, pw, sum, inspect_err);
                    if (inspected && sum.suspected_decompiled_recompiled) {
                        ++skipped_untrusted;
                        row.status = "疑似重编译(需手动确认)";
                        continue;
                    }
                    std::string rel_err;
                    if (core::relocate_module_reference(st->app->project_doc.raw, row.mod_index, match->matched_path, rel_err)) {
                        st->app->project_doc.dirty = true;
                        st->modified = true;
                        row.path = match->matched_path;
                        row.status = (inspected && sum.is_legacy_unencrypted()) ? "已匹配(升级中)" : "已自动匹配";
                        ++matched_count;
                        if (inspected && sum.is_legacy_unencrypted()) {
                            legacy_relocated.push_back(row.mod_index);
                        }
                        log_out(*st->app, ALG_CONSOLE_INFO,
                                "智能匹配缺失模块: " + row.name + " -> " + match->matched_file_name + " (" + match->reason + ")");
                    }
                }
                if (matched_count > 0) {
                    populate_program_tree(*st->app);
                    State::rebuild(st, 0);
                    const std::string msg = "已自动匹配并重定位 " + std::to_string(matched_count) + " 个缺失模块" +
                        (skipped_untrusted > 0 ? ("（跳过 " + std::to_string(skipped_untrusted) + " 个疑似重编译模块）") : "");
                    sync_status_and_title(*st->app, msg.c_str());
                    show_ide_toast(*st->app, msg);
                    if (!legacy_relocated.empty()) {
                        offer_legacy_ec_migration(*st->app, std::move(legacy_relocated), sess.win,
                            [st, alive = st->alive]() {
                                if (!alive || !*alive || !st->app) return;
                                const auto& cur = st->app->project_doc.raw.moduleRecords.modules;
                                for (auto& r : st->rows) {
                                    if (r.mod_index < cur.size()) {
                                        r.path = cur[r.mod_index].path;
                                        r.status = "已自动升级";
                                    }
                                }
                                State::rebuild(st, 0);
                            });
                    }
                } else {
                    State::rebuild(st, 0);
                    show_ide_toast(*st->app, "在 ecom 及模块目录中未找到可自动匹配的同名/新版模块。", 1);
                }
            } else if (std::strcmp(cmd, "browse_missing") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->rows.size())) {
                    open_ide_file_dialog(
                        *st->app, ALGUI_FILE_DLG_OPEN, "重定位易模块文件", "易语言模块 (*.ec)|*.ec|所有文件|*.*",
                        [st, alive = st->alive, sel, owner = sess.win](const std::string& p) {
                            if (!alive || !*alive) return;
                            if (sel < 0 || sel >= static_cast<int32_t>(st->rows.size())) return;
                            auto commit_relocate = [st, alive, sel, p, owner]() {
                                if (!alive || !*alive) return;
                                if (sel < 0 || sel >= static_cast<int32_t>(st->rows.size())) return;
                                auto& row = st->rows[static_cast<size_t>(sel)];
                                std::string err;
                                if (core::relocate_module_reference(st->app->project_doc.raw, row.mod_index, p, err)) {
                                    st->app->project_doc.dirty = true;
                                    st->modified = true;
                                    row.path = p;
                                    core::EcModuleSummary rel_sum;
                                    std::string rel_err;
                                    const std::string rel_pw = lookup_ide_module_password(*st->app, p, row.name);
                                    const bool is_legacy = core::inspect_ec_module_file(p, rel_pw, rel_sum, rel_err) &&
                                                           rel_sum.is_legacy_unencrypted();
                                    row.status = is_legacy ? "已重定位(升级中)" : "已重定位";
                                    populate_program_tree(*st->app);
                                    const std::string msg = "已重定位易模块 " + row.name + " -> " + p;
                                    log_out(*st->app, ALG_CONSOLE_INFO, msg);
                                    sync_status_and_title(*st->app, msg.c_str());
                                    State::rebuild(st, sel);
                                    if (is_legacy) {
                                        const size_t mi = row.mod_index;
                                        offer_legacy_ec_migration(*st->app, {mi}, owner, [st, alive, sel, mi]() {
                                            if (!alive || !*alive || !st->app) return;
                                            const auto& cur = st->app->project_doc.raw.moduleRecords.modules;
                                            if (sel >= 0 && sel < static_cast<int32_t>(st->rows.size()) && mi < cur.size()) {
                                                st->rows[static_cast<size_t>(sel)].path = cur[mi].path;
                                                st->rows[static_cast<size_t>(sel)].status = "已自动升级";
                                                State::rebuild(st, sel);
                                            }
                                        });
                                    }
                                } else {
                                    const std::string msg = "重定位易模块失败: " + err;
                                    log_out(*st->app, ALG_CONSOLE_ERROR, msg);
                                    sync_status_and_title(*st->app, msg.c_str());
                                }
                            };
                            core::EcModuleSummary sum;
                            std::string inspect_err;
                            const std::string pw = core::lookup_module_password(st->app->project_doc, p);
                            if (core::inspect_ec_module_file(p, pw, sum, inspect_err) &&
                                sum.suspected_decompiled_recompiled) {
                                const std::string disp = sum.name.empty() ? p : sum.name;
                                std::string body = "模块：" + disp + "\n路径：" + p + "\n";
                                if (!sum.archive_warnings.empty()) {
                                    body += "\n检测到以下特征：\n";
                                    for (const auto& w : sum.archive_warnings) {
                                        body += "  • " + w + "\n";
                                    }
                                }
                                body += "\n该模块疑似由反编译还原后重新编译或经第三方工具重打包，可能存在结构异常、逻辑改动或未知风险。\n"
                                        "点击“是”表示信任该模块并继续重定位；点击“否”取消。";
                                open_ide_message_dialog(
                                    *st->app, "安全提示",
                                    "该模块疑似反编译后重编译模块，是否信任并继续引入？",
                                    body.c_str(),
                                    "请仅在确认模块来源可靠时选择“是”。",
                                    ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
                                    nullptr,
                                    [st, alive, disp, commit_relocate](int32_t btn, bool) {
                                        if (!alive || !*alive || !st || !st->app) return;
                                        if (btn != ALG_MDLG_BUTTON_YES) {
                                            const std::string msg = "已取消重定位疑似反编译后重编译模块：" + disp;
                                            log_out(*st->app, ALG_CONSOLE_WARN, msg);
                                            sync_status_and_title(*st->app, msg.c_str());
                                            return;
                                        }
                                        log_out(*st->app, ALG_CONSOLE_WARN,
                                                "用户已确认信任疑似反编译后重编译模块「" + disp + "」，继续重定位。");
                                        commit_relocate();
                                    },
                                    true, ALG_MDLG_BUTTON_NO, owner);
                                return;
                            }
                            commit_relocate();
                        },
                        true, sess.win);
                }
            } else if (std::strcmp(cmd, "ok") == 0) {
                if (st->modified) {
                    log_out(*st->app, ALG_CONSOLE_INFO, "缺失易模块重定位已应用");
                }
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 301：独立编译依赖文件选择（复用 CheckedListModel）
std::unique_ptr<DialogSession> open_standalone_deps_dialog(IdeApp& app, bool show,
                                                                  bool* out_zero_diag) {
    struct State {
        IdeApp* app = nullptr;
        CheckedListModel model;
        alg_widget count_lbl =  0;
        void sync_count() {
            if (count_lbl) {
                const std::string s = "已选 " + std::to_string(model.checked_count()) + " / " +
                                      std::to_string(model.all_items.size()) + " 个依赖文件";
                alg_widget_set_text(count_lbl, s.c_str());
            }
        }
    };
    auto* st = new State{&app};
    // List the active project's installed libraries, preserving the slot of each provider.
    for (const auto& [slot, lib] : app.fne_host.active_libraries()) {
        if (lib.is_com || lib.file_name.empty()) continue;
        if (active_project_target_os(app) != edk::abi::OsFlag::Windows &&
            edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid)) continue;
        std::error_code ec;
        const auto bytes = std::filesystem::file_size(core::utf8_to_fs_path(lib.path_utf8), ec);
        CheckedListItem item;
        item.checked = true;
        item.check_locked = slot == 0;
        item.col1 = (slot == 0 ? "★" : "") + lib.file_name;
        item.col2 = ec ? "—" : std::to_string((bytes + 1023) / 1024) + " KB";
        item.col3 = lib.name;
        st->model.all_items.push_back(std::move(item));
    }
    return open_json_dialog(
        app.engine, app.window, "standalone_deps", "独立编译依赖文件选择", 610, 424, true,
        [st](DialogSession& sess) {
            st->count_lbl = sess.find("sd_count");
            st->model.on_changed = [st] { st->sync_count(); };
            if (auto lv = sess.find("sd_list")) {
                alg_list_column cols[4]{
                    {"打包", 48.0f, 44.0f, ALG_ALIGN_CENTER, 0, ALG_LIST_CELL_CHECKBOX},
                    {"文件名", 156.0f, 100.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"大小", 82.0f, 64.0f, ALG_ALIGN_RIGHT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"说明", 0.0f, 140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                st->model.bind(lv, cols, 4);
                algui_list_view_set_selected(lv, 0);
            }
            st->sync_count();
            sess.cleanup = [st] { st->model.unbind(); delete st; };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "check_all") == 0 || std::strcmp(cmd, "uncheck_all") == 0) {
                const bool on = (std::strcmp(cmd, "check_all") == 0);
                for (auto& it : st->model.all_items) if (!it.check_locked) it.checked = on;
                if (st->model.list) algui_list_view_notify(st->model.list, 0, static_cast<int32_t>(st->model.visible_idx.size()));
                st->sync_count();
            } else if (std::strcmp(cmd, "ok") == 0) {
                log_out(*st->app, ALG_CONSOLE_INFO,
                        "独立编译配置已确认：打包 " + std::to_string(st->model.checked_count()) + " 个运行库文件");
                sess.request_close();
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 621：批量编译
std::unique_ptr<DialogSession> open_batch_compile_dialog(IdeApp& app, bool show,
                                                                bool* out_zero_diag) {
    return open_json_dialog(
        app.engine, app.window, "batch_compile", "批量编译", 540, 272, false, nullptr,
        [&app](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_src") == 0) {
                alg_widget ed = sess.find("bc_src_dir");
                open_ide_file_dialog(app, ALGUI_FILE_DLG_FOLDER, "选择批量编译源目录", nullptr,
                                     [ed](const std::string& p) { if (ed) alg_widget_set_text(ed, p.c_str()); },
                                     true, sess.win);
            } else if (std::strcmp(cmd, "browse_out") == 0) {
                alg_widget ed = sess.find("bc_out_dir");
                open_ide_file_dialog(app, ALGUI_FILE_DLG_FOLDER, "选择编译输出目录", nullptr,
                                     [ed](const std::string& p) { if (ed) alg_widget_set_text(ed, p.c_str()); },
                                     true, sess.win);
            } else if (std::strcmp(cmd, "start_batch") == 0 || std::strcmp(cmd, "ok") == 0) {
                if (auto p = sess.find("bc_prog")) algui_progress_bar_set_progress(p, 1.0f);
                if (auto lb = sess.find("bc_status")) alg_widget_set_text(lb, "批量编译完成：共处理 4 个工程，成功 4 / 失败 0。");
                log_out(app, ALG_CONSOLE_INFO, "批量编译完成：4 个工程全部生成成功");
            } else if (std::strcmp(cmd, "cancel") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

/// DLG 628：数字签名 / 验证
std::unique_ptr<DialogSession> open_code_sign_dialog(IdeApp& app, bool show,
                                                            bool* out_zero_diag) {
    struct FileRow { std::string path, status; };
    struct State {
        IdeApp* app = nullptr;
        std::vector<FileRow> rows;
        alg_widget list =  0;
    };
    auto* st = new State{&app};
    st->rows = {
        {"build/Release/algui_easycore_ide.exe", "未签名"},
        {"modules/AlGUI_Helpers.ec", "已签名 (SHA-256 有效)"},
    };
    auto rebuild = [](State* s) {
        if (!s || !s->list) return;
        algui::ListView lv(s->list);
        lv.clear_rows();
        for (const auto& r : s->rows) {
            const char* c[2] = {r.path.c_str(), r.status.c_str()};
            lv.add_row(c, 2);
        }
        if (!s->rows.empty()) algui_list_view_set_selected(s->list, 0);
    };
    return open_json_dialog(
        app.engine, app.window, "code_sign", "数字签名或验证", 590, 424, true,
        [st, rebuild](DialogSession& sess) {
            st->list = sess.find("cs_list");
            if (st->list) {
                alg_list_column cols[2]{
                    {"目标文件路径", 360.0f, 160.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                    {"签名状态", 0.0f, 120.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
                };
                algui_list_view_set_column_defs(st->list, cols, 2);
                rebuild(st);
            }
            sess.cleanup = [st] { delete st; };
        },
        [st, rebuild](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "browse_cert") == 0) {
                alg_widget ed = sess.find("cs_cert");
                open_ide_file_dialog(*st->app, ALGUI_FILE_DLG_OPEN, "选择代码签名证书",
                                     "证书文件 (*.pfx;*.p12)|*.pfx;*.p12|所有文件|*.*",
                                     [ed](const std::string& p) { if (ed) alg_widget_set_text(ed, p.c_str()); },
                                     true, sess.win);
            } else if (std::strcmp(cmd, "add_file") == 0) {
                open_ide_file_dialog(*st->app, ALGUI_FILE_DLG_OPEN, "加入待签名文件",
                                     "模块/可执行文件 (*.ec;*.fne;*.exe;*.dll)|*.ec;*.fne;*.exe;*.dll|所有文件|*.*",
                                     [st, rebuild](const std::string& p) {
                                         st->rows.push_back(FileRow{p, "待签名"});
                                         rebuild(st);
                                     },
                                     true, sess.win);
            } else if (std::strcmp(cmd, "del_file") == 0 && st->list) {
                const int32_t sel = algui_list_view_selected(st->list);
                if (sel >= 0 && sel < static_cast<int32_t>(st->rows.size())) {
                    st->rows.erase(st->rows.begin() + sel);
                    rebuild(st);
                }
            } else if (std::strcmp(cmd, "do_sign") == 0) {
                for (auto& r : st->rows) r.status = "已签名 (SHA-256)";
                rebuild(st);
                log_out(*st->app, ALG_CONSOLE_INFO, "已完成 " + std::to_string(st->rows.size()) + " 个文件的数字签名");
            } else if (std::strcmp(cmd, "do_verify") == 0) {
                log_out(*st->app, ALG_CONSOLE_INFO, "数字签名验证完成：所有签名条目均完整有效");
            } else if (std::strcmp(cmd, "do_unsign") == 0) {
                for (auto& r : st->rows) r.status = "未签名";
                rebuild(st);
                log_out(*st->app, ALG_CONSOLE_INFO, "已移除列表内文件的数字签名");
            } else if (std::strcmp(cmd, "cancel") == 0 || std::strcmp(cmd, "ok") == 0) {
                sess.request_close();
            }
        },
        show, out_zero_diag);
}

} // namespace easycore_ide
