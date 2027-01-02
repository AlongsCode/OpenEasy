#include "ide_code_workspace_internal.hpp"
#include "ide_core/ide_debug_session.hpp"
#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

namespace code_ws_detail {

// ---- 编译提交诊断与 easycl 诊断行映射归并 -------------------------------------

void collect_commit_diagnostics_for_tab(IdeApp& app, const DocTabInfo& tab,
                                        const std::string& src,
                                        const core::CodeCommitResult& commit_res,
                                        std::vector<core::BuildDiagnostic>& out) {
    const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
        ? "当前工程" : app.project_doc.raw.userInfo.programName;
    const auto visible_lines = statement_editor_lines(tab.editor, src);
    std::unordered_set<std::string> seen;
    for (const auto& d : commit_res.diagnostics) {
        core::BuildDiagnostic bd;
        bd.kind = d.kind;
        bd.code = d.code.empty() ? (d.kind == 1 ? "W2001" : "E2001") : d.code;
        if (bd.kind == 1 && bd.code == "D1011") continue;
        bd.message = d.sub_name.empty() ? d.message : ("[" + d.sub_name + "] " + d.message);
        bd.project = proj_name;
        bd.file = tab.title;
        const size_t line = static_cast<size_t>(d.line);
        bd.line = line < visible_lines.size() && visible_lines[line] ? visible_lines[line] : d.line;
        const std::string key = std::to_string(bd.kind) + "|" + bd.code + "|" + bd.message + "|" +
                                std::to_string(bd.line);
        if (!seen.insert(key).second) continue;
        out.push_back(std::move(bd));
    }
}

void apply_tab_compile_diagnostics(IdeApp& app, const DocTabInfo& tab,
                                   std::vector<core::BuildDiagnostic> merged) {
    if (tab.asm_index < 0 ||
        static_cast<size_t>(tab.asm_index) >= app.project_doc.raw.program.assemblies.size()) {
        return;
    }
    const std::string& title = tab.title;
    const uint32_t asm_id = app.project_doc.raw.program.assemblies[static_cast<size_t>(tab.asm_index)].id;
    std::erase_if(app.build_diagnostics, [&](const core::BuildDiagnostic& bd) {
        if (bd.target_kind == core::BuildDiagTargetKind::None && bd.handler_id == 0 &&
            bd.file == title &&
            (bd.code == "E1001" || bd.code == "E1002" || bd.code == "E1003" ||
             bd.code == "E1004" || bd.code == "W1005")) {
            return false;
        }
        if (bd.file == title || bd.file.rfind(title + " › ", 0) == 0 || bd.file.rfind(title + " [", 0) == 0) {
            return true;
        }
        if (bd.handler_id != 0) {
            if (const auto* h = app.project_doc.raw.program.FindHandler(bd.handler_id)) {
                if (h->assembly == asm_id) return true;
            }
        }
        return false;
    });
    // 同一行同类型的旧诊断（如内置实时校验或全量编译诊断）被新结果替换，避免重复报错
    std::erase_if(app.build_diagnostics, [&](const core::BuildDiagnostic& bd) {
        for (const auto& d : merged) {
            if (bd.kind == d.kind && bd.line == d.line &&
                (bd.file == d.file ||
                 (diag_file_matches_doc_title(bd.file, title) && diag_file_matches_doc_title(d.file, title)))) {
                return true;
            }
        }
        return false;
    });
    auto is_saved_stmt_diag = [](const std::string& m) {
        return m.find("的待编译语句") != std::string::npos ||
               (m.find("子程序“") != std::string::npos && m.find("（语句：") != std::string::npos);
    };
    std::vector<core::BuildDiagnostic> kept;
    kept.reserve(merged.size());
    for (auto& d : merged) {
        if (is_saved_stmt_diag(d.message)) {
            bool has_real = false;
            for (const auto& o : merged) {
                if (&o != &d && o.kind == 0 && o.line == d.line &&
                    !is_saved_stmt_diag(o.message)) {
                    has_real = true;
                    break;
                }
            }
            if (has_real) continue;
        }
        kept.push_back(std::move(d));
    }
    for (auto& d : kept) app.build_diagnostics.push_back(std::move(d));
    rebuild_error_list(app);
    apply_build_diagnostics_to_editor(app, tab);
}

void parse_and_merge_easycl_lines(IdeApp& app, const DocTabInfo& tab,
                                  const core::IdeProjectDoc& tdoc,
                                  const std::string& project_path,
                                  const std::vector<std::string>& raw_lines,
                                  std::vector<core::BuildDiagnostic>& merged) {
    const std::string& title = tab.title;
    std::unordered_set<std::string> seen;
    for (const auto& existing : merged) {
        const std::string key = std::to_string(existing.kind) + "|" + existing.code + "|" +
                                existing.message + "|" + std::to_string(existing.line);
        seen.insert(key);
    }
    auto push_diag = [&](core::BuildDiagnostic bd) {
        if (bd.kind == 1 && bd.code == "D1011") return;
        const std::string key = std::to_string(bd.kind) + "|" + bd.code + "|" + bd.message + "|" +
                                std::to_string(bd.line);
        if (!seen.insert(key).second) return;
        merged.push_back(std::move(bd));
    };

    const std::string exp_src_cached = export_code_editor_source_utf8(tab.editor);
    const auto emap_cached = statement_editor_lines(tab.editor, exp_src_cached);
    uint32_t tab_asm_id = 0;
    std::string tab_asm_name;
    if (tab.asm_index >= 0 &&
        static_cast<size_t>(tab.asm_index) < tdoc.raw.program.assemblies.size()) {
        const auto& a = tdoc.raw.program.assemblies[static_cast<size_t>(tab.asm_index)];
        tab_asm_id = a.id;
        tab_asm_name = a.name;
    }

    for (const std::string& line : raw_lines) {
        core::BuildDiagnostic d;
        std::string clean;
        if (!core::parse_easycl_diagnostic_line(line, tdoc, d, clean)) continue;

        // 实时检查对整工程快照执行 easycl check，必须严格过滤掉不属于当前程序集页签的诊断，
        // 避免打开多个程序集页签时，页签 B 把页签 A 的未重映射诊断（子程序内语句号）泄漏并重复写入错误列表。
        using TK = core::BuildDiagTargetKind;
        if (d.target_kind == TK::GlobalVariable ||
            d.target_kind == TK::DataType ||
            d.target_kind == TK::DataTypeMember ||
            d.target_kind == TK::DllParameter) {
            continue;
        }
        if (d.target_kind == TK::AssemblyVariable && d.owner_id != 0 &&
            tab_asm_id != 0 && d.owner_id != tab_asm_id) {
            continue;
        }
        if (d.handler_id != 0) {
            if (const auto* h = tdoc.raw.program.FindHandler(d.handler_id)) {
                if (tab_asm_id != 0 && h->assembly != tab_asm_id) continue;
            } else if (tab_asm_id != 0) {
                continue;
            }
            int32_t row = -1;
            if (d.target_kind == core::BuildDiagTargetKind::Statement) {
                // 快照 .e 里待编译语句恢复后会改变后续字节偏移，但语句序号不变，优先按序号定位。
                int32_t ordinal = 0;
                if (parse_diag_statement_ordinal(d.message, ordinal)) {
                    if (const auto* h0 = tdoc.raw.program.FindHandler(d.handler_id)) {
                        row = resolve_statement_ordinal_editor_row(app, tab, *h0, ordinal, true, nullptr);
                    }
                }
            }
            if (row < 0 && d.target_kind == core::BuildDiagTargetKind::Statement) {
                if (const auto* h = tdoc.raw.program.FindHandler(d.handler_id)) {
                    const auto srows = core::collect_handler_statement_rows(*h, tdoc.raw.Charset());
                    int32_t sidx = -1;
                    for (size_t i = 0; i < srows.size(); ++i) {
                        if (srows[i].offset == d.stmt_offset) { sidx = static_cast<int32_t>(i); break; }
                        if (srows[i].offset <= d.stmt_offset) sidx = static_cast<int32_t>(i);
                    }
                    if (sidx >= 0) {
                        const int32_t rc_ed = algui_code_editor_row_count(tab.editor);
                        int32_t sub_row = -1;
                        for (int32_t r = 0; r < rc_ed; ++r) {
                            if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_SUB) continue;
                            const char* nm = algui_code_editor_cell_text(tab.editor, r, 0);
                            if (!nm) continue;
                            std::string_view nv(nm);
                            if (nv == h->name || (nv.size() > h->name.size() && nv.rfind(h->name, 0) == 0 &&
                                (nv[h->name.size()] == ',' || nv.compare(h->name.size(), 3, "，") == 0))) {
                                sub_row = r;
                                break;
                            }
                        }
                        if (sub_row >= 0) {
                            int32_t cnt = 0;
                            for (int32_t r = sub_row + 1; r < rc_ed; ++r) {
                                if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) break;
                                if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) continue;
                                const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                if (!t) continue;
                                std::string_view tv(t);
                                while (!tv.empty() && (tv.front() == ' ' || tv.front() == '\t')) tv.remove_prefix(1);
                                if (tv.empty()) continue;
                                if (cnt == sidx) { row = r; break; }
                                ++cnt;
                            }
                        }
                    }
                }
            }
            if (row < 0) row = resolve_diagnostic_editor_row(app, tab, d);
            if (row >= 0 && row < algui_code_editor_row_count(tab.editor)) {
                d.target_kind = core::BuildDiagTargetKind::None;
                d.handler_id = 0;
                d.stmt_offset = 0;
                d.line = row + 1;
                d.file = title;
                sync_diag_message_editor_line(d.message, d.line);
                push_diag(std::move(d));
                continue;
            }
        }
        if (d.message.find("的待编译语句（") != std::string::npos ||
            (d.message.find("子程序“") != std::string::npos && d.message.find("（语句：") != std::string::npos)) {
            auto map_stmt = [&](int32_t sl) -> int32_t {
                if (sl > 0 && static_cast<size_t>(sl) < emap_cached.size() &&
                    emap_cached[static_cast<size_t>(sl)] > 0) {
                    return emap_cached[static_cast<size_t>(sl)] - 1;
                }
                return -1;
            };
            int32_t row = -1;
            const size_t lp0 = d.message.find("（");
            const size_t rp0 = lp0 == std::string::npos ? std::string::npos : d.message.find("）", lp0);
            if (lp0 != std::string::npos && rp0 != std::string::npos && rp0 > lp0) {
                const std::string where = d.message.substr(lp0 + 3, rp0 - lp0 - 3);
                const size_t c2 = where.rfind(':');
                const size_t c1 = c2 == std::string::npos ? std::string::npos : where.rfind(':', c2 - 1);
                if (c2 != std::string::npos && c1 != std::string::npos) {
                    const std::string line_s = where.substr(c1 + 1, c2 - c1 - 1);
                    bool ok = !line_s.empty();
                    for (char ch : line_s) if (ch < '0' || ch > '9') ok = false;
                    if (ok) row = map_stmt(std::atoi(line_s.c_str()));
                }
            }
            if (row < 0) {
                std::string sub_n, stmt_n;
                const size_t sp = d.message.find("子程序“");
                const size_t sq = sp == std::string::npos ? std::string::npos : d.message.find("”", sp + 12);
                if (sq != std::string::npos) sub_n = d.message.substr(sp + 12, sq - sp - 12);
                const size_t tp = d.message.find("（语句：");
                const size_t tq = tp == std::string::npos ? std::string::npos : d.message.rfind("）");
                if (tq != std::string::npos && tq > tp + 12) stmt_n = d.message.substr(tp + 12, tq - tp - 12);
                auto trimv = [](std::string_view v) {
                    while (!v.empty() && (v.front() == ' ' || v.front() == '\t' || v.front() == '\r')) v.remove_prefix(1);
                    while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r')) v.remove_suffix(1);
                    return v;
                };
                if (!sub_n.empty()) {
                    const int32_t rc_ed = algui_code_editor_row_count(tab.editor);
                    int32_t sub_row = -1, sub_end = rc_ed;
                    for (int32_t r = 0; r < rc_ed; ++r) {
                        if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_SUB) continue;
                        if (sub_row >= 0) { sub_end = r; break; }
                        const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                        if (!t) continue;
                        std::string_view sv = trimv(t);
                        if (sv.substr(0, sub_n.size()) == sub_n) {
                            if (sv.size() == sub_n.size() || sv[sub_n.size()] == ',' || sv[sub_n.size()] == ' ' ||
                                (sv.size() > sub_n.size() + 2 && sv.compare(sub_n.size(), 3, "，") == 0)) {
                                sub_row = r;
                            }
                        }
                    }
                    const std::string_view want = trimv(stmt_n);
                    if (sub_row >= 0 && !want.empty()) {
                        for (int32_t pass = 0; pass < 2 && row < 0; ++pass) {
                            for (int32_t r = sub_row + 1; r < sub_end; ++r) {
                                if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) continue;
                                const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                if (!t) continue;
                                std::string_view tv2 = trimv(t);
                                const bool exact = tv2 == want;
                                const bool prefix = want.size() >= 12 && tv2.size() >= 12 &&
                                                    tv2.substr(0, 12) == want.substr(0, 12);
                                if ((pass == 0 && exact) || (pass == 1 && !exact && prefix)) {
                                    row = r;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            if (row >= 0) {
                d.target_kind = core::BuildDiagTargetKind::None;
                d.handler_id = 0;
                d.stmt_offset = 0;
                d.line = row + 1;
                d.file = title;
                sync_diag_message_editor_line(d.message, d.line);
                push_diag(std::move(d));
                continue;
            }
            // 未能定位到本页签的子程序且该子程序归属其他程序集时直接跳过
            if (tab_asm_id != 0) {
                const size_t sp = d.message.find("子程序“");
                const size_t sq = sp == std::string::npos ? std::string::npos : d.message.find("”", sp + 12);
                if (sq != std::string::npos) {
                    const std::string sub_check = d.message.substr(sp + 12, sq - sp - 12);
                    bool in_this = false, in_other = false;
                    for (const auto& h : tdoc.raw.program.handlers) {
                        if (h.name != sub_check) continue;
                        if (h.assembly == tab_asm_id) in_this = true;
                        else in_other = true;
                    }
                    if (!in_this && in_other) continue;
                }
            }
        }
        // check 的错误行没有结构化标签：从「程序集 "X" › 子程序 "Y" path:line:col」恢复定位
        if (d.handler_id == 0 && d.line <= 0) {
            auto quoted_after = [](const std::string& text, const char* key, std::string& out) -> bool {
                const size_t k = text.find(key);
                if (k == std::string::npos) return false;
                size_t p = k + std::char_traits<char>::length(key);
                while (p < text.size() && (text[p] == ' ' || text[p] == '\t')) ++p;
                if (p >= text.size()) return false;
                if (text[p] == '"') {
                    ++p;
                } else if (text.compare(p, 3, "\xE2\x80\x9C") == 0 ||
                           text.compare(p, 3, "\xE2\x80\x9D") == 0) {
                    p += 3;
                }
                size_t best = std::string::npos;
                auto consider = [&](const char* s) {
                    const size_t q = text.find(s, p);
                    if (q != std::string::npos && (best == std::string::npos || q < best)) best = q;
                };
                consider("\xE2\x80\x9D");
                consider("\xE2\x80\x9C");
                consider("\"");
                consider("：");
                consider(":");
                consider(" ");
                if (best == std::string::npos || best <= p) return false;
                out = text.substr(p, best - p);
                return !out.empty();
            };
            std::string asm_n, sub_n;
            if (quoted_after(d.message, "程序集", asm_n) &&
                quoted_after(d.message, "子程序", sub_n)) {
                if (!asm_n.empty() && asm_n != title &&
                    (tab_asm_name.empty() || asm_n != tab_asm_name)) {
                    continue;
                }
                int32_t mapped_row = -1;
                const size_t where_end = d.message.find("：");
                const std::string where = where_end == std::string::npos
                    ? d.message : d.message.substr(0, where_end);
                size_t c2 = where.rfind(':');
                size_t c1 = c2 == std::string::npos ? std::string::npos : where.rfind(':', c2 - 1);
                if (c2 != std::string::npos && c1 != std::string::npos) {
                    const std::string col_s = where.substr(c2 + 1);
                    const std::string line_s = where.substr(c1 + 1, c2 - c1 - 1);
                    bool digits_ok = !line_s.empty() && !col_s.empty();
                    for (char ch : line_s) if (ch < '0' || ch > '9') digits_ok = false;
                    for (char ch : col_s) if (ch < '0' || ch > '9') digits_ok = false;
                    if (digits_ok) {
                        const int32_t src_line = std::atoi(line_s.c_str());
                        if (src_line > 0 && static_cast<size_t>(src_line) < emap_cached.size() &&
                            emap_cached[static_cast<size_t>(src_line)] > 0) {
                            mapped_row = emap_cached[static_cast<size_t>(src_line)] - 1;
                        }
                        if (mapped_row < 0) {
                            std::string rel = where.substr(0, c1);
                            const size_t sp = rel.rfind(sub_n);
                            if (sp != std::string::npos) {
                                size_t q = sp + sub_n.size();
                                if (q < rel.size() && rel[q] == '"') {
                                    ++q;
                                } else if (q + 3 <= rel.size() &&
                                           (rel.compare(q, 3, "\xE2\x80\x9D") == 0 ||
                                            rel.compare(q, 3, "\xE2\x80\x9C") == 0)) {
                                    q += 3;
                                }
                                while (q < rel.size() && (rel[q] == ' ' || rel[q] == '\t')) ++q;
                                rel = rel.substr(q);
                            }
                            std::error_code fec;
                            const auto proj_dir = std::filesystem::path(
                                core::utf8_to_fs_path(project_path)).parent_path();
                            std::vector<std::filesystem::path> cands;
                            if (!rel.empty()) {
                                const auto rp = core::utf8_to_fs_path(rel);
                                if (rp.is_absolute()) cands.push_back(rp);
                                cands.push_back(proj_dir / rp);
                                cands.push_back(proj_dir / rp.filename());
                            }
                            std::string want;
                            for (const auto& fp : cands) {
                                if (!std::filesystem::is_regular_file(fp, fec)) continue;
                                std::ifstream in(fp, std::ios::binary);
                                if (!in) continue;
                                std::string ln;
                                for (int32_t k = 1; k <= src_line && std::getline(in, ln); ++k) {
                                    if (k == src_line) {
                                        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
                                        want = ln;
                                        break;
                                    }
                                }
                                if (!want.empty()) break;
                            }
                            auto norm_view = [](std::string_view v) {
                                std::string o;
                                o.reserve(v.size());
                                for (size_t i = 0; i < v.size(); ++i) {
                                    const unsigned char c = static_cast<unsigned char>(v[i]);
                                    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
                                    if (c == 0xE3 && i + 2 < v.size() &&
                                        static_cast<unsigned char>(v[i + 1]) == 0x80 &&
                                        static_cast<unsigned char>(v[i + 2]) == 0x80) {
                                        i += 2;
                                        continue;
                                    }
                                    if (c == 0xEF && i + 2 < v.size()) {
                                        const unsigned char c1b = static_cast<unsigned char>(v[i + 1]);
                                        const unsigned char c2b = static_cast<unsigned char>(v[i + 2]);
                                        if ((c1b == 0xBC || c1b == 0xBD) && c2b >= 0x80 && c2b <= 0xBF) {
                                            const unsigned cp = ((c & 0x0Fu) << 12) | ((c1b & 0x3Fu) << 6) | (c2b & 0x3Fu);
                                            if (cp >= 0xFF01 && cp <= 0xFF5E) {
                                                o.push_back(static_cast<char>(cp - 0xFEE0));
                                                i += 2;
                                                continue;
                                            }
                                        }
                                    }
                                    o.push_back(static_cast<char>(c));
                                }
                                return o;
                            };
                            const std::string want_norm = norm_view(want);
                            const std::string_view want_sv = want_norm;
                            if (!want_sv.empty()) {
                                std::string_view es = exp_src_cached;
                                int32_t li = 0;
                                while (!es.empty()) {
                                    const size_t e = es.find('\n');
                                    std::string_view lv = es.substr(0, e);
                                    es.remove_prefix(e == std::string_view::npos ? es.size() : e + 1);
                                    if (!lv.empty() && lv.back() == '\r') lv.remove_suffix(1);
                                    ++li;
                                    if (norm_view(lv) == want_sv &&
                                        static_cast<size_t>(li) < emap_cached.size() &&
                                        emap_cached[static_cast<size_t>(li)] > 0) {
                                        mapped_row = emap_cached[static_cast<size_t>(li)] - 1;
                                        break;
                                    }
                                }
                                const int32_t rc_ed = algui_code_editor_row_count(tab.editor);
                                int32_t sub_row = -1;
                                for (int32_t r = 0; r < rc_ed; ++r) {
                                    if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) {
                                        const char* nm = algui_code_editor_cell_text(tab.editor, r, 0);
                                        if (nm) {
                                            std::string_view nv(nm);
                                            if (nv == sub_n || (nv.size() > sub_n.size() && nv.rfind(sub_n, 0) == 0 &&
                                                (nv[sub_n.size()] == ',' || nv.compare(sub_n.size(), 3, "，") == 0))) {
                                                sub_row = r;
                                                break;
                                            }
                                        }
                                    }
                                }
                                auto scan_row = [&](int32_t r) -> bool {
                                    if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) return false;
                                    const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                    if (!t) return false;
                                    if (norm_view(t) == want_sv) { mapped_row = r; return true; }
                                    return false;
                                };
                                if (mapped_row < 0 && sub_row >= 0) {
                                    for (int32_t r = sub_row + 1; r < rc_ed; ++r) {
                                        if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) break;
                                        if (scan_row(r)) break;
                                    }
                                }
                                if (mapped_row < 0) {
                                    for (int32_t r = 0; r < rc_ed; ++r) if (scan_row(r)) break;
                                }
                                if (mapped_row < 0 && sub_row >= 0) {
                                    int32_t target_ord = -1;
                                    for (const auto& fp : cands) {
                                        if (!std::filesystem::is_regular_file(fp, fec)) continue;
                                        std::ifstream in(fp, std::ios::binary);
                                        if (!in) continue;
                                        std::string ln;
                                        bool in_sub = false;
                                        int32_t k = 0;
                                        int32_t cnt = 0;
                                        while (std::getline(in, ln)) {
                                            ++k;
                                            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
                                            std::string_view sv(ln);
                                            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
                                            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
                                            if (sv.rfind(".子程序", 0) == 0) {
                                                in_sub = sv.find(sub_n) != std::string_view::npos;
                                                continue;
                                            }
                                            if (in_sub) {
                                                if (!sv.empty() && sv.front() != '.' && sv.front() != '\'' && sv.front() != '/') ++cnt;
                                                if (k == src_line) { target_ord = cnt; break; }
                                            }
                                        }
                                        if (target_ord > 0) break;
                                    }
                                    if (target_ord > 0) {
                                        int32_t cnt = 0;
                                        for (int32_t r = sub_row + 1; r < rc_ed; ++r) {
                                            if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) break;
                                            if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) continue;
                                            const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                            if (!t) continue;
                                            std::string_view tv(t);
                                            while (!tv.empty() && (tv.front() == ' ' || tv.front() == '\t')) tv.remove_prefix(1);
                                            if (tv.empty()) continue;
                                            if (++cnt == target_ord) { mapped_row = r; break; }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                if (mapped_row >= 0) {
                    d.handler_id = 0;
                    d.target_kind = core::BuildDiagTargetKind::None;
                    d.file = title;
                    d.line = mapped_row + 1;
                    sync_diag_message_editor_line(d.message, d.line);
                } else {
                    int n_stmt = 0;
                    const size_t sp = d.message.find("第 ");
                    if (sp != std::string::npos) {
                        n_stmt = std::atoi(d.message.c_str() + sp + std::strlen("第 "));
                    }
                    if (n_stmt <= 0) n_stmt = 1;
                    for (const auto& h : tdoc.raw.program.handlers) {
                        if (h.name != sub_n) continue;
                        if (const auto* a = tdoc.raw.program.FindAssembly(h.assembly)) {
                            if (!asm_n.empty() && a->name != asm_n) continue;
                        }
                        const int32_t ord_row = resolve_statement_ordinal_editor_row(
                            app, tab, h, n_stmt, false, nullptr);
                        if (ord_row >= 0) { mapped_row = ord_row; break; }
                        auto disp = eobjparse::program::DecodeHandlerCode(h.code, tdoc.raw.Charset());
                        const auto stmts = std::move(disp.statements);
                        uint32_t off = 0;
                        if (!stmts.empty()) {
                            const size_t idx = static_cast<size_t>(
                                std::min<int32_t>(n_stmt - 1, static_cast<int32_t>(stmts.size()) - 1));
                            off = stmts[idx].offset;
                        }
                        const auto srows = core::collect_handler_statement_rows(h, tdoc.raw.Charset());
                        int32_t sidx = -1;
                        for (size_t i = 0; i < srows.size(); ++i) {
                            if (srows[i].offset == off) { sidx = static_cast<int32_t>(i); break; }
                            if (srows[i].offset <= off) sidx = static_cast<int32_t>(i);
                        }
                        if (sidx < 0) sidx = 0;
                        const int32_t rc_ed2 = algui_code_editor_row_count(tab.editor);
                        int32_t sub_row2 = -1;
                        for (int32_t r = 0; r < rc_ed2; ++r) {
                            if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_SUB) continue;
                            const char* nm = algui_code_editor_cell_text(tab.editor, r, 0);
                            if (!nm) continue;
                            std::string_view nv(nm);
                            if (nv == sub_n || (nv.size() > sub_n.size() && nv.rfind(sub_n, 0) == 0 &&
                                (nv[sub_n.size()] == ',' || nv.compare(sub_n.size(), 3, "，") == 0))) {
                                sub_row2 = r;
                                break;
                            }
                        }
                        if (sub_row2 >= 0) {
                            int32_t cnt = 0;
                            for (int32_t r = sub_row2 + 1; r < rc_ed2; ++r) {
                                if (algui_code_editor_row_decl_kind(tab.editor, r) == ALGUI_CODE_DECL_SUB) break;
                                if (algui_code_editor_row_decl_kind(tab.editor, r) != ALGUI_CODE_DECL_NONE) continue;
                                const char* t = algui_code_editor_cell_text(tab.editor, r, 0);
                                if (!t) continue;
                                std::string_view tv(t);
                                while (!tv.empty() && (tv.front() == ' ' || tv.front() == '\t')) tv.remove_prefix(1);
                                if (tv.empty()) continue;
                                if (cnt == sidx) { mapped_row = r; break; }
                                ++cnt;
                            }
                        }
                        break;
                    }
                    if (mapped_row >= 0) {
                        d.handler_id = 0;
                        d.target_kind = core::BuildDiagTargetKind::None;
                        d.file = title;
                        d.line = mapped_row + 1;
                        sync_diag_message_editor_line(d.message, d.line);
                    }
                }
            }
        }
        // 最终防线：未归属当前页签（如 file 指向其他程序集或声明表）的整工程诊断不得泄漏入本页
        if (!d.file.empty() &&
            !diag_file_matches_doc_title(d.file, title) &&
            (tab_asm_name.empty() || !diag_file_matches_doc_title(d.file, tab_asm_name))) {
            continue;
        }
        push_diag(std::move(d));
    }
}

} // namespace code_ws_detail

void apply_live_easycl_lines_to_tab(IdeApp& app, const DocTabInfo& tab,
                                    const core::IdeProjectDoc& tdoc,
                                    const std::string& project_path,
                                    const std::vector<std::string>& raw_lines) {
    std::vector<core::BuildDiagnostic> merged;
    code_ws_detail::parse_and_merge_easycl_lines(app, tab, tdoc, project_path, raw_lines, merged);
    code_ws_detail::apply_tab_compile_diagnostics(app, tab, std::move(merged));
}

} // namespace easycore_ide
