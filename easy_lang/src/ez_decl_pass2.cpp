#include "ez_compiler_internal.hpp"

#include "easy_lang/lexer.hpp"
#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/text.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <limits>

namespace easy_lang::ez_detail {

namespace {


// Splits an executable statement line into code and optional trailing comment (//, ', ‘, ’)
// while respecting ASCII "..." and Chinese “...” string literals.
void split_inline_comment(std::string_view line, std::string& code_out, std::string& comment_out) {
    bool in_ascii = false;
    int cn_depth = 0;
    for (size_t i = 0; i < line.size();) {
        if (in_ascii) {
            if (line[i] == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                i += 2;
                continue;
            }
            if (line[i] == '"') {
                in_ascii = false;
            }
            ++i;
            continue;
        }
        if (cn_depth > 0) {
            if (line.substr(i).starts_with("\xE2\x80\x9C")) {
                ++cn_depth;
                i += 3;
                continue;
            }
            if (line.substr(i).starts_with("\xE2\x80\x9D")) {
                --cn_depth;
                i += 3;
                continue;
            }
            i += utf8_char_length(static_cast<unsigned char>(line[i]));
            continue;
        }
        if (line[i] == '"') {
            in_ascii = true;
            ++i;
            continue;
        }
        if (line.substr(i).starts_with("\xE2\x80\x9C")) {
            cn_depth = 1;
            i += 3;
            continue;
        }
        if (line[i] == '\'') {
            code_out = trim_str(line.substr(0, i));
            comment_out = trim_str(line.substr(i + 1));
            return;
        }
        if (line.substr(i).starts_with("//")) {
            code_out = trim_str(line.substr(0, i));
            comment_out = trim_str(line.substr(i + 2));
            return;
        }
        if (line.substr(i).starts_with("\xE2\x80\x98") || line.substr(i).starts_with("\xE2\x80\x99")) {
            code_out = trim_str(line.substr(0, i));
            comment_out = trim_str(line.substr(i + 3));
            return;
        }
        i += utf8_char_length(static_cast<unsigned char>(line[i]));
    }
    code_out = trim_str(line);
    comment_out.clear();
}

// Pending Binary Statement Encoding (Compatible with easycl RestoreSavedStatements)

void append_u16_le(eobjparse::bytes& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

void append_u32_le(eobjparse::bytes& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void append_pending_row(eobjparse::bytes& stream,
                        uint8_t tag,
                        uint32_t command,
                        uint16_t library,
                        uint16_t flags,
                        std::string_view first_text,
                        std::string_view second_text) {
    stream.push_back(tag);
    append_u32_le(stream, command);
    append_u16_le(stream, library);
    append_u16_le(stream, flags);
    append_u32_le(stream, static_cast<uint32_t>(first_text.size()));
    if (!first_text.empty()) {
        stream.append(first_text.data(), first_text.size());
    }
    append_u32_le(stream, static_cast<uint32_t>(second_text.size()));
    if (!second_text.empty()) {
        stream.append(second_text.data(), second_text.size());
    }
    stream.push_back(eobjparse::program::TokenByte(eobjparse::program::Token::NoCallTarget));
    stream.push_back(eobjparse::program::TokenByte(eobjparse::program::Token::ArgumentsEnd));
}

std::string normalize_call_parens(std::string_view keyword, std::string_view tail) {
    tail = trim_sv(tail);
    if (tail.empty()) {
        return std::string(keyword) + " ()";
    }
    if (tail.front() == '(' || tail.starts_with("\xEF\xBC\x88")) {
        return std::string(keyword) + " " + std::string(tail);
    }
    return std::string(keyword) + " (" + std::string(tail) + ")";
}

struct ControlFrame {
    enum class Kind : uint8_t { If, IfTrue, Switch, Loop } kind = Kind::If;
    uint32_t open_line = 0;
    bool seen_else_or_default = false;
    uint32_t expected_tail_cmd = 0;
};

struct HandlerStreamBuilder {
    eobjparse::bytes stream;
    std::vector<ControlFrame> stack;

    void emit_statement(uint32_t handler_id,
                        std::string_view raw_trimmed,
                        const SourceLocation& loc,
                        SourceMap& smap,
                        std::vector<EzDiagnostic>& diags,
                        bool& ok) {
        std::string code;
        std::string comment;
        split_inline_comment(raw_trimmed, code, comment);
        if (code.empty()) return;

        using Tok = eobjparse::program::Token;
        const auto tb = [](Tok t) noexcept { return eobjparse::program::TokenByte(t); };

        // Conditional compilation markers (.条件判断开始 / .条件判断 / .条件默认 / .条件否则 / .条件判断结束)
        // must remain verbatim 0x6A pending text rows for easycl::project::FilterConditionalMethods.
        if (starts_with_decl_directive(code, ".条件判断开始") ||
            starts_with_decl_directive(code, ".条件判断") ||
            starts_with_decl_directive(code, ".条件默认") ||
            starts_with_decl_directive(code, ".条件否则") ||
            starts_with_decl_directive(code, ".条件判断结束")) {
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::CallStatement), 0u,
                               eobjparse::program::CallLibrary::kPendingText,
                               0x0040u, code, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }

        std::string_view body = code;
        const bool had_dot = (!body.empty() && body.front() == '.');
        if (had_dot) body.remove_prefix(1);

        auto fail = [&](std::string msg) {
            ok = false;
            diags.push_back(EzDiagnostic{loc, "E2101", std::move(msg), true});
        };

        // 1. Structural block closers & separators
        if (starts_with_decl_directive(body, "如果结束")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::If) {
                fail("多余的 '如果结束'，找不到匹配的 '如果'");
                return;
            }
            if (!stack.back().seen_else_or_default) stream.push_back(tb(Tok::ElseSeparator));
            stack.pop_back();
            stream.push_back(tb(Tok::IfBranchEnd));
            stream.push_back(tb(Tok::IfEnd));
            return;
        }
        if (starts_with_decl_directive(body, "如果真结束")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::IfTrue) {
                fail("多余的 '如果真结束'，找不到匹配的 '如果真'");
                return;
            }
            stack.pop_back();
            stream.push_back(tb(Tok::IfTrueBranchEnd));
            stream.push_back(tb(Tok::IfTrueEnd));
            return;
        }
        if (starts_with_decl_directive(body, "否则")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::If ||
                stack.back().seen_else_or_default) {
                fail("'否则' 必须位于 '如果' 块内且只能出现一次");
                return;
            }
            stack.back().seen_else_or_default = true;
            stream.push_back(tb(Tok::ElseSeparator));
            return;
        }
        if (starts_with_decl_directive(body, "判断结束")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::Switch) {
                fail("多余的 '判断结束'，找不到匹配的 '判断开始'");
                return;
            }
            if (!stack.back().seen_else_or_default) {
                stream.push_back(tb(Tok::CaseBranchEnd));
                stream.push_back(tb(Tok::DefaultSeparator));
            }
            stack.pop_back();
            stream.push_back(tb(Tok::DefaultBranchEnd));
            stream.push_back(tb(Tok::SwitchEnd));
            return;
        }
        if (starts_with_decl_directive(body, "默认")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::Switch ||
                stack.back().seen_else_or_default) {
                fail("'默认' 必须位于 '判断' 块内且只能出现一次");
                return;
            }
            stack.back().seen_else_or_default = true;
            stream.push_back(tb(Tok::CaseBranchEnd));
            stream.push_back(tb(Tok::DefaultSeparator));
            return;
        }

        // 2. Control-flow headers & loop tails (pending rows with exact block tag)
        if (starts_with_decl_directive(body, "如果真")) {
            stack.push_back(ControlFrame{ControlFrame::Kind::IfTrue, loc.line, false, 0u});
            const std::string norm =
                normalize_call_parens("如果真", body.substr(std::string_view("如果真").size()));
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::IfTrueStatement), 1u, 0u, 0x0040u, norm, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }
        if (starts_with_decl_directive(body, "如果")) {
            stack.push_back(ControlFrame{ControlFrame::Kind::If, loc.line, false, 0u});
            const std::string norm =
                normalize_call_parens("如果", body.substr(std::string_view("如果").size()));
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::IfStatement), 0u, 0u, 0x0040u, norm, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }
        if (starts_with_decl_directive(body, "判断开始")) {
            stack.push_back(ControlFrame{ControlFrame::Kind::Switch, loc.line, false, 0u});
            stream.push_back(tb(Tok::SwitchBegin));
            const std::string norm =
                normalize_call_parens("判断", body.substr(std::string_view("判断开始").size()));
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::CaseStatement), 2u, 0u, 0x0040u, norm, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }
        // Note: must check loop keywords before "判断" because "判断循环首/尾" starts with "判断"!
        struct LoopSpec {
            std::string_view head;
            std::string_view tail;
            uint32_t head_cmd;
            uint32_t tail_cmd;
        };
        static constexpr LoopSpec kLoops[] = {
            {"计次循环首", "计次循环尾", 7u, 8u},
            {"判断循环首", "判断循环尾", 3u, 4u},
            {"循环判断首", "循环判断尾", 5u, 6u},
            {"变量循环首", "变量循环尾", 9u, 10u},
        };
        for (const auto& lp : kLoops) {
            if (starts_with_decl_directive(body, lp.head)) {
                stack.push_back(ControlFrame{ControlFrame::Kind::Loop, loc.line, false, lp.tail_cmd});
                const std::string norm = normalize_call_parens(lp.head, body.substr(lp.head.size()));
                const uint32_t off = static_cast<uint32_t>(stream.size());
                append_pending_row(stream, tb(Tok::LoopBegin), lp.head_cmd, 0u, 0x0040u, norm, comment);
                smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
                return;
            }
            if (starts_with_decl_directive(body, lp.tail)) {
                if (stack.empty() || stack.back().kind != ControlFrame::Kind::Loop ||
                    stack.back().expected_tail_cmd != lp.tail_cmd) {
                    fail("循环尾 '" + std::string(lp.tail) + "' 与当前循环首不匹配");
                    return;
                }
                stack.pop_back();
                stream.push_back(tb(Tok::LoopBodyEnd));
                const std::string norm = normalize_call_parens(lp.tail, body.substr(lp.tail.size()));
                const uint32_t off = static_cast<uint32_t>(stream.size());
                append_pending_row(stream, tb(Tok::LoopTail), lp.tail_cmd, 0u, 0x0040u, norm, comment);
                smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
                return;
            }
        }
        if (starts_with_decl_directive(body, "判断")) {
            const std::string norm =
                normalize_call_parens("判断", body.substr(std::string_view("判断").size()));
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::Switch) {
                // First bare `判断 (...)` opens a Switch block (matches source_export output).
                stack.push_back(ControlFrame{ControlFrame::Kind::Switch, loc.line, false, 0u});
                stream.push_back(tb(Tok::SwitchBegin));
            } else {
                stream.push_back(tb(Tok::CaseBranchEnd));
            }
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::CaseStatement), 2u, 0u, 0x0040u, norm, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }

        // 3. Modern structured statements (.尝试 / .出错 / .尝试结束 / .并发 / .并发结束)
        std::string stmt_text = code;
        if (starts_with_decl_directive(body, "尝试结束")) {
            stmt_text = normalize_call_parens("_尝试结束", body.substr(std::string_view("尝试结束").size()));
        } else if (starts_with_decl_directive(body, "尝试")) {
            stmt_text = normalize_call_parens("尝试", body.substr(std::string_view("尝试").size()));
        } else if (starts_with_decl_directive(body, "出错")) {
            stmt_text = normalize_call_parens("出错", body.substr(std::string_view("出错").size()));
        } else if (starts_with_decl_directive(body, "并发结束")) {
            stmt_text = normalize_call_parens("_并发结束", body.substr(std::string_view("并发结束").size()));
        } else if (starts_with_decl_directive(body, "并发")) {
            stmt_text = normalize_call_parens("并发", body.substr(std::string_view("并发").size()));
        } else if (!had_dot) {
            // Normalize bare keyword statements without parens (e.g. `返回 42`, `返回`, `跳出循环`, `到循环尾`, `结束`).
            static constexpr std::string_view kBareKeywords[] = {
                "返回", "跳出循环", "到循环尾", "结束",
            };
            for (const std::string_view kw : kBareKeywords) {
                if (starts_with_decl_directive(body, kw)) {
                    const std::string_view tail = trim_sv(body.substr(kw.size()));
                    if (tail.empty() ||
                        (tail.front() != '(' && !tail.starts_with("\xEF\xBC\x88") &&
                         tail.front() != '=' && !tail.starts_with("\xEF\xBC\x9D"))) {
                        stmt_text = normalize_call_parens(kw, tail);
                    }
                    break;
                }
            }
        }

        const uint32_t off = static_cast<uint32_t>(stream.size());
        append_pending_row(stream, tb(Tok::CallStatement), 0u,
                           eobjparse::program::CallLibrary::kPendingText,
                           0x0040u, stmt_text, comment);
        smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
    }

    void finalize(eobjparse::sections::Handler& h,
                  const std::string& rel_file,
                  std::vector<EzDiagnostic>& diags,
                  bool& ok) {
        if (!stack.empty()) {
            ok = false;
            diags.push_back(EzDiagnostic{
                SourceLocation{rel_file, stack.back().open_line, 1u},
                "E2102",
                "子程序 \"" + h.name + "\" 存在未闭合的控制块",
                true,
            });
            return;
        }
        h.code = {};
        if (stream.empty()) return;
        h.code.statements = std::move(stream);
        if (!eobjparse::program::ReindexHandlerBlocks(h.code)) {
            ok = false;
            diags.push_back(EzDiagnostic{
                SourceLocation{rel_file, 1u, 1u},
                "E2103",
                "子程序 \"" + h.name + "\" 语句流重建索引失败",
                true,
            });
            return;
        }
        h.code.offsets = eobjparse::program::DecodeStatementOffsets(h.code.statementOffsets);
    }
};

} // namespace


// ----------------------------------------------------------------------------
// PASS 2: Resolve types, members, params, locals, DLLs, attributes, statements
// ----------------------------------------------------------------------------

void run_decl_resolution_pass2(EzLoadContext& ctx) {
    auto& proj = ctx.out.project;
    auto& smap = ctx.out.source_map;

    for (const size_t sidx : ctx.ordered_src) {
        const std::string& rel = ctx.src_norm_paths[sidx];
        const auto& lines = ctx.cached_lines[sidx];

        size_t cur_asm_idx = std::string::npos;
        if (auto imp = ctx.file_implicit_asm.find(sidx); imp != ctx.file_implicit_asm.end()) {
            cur_asm_idx = imp->second;
        }
        size_t cur_handler_idx = std::string::npos;
        size_t cur_dt_idx = std::string::npos;
        size_t cur_dll_idx = std::string::npos;
        bool cur_handler_body_started = false;
        HandlerStreamBuilder cur_stream;

        uint32_t last_attr_target = 0;
        uint32_t last_attr_owner = 0;
        eobjparse::sections::AttrTargetKind last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;

        auto flush_handler = [&]() {
            if (cur_handler_idx != std::string::npos) {
                if (!ctx.opts.skip_statement_bodies) {
                    cur_stream.finalize(proj.program.handlers[cur_handler_idx], rel, ctx.out.diagnostics, ctx.out.ok);
                }
                cur_stream = HandlerStreamBuilder{};
                cur_handler_idx = std::string::npos;
                cur_handler_body_started = false;
            }
        };

        for (const auto& ln : lines) {
            if (is_comment_line(ln.trimmed)) continue;
            const std::string_view t = ln.trimmed;
            const SourceLocation loc{rel, ln.line_no, ln.first_col};

            if (starts_with_decl_directive(t, ".版本") || starts_with_decl_directive(t, ".支持库")) continue;

            if ((cur_handler_idx == std::string::npos || !cur_handler_body_started)) {
                if (const auto attr_decl = parse_attr_directive_line(t)) {
                    if (last_attr_target == 0 || attr_decl->name.empty()) continue;
                    eobjparse::sections::ExtendedAttribute attr;
                    attr.targetId = last_attr_target;
                    attr.ownerId = last_attr_owner;
                    attr.targetKind = last_attr_kind;
                    attr.name = attr_decl->name;
                    attr.value = attr_decl->value;
                    if (last_attr_kind == eobjparse::sections::AttrTargetKind::Handler &&
                        cur_handler_idx < ctx.handler_pkg_names.size() && attr.name == "易包") {
                        const std::string pkg_val = unquote_decl_literal(attr.value);
                        if (!pkg_val.empty()) {
                            ctx.handler_pkg_names[cur_handler_idx] = pkg_val;
                        }
                    }
                    proj.extendedAttributes.present = true;
                    proj.extendedAttributes.Add(std::move(attr));
                    continue;
                }
            }

            if (const auto asm_hdr = parse_assembly_header_line(t)) {
                (void)asm_hdr;
                flush_handler();
                cur_dt_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                auto it = ctx.line_to_asm[sidx].find(ln.line_no);
                if (it != ctx.line_to_asm[sidx].end()) {
                    cur_asm_idx = it->second;
                    auto& a = proj.program.assemblies[cur_asm_idx];
                    if (a.IsClass()) {
                        if (const auto cls_hdr = parse_class_header_line(t, true);
                            cls_hdr && !cls_hdr->base_class.empty()) {
                            if (auto cit = ctx.class_ids.find(cls_hdr->base_class); cit != ctx.class_ids.end()) {
                                a.baseClass = cit->second;
                            } else {
                                ctx.out.ok = false;
                                ctx.out.diagnostics.push_back(EzDiagnostic{
                                    loc, "E2002", "未知基类: \"" + cls_hdr->base_class + "\"", true});
                            }
                        }
                    }
                    last_attr_target = a.id;
                    last_attr_owner = 0;
                    last_attr_kind = a.IsClass() ? eobjparse::sections::AttrTargetKind::Class
                                                 : eobjparse::sections::AttrTargetKind::Assembly;
                }
                continue;
            }

            if (cur_asm_idx != std::string::npos) {
                if (const auto var_decl = parse_assembly_var_line(t)) {
                    if (var_decl->name.empty()) continue;
                    auto& a = proj.program.assemblies[cur_asm_idx];
                    eobjparse::sections::Variable v;
                    v.decoded = true;
                    v.id = ctx.alloc_id(edk::ids::kKindAssemblyVariable);
                    v.name = var_decl->name;
                    v.type = ctx.resolve_type(var_decl->type_name, loc, false);
                    if (var_decl->is_public) v.flags |= 0x0100u;
                    if (!var_decl->array_bounds_spec.empty()) {
                        apply_decl_array_bounds(var_decl->array_bounds_spec, v);
                    }
                    if (!var_decl->remark.empty()) {
                        v.remark = var_decl->remark;
                        v.hadRemarkField = true;
                    }
                    const uint32_t item_idx = static_cast<uint32_t>(a.variableList.size());
                    last_attr_target = v.id;
                    last_attr_owner = a.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::AssemblyVar;
                    smap.add_symbol(v.id, loc);
                    ctx.out.decl_locations.push_back(EzDeclLocation{
                        EzDeclLocation::Kind::AssemblyVariable, 0u, a.id, item_idx, loc});
                    a.variableList.push_back(std::move(v));
                    continue;
                }
            }

            if (const auto sub_hdr = parse_sub_header_line(t)) {
                flush_handler();
                cur_dt_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                auto it = ctx.line_to_handler[sidx].find(ln.line_no);
                if (it != ctx.line_to_handler[sidx].end()) {
                    cur_handler_idx = it->second;
                    cur_handler_body_started = false;
                    auto& h = proj.program.handlers[cur_handler_idx];
                    if (!sub_hdr->return_type.empty()) {
                        h.resultType = ctx.resolve_type(sub_hdr->return_type, loc, true);
                    }
                    last_attr_target = h.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Handler;
                }
                continue;
            }

            if (cur_handler_idx != std::string::npos) {
                if (const auto param_decl = parse_param_line(t)) {
                    if (param_decl->name.empty()) continue;
                    auto& h = proj.program.handlers[cur_handler_idx];
                    eobjparse::sections::Variable v;
                    v.decoded = true;
                    v.id = ctx.alloc_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
                    v.name = param_decl->name;
                    v.type = ctx.resolve_type(param_decl->type_name, loc, false);
                    if (param_decl->by_ref) v.flags |= 0x02u;
                    if (param_decl->optional) v.flags |= 0x04u;
                    if (param_decl->is_array) v.flags |= 0x08u;
                    if (!param_decl->remark.empty()) {
                        v.remark = param_decl->remark;
                        v.hadRemarkField = true;
                    }
                    const uint32_t item_idx = static_cast<uint32_t>(h.argumentVariables.size());
                    last_attr_target = v.id;
                    last_attr_owner = h.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Param;
                    ctx.out.decl_locations.push_back(EzDeclLocation{
                        EzDeclLocation::Kind::Parameter, h.id, h.assembly, item_idx, loc});
                    h.argumentVariables.push_back(std::move(v));
                    continue;
                }

                if (const auto local_decl = parse_local_var_line(t)) {
                    if (local_decl->name.empty()) continue;
                    auto& h = proj.program.handlers[cur_handler_idx];
                    eobjparse::sections::Variable v;
                    v.decoded = true;
                    v.id = ctx.alloc_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
                    v.name = local_decl->name;
                    v.type = ctx.resolve_type(local_decl->type_name, loc, false);
                    if (local_decl->is_static) v.flags |= 0x01u;
                    if (!local_decl->array_bounds_spec.empty()) {
                        apply_decl_array_bounds(local_decl->array_bounds_spec, v);
                    }
                    if (!local_decl->remark.empty()) {
                        v.remark = local_decl->remark;
                        v.hadRemarkField = true;
                    }
                    const uint32_t item_idx = static_cast<uint32_t>(h.localVariables.size());
                    last_attr_target = v.id;
                    last_attr_owner = h.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Local;
                    ctx.out.decl_locations.push_back(EzDeclLocation{
                        EzDeclLocation::Kind::LocalVariable, h.id, h.assembly, item_idx, loc});
                    h.localVariables.push_back(std::move(v));
                    continue;
                }
            }

            if (parse_datatype_header_line(t).has_value()) {
                flush_handler();
                cur_dll_idx = std::string::npos;
                auto it = ctx.line_to_dt[sidx].find(ln.line_no);
                if (it != ctx.line_to_dt[sidx].end()) {
                    cur_dt_idx = it->second;
                    last_attr_target = proj.program.dataTypes[cur_dt_idx].id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::DataType;
                } else {
                    cur_dt_idx = std::string::npos;
                    last_attr_target = 0;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;
                }
                continue;
            }

            if (cur_dt_idx != std::string::npos) {
                if (const auto mem_decl = parse_datatype_member_line(t)) {
                    if (mem_decl->name.empty()) continue;
                    auto& dt = proj.program.dataTypes[cur_dt_idx];
                    const bool dup_member = std::any_of(
                        dt.memberList.begin(), dt.memberList.end(),
                        [&](const auto& existing_m) { return existing_m.name == mem_decl->name; });
                    if (dup_member) {
                        ctx.out.ok = false;
                        ctx.out.diagnostics.push_back(EzDiagnostic{
                            loc,
                            "E2004",
                            "自定义数据类型\"" + dt.name + "\"内存在重复成员名: \"" + mem_decl->name + "\"",
                            true,
                        });
                        last_attr_target = 0;
                        last_attr_owner = 0;
                        last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;
                        continue;
                    }
                    eobjparse::sections::Variable m;
                    m.decoded = true;
                    m.id = ctx.alloc_id(edk::ids::kScopeMember | edk::ids::kKindVariable);
                    m.name = mem_decl->name;
                    m.type = ctx.resolve_type(mem_decl->type_name, loc, false);
                    if (mem_decl->by_ref) m.flags |= 0x01u;
                    if (!mem_decl->array_bounds_spec.empty()) {
                        apply_decl_array_bounds(mem_decl->array_bounds_spec, m);
                    }
                    if (!mem_decl->remark.empty()) {
                        m.remark = mem_decl->remark;
                        m.hadRemarkField = true;
                    }
                    const uint32_t item_idx = static_cast<uint32_t>(dt.memberList.size());
                    last_attr_target = m.id;
                    last_attr_owner = dt.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Member;
                    ctx.out.decl_locations.push_back(EzDeclLocation{
                        EzDeclLocation::Kind::DataTypeMember, 0u, dt.id, item_idx, loc});
                    dt.memberList.push_back(std::move(m));
                    continue;
                }
            }

            if (const auto g_decl = parse_global_var_line(t)) {
                auto it = ctx.line_to_global[sidx].find(ln.line_no);
                if (it != ctx.line_to_global[sidx].end()) {
                    auto& g = proj.program.globals[it->second];
                    g.type = ctx.resolve_type(g_decl->type_name, loc, false);
                    last_attr_target = g.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Global;
                }
                continue;
            }

            if (const auto dll_decl = parse_dll_command_line(t)) {
                flush_handler();
                cur_dt_idx = std::string::npos;
                auto it = ctx.line_to_dll[sidx].find(ln.line_no);
                if (it != ctx.line_to_dll[sidx].end()) {
                    cur_dll_idx = it->second;
                    auto& cmd = proj.program.dllCommands[cur_dll_idx];
                    if (!dll_decl->return_type.empty()) {
                        cmd.returnType = ctx.resolve_type(dll_decl->return_type, loc, true);
                    }
                    last_attr_target = cmd.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::DllCommand;
                }
                continue;
            }

            if (cur_dll_idx != std::string::npos) {
                if (const auto lib_val = parse_dll_library_line(t)) {
                    if (!lib_val->empty()) proj.program.dllCommands[cur_dll_idx].library = *lib_val;
                    continue;
                }
                if (const auto api_val = parse_dll_entry_line(t)) {
                    if (!api_val->empty()) proj.program.dllCommands[cur_dll_idx].api = *api_val;
                    continue;
                }
                if (const auto dp_decl = parse_dll_param_line(t, cur_handler_idx == std::string::npos)) {
                    if (dp_decl->name.empty()) continue;
                    auto& cmd = proj.program.dllCommands[cur_dll_idx];
                    eobjparse::sections::Variable p;
                    p.decoded = true;
                    p.id = ctx.alloc_id(edk::ids::kScopeDllParam | edk::ids::kKindVariable);
                    p.name = dp_decl->name;
                    p.type = ctx.resolve_type(dp_decl->type_name, loc, false);
                    if (dp_decl->by_ref) p.flags |= 0x02u;
                    if (dp_decl->is_array) p.flags |= 0x08u;
                    if (!dp_decl->remark.empty()) {
                        p.remark = dp_decl->remark;
                        p.hadRemarkField = true;
                    }
                    const uint32_t item_idx = static_cast<uint32_t>(cmd.parameterList.size());
                    last_attr_target = p.id;
                    last_attr_owner = cmd.id;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::DllParam;
                    ctx.out.decl_locations.push_back(EzDeclLocation{
                        EzDeclLocation::Kind::DllParameter, 0u, cmd.id, item_idx, loc});
                    cmd.parameterList.push_back(std::move(p));
                    continue;
                }
            }

            if (parse_resource_constant_line(t).has_value()) {
                last_attr_target = 0;
                continue;
            }

            // Executable statement line inside a .子程序: encode pending row + record SourceMap!
            if (cur_handler_idx != std::string::npos) {
                cur_handler_body_started = true;
                if (!ctx.opts.skip_statement_bodies) {
                    const uint32_t hid = proj.program.handlers[cur_handler_idx].id;
                    cur_stream.emit_statement(hid, t, loc, smap, ctx.out.diagnostics, ctx.out.ok);
                }
            }
        }

        flush_handler();
    }
}

} // namespace easy_lang::ez_detail
