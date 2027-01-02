#include "ide_app.hpp"
#include "dialogs_ide.h"
#include "ide_core/ide_text_utils.hpp"

#include <unordered_set>

namespace easycore_ide {

namespace {

bool s_applying_smart_var = false;
bool s_smart_var_prompt_active = false;

bool is_plain_statement_for_smart_var(std::string_view stmt_text) noexcept {
    const std::string_view t = core::trim_ascii_sv(stmt_text);
    if (t.empty()) return false;
    // 条件判断里的名称属于编译宏，不能提示创建同名局部变量。
    const auto name = t.substr(0, t.find_first_of(" \t("));
    if (name == "条件判断" || name == "条件判断开始" ||
        name.starts_with("条件判断（") || name.starts_with("条件判断开始（")) return false;
    if (t.front() == '\'' || t.front() == '.' || t.starts_with("//") ||
        t.starts_with("‘") || t.starts_with("’") || t.starts_with("．")) {
        return false;
    }
    return true;
}

std::unordered_set<std::string> collect_open_extra_decl_names(const IdeApp& app) {
    std::unordered_set<std::string> out;
    for (const auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Code || !d.editor) continue;
        if (d.key != "code:globals" && d.key != "code:datatypes" &&
            d.key != "code:dll" && d.key != "code:constants") {
            continue;
        }
        const int32_t rc = algui_code_editor_row_count(d.editor);
        for (int32_t r = 0; r < rc; ++r) {
            const int32_t dk = algui_code_editor_row_decl_kind(d.editor, r);
            if (dk == ALGUI_CODE_DECL_GLOBAL || dk == ALGUI_CODE_DECL_DATA_TYPE ||
                dk == ALGUI_CODE_DECL_DLL_CMD || dk == ALGUI_CODE_DECL_CONSTANT) {
                if (const char* nm = algui_code_editor_cell_text(d.editor, r, 0)) {
                    const std::string_view t = core::trim_ascii_sv(nm);
                    if (!t.empty()) out.emplace(t);
                }
            }
        }
    }
    return out;
}

size_t clamped_utf8_char_len(std::string_view sv, size_t pos) noexcept {
    if (pos >= sv.size()) return 0u;
    return std::min(core::utf8_char_len(static_cast<unsigned char>(sv[pos])), sv.size() - pos);
}

bool is_epl_ident_char_at(std::string_view sv, size_t pos, size_t& out_len) noexcept {
    out_len = clamped_utf8_char_len(sv, pos);
    if (out_len == 0u) return false;
    const unsigned char c = static_cast<unsigned char>(sv[pos]);
    if (out_len == 1u) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_';
    }
    const std::string_view ch = sv.substr(pos, out_len);
    static constexpr std::string_view kPuncts[] = {
        "（", "）", "【", "】", "［", "］", "，", "．",
        "＝", "＋", "－", "×", "÷", "＞", "＜", "≠",
        "≥", "≤", "≈", "“", "”", "‘", "’", "　", "、",
        "；", "：", "！", "？", "《", "》"
    };
    for (std::string_view p : kPuncts) {
        if (ch == p) return false;
    }
    return true;
}

std::string replace_identifier_in_statement_line(std::string_view line,
                                                 std::string_view old_ident,
                                                 std::string_view new_ident) {
    if (old_ident.empty() || old_ident == new_ident) return std::string(line);
    std::string out;
    out.reserve(line.size());
    bool in_ascii_str = false;
    int cn_str_depth = 0;
    bool in_date = false;
    size_t i = 0u;
    while (i < line.size()) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (in_ascii_str) {
            out.push_back(line[i]);
            if (c == '"') in_ascii_str = false;
            ++i;
            continue;
        }
        if (cn_str_depth > 0) {
            if (line.substr(i).starts_with("“")) {
                out.append("“");
                ++cn_str_depth;
                i += 3u;
            } else if (line.substr(i).starts_with("”")) {
                out.append("”");
                --cn_str_depth;
                i += 3u;
            } else {
                const size_t cl = clamped_utf8_char_len(line, i);
                out.append(line.data() + i, cl);
                i += cl;
            }
            continue;
        }
        if (in_date) {
            out.push_back(line[i]);
            if (c == ']') in_date = false;
            ++i;
            continue;
        }
        if (c == '\'' || (c == '/' && i + 1u < line.size() && line[i + 1u] == '/') ||
            line.substr(i).starts_with("‘") || line.substr(i).starts_with("’")) {
            out.append(line.data() + i, line.size() - i);
            break;
        }
        if (c == '"') {
            in_ascii_str = true;
            out.push_back('"');
            ++i;
            continue;
        }
        if (line.substr(i).starts_with("“")) {
            cn_str_depth = 1;
            out.append("“");
            i += 3u;
            continue;
        }
        if (c == '[') {
            // 仅日期字面量 `[...]` 跳过；下标 `[expr]` 内标识符仍需替换
            const size_t close = line.find(']', i + 1u);
            if (close != std::string_view::npos) {
                const std::string_view inside = line.substr(i + 1u, close - i - 1u);
                if (inside.find("年") != std::string_view::npos || inside.find('-') != std::string_view::npos) {
                    in_date = true;
                    out.push_back('[');
                    ++i;
                    continue;
                }
            }
        }

        if (i + old_ident.size() <= line.size() &&
            line.substr(i, old_ident.size()) == old_ident) {
            // 左边界不能是标识符字符、#、&、.、．
            bool left_ok = true;
            if (i > 0u) {
                const size_t p = core::utf8_prev_cp(line, i);
                size_t pl = 0u;
                const std::string_view prev_ch = line.substr(p, i - p);
                if (is_epl_ident_char_at(line, p, pl) || prev_ch == "#" || prev_ch == "&" ||
                    prev_ch == "." || prev_ch == "．") {
                    left_ok = false;
                }
            }
            // 右边界不能是标识符字符，且后随空白后不能直接是 ( / （（调用名不替换）
            bool right_ok = true;
            const size_t after = i + old_ident.size();
            if (after < line.size()) {
                size_t nl = 0u;
                if (is_epl_ident_char_at(line, after, nl)) {
                    right_ok = false;
                } else {
                    size_t ws = after;
                    while (ws < line.size() && (line[ws] == ' ' || line[ws] == '\t')) ++ws;
                    if (ws < line.size() && (line[ws] == '(' || line.substr(ws).starts_with("（"))) {
                        right_ok = false;
                    }
                }
            }
            if (left_ok && right_ok) {
                out.append(new_ident.data(), new_ident.size());
                i += old_ident.size();
                continue;
            }
        }
        const size_t cl = clamped_utf8_char_len(line, i);
        out.append(line.data() + i, cl);
        i += cl;
    }
    return out;
}

std::string join_source_lines(const std::vector<std::string>& lines) {
    std::string out;
    size_t total = 0u;
    for (const auto& l : lines) total += l.size() + 1u;
    out.reserve(total);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0u) out.push_back('\n');
        out.append(lines[i]);
    }
    if (out.empty() || out.back() != '\n') out.push_back('\n');
    return out;
}

std::string extract_directive_first_field(std::string_view trimmed_line, std::string_view prefix) {
    if (!trimmed_line.starts_with(prefix)) return {};
    std::string_view rest = core::trim_ascii_sv(trimmed_line.substr(prefix.size()));
    const size_t comma = rest.find(',');
    if (comma != std::string_view::npos) rest = rest.substr(0, comma);
    return std::string(core::trim_ascii_sv(rest));
}

int32_t find_statement_row_by_text(alg_widget ce, std::string_view sub_name,
                                   std::string_view stmt_trimmed, int32_t approx_row) {
    if (!ce || stmt_trimmed.empty()) return approx_row;
    const int32_t rc = algui_code_editor_row_count(ce);
    std::string cur_sub;
    int32_t best = -1;
    int32_t best_dist = 1000000;
    for (int32_t r = 0; r < rc; ++r) {
        const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
        if (dk == ALGUI_CODE_DECL_SUB) {
            const char* sn = algui_code_editor_cell_text(ce, r, 0);
            cur_sub = sn ? std::string(core::trim_ascii_sv(sn)) : std::string{};
            continue;
        }
        if (dk != ALGUI_CODE_DECL_NONE) continue;
        if (!sub_name.empty() && cur_sub != sub_name) continue;
        const char* ct = algui_code_editor_cell_text(ce, r, 0);
        if (ct && core::trim_ascii_sv(ct) == stmt_trimmed) {
            const int32_t dist = approx_row >= 0 ? std::abs(r - approx_row) : 0;
            if (dist < best_dist) {
                best = r;
                best_dist = dist;
            }
        }
    }
    return best >= 0 ? best : approx_row;
}

struct PendingSmartVarChain {
    IdeApp*                              app = nullptr;
    alg_widget                           ce = 0;
    int32_t                              stmt_row = -1;
    std::string                          sub_name;
    std::string                          stmt_text;
    std::unordered_set<std::string>      prompted_names;
};

void prompt_next_smart_var(std::shared_ptr<PendingSmartVarChain> chain);

} // namespace

bool is_smart_var_busy() noexcept {
    return s_applying_smart_var || s_smart_var_prompt_active;
}

std::string find_enclosing_sub_name(alg_widget ce, int32_t stmt_row) {
    if (!ce || stmt_row < 0) return {};
    const int32_t rc = algui_code_editor_row_count(ce);
    const int32_t start = std::min(stmt_row, rc - 1);
    for (int32_t r = start; r >= 0; --r) {
        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_SUB) {
            const char* nm = algui_code_editor_cell_text(ce, r, 0);
            return nm ? std::string(core::trim_ascii_sv(nm)) : std::string{};
        }
    }
    return {};
}

bool apply_smart_var_declaration(IdeApp& app,
                                 alg_widget ce,
                                 int32_t stmt_row,
                                 const core::SmartVarCandidate& candidate,
                                 const std::string& final_name,
                                 core::SmartVarScope scope,
                                 const std::string& type_name,
                                 bool is_array) {
    if (!ce || final_name.empty()) return false;
    const std::string eff_type = type_name.empty() ? std::string("整数型") : type_name;
    const std::string sub_name = find_enclosing_sub_name(ce, stmt_row);
    const char* raw_stmt = (stmt_row >= 0 && stmt_row < algui_code_editor_row_count(ce))
        ? algui_code_editor_cell_text(ce, stmt_row, 0) : nullptr;
    const std::string orig_stmt_trimmed = raw_stmt ? std::string(core::trim_ascii_sv(raw_stmt)) : std::string{};

    // 计算当前语句在所在子程序内的相对正文序号，用于重命名语句行时精确定位
    int32_t target_stmt_ordinal = -1;
    if (stmt_row >= 0 && !orig_stmt_trimmed.empty()) {
        int32_t sub_r = -1;
        for (int32_t r = stmt_row; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_SUB) {
                sub_r = r;
                break;
            }
        }
        int32_t ord = 0;
        for (int32_t r = sub_r + 1; r <= stmt_row; ++r) {
            if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_NONE) {
                const char* c0 = algui_code_editor_cell_text(ce, r, 0);
                if (c0 && core::trim_ascii_sv(c0) == orig_stmt_trimmed) {
                    if (r == stmt_row) {
                        target_stmt_ordinal = ord;
                        break;
                    }
                    ++ord;
                }
            }
        }
    }

    auto rewrite_statement_in_lines = [&](std::vector<std::string>& lines) -> bool {
        if (final_name == candidate.name || orig_stmt_trimmed.empty()) return false;
        std::string cur_sub;
        int32_t ord = 0;
        for (size_t i = 0; i < lines.size(); ++i) {
            const std::string_view t = core::trim_ascii_sv(lines[i]);
            if (core::starts_with_decl_prefix(t, ".子程序")) {
                cur_sub = extract_directive_first_field(t, ".子程序");
                ord = 0;
                continue;
            }
            if (!sub_name.empty() && cur_sub != sub_name) continue;
            if (t == orig_stmt_trimmed) {
                if (target_stmt_ordinal < 0 || ord == target_stmt_ordinal) {
                    const std::string replaced =
                        replace_identifier_in_statement_line(lines[i], candidate.name, final_name);
                    if (replaced != lines[i]) {
                        lines[i] = replaced;
                        return true;
                    }
                }
                ++ord;
            }
        }
        return false;
    };

    const std::string decl_suffix = final_name + ", " + eff_type + (is_array ? ", , \"0\"" : "");
    const char* scope_label = (scope == core::SmartVarScope::Global)   ? "全局变量"
                            : (scope == core::SmartVarScope::Assembly) ? "程序集变量"
                                                                       : "局部变量";

    bool ok = false;
    if (scope == core::SmartVarScope::Global) {
        const std::string decl_line = ".全局变量 " + decl_suffix;
        alg_widget glob_ed = 0;
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.key == "code:globals" && d.editor) {
                glob_ed = d.editor;
                break;
            }
        }
        std::string next_glob_src;
        if (glob_ed) {
            next_glob_src = export_code_editor_source_utf8(glob_ed);
            if (next_glob_src.empty()) next_glob_src = ".版本 2\n\n";
            if (next_glob_src.back() != '\n') next_glob_src.push_back('\n');
            next_glob_src += decl_line + "\n";
            s_applying_smart_var = true;
            int32_t err_ln = 0;
            ok = (algui_code_editor_replace_source_undoable(glob_ed, next_glob_src.c_str(), &err_ln) != 0);
            s_applying_smart_var = false;
            if (ok) mark_code_editor_unsaved(app, glob_ed);
        } else {
            next_glob_src = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
            if (next_glob_src.empty() || next_glob_src.find(".版本") == std::string::npos) {
                next_glob_src = ".版本 2\n\n";
            }
            if (next_glob_src.back() != '\n') next_glob_src.push_back('\n');
            next_glob_src += decl_line + "\n";
            ok = true;
        }
        core::CodeCommitResult gres;
        if (core::commit_globals_source(app.project_doc.raw, next_glob_src, app.sdk_meta, gres)) {
            sync_global_word_list(app);
            app.project_doc.dirty = true;
            ok = true;
        }
        populate_program_tree(app);

        if (final_name != candidate.name) {
            std::vector<std::string> lines =
                core::split_lines_crlf(export_code_editor_source_utf8(ce), /*strip_bom=*/false);
            if (rewrite_statement_in_lines(lines)) {
                const std::string next_asm = join_source_lines(lines);
                s_applying_smart_var = true;
                int32_t err_ln = 0;
                (void)algui_code_editor_replace_source_undoable(ce, next_asm.c_str(), &err_ln);
                s_applying_smart_var = false;
                mark_code_editor_unsaved(app, ce);
            }
        }
    } else {
        std::vector<std::string> lines =
            core::split_lines_crlf(export_code_editor_source_utf8(ce), /*strip_bom=*/false);
        (void)rewrite_statement_in_lines(lines);

        size_t insert_at = lines.size();
        if (scope == core::SmartVarScope::Local) {
            const std::string decl_line = ".局部变量 " + decl_suffix;
            size_t sub_idx = lines.size();
            for (size_t i = 0; i < lines.size(); ++i) {
                const std::string_view t = core::trim_ascii_sv(lines[i]);
                if (core::starts_with_decl_prefix(t, ".子程序")) {
                    const std::string nm = extract_directive_first_field(t, ".子程序");
                    if (sub_name.empty() || nm == sub_name) {
                        sub_idx = i;
                        break;
                    }
                }
            }
            if (sub_idx >= lines.size()) return false;
            insert_at = sub_idx + 1u;
            while (insert_at < lines.size()) {
                const std::string_view t = core::trim_ascii_sv(lines[insert_at]);
                if (core::starts_with_decl_prefix(t, ".参数") ||
                    core::starts_with_decl_prefix(t, ".局部变量") ||
                    (!t.empty() && t.front() == '@')) {
                    ++insert_at;
                    continue;
                }
                if (t.empty()) {
                    size_t peek = insert_at + 1u;
                    while (peek < lines.size() && core::trim_ascii_sv(lines[peek]).empty()) ++peek;
                    if (peek < lines.size()) {
                        const std::string_view pt = core::trim_ascii_sv(lines[peek]);
                        if (core::starts_with_decl_prefix(pt, ".参数") ||
                            core::starts_with_decl_prefix(pt, ".局部变量")) {
                            insert_at = peek;
                            continue;
                        }
                    }
                }
                break;
            }
            lines.insert(lines.begin() + static_cast<ptrdiff_t>(insert_at), decl_line);
        } else {
            const std::string decl_line = ".程序集变量 " + decl_suffix;
            size_t asm_idx = lines.size();
            for (size_t i = 0; i < lines.size(); ++i) {
                const std::string_view t = core::trim_ascii_sv(lines[i]);
                if (core::starts_with_decl_prefix(t, ".程序集")) {
                    asm_idx = i;
                    break;
                }
            }
            if (asm_idx < lines.size()) {
                insert_at = asm_idx + 1u;
                while (insert_at < lines.size()) {
                    const std::string_view t = core::trim_ascii_sv(lines[insert_at]);
                    if (core::starts_with_decl_prefix(t, ".程序集变量") ||
                        (!t.empty() && t.front() == '@')) {
                        ++insert_at;
                        continue;
                    }
                    if (t.empty()) {
                        size_t peek = insert_at + 1u;
                        while (peek < lines.size() && core::trim_ascii_sv(lines[peek]).empty()) ++peek;
                        if (peek < lines.size() &&
                            core::starts_with_decl_prefix(core::trim_ascii_sv(lines[peek]), ".程序集变量")) {
                            insert_at = peek;
                            continue;
                        }
                    }
                    break;
                }
            } else {
                insert_at = 0u;
                for (size_t i = 0; i < lines.size(); ++i) {
                    if (core::starts_with_decl_prefix(core::trim_ascii_sv(lines[i]), ".版本")) {
                        insert_at = i + 1u;
                        break;
                    }
                }
            }
            lines.insert(lines.begin() + static_cast<ptrdiff_t>(insert_at), decl_line);
        }

        const std::string next_src = join_source_lines(lines);
        s_applying_smart_var = true;
        int32_t err_ln = 0;
        ok = (algui_code_editor_replace_source_undoable(ce, next_src.c_str(), &err_ln) != 0);
        s_applying_smart_var = false;
        if (ok) {
            mark_code_editor_unsaved(app, ce);
        }
    }

    if (ok) {
        const std::string msg = std::string("已新建") + scope_label + " " + final_name +
                                " (" + eff_type + (is_array ? " 数组" : "") + ")";
        log_out(app, ALG_CONSOLE_INFO, msg);
        show_ide_toast(app, msg, 0);
    }
    return ok;
}

namespace {

void prompt_next_smart_var(std::shared_ptr<PendingSmartVarChain> chain) {
    if (!chain || !chain->app || !chain->ce) {
        s_smart_var_prompt_active = false;
        return;
    }
    IdeApp& app = *chain->app;
    for (;;) {
        const std::string asm_src = export_code_editor_source_utf8(chain->ce);
        const std::unordered_set<std::string> extra_defined = collect_open_extra_decl_names(app);

        core::SmartVarRequest sreq;
        sreq.statement_utf8 = chain->stmt_text;
        sreq.assembly_source_utf8 = asm_src;
        sreq.statement_row = chain->stmt_row;
        sreq.sub_name_hint = chain->sub_name;
        sreq.project = &app.project_doc.raw;
        sreq.sdk = &app.sdk_meta;
        sreq.settings = &app.general_settings;

        const std::vector<core::SmartVarCandidate> all_cands = core::analyze_undefined_variables(sreq);
        core::SmartVarCandidate next_cand;
        bool has_next = false;
        for (const auto& c : all_cands) {
            if (chain->prompted_names.count(c.name) > 0u) continue;
            if (extra_defined.count(c.name) > 0u) continue;
            next_cand = c;
            has_next = true;
            break;
        }
        if (!has_next) {
            s_smart_var_prompt_active = false;
            const int32_t shifted = find_statement_row_by_text(chain->ce, chain->sub_name,
                                                               core::trim_ascii_sv(chain->stmt_text), chain->stmt_row);
            if (shifted >= 0) {
                (void)validate_editor_statement_row(app, chain->ce, shifted, true);
            }
            const int32_t rc = algui_code_editor_row_count(chain->ce);
            if (shifted >= 0 && shifted + 1 < rc &&
                algui_code_editor_row_decl_kind(chain->ce, shifted + 1) == ALGUI_CODE_DECL_NONE) {
                algui_code_editor_focus_cell(chain->ce, shifted + 1, 0, 1);
            }
            return;
        }

        chain->prompted_names.insert(next_cand.name);
        s_smart_var_prompt_active = true;

        // 智能变量静默模式：不再弹窗确认，直接按智能推导类型与前缀归属自动创建
        if (app.general_settings.smart_var_auto_create_silent) {
            const core::SmartVarScope scope = next_cand.default_scope;
            const bool infer_on = app.general_settings.auto_infer_var_type;
            const std::string type_name = (infer_on && !next_cand.inferred_type.empty())
                                              ? next_cand.inferred_type
                                              : std::string("整数型");
            const bool is_array = infer_on && next_cand.inferred_array;
            std::string final_name = next_cand.name;
            if (app.general_settings.smart_var_strip_prefix &&
                !next_cand.matched_prefix.empty() &&
                scope == next_cand.default_scope &&
                final_name.size() > next_cand.matched_prefix.size() &&
                final_name.starts_with(next_cand.matched_prefix)) {
                final_name.erase(0, next_cand.matched_prefix.size());
            }
            const int32_t cur_row = find_statement_row_by_text(
                chain->ce, chain->sub_name, core::trim_ascii_sv(chain->stmt_text), chain->stmt_row);
            if (apply_smart_var_declaration(app, chain->ce, cur_row, next_cand,
                                            final_name, scope, type_name, is_array)) {
                if (final_name != next_cand.name) {
                    chain->stmt_text = replace_identifier_in_statement_line(
                        chain->stmt_text, next_cand.name, final_name);
                }
                chain->stmt_row = find_statement_row_by_text(
                    chain->ce, chain->sub_name, core::trim_ascii_sv(chain->stmt_text), cur_row + 1);
            }
            continue;
        }

        open_new_variable_dialog(
            app, next_cand, /*show=*/true,
            [chain, next_cand](const std::string& final_name, core::SmartVarScope scope,
                               const std::string& type_name, bool is_array) {
                if (!chain || !chain->app || !chain->ce) {
                    s_smart_var_prompt_active = false;
                    return;
                }
                const int32_t cur_row = find_statement_row_by_text(
                    chain->ce, chain->sub_name, core::trim_ascii_sv(chain->stmt_text), chain->stmt_row);
                if (apply_smart_var_declaration(*chain->app, chain->ce, cur_row, next_cand,
                                                final_name, scope, type_name, is_array)) {
                    if (final_name != next_cand.name) {
                        chain->stmt_text = replace_identifier_in_statement_line(
                            chain->stmt_text, next_cand.name, final_name);
                    }
                    chain->stmt_row = find_statement_row_by_text(
                        chain->ce, chain->sub_name, core::trim_ascii_sv(chain->stmt_text), cur_row + 1);
                }
                prompt_next_smart_var(chain);
            },
            [chain]() {
                s_smart_var_prompt_active = false;
                if (chain && chain->app && chain->ce) {
                    const int32_t shifted = find_statement_row_by_text(
                        chain->ce, chain->sub_name, core::trim_ascii_sv(chain->stmt_text), chain->stmt_row);
                    if (shifted >= 0) {
                        (void)validate_editor_statement_row(*chain->app, chain->ce, shifted, true);
                    }
                    alg_widget_set_focus(chain->ce);
                }
            });
        return;
    }
}

} // namespace

size_t handle_statement_undefined_vars(IdeApp& app,
                                       alg_widget ce,
                                       int32_t stmt_row,
                                       std::string_view stmt_text,
                                       bool interactive,
                                       std::vector<core::SmartVarCandidate>* out_candidates) {
    if (out_candidates) out_candidates->clear();
    if (!ce || stmt_row < 0 || !app.general_settings.precompile_prompt_new_var) return 0u;
    if (is_debug_readonly(app) || app.safe_view_only) return 0u;
    if (!is_assembly_code_tab(app, ce)) return 0u;
    if (algui_code_editor_row_flags(ce, stmt_row) & ALGUI_CODE_ROW_INACTIVE) return 0u;
    if (algui_code_editor_row_decl_kind(ce, stmt_row) != ALGUI_CODE_DECL_NONE) return 0u;
    if (!is_plain_statement_for_smart_var(stmt_text)) return 0u;

    const std::string sub_name = find_enclosing_sub_name(ce, stmt_row);
    if (sub_name.empty()) return 0u;

    const std::string asm_src = export_code_editor_source_utf8(ce);
    const std::unordered_set<std::string> extra_defined = collect_open_extra_decl_names(app);

    core::SmartVarRequest sreq;
    sreq.statement_utf8 = stmt_text;
    sreq.assembly_source_utf8 = asm_src;
    sreq.statement_row = stmt_row;
    sreq.sub_name_hint = sub_name;
    sreq.project = &app.project_doc.raw;
    sreq.sdk = &app.sdk_meta;
    sreq.settings = &app.general_settings;

    std::vector<core::SmartVarCandidate> cands = core::analyze_undefined_variables(sreq);
    cands.erase(std::remove_if(cands.begin(), cands.end(),
                               [&](const core::SmartVarCandidate& c) {
                                   return extra_defined.count(c.name) > 0u;
                               }),
                cands.end());
    if (out_candidates) *out_candidates = cands;
    if (cands.empty()) return 0u;

    if (interactive && !app.suppress_mru_persist && !s_smart_var_prompt_active) {
        auto chain = std::make_shared<PendingSmartVarChain>();
        chain->app = &app;
        chain->ce = ce;
        chain->stmt_row = stmt_row;
        chain->sub_name = sub_name;
        chain->stmt_text = std::string(stmt_text);
        prompt_next_smart_var(chain);
    }
    return cands.size();
}

} // namespace easycore_ide
