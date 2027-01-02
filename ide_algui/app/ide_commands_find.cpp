#include "ide_commands_internal.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

// ---- 代码页查找替换栏 / 匹配高亮 / 单步与批量替换命令 --------------------------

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

namespace commands_detail {

alg_widget ensure_code_editor_for_find(IdeApp& app, alg_widget ed) {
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

} // namespace commands_detail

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
    alg_widget ed = commands_detail::ensure_code_editor_for_find(app, 0);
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
    ed = commands_detail::ensure_code_editor_for_find(app, ed);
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
    if (is_debug_readonly(app)) return false;
    if (query.empty()) return false;
    if (app.safe_view_only) {
        sync_status_and_title(app, "安全查看模式下禁止替换代码内容");
        return false;
    }
    ed = commands_detail::ensure_code_editor_for_find(app, ed);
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
    if (is_debug_readonly(app)) return 0;
    if (query.empty()) return 0;
    if (app.safe_view_only) {
        sync_status_and_title(app, "安全查看模式下禁止全部替换");
        return 0;
    }
    ed = commands_detail::ensure_code_editor_for_find(app, ed);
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

} // namespace easycore_ide
