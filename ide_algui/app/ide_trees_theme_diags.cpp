#include "ide_app.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_debug_session.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace easycore_ide {

bool diag_file_matches_doc_title(const std::string& diag_file, const std::string& doc_title) {
    if (doc_title.empty() || diag_file.empty()) return false;
    if (diag_file == doc_title) return true;
    if (diag_file.size() > doc_title.size() && diag_file.compare(0, doc_title.size(), doc_title) == 0) {
        const std::string_view tail(diag_file.data() + doc_title.size(), diag_file.size() - doc_title.size());
        if (tail.starts_with(" › ") || tail.starts_with(" > ") || tail.starts_with(" [")) return true;
    }
    return false;
}


bool parse_diag_statement_ordinal(std::string_view text, int32_t& ordinal) {
    ordinal = 0;
    constexpr std::string_view kPrefix = "第 ";
    constexpr std::string_view kSuffix = " 条语句";
    for (size_t p = 0; (p = text.find(kPrefix, p)) != std::string_view::npos; p += kPrefix.size()) {
        const size_t q = text.find(kSuffix, p + kPrefix.size());
        if (q == std::string_view::npos) continue;
        size_t a = p + kPrefix.size(), b = q;
        while (a < b && (text[a] == ' ' || text[a] == '\t')) ++a;
        while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t')) --b;
        if (a >= b || b - a > 6) continue;
        int32_t v = 0;
        bool ok = true;
        for (size_t i = a; i < b; ++i) {
            const char c = text[i];
            if (c < '0' || c > '9') { ok = false; break; }
            v = v * 10 + (c - '0');
        }
        if (ok && v > 0) { ordinal = v; return true; }
    }
    return false;
}


int32_t resolve_statement_ordinal_editor_row(const IdeApp& app, const DocTabInfo& tab,
                                             const eobjparse::sections::Handler& h, int32_t ordinal,
                                             bool exclude_masked_in_ordinal,
                                             uint32_t* out_stmt_offset) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor || ordinal <= 0) {
        return -1;
    }
    const alg_widget ce = tab.editor;
    const int32_t rc = algui_code_editor_row_count(ce);
    if (rc <= 0) {
        return -1;
    }
    const auto charset = app.project_doc.raw.Charset();
    auto decoded = eobjparse::program::DecodeHandlerCode(h.code, charset);
    std::vector<eobjparse::program::Statement> all_stmts;
    const bool has_folded = std::any_of(decoded.statements.begin(), decoded.statements.end(),
                                        [](const eobjparse::program::Statement& row) {
                                            return row.hasCall && (row.flags & 8u) != 0u;
                                        });
    const std::span<const uint8_t> stream(h.code.statements.data(), h.code.statements.size());
    if (has_folded) {
        if (auto expanded = eobjparse::program::DecodeStatementsForSource(stream, charset)) {
            all_stmts = std::move(*expanded);
        } else {
            all_stmts = std::move(decoded.statements);
        }
    } else {
        all_stmts = std::move(decoded.statements);
    }
    auto is_displayed_stmt = [](const eobjparse::program::Statement& st) -> bool {
        const uint8_t tag = st.tag;
        if ((tag >= 0x51u && tag <= 0x55u) || tag == 0x75u || tag == 0x50u ||
            tag == 0x72u || tag == 0x73u || tag == 0x6Du || tag == 0x6Fu || tag == 0x74u) {
            return false;
        }
        if (!st.hasCall) {
            const bool pending = (st.flags & 0x60u) == 0x40u && !st.firstText.empty();
            if (!pending) return false;
        }
        if (st.library == 0xFFFFu && st.firstText.empty() && st.secondText.empty()) return false;
        return true;
    };

    int32_t kept_idx = -1;
    uint32_t matched_offset = 0;
    if (exclude_masked_in_ordinal) {
        // easycl 语义检查会先执行 RemoveCommentedStatements 再按 index+1 编号“第 N 条语句”，
        // 而代码编辑器保留屏蔽行与待编译行；先在未屏蔽流取原始偏移，再映射回完整显示流。
        std::vector<eobjparse::program::Statement> unmasked = all_stmts;
        eobjparse::program::RemoveCommentedStatements(unmasked, stream);
        const eobjparse::program::Statement* target = nullptr;
        if (static_cast<size_t>(ordinal) <= unmasked.size()) {
            target = &unmasked[static_cast<size_t>(ordinal - 1)];
        } else if (static_cast<size_t>(ordinal) <= all_stmts.size()) {
            target = &all_stmts[static_cast<size_t>(ordinal - 1)];
        }
        if (!target || !is_displayed_stmt(*target)) return -1;
        int32_t kept_count = 0;
        for (const auto& st : all_stmts) {
            const bool keep = is_displayed_stmt(st);
            if (keep && st.offset == target->offset && st.tag == target->tag) {
                kept_idx = kept_count;
                matched_offset = st.offset;
                break;
            }
            if (keep) ++kept_count;
        }
    } else {
        if (static_cast<size_t>(ordinal) > all_stmts.size()) {
            return -1;
        }
        int32_t kept_count = 0;
        for (size_t i = 0; i < all_stmts.size(); ++i) {
            const bool keep = is_displayed_stmt(all_stmts[i]);
            if (static_cast<int32_t>(i) == ordinal - 1) {
                if (keep) {
                    kept_idx = kept_count;
                    matched_offset = all_stmts[i].offset;
                }
                break;
            }
            if (keep) ++kept_count;
        }
    }
    if (kept_idx < 0) return -1;

    auto trim_ws = [](std::string_view v) {
        while (!v.empty() && (v.front() == ' ' || v.front() == '\t' || v.front() == '\r')) v.remove_prefix(1);
        while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r')) v.remove_suffix(1);
        return v;
    };
    int32_t sub_row = -1;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ce, r) != ALGUI_CODE_DECL_SUB) continue;
        const char* nm = algui_code_editor_cell_text(ce, r, 0);
        if (!nm) continue;
        const std::string_view nv = trim_ws(nm);
        if (nv == h.name || (nv.size() > h.name.size() && nv.rfind(h.name, 0) == 0 &&
            (nv[h.name.size()] == ',' || nv[h.name.size()] == ' ' ||
             nv.compare(h.name.size(), 3, "，") == 0))) {
            sub_row = r;
            break;
        }
    }
    if (sub_row < 0) return -1;
    int32_t cur = 0;
    for (int32_t r = sub_row + 1; r < rc; ++r) {
        const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
        if (dk == ALGUI_CODE_DECL_SUB) break;
        if (dk != ALGUI_CODE_DECL_NONE) continue;
        const char* txt = algui_code_editor_cell_text(ce, r, 0);
        if (!txt) continue;
        const std::string_view tv = trim_ws(txt);
        if (tv.empty()) continue;
        if (cur == kept_idx) {
            if (out_stmt_offset) *out_stmt_offset = matched_offset;
            return r;
        }
        ++cur;
    }
    return -1;
}


// 错误列表“行”列显示：已打开代码页实时按当前编辑器物理行解析；未打开页沿用重映射后的整页行号。
int32_t error_diag_display_line(const IdeApp& app, const core::BuildDiagnostic& diag) {
    const int32_t line = diag.line;
    if (diag.file.empty()) return line;
    const DocTabInfo* dtab = nullptr;
    for (const auto& tab : app.doc_list) {
        if (tab.kind == DocTabInfo::Kind::Code && tab.editor &&
            diag_file_matches_doc_title(diag.file, tab.title)) {
            dtab = &tab;
            break;
        }
    }
    if (!dtab) return line;
    const int32_t r = resolve_diagnostic_editor_row(app, *dtab, diag);
    if (r >= 0) return r + 1;
    // 回退处理：commit 阶段只有“第 N 条语句”且行号缺失时，按“程序集 › 子程序”名定位
    if (line <= 0) {
        int32_t ordinal = 0;
        if (parse_diag_statement_ordinal(diag.message, ordinal)) {
            const std::string_view fv(diag.file);
            constexpr std::string_view kSepU8 = " › ";
            constexpr std::string_view kSepAscii = " > ";
            size_t sep_len = 0;
            size_t sp = fv.find(kSepU8);
            if (sp != std::string_view::npos) {
                sep_len = kSepU8.size();
            } else {
                sp = fv.find(kSepAscii);
                if (sp != std::string_view::npos) sep_len = kSepAscii.size();
            }
            if (sp != std::string_view::npos) {
                std::string_view sub_v = fv.substr(sp + sep_len);
                while (!sub_v.empty() && (sub_v.front() == ' ' || sub_v.front() == '\t')) sub_v.remove_prefix(1);
                while (!sub_v.empty() && (sub_v.back() == ' ' || sub_v.back() == '\t')) sub_v.remove_suffix(1);
                const auto& prog = app.project_doc.raw.program;
                if (dtab->asm_index >= 0 && static_cast<size_t>(dtab->asm_index) < prog.assemblies.size()) {
                    const auto aid = prog.assemblies[static_cast<size_t>(dtab->asm_index)].id;
                    for (const auto& h : prog.handlers) {
                        if (h.assembly == aid && h.name == sub_v) {
                            const int32_t rr = resolve_statement_ordinal_editor_row(
                                app, *dtab, h, ordinal, true, nullptr);
                            if (rr >= 0) return rr + 1;
                        }
                    }
                }
            }
        }
    }
    return line;
}


void sync_diag_message_editor_line(std::string& message, int32_t editor_line) {
    if (editor_line <= 0 || message.empty()) return;
    // 将编译器无 sourceMap 时按底层二进制语句流打印的 “第 N 条语句” 同步为编辑器真实整页行号 “第 <editor_line> 行”，
    // 消除编辑器红点、错误列表“行”列与错误说明文字三套数字打架的问题。
    constexpr std::string_view kSuffix = " 条语句";
    const std::string replacement = "第 " + std::to_string(editor_line) + " 行";
    const auto replace_pattern = [&](std::string_view prefix) {
        size_t pos = 0;
        while ((pos = message.find(prefix, pos)) != std::string::npos) {
            const size_t digits_start = pos + prefix.size();
            size_t q = digits_start;
            while (q < message.size() && message[q] >= '0' && message[q] <= '9') ++q;
            if (q > digits_start && message.compare(q, kSuffix.size(), kSuffix) == 0) {
                const size_t lead = prefix.size() - std::string_view("第 ").size();
                message.replace(pos + lead, (q + kSuffix.size()) - (pos + lead), replacement);
                pos += lead + replacement.size();
            } else {
                pos = digits_start;
            }
        }
    };
    replace_pattern(" 第 ");
    replace_pattern("（第 ");
}


int32_t resolve_diagnostic_editor_row(const IdeApp& app, const DocTabInfo& tab,
                                      const core::BuildDiagnostic& diag) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return -1;
    const alg_widget ce = tab.editor;
    const int32_t rc = algui_code_editor_row_count(ce);
    if (rc <= 0) return -1;

    auto is_nonblank_stmt = [&](int32_t r) -> bool {
        if (algui_code_editor_row_decl_kind(ce, r) != ALGUI_CODE_DECL_NONE) return false;
        const char* txt = algui_code_editor_cell_text(ce, r, 0);
        if (!txt) return false;
        while (*txt == ' ' || *txt == '\t' || *txt == '\r' || *txt == '\n') ++txt;
        return *txt != '\0';
    };
    auto find_sub_row = [&](std::string_view sub_name) -> int32_t {
        for (int32_t r = 0; r < rc; ++r) {
            if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_SUB) {
                const char* nm = algui_code_editor_cell_text(ce, r, 0);
                if (nm && sub_name == nm) return r;
            }
        }
        return -1;
    };
    auto find_nth_in_section = [&](int32_t start_row, int32_t stop_dk,
                                   int32_t want_dk, int32_t nth) -> int32_t {
        if (nth < 0) return start_row;
        int32_t seen = 0;
        for (int32_t r = start_row + 1; r < rc; ++r) {
            const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
            if (stop_dk != ALGUI_CODE_DECL_NONE && dk == stop_dk) break;
            if (dk == want_dk) {
                if (seen == nth) return r;
                ++seen;
            }
        }
        return start_row;
    };

    using TK = core::BuildDiagTargetKind;
    if (app.has_loaded_project) {
        const auto& prog = app.project_doc.raw.program;
        switch (diag.target_kind) {
            case TK::GlobalVariable: {
                if (tab.key != "code:globals") return -1;
                if (diag.item_index >= 0) {
                    int32_t seen = 0;
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_GLOBAL) {
                            if (seen == diag.item_index) return r;
                            ++seen;
                        }
                    }
                }
                return diag.line > 0 ? std::clamp<int32_t>(diag.line - 1, 0, rc - 1) : 0;
            }
            case TK::DataType:
            case TK::DataTypeMember: {
                if (tab.key != "code:datatypes") return -1;
                std::string dt_name;
                int32_t dt_visible_ordinal = -1;
                int32_t visible_seen = 0;
                for (const auto& dt : prog.dataTypes) {
                    if (dt.flags & 0x02u) continue;
                    if (dt.id == diag.owner_id) {
                        dt_name = dt.name;
                        dt_visible_ordinal = visible_seen;
                        break;
                    }
                    ++visible_seen;
                }
                int32_t dt_row = -1;
                if (dt_visible_ordinal >= 0) {
                    int32_t seen_rows = 0;
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_DATA_TYPE) {
                            if (seen_rows == dt_visible_ordinal) {
                                const char* nm = algui_code_editor_cell_text(ce, r, 0);
                                if (dt_name.empty() || (nm && dt_name == nm)) {
                                    dt_row = r;
                                }
                                break;
                            }
                            ++seen_rows;
                        }
                    }
                }
                if (dt_row < 0 && !dt_name.empty()) {
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_DATA_TYPE) {
                            const char* nm = algui_code_editor_cell_text(ce, r, 0);
                            if (nm && dt_name == nm) { dt_row = r; break; }
                        }
                    }
                }
                if (dt_row >= 0) {
                    if (diag.target_kind == TK::DataType) return dt_row;
                    return find_nth_in_section(dt_row, ALGUI_CODE_DECL_DATA_TYPE,
                                               ALGUI_CODE_DECL_MEMBER, diag.item_index);
                }
                return diag.line > 0 ? std::clamp<int32_t>(diag.line - 1, 0, rc - 1) : 0;
            }
            case TK::DllParameter: {
                if (tab.key != "code:dll") return -1;
                std::string dll_name;
                for (const auto& dll : prog.dllCommands) {
                    if (dll.id == diag.owner_id) { dll_name = dll.name; break; }
                }
                int32_t dll_row = -1;
                if (!dll_name.empty()) {
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_DLL_CMD) {
                            const char* nm = algui_code_editor_cell_text(ce, r, 0);
                            if (nm && dll_name == nm) { dll_row = r; break; }
                        }
                    }
                }
                if (dll_row >= 0) {
                    return find_nth_in_section(dll_row, ALGUI_CODE_DECL_DLL_CMD,
                                               ALGUI_CODE_DECL_DLL_PARAM, diag.item_index);
                }
                return diag.line > 0 ? std::clamp<int32_t>(diag.line - 1, 0, rc - 1) : 0;
            }
            case TK::AssemblyVariable: {
                if (tab.asm_index < 0 ||
                    static_cast<size_t>(tab.asm_index) >= prog.assemblies.size()) return -1;
                if (prog.assemblies[static_cast<size_t>(tab.asm_index)].id != diag.owner_id) return -1;
                if (diag.item_index >= 0) {
                    int32_t seen = 0;
                    for (int32_t r = 0; r < rc; ++r) {
                        if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_ASSEMBLY_VAR) {
                            if (seen == diag.item_index) return r;
                            ++seen;
                        }
                    }
                }
                return 0;
            }
            case TK::Subroutine:
            case TK::Parameter:
            case TK::LocalVariable:
            case TK::Statement:
            case TK::None: {
                if (diag.handler_id != 0) {
                    if (tab.asm_index < 0 ||
                        static_cast<size_t>(tab.asm_index) >= prog.assemblies.size()) return -1;
                    const auto* h = prog.FindHandler(diag.handler_id);
                    if (!h || prog.assemblies[static_cast<size_t>(tab.asm_index)].id != h->assembly) {
                        return -1;
                    }
                    const int32_t sub_row = find_sub_row(h->name);
                    if (sub_row < 0) return -1;
                    if (diag.target_kind == TK::Subroutine) return sub_row;
                    if (diag.target_kind == TK::Statement) {
                        // easycl 在快照 .e 上恢复待编译语句后会改变后续语句的字节偏移，
                        // 但语句序号保持不变；优先用“第 N 条语句”定位，避免错行。
                        int32_t ordinal = 0;
                        if (parse_diag_statement_ordinal(diag.message, ordinal)) {
                            const int32_t r = resolve_statement_ordinal_editor_row(
                                app, tab, *h, ordinal, true, nullptr);
                            if (r >= 0) return r;
                        }
                    }
                    if (diag.target_kind == TK::Parameter) {
                        return find_nth_in_section(sub_row, ALGUI_CODE_DECL_SUB,
                                                   ALGUI_CODE_DECL_PARAM, diag.item_index);
                    }
                    if (diag.target_kind == TK::LocalVariable) {
                        return find_nth_in_section(sub_row, ALGUI_CODE_DECL_SUB,
                                                   ALGUI_CODE_DECL_LOCAL, diag.item_index);
                    }
                    // Statement（按 stmt_offset 映射至非空语句行，与调试器行号规则一致）
                    const auto stmt_rows = core::collect_handler_statement_rows(
                        *h, app.project_doc.raw.Charset());
                    int32_t stmt_idx = -1;
                    for (size_t i = 0; i < stmt_rows.size(); ++i) {
                        if (stmt_rows[i].offset == diag.stmt_offset) {
                            stmt_idx = static_cast<int32_t>(i);
                            break;
                        }
                        if (stmt_rows[i].offset <= diag.stmt_offset) {
                            stmt_idx = static_cast<int32_t>(i);
                        }
                    }
                    if (stmt_idx < 0 && diag.line > 0) stmt_idx = diag.line - 1;
                    if (stmt_idx < 0) return sub_row;
                    int32_t cur_body = 0;
                    int32_t last_body = sub_row;
                    for (int32_t r = sub_row + 1; r < rc; ++r) {
                        const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
                        if (dk == ALGUI_CODE_DECL_SUB) break;
                        if (is_nonblank_stmt(r)) {
                            last_body = r;
                            if (cur_body == stmt_idx) return r;
                            ++cur_body;
                        }
                    }
                    return last_body;
                }
                break;
            }
        }
    }

    // 回退匹配：代码页实时语法错误或合成诊断（无 handler_id，按标签名 + 1 基整页行号匹配）
    if (diag.target_kind == TK::None && diag.handler_id == 0 && !diag.file.empty() &&
        diag_file_matches_doc_title(diag.file, tab.title) && diag.line > 0) {
        return std::clamp<int32_t>(diag.line - 1, 0, rc - 1);
    }
    return -1;
}


void remap_build_diagnostics_to_editor_lines(IdeApp& app, std::vector<core::BuildDiagnostic>& diags) {
    if (diags.empty() || !app.has_loaded_project) return;
    using TK = core::BuildDiagTargetKind;
    const auto& prog = app.project_doc.raw.program;

    auto find_asm_index_by_id = [&](uint32_t asm_id) -> int32_t {
        for (size_t i = 0; i < prog.assemblies.size(); ++i) {
            if (prog.assemblies[i].id == asm_id) return static_cast<int32_t>(i);
        }
        return -1;
    };

    struct TargetPage {
        std::string key;
        int32_t     asm_index = -1;
    };
    auto resolve_target_page = [&](const core::BuildDiagnostic& d) -> TargetPage {
        switch (d.target_kind) {
            case TK::GlobalVariable:
                return {"code:globals", -1};
            case TK::DataType:
            case TK::DataTypeMember:
                return {"code:datatypes", -1};
            case TK::DllParameter:
                return {"code:dll", -1};
            case TK::AssemblyVariable:
                if (d.owner_id != 0) {
                    const int32_t ai = find_asm_index_by_id(d.owner_id);
                    if (ai >= 0) return {ai == 0 ? "code:main" : ("code:asm:" + std::to_string(ai)), ai};
                }
                return {};
            case TK::Subroutine:
            case TK::Parameter:
            case TK::LocalVariable:
            case TK::Statement:
            case TK::None:
                if (d.handler_id != 0) {
                    if (const auto* h = prog.FindHandler(d.handler_id)) {
                        const int32_t ai = find_asm_index_by_id(h->assembly);
                        if (ai >= 0) return {ai == 0 ? "code:main" : ("code:asm:" + std::to_string(ai)), ai};
                    }
                }
                return {};
        }
        return {};
    };

    // 1) 优先用已打开的实时代码页签重映射（保留未保存编辑后的精确行号）；
    //    未打开的目标页收集下来，按页签分组通过隐藏的临时代码编辑器一次性按相同排版规则换算。
    std::unordered_map<std::string, std::pair<TargetPage, std::vector<size_t>>> closed_groups;
    for (size_t idx = 0; idx < diags.size(); ++idx) {
        auto& diag = diags[idx];
        const TargetPage tp = resolve_target_page(diag);
        if (tp.key.empty()) continue;

        int32_t mapped_row = -1;
        bool found_open_tab = false;
        for (const auto& tab : app.doc_list) {
            if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
            const bool tab_match = (tp.asm_index >= 0)
                ? (tab.asm_index == tp.asm_index)
                : (tab.key == tp.key);
            if (!tab_match) continue;
            found_open_tab = true;
            mapped_row = resolve_diagnostic_editor_row(app, tab, diag);
            break;
        }
        if (found_open_tab) {
            if (mapped_row >= 0) {
                if (diag.target_kind == TK::Statement && diag.handler_id != 0) {
                    int32_t ord = 0;
                    if (parse_diag_statement_ordinal(diag.message, ord)) {
                        if (const auto* h = prog.FindHandler(diag.handler_id)) {
                            uint32_t pre_off = 0;
                            for (const auto& tab : app.doc_list) {
                                if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
                                const bool tab_match = (tp.asm_index >= 0)
                                    ? (tab.asm_index == tp.asm_index)
                                    : (tab.key == tp.key);
                                if (!tab_match) continue;
                                if (resolve_statement_ordinal_editor_row(
                                        app, tab, *h, ord, true, &pre_off) >= 0) {
                                    diag.stmt_offset = pre_off;
                                }
                                break;
                            }
                        }
                    }
                }
                diag.line = mapped_row + 1;
                sync_diag_message_editor_line(diag.message, diag.line);
            }
        } else {
            auto& entry = closed_groups[tp.key];
            entry.first = tp;
            entry.second.push_back(idx);
        }
    }

    // 2) 对尚未打开的代码页签：直接从内存工程模型格式化并交由隐藏临时代码编辑器按 1:1 规则算出行号，
    //    确保“页签没打开直接编译”也能显示与代码编辑器完全一致的整页行号。
    if (!closed_groups.empty() && app.window) {
        alg_widget root = alg_window_root(app.window);
        if (root) {
            const alg_rect zero{0, 0, 0, 0};
            alg_widget scratch_ce = alg_widget_create_ex(root, ALGUI_CLASS_CODE_EDITOR, &zero);
            if (scratch_ce) {
                alg_widget_set_visible(scratch_ce, 0);
                alg_widget_set_focusable(scratch_ce, 0);
                for (const auto& [key, grp] : closed_groups) {
                    const TargetPage& tp = grp.first;
                    std::string src;
                    if (tp.asm_index >= 0) {
                        src = ec::core::format_assembly_source(
                            app.project_doc.raw, static_cast<size_t>(tp.asm_index), &app.sdk_meta);
                    } else if (tp.key == "code:globals") {
                        src = ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta);
                    } else if (tp.key == "code:datatypes") {
                        src = ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta);
                    } else if (tp.key == "code:dll") {
                        src = ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta);
                    }
                    if (src.empty()) continue;
                    int32_t err_ln = 0;
                    if (!algui_code_editor_load_source(scratch_ce, src.c_str(), &err_ln)) continue;

                    DocTabInfo temp_tab{};
                    temp_tab.kind = DocTabInfo::Kind::Code;
                    temp_tab.key = tp.key;
                    temp_tab.asm_index = tp.asm_index;
                    temp_tab.editor = scratch_ce;
                    for (size_t idx : grp.second) {
                        auto& diag = diags[idx];
                        const int32_t row = resolve_diagnostic_editor_row(app, temp_tab, diag);
                        if (row >= 0) {
                            if (diag.target_kind == TK::Statement && diag.handler_id != 0) {
                                int32_t ord = 0;
                                if (parse_diag_statement_ordinal(diag.message, ord)) {
                                    if (const auto* h = prog.FindHandler(diag.handler_id)) {
                                        uint32_t pre_off = 0;
                                        if (resolve_statement_ordinal_editor_row(
                                                app, temp_tab, *h, ord, true, &pre_off) >= 0) {
                                            diag.stmt_offset = pre_off;
                                        }
                                    }
                                }
                            }
                            diag.line = row + 1;
                            sync_diag_message_editor_line(diag.message, diag.line);
                        }
                    }
                }
                alg_widget_destroy(scratch_ce);
            }
        }
    }

    // 3) 重映射完成后去重，防止同一错误因来源不同产生重复行
    std::unordered_set<std::string> seen;
    std::vector<core::BuildDiagnostic> deduped;
    deduped.reserve(diags.size());
    for (auto& d : diags) {
        const std::string key = std::to_string(d.kind) + "|" + d.code + "|" + d.file + "|" +
                                d.message + "|" + std::to_string(d.line);
        if (seen.insert(key).second) {
            deduped.push_back(std::move(d));
        }
    }
    diags = std::move(deduped);
}


void apply_build_diagnostics_to_editor(const IdeApp& app, const DocTabInfo& tab) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return;
    const alg_widget ce = tab.editor;
    const int32_t rc = algui_code_editor_row_count(ce);
    const uint32_t diag_mask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    for (int32_t r = 0; r < rc; ++r) {
        const uint32_t fl = algui_code_editor_row_flags(ce, r);
        if (fl & diag_mask) {
            algui_code_editor_set_row_flags(ce, r, fl & ~diag_mask);
        }
    }
    for (const auto& d : app.build_diagnostics) {
        if (d.kind != 0 && d.kind != 1) continue;
        const int32_t r = resolve_diagnostic_editor_row(app, tab, d);
        if (r < 0 || r >= rc) continue;
        const uint32_t fl = algui_code_editor_row_flags(ce, r);
        const uint32_t add = (d.kind == 0) ? ALGUI_CODE_ROW_ERROR : ALGUI_CODE_ROW_WARNING;
        algui_code_editor_set_row_flags(ce, r, fl | add);
    }
}


void apply_build_diagnostics_to_all_editors(const IdeApp& app) {
    for (const auto& tab : app.doc_list) {
        if (tab.kind == DocTabInfo::Kind::Code && tab.editor) {
            apply_build_diagnostics_to_editor(app, tab);
        }
    }
}

} // namespace easycore_ide
