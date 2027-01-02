#include "statement_formatter_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easy_lang {

namespace fmt_detail {

std::string clean_stmt_text(std::string_view sv) {
    const size_t nul = sv.find('\0');
    if (nul != std::string_view::npos) {
        sv = sv.substr(0, nul);
    }
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        if (c == '\r' || c == '\n') {
            out.push_back(' ');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string join_arguments(std::span<const eobjparse::program::Argument> args,
                           const StatementFormatResolver& resolver,
                           const StatementFormatOptions& opts) {
    const char* comma = opts.use_fullwidth_comma ? "，" : ", ";
    std::string out;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i > 0u) {
            out += comma;
        }
        out += format_argument(args[i], resolver, opts);
    }
    return out;
}

} // namespace fmt_detail

namespace {

using Arg = eobjparse::program::Argument;
using Statement = eobjparse::program::Statement;
using Token = eobjparse::program::Token;
using eobjparse::program::TokenByte;
namespace CallLibrary = eobjparse::program::CallLibrary;
using namespace fmt_detail;

std::string_view ltrim_horizontal(std::string_view sv) noexcept {
    while (!sv.empty()) {
        if (sv.front() == ' ' || sv.front() == '\t') {
            sv.remove_prefix(1u);
        } else if (sv.size() >= 3u && sv.starts_with("\xE3\x80\x80")) { // U+3000 full-width space
            sv.remove_prefix(3u);
        } else if (sv.size() >= 3u && sv.starts_with("\xEF\xBB\xBF")) { // UTF-8 BOM
            sv.remove_prefix(3u);
        } else {
            break;
        }
    }
    return sv;
}

// True iff non-empty text begins with a line-comment leader (', //, ‘, ’).
bool has_comment_prefix(std::string_view sv) noexcept {
    const std::string_view trimmed = ltrim_horizontal(sv);
    if (trimmed.empty()) {
        return false;
    }
    return eobjparse::program::IsPureCommentText(trimmed) || trimmed.starts_with("//");
}


std::string format_ctrl_keyword(std::string_view keyword, const StatementFormatOptions& opts) {
    if (opts.dot_control_keywords) {
        std::string out;
        out.reserve(keyword.size() + 1u);
        out.push_back('.');
        out.append(keyword);
        return out;
    }
    return std::string(keyword);
}

std::string apply_mask_prefix(std::string text, bool masked, const StatementFormatOptions& opts) {
    if (!masked) {
        return text;
    }
    if (opts.preserve_comment_prefix && has_comment_prefix(text)) {
        return text;
    }
    return "' " + text;
}


std::pair<std::string, std::string> resolve_loop_pair(const Statement& st,
                                                      std::string_view pending_text,
                                                      const StatementFormatResolver& resolver) {
    if (!pending_text.empty()) {
        std::string_view p = ltrim_horizontal(pending_text);
        if (!p.empty() && p.front() == '.') {
            p.remove_prefix(1u);
        }
        if (p.starts_with("判断循环首")) return {"判断循环首", "判断循环尾"};
        if (p.starts_with("循环判断首")) return {"循环判断首", "循环判断尾"};
        if (p.starts_with("变量循环首")) return {"变量循环首", "变量循环尾"};
        if (p.starts_with("计次循环首")) return {"计次循环首", "计次循环尾"};
    }

    const ResolvedCommandDisplay cmd = resolver.resolve_command(st.library, st.command, false);
    switch (cmd.syntax_key) {
        case 0x0004u: return {"判断循环首", "判断循环尾"};
        case 0x0006u: return {"循环判断首", "循环判断尾"};
        case 0x0008u: return {"变量循环首", "变量循环尾"};
        case 0x000Au: return {"计次循环首", "计次循环尾"};
        default: break;
    }
    if (cmd.name == "判断循环首") return {"判断循环首", "判断循环尾"};
    if (cmd.name == "循环判断首") return {"循环判断首", "循环判断尾"};
    if (cmd.name == "变量循环首") return {"变量循环首", "变量循环尾"};
    if (cmd.name == "计次循环首") return {"计次循环首", "计次循环尾"};

    if (st.library == 0u) {
        switch (st.command) {
            case 3u: return {"判断循环首", "判断循环尾"};
            case 5u: return {"循环判断首", "循环判断尾"};
            case 9u: return {"变量循环首", "变量循环尾"};
            case 7u: return {"计次循环首", "计次循环尾"};
            default: break;
        }
    }
    return {"计次循环首", "计次循环尾"};
}

std::string resolve_loop_tail_standalone(const Statement& st,
                                         std::string_view pending_text,
                                         const StatementFormatResolver& resolver) {
    if (!pending_text.empty()) {
        std::string_view p = ltrim_horizontal(pending_text);
        if (!p.empty() && p.front() == '.') {
            p.remove_prefix(1u);
        }
        if (p.starts_with("判断循环尾")) return "判断循环尾";
        if (p.starts_with("循环判断尾")) return "循环判断尾";
        if (p.starts_with("变量循环尾")) return "变量循环尾";
        if (p.starts_with("计次循环尾")) return "计次循环尾";
    }

    const ResolvedCommandDisplay cmd = resolver.resolve_command(st.library, st.command, false);
    switch (cmd.syntax_key) {
        case 0x0005u: return "判断循环尾";
        case 0x0007u: return "循环判断尾";
        case 0x0009u: return "变量循环尾";
        case 0x000Bu: return "计次循环尾";
        default: break;
    }
    if (cmd.name == "判断循环尾" || cmd.name == "循环判断尾" ||
        cmd.name == "变量循环尾" || cmd.name == "计次循环尾") {
        return cmd.name;
    }
    if (st.library == 0u) {
        switch (st.command) {
            case 4u:  return "判断循环尾";
            case 6u:  return "循环判断尾";
            case 10u: return "变量循环尾";
            case 8u:  return "计次循环尾";
            default:  break;
        }
    }
    return "计次循环尾";
}

std::string format_control_head_text(std::string_view keyword,
                                     const Statement& st,
                                     bool has_pending,
                                     std::string_view pending_clean,
                                     const StatementFormatResolver& resolver,
                                     const StatementFormatOptions& opts) {
    if (!has_pending) {
        return format_ctrl_keyword(keyword, opts) + " (" +
               join_arguments(st.arguments, resolver, opts) + ")";
    }
    if (opts.preserve_comment_prefix && has_comment_prefix(pending_clean)) {
        return std::string(pending_clean);
    }
    std::string p(pending_clean);
    if (!p.empty() && p.front() == '.') {
        p.erase(0u, 1u);
    }
    static constexpr std::string_view kJudge = "判断";
    static constexpr std::string_view kJudgeStart = "判断开始";
    if (keyword == kJudgeStart && p.starts_with(kJudge) && !p.starts_with(kJudgeStart)) {
        p.insert(kJudge.size(), "开始");
    }
    return opts.dot_control_keywords ? ("." + p) : p;
}

std::string render_formatted_line(const FormattedLine& ln, const StatementFormatOptions& opts) {
    if (ln.code.empty() && ln.comment.empty()) {
        return {};
    }
    std::string out;
    if (opts.indent_blocks && !opts.indent_unit.empty()) {
        const int total_levels = std::max(0, opts.base_indent_level + ln.depth);
        out.reserve(static_cast<size_t>(total_levels) * opts.indent_unit.size() +
                    ln.code.size() + ln.comment.size() + 6u);
        for (int i = 0; i < total_levels; ++i) {
            out += opts.indent_unit;
        }
    }
    out += ln.code;
    if (!ln.comment.empty()) {
        if (!ln.code.empty()) {
            out += "  ' ";
        } else {
            out += "' ";
        }
        out += ln.comment;
    }
    return out;
}

} // namespace

using namespace fmt_detail;
using Statement = eobjparse::program::Statement;
using Token = eobjparse::program::Token;
using eobjparse::program::TokenByte;
namespace CallLibrary = eobjparse::program::CallLibrary;

std::string format_statement_line(const Statement& st,
                                  const StatementFormatResolver& resolver,
                                  const StatementFormatOptions& opts) {
    const uint8_t tag = st.tag;

    if (tag >= TokenByte(Token::IfBranchEnd) && tag <= kStreamSeparatorLast) {
        return {};
    }
    if (tag == TokenByte(Token::SwitchBegin) || tag == TokenByte(Token::EditPlaceholder)) {
        return {};
    }
    if (tag == TokenByte(Token::ElseSeparator)) {
        return format_ctrl_keyword("否则", opts);
    }
    if (tag == TokenByte(Token::DefaultSeparator)) {
        return format_ctrl_keyword("默认", opts);
    }
    if (tag == TokenByte(Token::IfEnd)) {
        return format_ctrl_keyword("如果结束", opts);
    }
    if (tag == TokenByte(Token::IfTrueEnd)) {
        return format_ctrl_keyword("如果真结束", opts);
    }
    if (tag == TokenByte(Token::SwitchEnd)) {
        return format_ctrl_keyword("判断结束", opts);
    }

    if (!st.hasCall) {
        return {};
    }

    const bool masked = eobjparse::program::IsMaskedStatement(st.flags);
    if (masked && !opts.include_masked) {
        return {};
    }

    const bool is_folded = eobjparse::program::IsFoldedBlockHeader(st.tag, st.library, st.flags);
    const std::string first_clean = clean_stmt_text(st.firstText);
    const std::string second_clean = clean_stmt_text(st.secondText);
    const bool first_non_blank = !ltrim_horizontal(first_clean).empty();
    const bool has_pending =
        !is_folded && first_non_blank && eobjparse::program::IsPendingStatementFlags(st.flags);

    auto attach_comment = [&](std::string code, std::string comment) -> std::string {
        if (comment.empty()) {
            return code;
        }
        if (code.empty()) {
            return "' " + comment;
        }
        return code + "  ' " + comment;
    };

    if (has_pending && tag == TokenByte(Token::CallStatement)) {
        return attach_comment(apply_mask_prefix(first_clean, masked, opts), second_clean);
    }

    if (tag == TokenByte(Token::IfStatement)) {
        return attach_comment(
            apply_mask_prefix(
                format_control_head_text("如果", st, has_pending, first_clean, resolver, opts),
                masked, opts),
            second_clean);
    }
    if (tag == TokenByte(Token::IfTrueStatement)) {
        return attach_comment(
            apply_mask_prefix(
                format_control_head_text("如果真", st, has_pending, first_clean, resolver, opts),
                masked, opts),
            second_clean);
    }
    if (tag == TokenByte(Token::CaseStatement)) {
        return attach_comment(
            apply_mask_prefix(
                format_control_head_text("判断", st, has_pending, first_clean, resolver, opts),
                masked, opts),
            second_clean);
    }
    if (tag == TokenByte(Token::LoopBegin)) {
        const auto [head, tail] = resolve_loop_pair(
            st, has_pending ? std::string_view(first_clean) : std::string_view{}, resolver);
        (void)tail;
        return attach_comment(
            apply_mask_prefix(
                format_control_head_text(head, st, has_pending, first_clean, resolver, opts),
                masked, opts),
            second_clean);
    }
    if (tag == TokenByte(Token::LoopTail)) {
        const std::string tail = resolve_loop_tail_standalone(
            st, has_pending ? std::string_view(first_clean) : std::string_view{}, resolver);
        return attach_comment(
            apply_mask_prefix(
                format_control_head_text(tail, st, has_pending, first_clean, resolver, opts),
                masked, opts),
            second_clean);
    }

    if (is_folded) {
        if (first_non_blank) {
            std::string code = (opts.preserve_comment_prefix && has_comment_prefix(first_clean))
                                   ? first_clean
                                   : ("' " + first_clean);
            return attach_comment(std::move(code), second_clean);
        }
        if (!second_clean.empty()) {
            return "' " + second_clean;
        }
        return "' *** 缩略程序块 ***";
    }

    if (st.library == CallLibrary::kPendingText) {
        if (!first_non_blank && !second_clean.empty()) {
            return "' " + second_clean;
        }
        if (first_non_blank) {
            std::string code = (opts.preserve_comment_prefix && has_comment_prefix(first_clean))
                                   ? first_clean
                                   : ("' " + first_clean);
            return attach_comment(std::move(code), second_clean);
        }
        return {};
    }

    if (tag == TokenByte(Token::CallStatement) &&
        st.library == 0u &&
        (st.receiver.kind == Arg::Kind::None || eobjparse::program::IsAbsentArgument(st.receiver))) {
        const uint16_t sk = resolver.resolve_command(st.library, st.command, false).syntax_key;
        const SpecialOp op = classify_special_op(st.library, st.command, false, sk, resolver);
        if (op == SpecialOp::TryBegin) {
            return attach_comment(apply_mask_prefix(format_ctrl_keyword("尝试", opts), masked, opts),
                                  second_clean);
        }
        if (op == SpecialOp::TryCatch) {
            std::string code = format_ctrl_keyword("出错", opts);
            if (!st.arguments.empty() && !eobjparse::program::IsAbsentArgument(st.arguments[0])) {
                code += " (" + format_argument(st.arguments[0], resolver, opts) + ")";
            }
            return attach_comment(apply_mask_prefix(std::move(code), masked, opts), second_clean);
        }
        if (op == SpecialOp::TryEnd) {
            return attach_comment(apply_mask_prefix(format_ctrl_keyword("尝试结束", opts), masked, opts),
                                  second_clean);
        }
        if (op == SpecialOp::ConcurrentBegin) {
            std::string code = format_ctrl_keyword("并发", opts);
            if (!st.arguments.empty() && !eobjparse::program::IsAbsentArgument(st.arguments[0])) {
                code += " (" + format_argument(st.arguments[0], resolver, opts) + ")";
            }
            return attach_comment(apply_mask_prefix(std::move(code), masked, opts), second_clean);
        }
        if (op == SpecialOp::ConcurrentEnd) {
            return attach_comment(apply_mask_prefix(format_ctrl_keyword("并发结束", opts), masked, opts),
                                  second_clean);
        }
    }

    const Arg* recv =
        (st.receiver.kind != Arg::Kind::None && !eobjparse::program::IsAbsentArgument(st.receiver))
            ? &st.receiver
            : nullptr;
    std::string code = format_call_expression(st.library, st.command, recv, st.arguments, resolver, opts);
    if (masked) {
        code = apply_mask_prefix(std::move(code), true, opts);
    } else if (!code.empty() && code.front() == '.') {
        code.insert(code.begin(), ' ');
    }
    return attach_comment(std::move(code), second_clean);
}

std::vector<FormattedLine> format_handler_lines(std::span<const Statement> statements,
                                                const StatementFormatResolver& resolver,
                                                const StatementFormatOptions& opts) {
    struct OpenFrame {
        enum class Kind : uint8_t { If, IfTrue, Switch, Loop, Try, Concurrent } kind = Kind::If;
        bool started = true;
        bool masked = false;
        std::string end_word;
    };

    std::vector<OpenFrame> stack;
    std::vector<FormattedLine> out;
    out.reserve(statements.size());
    uint32_t line_no = 0u;

    const auto cur_depth = [&]() -> int {
        int d = 0;
        for (const auto& f : stack) {
            if (f.started) {
                ++d;
            }
        }
        return d;
    };

    const auto emit = [&](uint32_t offset, int depth, std::string code, std::string comment = {}) {
        out.push_back(FormattedLine{
            ++line_no,
            offset,
            std::max(0, depth),
            std::move(code),
            std::move(comment),
        });
    };

    for (const auto& st : statements) {
        const uint8_t tag = st.tag;

        // Structural branch-end markers (0x51..0x56) and edit placeholder (0x75).
        if ((tag >= TokenByte(Token::IfBranchEnd) && tag <= kStreamSeparatorLast) ||
            tag == TokenByte(Token::EditPlaceholder)) {
            continue;
        }

        if (tag == TokenByte(Token::ElseSeparator)) {
            if (!stack.empty() && stack.back().kind == OpenFrame::Kind::If) {
                const bool frame_masked = stack.back().masked;
                if (!frame_masked || opts.include_masked) {
                    emit(st.offset, cur_depth() - 1,
                         apply_mask_prefix(format_ctrl_keyword("否则", opts), frame_masked, opts));
                }
            }
            continue;
        }

        if (tag == TokenByte(Token::IfEnd)) {
            if (!stack.empty() && stack.back().kind == OpenFrame::Kind::If) {
                const bool frame_masked = stack.back().masked;
                stack.pop_back();
                if (!frame_masked || opts.include_masked) {
                    emit(st.offset, cur_depth(),
                         apply_mask_prefix(format_ctrl_keyword("如果结束", opts), frame_masked, opts));
                }
            }
            continue;
        }

        if (tag == TokenByte(Token::IfTrueEnd)) {
            if (!stack.empty() && stack.back().kind == OpenFrame::Kind::IfTrue) {
                const bool frame_masked = stack.back().masked;
                stack.pop_back();
                if (!frame_masked || opts.include_masked) {
                    emit(st.offset, cur_depth(),
                         apply_mask_prefix(format_ctrl_keyword("如果真结束", opts), frame_masked, opts));
                }
            }
            continue;
        }

        if (tag == TokenByte(Token::SwitchBegin)) {
            stack.push_back(OpenFrame{OpenFrame::Kind::Switch, false, false, "判断结束"});
            continue;
        }

        if (tag == TokenByte(Token::DefaultSeparator)) {
            if (!stack.empty() && stack.back().kind == OpenFrame::Kind::Switch) {
                if (stack.back().started && stack.back().masked && !opts.include_masked) {
                    continue;
                }
                if (!stack.back().started) {
                    emit(st.offset, cur_depth(), format_ctrl_keyword("判断开始", opts) + " (真)");
                    stack.back().started = true;
                    stack.back().masked = false;
                }
                emit(st.offset, cur_depth() - 1,
                     apply_mask_prefix(format_ctrl_keyword("默认", opts), stack.back().masked, opts));
            }
            continue;
        }

        if (tag == TokenByte(Token::SwitchEnd)) {
            if (!stack.empty() && stack.back().kind == OpenFrame::Kind::Switch) {
                const bool was_started = stack.back().started;
                const bool frame_masked = stack.back().masked;
                stack.pop_back();
                if (was_started && (!frame_masked || opts.include_masked)) {
                    emit(st.offset, cur_depth(),
                         apply_mask_prefix(format_ctrl_keyword("判断结束", opts), frame_masked, opts));
                }
            }
            continue;
        }

        if (!st.hasCall) {
            continue;
        }

        const bool masked = eobjparse::program::IsMaskedStatement(st.flags);
        const bool is_folded = eobjparse::program::IsFoldedBlockHeader(st.tag, st.library, st.flags);
        const std::string first_clean = clean_stmt_text(st.firstText);
        const std::string second_clean = clean_stmt_text(st.secondText);
        const bool first_non_blank = !ltrim_horizontal(first_clean).empty();
        const bool has_pending =
            !is_folded && first_non_blank && eobjparse::program::IsPendingStatementFlags(st.flags);

        // Pending statement (0x6A with flags & 0x40): preserve verbatim source in firstText.
        if (has_pending && tag == TokenByte(Token::CallStatement)) {
            if (masked && !opts.include_masked) {
                continue;
            }
            emit(st.offset, cur_depth(),
                 apply_mask_prefix(first_clean, masked, opts),
                 second_clean);
            continue;
        }

        if (tag == TokenByte(Token::IfStatement)) {
            if (masked && !opts.include_masked) {
                stack.push_back(OpenFrame{OpenFrame::Kind::If, false, true, "如果结束"});
                continue;
            }
            emit(st.offset, cur_depth(),
                 apply_mask_prefix(
                     format_control_head_text("如果", st, has_pending, first_clean, resolver, opts),
                     masked, opts),
                 second_clean);
            stack.push_back(OpenFrame{OpenFrame::Kind::If, true, masked, "如果结束"});
            continue;
        }

        if (tag == TokenByte(Token::IfTrueStatement)) {
            if (masked && !opts.include_masked) {
                stack.push_back(OpenFrame{OpenFrame::Kind::IfTrue, false, true, "如果真结束"});
                continue;
            }
            emit(st.offset, cur_depth(),
                 apply_mask_prefix(
                     format_control_head_text("如果真", st, has_pending, first_clean, resolver, opts),
                     masked, opts),
                 second_clean);
            stack.push_back(OpenFrame{OpenFrame::Kind::IfTrue, true, masked, "如果真结束"});
            continue;
        }

        if (tag == TokenByte(Token::CaseStatement)) {
            if (masked && !opts.include_masked) {
                continue;
            }
            if (!stack.empty() && stack.back().kind == OpenFrame::Kind::Switch) {
                if (!stack.back().started) {
                    emit(st.offset, cur_depth(),
                         apply_mask_prefix(
                             format_control_head_text("判断开始", st, has_pending, first_clean, resolver, opts),
                             masked, opts),
                         second_clean);
                    stack.back().started = true;
                    stack.back().masked = masked;
                } else {
                    if (!masked) {
                        stack.back().masked = false;
                    }
                    emit(st.offset, cur_depth() - 1,
                         apply_mask_prefix(
                             format_control_head_text("判断", st, has_pending, first_clean, resolver, opts),
                             masked, opts),
                         second_clean);
                }
            } else {
                emit(st.offset, cur_depth(),
                     apply_mask_prefix(
                         format_control_head_text("判断", st, has_pending, first_clean, resolver, opts),
                         masked, opts),
                     second_clean);
            }
            continue;
        }

        if (tag == TokenByte(Token::LoopBegin)) {
            const auto [head, tail] = resolve_loop_pair(
                st, has_pending ? std::string_view(first_clean) : std::string_view{}, resolver);
            if (masked && !opts.include_masked) {
                stack.push_back(OpenFrame{OpenFrame::Kind::Loop, false, true, tail});
                continue;
            }
            emit(st.offset, cur_depth(),
                 apply_mask_prefix(
                     format_control_head_text(head, st, has_pending, first_clean, resolver, opts),
                     masked, opts),
                 second_clean);
            stack.push_back(OpenFrame{OpenFrame::Kind::Loop, true, masked, tail});
            continue;
        }

        if (tag == TokenByte(Token::LoopTail)) {
            if (!stack.empty() && stack.back().kind == OpenFrame::Kind::Loop) {
                const std::string tail = stack.back().end_word;
                const bool eff_masked = masked || stack.back().masked;
                stack.pop_back();
                if (!eff_masked || opts.include_masked) {
                    emit(st.offset, cur_depth(),
                         apply_mask_prefix(
                             format_control_head_text(tail, st, has_pending, first_clean, resolver, opts),
                             eff_masked, opts),
                         second_clean);
                }
            }
            continue;
        }

        // Folded block header (0x6A, library=0xFFFF, flags & 0x08).
        if (is_folded) {
            if (masked && !opts.include_masked) {
                continue;
            }
            if (first_non_blank) {
                std::string code = (opts.preserve_comment_prefix && has_comment_prefix(first_clean))
                                       ? first_clean
                                       : ("' " + first_clean);
                emit(st.offset, cur_depth(), std::move(code), second_clean);
            } else if (!second_clean.empty()) {
                emit(st.offset, cur_depth(), "' " + second_clean);
            } else {
                emit(st.offset, cur_depth(), "' *** 缩略程序块 ***");
            }
            continue;
        }

        // Pure comment or blank line (library == 0xFFFF, non-pending).
        if (st.library == CallLibrary::kPendingText) {
            if (masked && !opts.include_masked) {
                continue;
            }
            if (!first_non_blank && !second_clean.empty()) {
                emit(st.offset, cur_depth(), "' " + second_clean);
            } else if (first_non_blank) {
                std::string code = (opts.preserve_comment_prefix && has_comment_prefix(first_clean))
                                       ? first_clean
                                       : ("' " + first_clean);
                emit(st.offset, cur_depth(), std::move(code), second_clean);
            } else if (opts.emit_blank_lines) {
                emit(st.offset, cur_depth(), {});
            }
            continue;
        }

        // Modern structured flow blocks encoded as core 0x6A calls (.尝试/.出错/.尝试结束/.并发/.并发结束).
        if (tag == TokenByte(Token::CallStatement) &&
            st.library == 0u &&
            (st.receiver.kind == Arg::Kind::None || eobjparse::program::IsAbsentArgument(st.receiver))) {
            const uint16_t sk = resolver.resolve_command(st.library, st.command, false).syntax_key;
            const SpecialOp op = classify_special_op(st.library, st.command, false, sk, resolver);

            if (op == SpecialOp::TryBegin) {
                if (masked && !opts.include_masked) {
                    stack.push_back(OpenFrame{OpenFrame::Kind::Try, false, true, "尝试结束"});
                    continue;
                }
                emit(st.offset, cur_depth(),
                     apply_mask_prefix(format_ctrl_keyword("尝试", opts), masked, opts),
                     second_clean);
                stack.push_back(OpenFrame{OpenFrame::Kind::Try, true, masked, "尝试结束"});
                continue;
            }
            if (op == SpecialOp::TryCatch) {
                const bool in_try = !stack.empty() && stack.back().kind == OpenFrame::Kind::Try;
                const bool eff_masked = masked || (in_try && stack.back().masked);
                if (eff_masked && !opts.include_masked) {
                    continue;
                }
                const int d = (in_try && stack.back().started) ? (cur_depth() - 1) : cur_depth();
                std::string code = format_ctrl_keyword("出错", opts);
                if (!st.arguments.empty() && !eobjparse::program::IsAbsentArgument(st.arguments[0])) {
                    code += " (" + format_argument(st.arguments[0], resolver, opts) + ")";
                }
                emit(st.offset, d, apply_mask_prefix(std::move(code), eff_masked, opts), second_clean);
                continue;
            }
            if (op == SpecialOp::TryEnd) {
                bool eff_masked = masked;
                if (!stack.empty() && stack.back().kind == OpenFrame::Kind::Try) {
                    eff_masked = eff_masked || stack.back().masked;
                    stack.pop_back();
                }
                if (eff_masked && !opts.include_masked) {
                    continue;
                }
                emit(st.offset, cur_depth(),
                     apply_mask_prefix(format_ctrl_keyword("尝试结束", opts), eff_masked, opts),
                     second_clean);
                continue;
            }
            if (op == SpecialOp::ConcurrentBegin) {
                if (masked && !opts.include_masked) {
                    stack.push_back(OpenFrame{OpenFrame::Kind::Concurrent, false, true, "并发结束"});
                    continue;
                }
                std::string code = format_ctrl_keyword("并发", opts);
                if (!st.arguments.empty() && !eobjparse::program::IsAbsentArgument(st.arguments[0])) {
                    code += " (" + format_argument(st.arguments[0], resolver, opts) + ")";
                }
                emit(st.offset, cur_depth(),
                     apply_mask_prefix(std::move(code), masked, opts),
                     second_clean);
                stack.push_back(OpenFrame{OpenFrame::Kind::Concurrent, true, masked, "并发结束"});
                continue;
            }
            if (op == SpecialOp::ConcurrentEnd) {
                bool eff_masked = masked;
                if (!stack.empty() && stack.back().kind == OpenFrame::Kind::Concurrent) {
                    eff_masked = eff_masked || stack.back().masked;
                    stack.pop_back();
                }
                if (eff_masked && !opts.include_masked) {
                    continue;
                }
                emit(st.offset, cur_depth(),
                     apply_mask_prefix(format_ctrl_keyword("并发结束", opts), eff_masked, opts),
                     second_clean);
                continue;
            }
        }

        // Ordinary statement call (expression / assignment / async / method / subprogram / DLL / SDK).
        if (masked && !opts.include_masked) {
            continue;
        }
        const Arg* recv =
            (st.receiver.kind != Arg::Kind::None && !eobjparse::program::IsAbsentArgument(st.receiver))
                ? &st.receiver
                : nullptr;
        std::string stmt_code =
            format_call_expression(st.library, st.command, recv, st.arguments, resolver, opts);
        if (masked) {
            stmt_code = apply_mask_prefix(std::move(stmt_code), true, opts);
        } else if (!stmt_code.empty() && stmt_code.front() == '.') {
            stmt_code.insert(stmt_code.begin(), ' ');
        }
        emit(st.offset, cur_depth(), std::move(stmt_code), second_clean);
    }

    if (opts.close_unclosed_blocks) {
        while (!stack.empty()) {
            const OpenFrame f = stack.back();
            stack.pop_back();
            if (!f.started) {
                continue;
            }
            if (f.masked && !opts.include_masked) {
                continue;
            }
            std::string end_code = format_ctrl_keyword(f.end_word, opts);
            if (f.kind == OpenFrame::Kind::Loop) {
                end_code += " ()";
            }
            emit(0u, cur_depth(), apply_mask_prefix(std::move(end_code), f.masked, opts));
        }
    }

    return out;
}

std::vector<std::string> format_handler_body(std::span<const Statement> statements,
                                             const StatementFormatResolver& resolver,
                                             const StatementFormatOptions& opts) {
    const std::vector<FormattedLine> lines = format_handler_lines(statements, resolver, opts);
    std::vector<std::string> out;
    out.reserve(lines.size());
    for (const auto& ln : lines) {
        out.push_back(render_formatted_line(ln, opts));
    }
    return out;
}

} // namespace easy_lang
