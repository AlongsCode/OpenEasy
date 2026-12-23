#include "easy_lang/statement_formatter.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easy_lang {

namespace {

using Arg = eobjparse::program::Argument;
using Statement = eobjparse::program::Statement;
using Token = eobjparse::program::Token;
using eobjparse::program::TokenByte;
namespace CallLibrary = eobjparse::program::CallLibrary;

constexpr uint8_t kStreamSeparatorLast = 0x56u;

// Strip trailing/embedded NUL bytes and flatten CR/LF to spaces for single-line statement text.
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

bool smart_quotes_balanced(std::string_view s) noexcept {
    int depth = 0;
    for (size_t i = 0; i < s.size();) {
        const std::string_view tail = s.substr(i);
        if (tail.starts_with("“")) {
            ++depth;
            i += std::string_view("“").size();
        } else if (tail.starts_with("”")) {
            if (depth == 0) {
                return false;
            }
            --depth;
            i += std::string_view("”").size();
        } else {
            ++i;
        }
    }
    return depth == 0;
}

std::string ensure_leading_char(std::string_view text, char prefix) {
    if (!text.empty() && text.front() == prefix) {
        return std::string(text);
    }
    std::string out;
    out.reserve(text.size() + 1u);
    out.push_back(prefix);
    out.append(text);
    return out;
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

// Special syntax operations (core slot-0 operators, JSON literals, modern blocks).
enum class SpecialOp : uint8_t {
    None = 0,
    Mul,
    Div,
    IDiv,
    Mod,
    Add,
    Sub,
    Neg,
    Eq,
    Neq,
    Lt,
    Gt,
    Le,
    Ge,
    Like,
    And,
    Or,
    Not,
    Assign,
    AssignChain,
    AsyncSpawn,
    Await,
    JsonObject,
    JsonArray,
    TryBegin,
    TryCatch,
    TryEnd,
    ConcurrentBegin,
    ConcurrentEnd,
};

constexpr int infix_precedence(SpecialOp op) noexcept {
    switch (op) {
        case SpecialOp::Or:
            return 1;
        case SpecialOp::And:
            return 2;
        case SpecialOp::Eq:
        case SpecialOp::Neq:
        case SpecialOp::Lt:
        case SpecialOp::Gt:
        case SpecialOp::Le:
        case SpecialOp::Ge:
        case SpecialOp::Like:
            return 3;
        case SpecialOp::Add:
        case SpecialOp::Sub:
            return 4;
        case SpecialOp::Mul:
        case SpecialOp::Div:
        case SpecialOp::IDiv:
        case SpecialOp::Mod:
            return 5;
        default:
            return 0;
    }
}

constexpr bool is_associative_op(SpecialOp op) noexcept {
    return op == SpecialOp::Add || op == SpecialOp::Mul ||
           op == SpecialOp::And || op == SpecialOp::Or;
}

constexpr const char* infix_symbol(SpecialOp op, bool fullwidth) noexcept {
    switch (op) {
        case SpecialOp::Mul:  return fullwidth ? " × " : " * ";
        case SpecialOp::Div:  return fullwidth ? " ÷ " : " / ";
        case SpecialOp::IDiv: return " \\ ";
        case SpecialOp::Mod:  return " % ";
        case SpecialOp::Add:  return fullwidth ? " ＋ " : " + ";
        case SpecialOp::Sub:  return fullwidth ? " － " : " - ";
        case SpecialOp::Eq:   return " ＝ ";
        case SpecialOp::Neq:  return " ≠ ";
        case SpecialOp::Lt:   return fullwidth ? " ＜ " : " < ";
        case SpecialOp::Gt:   return fullwidth ? " ＞ " : " > ";
        case SpecialOp::Le:   return " ≤ ";
        case SpecialOp::Ge:   return " ≥ ";
        case SpecialOp::Like: return " ≈ ";
        case SpecialOp::And:  return " 且 ";
        case SpecialOp::Or:   return " 或 ";
        default:              return nullptr;
    }
}

SpecialOp classify_special_op(uint16_t library_slot,
                              uint32_t command_id,
                              bool has_receiver,
                              uint16_t syntax_key,
                              const StatementFormatResolver& resolver) {
    if (has_receiver) {
        return SpecialOp::None;
    }

    std::string json_kind;
    if (resolver.is_json_command(library_slot, command_id, &json_kind)) {
        if (json_kind == "object") {
            return SpecialOp::JsonObject;
        }
        if (json_kind == "array") {
            return SpecialOp::JsonArray;
        }
        if (command_id == 750u) {
            return SpecialOp::JsonObject;
        }
        if (command_id == 751u) {
            return SpecialOp::JsonArray;
        }
    }

    if (library_slot != 0u) {
        return SpecialOp::None;
    }

    if (syntax_key != 0u && syntax_key <= 0x00FFu) {
        switch (syntax_key) {
            case 0x0010u: return SpecialOp::Neg;
            case 0x0011u: return SpecialOp::Mul;
            case 0x0012u: return SpecialOp::Div;
            case 0x0013u: return SpecialOp::Add;
            case 0x0014u: return SpecialOp::Sub;
            case 0x0015u: return SpecialOp::Eq;
            case 0x0016u: return SpecialOp::Neq;
            case 0x0017u: return SpecialOp::Lt;
            case 0x0018u: return SpecialOp::Gt;
            case 0x0019u: return SpecialOp::Le;
            case 0x001Au: return SpecialOp::Ge;
            case 0x001Bu: return SpecialOp::And;
            case 0x001Cu: return SpecialOp::Or;
            case 0x001Du: return SpecialOp::Not;
            case 0x001Eu: return SpecialOp::Assign;
            case 0x001Fu: return SpecialOp::AssignChain;
            case 0x003Fu: return SpecialOp::AsyncSpawn;
            case 0x0040u: return SpecialOp::Await;
            case 0x0043u: return SpecialOp::TryBegin;
            case 0x0044u: return SpecialOp::TryCatch;
            case 0x0045u: return SpecialOp::TryEnd;
            case 0x0046u: return SpecialOp::ConcurrentBegin;
            case 0x0047u: return SpecialOp::ConcurrentEnd;
            default:      return SpecialOp::None;
        }
    }

    // Canonical krnln / ERT slot-0 command indices (also covers commands with syntax_key == 0
    // such as IDiv=17, Mod=18, Like=44, JsonObject=750, JsonArray=751, and offline sdk==nullptr).
    switch (command_id) {
        case 15u:  return SpecialOp::Mul;
        case 16u:  return SpecialOp::Div;
        case 17u:  return SpecialOp::IDiv;
        case 18u:  return SpecialOp::Mod;
        case 19u:  return SpecialOp::Add;
        case 20u:  return SpecialOp::Sub;
        case 21u:  return SpecialOp::Neg;
        case 38u:  return SpecialOp::Eq;
        case 39u:  return SpecialOp::Neq;
        case 40u:  return SpecialOp::Lt;
        case 41u:  return SpecialOp::Gt;
        case 42u:  return SpecialOp::Le;
        case 43u:  return SpecialOp::Ge;
        case 44u:  return SpecialOp::Like;
        case 45u:  return SpecialOp::And;
        case 46u:  return SpecialOp::Or;
        case 47u:  return SpecialOp::Not;
        case 52u:  return SpecialOp::Assign;
        case 53u:  return SpecialOp::AssignChain;
        case 745u: return SpecialOp::AsyncSpawn;
        case 746u: return SpecialOp::Await;
        case 750u: return SpecialOp::JsonObject;
        case 751u: return SpecialOp::JsonArray;
        case 753u: return SpecialOp::TryBegin;
        case 754u: return SpecialOp::TryCatch;
        case 755u: return SpecialOp::TryEnd;
        case 756u: return SpecialOp::ConcurrentBegin;
        case 757u: return SpecialOp::ConcurrentEnd;
        default:   return SpecialOp::None;
    }
}

SpecialOp classify_arg_special_op(const Arg& arg, const StatementFormatResolver& resolver) {
    if (arg.kind != Arg::Kind::Call || !arg.receiver.empty()) {
        return SpecialOp::None;
    }
    uint16_t syntax_key = 0u;
    if (arg.library == 0u) {
        syntax_key = resolver.resolve_command(arg.library, arg.command, false).syntax_key;
    }
    return classify_special_op(arg.library, arg.command, false, syntax_key, resolver);
}

constexpr bool needs_parens_as_postfix_base(SpecialOp op, size_t arg_count) noexcept {
    if (infix_precedence(op) > 0 && arg_count >= 2u) {
        return true;
    }
    switch (op) {
        case SpecialOp::Neg:
        case SpecialOp::AsyncSpawn:
        case SpecialOp::Await:
            return arg_count == 1u;
        case SpecialOp::Assign:
        case SpecialOp::AssignChain:
            return arg_count >= 2u;
        default:
            return false;
    }
}

std::string resolve_call_name(uint16_t library_slot,
                              uint32_t command_id,
                              bool has_receiver,
                              const ResolvedCommandDisplay* cached_cmd,
                              const StatementFormatResolver& resolver) {
    if (library_slot == CallLibrary::kUserSubprogram) {
        if (std::string name = resolver.resolve_handler(command_id); !name.empty()) {
            return name;
        }
        if (std::string name = resolver.resolve_command(library_slot, command_id, has_receiver).name;
            !name.empty()) {
            return name;
        }
        return "子程序_" + std::to_string(command_id & 0xFFFFu);
    }
    if (library_slot == CallLibrary::kDllCommand) {
        if (std::string name = resolver.resolve_dll_command(command_id); !name.empty()) {
            return name;
        }
        if (std::string name = resolver.resolve_command(library_slot, command_id, has_receiver).name;
            !name.empty()) {
            return name;
        }
        return "DLL命令_" + std::to_string(command_id & 0xFFFFu);
    }
    if (library_slot == CallLibrary::kPendingText) {
        return {};
    }

    if (cached_cmd != nullptr) {
        if (!cached_cmd->name.empty()) {
            return cached_cmd->name;
        }
    } else if (std::string name = resolver.resolve_command(library_slot, command_id, has_receiver).name;
               !name.empty()) {
        return name;
    }
    return "命令_" + std::to_string(command_id);
}

struct CallFormatResult {
    std::string text;
    bool is_low_prec = false;
};

CallFormatResult format_call_internal(uint16_t library_slot,
                                      uint32_t command_id,
                                      const Arg* receiver,
                                      std::span<const Arg> args,
                                      const StatementFormatResolver& resolver,
                                      const StatementFormatOptions& opts) {
    const bool has_receiver =
        (receiver != nullptr &&
         receiver->kind != Arg::Kind::None &&
         !eobjparse::program::IsAbsentArgument(*receiver));

    // Guard 19-byte empty call placeholder if passed directly to format_call_expression.
    if (library_slot == CallLibrary::kPendingText && command_id == 0u &&
        !has_receiver && args.empty()) {
        return {{}, false};
    }

    const char* comma = opts.use_fullwidth_comma ? "，" : ", ";
    const char* assign_op = opts.use_fullwidth_assign ? " ＝ " : " = ";

    ResolvedCommandDisplay cmd_display;
    bool have_cmd_display = false;
    if (library_slot < 0xFFFCu) {
        cmd_display = resolver.resolve_command(library_slot, command_id, has_receiver);
        have_cmd_display = true;
    }

    const SpecialOp op = classify_special_op(
        library_slot, command_id, has_receiver,
        have_cmd_display ? cmd_display.syntax_key : 0u, resolver);

    if (op == SpecialOp::JsonObject && (args.size() % 2u == 0u)) {
        if (args.empty()) {
            return {"{}", false};
        }
        std::string out = "{ ";
        for (size_t i = 0; i < args.size(); i += 2u) {
            if (i > 0u) {
                out += comma;
            }
            out += format_argument(args[i], resolver, opts);
            out += ": ";
            out += eobjparse::program::IsAbsentArgument(args[i + 1u])
                       ? std::string("空")
                       : format_argument(args[i + 1u], resolver, opts);
        }
        out += " }";
        return {std::move(out), false};
    }

    if (op == SpecialOp::JsonArray) {
        if (args.empty()) {
            return {"[]", false};
        }
        std::string out = "[";
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0u) {
                out += comma;
            }
            out += eobjparse::program::IsAbsentArgument(args[i])
                       ? std::string("空")
                       : format_argument(args[i], resolver, opts);
        }
        out += "]";
        return {std::move(out), false};
    }

    if (op == SpecialOp::Assign && args.size() >= 2u) {
        std::string out = format_argument(args[0], resolver, opts);
        out += assign_op;
        out += format_argument(args[1], resolver, opts);
        return {std::move(out), true};
    }

    if (op == SpecialOp::AssignChain && args.size() >= 2u) {
        // Binary encoding of 连续赋值 (cmd 53): args[0] = RHS value, args[1..n-1] = LHS targets.
        std::string out;
        for (size_t i = 1u; i < args.size(); ++i) {
            if (i > 1u) {
                out += assign_op;
            }
            out += format_argument(args[i], resolver, opts);
        }
        out += assign_op;
        out += format_argument(args[0], resolver, opts);
        return {std::move(out), true};
    }

    if (op == SpecialOp::Neg && args.size() == 1u) {
        bool wrap = false;
        if (args[0].kind == Arg::Kind::Call && args[0].accessors.empty()) {
            const SpecialOp child_op = classify_arg_special_op(args[0], resolver);
            wrap = needs_parens_as_postfix_base(child_op, args[0].args.size());
        }
        std::string inner = format_argument(args[0], resolver, opts);
        if (!wrap && !inner.empty() && inner.front() == '-') {
            wrap = true;
        }
        if (wrap) {
            return {"-(" + inner + ")", true};
        }
        return {"-" + inner, true};
    }

    if ((op == SpecialOp::AsyncSpawn || op == SpecialOp::Await) && args.size() == 1u) {
        bool wrap = false;
        if (args[0].kind == Arg::Kind::Call && args[0].accessors.empty()) {
            const SpecialOp child_op = classify_arg_special_op(args[0], resolver);
            wrap = infix_precedence(child_op) > 0;
        }
        std::string inner = format_argument(args[0], resolver, opts);
        if (wrap) {
            inner = "(" + inner + ")";
        }
        return {std::string(op == SpecialOp::AsyncSpawn ? "异步 " : "等待 ") + inner, true};
    }

    if (op == SpecialOp::Not && args.size() == 1u) {
        return {"取反 (" + format_argument(args[0], resolver, opts) + ")", false};
    }

    if (const char* op_str = infix_symbol(op, opts.use_fullwidth_operators);
        op_str != nullptr && args.size() >= 2u) {
        const int parent_prec = infix_precedence(op);
        std::string out;
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0u) {
                out += op_str;
            }
            bool wrap = false;
            if (args[i].kind == Arg::Kind::Call && args[i].accessors.empty()) {
                const SpecialOp child_op = classify_arg_special_op(args[i], resolver);
                const int child_prec = infix_precedence(child_op);
                if (child_prec > 0) {
                    if (child_prec < parent_prec) {
                        wrap = true;
                    } else if (child_prec == parent_prec) {
                        if (i > 0u && !(child_op == op && is_associative_op(op))) {
                            wrap = true;
                        } else if (i == 0u && parent_prec == 3) {
                            wrap = true;
                        }
                    }
                } else if (child_op == SpecialOp::Assign || child_op == SpecialOp::AssignChain ||
                           child_op == SpecialOp::AsyncSpawn || child_op == SpecialOp::Await) {
                    wrap = true;
                }
            }
            if (wrap) {
                out.push_back('(');
            }
            out += format_argument(args[i], resolver, opts);
            if (wrap) {
                out.push_back(')');
            }
        }
        return {std::move(out), true};
    }

    std::string out;
    if (has_receiver) {
        std::string r = format_argument(*receiver, resolver, opts);
        if (!r.empty()) {
            const bool wrap_recv =
                receiver->kind == Arg::Kind::Call &&
                receiver->accessors.empty() &&
                needs_parens_as_postfix_base(classify_arg_special_op(*receiver, resolver),
                                             receiver->args.size());
            if (wrap_recv) {
                out.push_back('(');
                out += r;
                out += ").";
            } else {
                out += r;
                out.push_back('.');
            }
        }
    }

    out += resolve_call_name(library_slot, command_id, has_receiver,
                             have_cmd_display ? &cmd_display : nullptr, resolver);
    out += " (";

    // Align with classic e.exe / MFC ECode_FormatCall:
    // SDK commands preserve full argument slots (including trailing empty slots, e.g. `信息框 (, 0, , )`),
    // while user subprograms (0xFFFE) and DLL commands (0xFFFD) trim trailing absent arguments.
    size_t visible_args = args.size();
    if (library_slot >= 0xFFF0u) {
        while (visible_args > 0u && eobjparse::program::IsAbsentArgument(args[visible_args - 1u])) {
            --visible_args;
        }
    }
    for (size_t i = 0; i < visible_args; ++i) {
        if (i > 0u) {
            out += comma;
        }
        out += format_argument(args[i], resolver, opts);
    }
    out.push_back(')');
    return {std::move(out), false};
}

std::string join_arguments(std::span<const Arg> args,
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

// Literal Formatters

std::string format_double_literal(double value, bool high_precision) {
    if (!std::isfinite(value)) {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "%.10g", value);
        return buf;
    }
    if (value == 0.0) {
        return "0";
    }
    const double max_plain_int = high_precision ? 9007199254740992.0 : 1e15;
    if (value == std::floor(value) && std::fabs(value) < max_plain_int) {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "%.0f", value);
        return buf;
    }
    if (high_precision) {
        char buf[64]{};
        const auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), value);
        if (ec == std::errc{}) {
            return std::string(buf, static_cast<size_t>(ptr - buf));
        }
        std::snprintf(buf, sizeof(buf), "%.17g", value);
        return buf;
    }
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%.10g", value);
    return buf;
}

std::string format_ole_datetime_literal(double serial) {
    if (!std::isfinite(serial) || std::fabs(serial) > 1e12) {
        return "[1899年12月30日]";
    }
    // OLE Automation DATE: integer part is signed days since 1899-12-30;
    // fractional part is always unsigned time-of-day magnitude (negative dates store -days - frac).
    const double days_f = std::trunc(serial);
    int64_t days = static_cast<int64_t>(days_f);
    const double frac = std::fabs(serial - days_f);
    int total_sec = static_cast<int>(std::round(frac * 86400.0));
    if (total_sec >= 86400) {
        ++days;
        total_sec = 0;
    }

    // Howard Hinnant civil-from-days formula (Unix epoch 1970-01-01 = OLE day 25569).
    const int64_t z = (days - 25569) + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const uint64_t doe = static_cast<uint64_t>(z - era * 146097);
    const uint64_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    const int64_t y = static_cast<int64_t>(yoe) + era * 400;
    const uint64_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const uint64_t mp = (5u * doy + 2u) / 153u;
    const uint64_t d = doy - (153u * mp + 2u) / 5u + 1u;
    const uint64_t m = mp < 10u ? mp + 3u : mp - 9u;
    const int64_t year = y + (m <= 2u ? 1 : 0);

    char buf[64]{};
    if (total_sec > 0) {
        const int hh = total_sec / 3600;
        const int mm = (total_sec % 3600) / 60;
        const int ss = total_sec % 60;
        std::snprintf(buf, sizeof(buf), "[%lld年%u月%u日%d时%d分%d秒]",
                      static_cast<long long>(year),
                      static_cast<unsigned>(m),
                      static_cast<unsigned>(d),
                      hh, mm, ss);
    } else {
        std::snprintf(buf, sizeof(buf), "[%lld年%u月%u日]",
                      static_cast<long long>(year),
                      static_cast<unsigned>(m),
                      static_cast<unsigned>(d));
    }
    return buf;
}

std::string quote_easy_text_literal(std::string_view utf8, bool prefer_smart_quotes) {
    const size_t nul = utf8.find('\0');
    if (nul != std::string_view::npos) {
        utf8 = utf8.substr(0, nul);
    }
    if (prefer_smart_quotes) {
        const std::string cleaned = clean_stmt_text(utf8);
        if (cleaned.find('"') == std::string::npos) {
            return "\"" + cleaned + "\"";
        }
        if (smart_quotes_balanced(cleaned)) {
            return "“" + cleaned + "”";
        }
        std::string out;
        out.reserve(cleaned.size() + 4u);
        out.push_back('"');
        for (char ch : cleaned) {
            if (ch == '"') {
                out += "\"\"";
            } else {
                out.push_back(ch);
            }
        }
        out.push_back('"');
        return out;
    }

    std::string out;
    out.reserve(utf8.size() + 2u);
    out.push_back('"');
    for (char ch : utf8) {
        if (ch == '\r') {
            out += "\\r";
        } else if (ch == '\n') {
            out += "\\n";
        } else if (ch == '"') {
            out += "\"\"";
        } else {
            out.push_back(ch);
        }
    }
    out.push_back('"');
    return out;
}

// Expression / Argument / Call Formatters

std::string format_call_expression(uint16_t library_slot,
                                   uint32_t command_id,
                                   const Arg* receiver,
                                   std::span<const Arg> args,
                                   const StatementFormatResolver& resolver,
                                   const StatementFormatOptions& opts) {
    return format_call_internal(library_slot, command_id, receiver, args, resolver, opts).text;
}

std::string format_argument(const Arg& arg,
                            const StatementFormatResolver& resolver,
                            const StatementFormatOptions& opts) {
    if (eobjparse::program::IsAbsentArgument(arg)) {
        return {};
    }

    std::string base;
    bool base_is_low_prec = false;

    switch (arg.kind) {
        case Arg::Kind::None:
        case Arg::Kind::Empty:
            return {};

        case Arg::Kind::Number:
            if (arg.token == TokenByte(Token::IntegerArrayIndex)) {
                base = arg.text.empty() ? std::to_string(arg.id) : clean_stmt_text(arg.text);
            } else if (opts.double_high_precision) {
                base = format_double_literal(arg.number, true);
            } else if (!arg.text.empty()) {
                base = clean_stmt_text(arg.text);
            } else {
                base = format_double_literal(arg.number, false);
            }
            break;

        case Arg::Kind::UInt64:
            base = arg.text.empty() ? std::to_string(arg.integer) : clean_stmt_text(arg.text);
            break;

        case Arg::Kind::Boolean:
            base = (arg.number != 0.0) ? "真" : "假";
            break;

        case Arg::Kind::DateTime:
            base = format_ole_datetime_literal(arg.number);
            break;

        case Arg::Kind::Text:
            base = quote_easy_text_literal(arg.text, opts.prefer_smart_quotes);
            break;

        case Arg::Kind::Constant: {
            if (arg.token == TokenByte(Token::ProjectConstant)) {
                const std::string name = resolver.resolve_constant(arg.id);
                if (!name.empty()) {
                    base = ensure_leading_char(name, '#');
                } else {
                    base = "#常量_" + std::to_string(arg.id & 0xFFFFu);
                }
            } else if (arg.token == TokenByte(Token::LibraryConstant)) {
                const std::string name = resolver.resolve_library_constant(arg.id);
                if (!name.empty()) {
                    base = ensure_leading_char(name, '#');
                } else {
                    base = "#库常量_" + std::to_string(arg.id & 0xFFFFu);
                }
            } else if (arg.token == TokenByte(Token::SubprogramAddress)) {
                const std::string name = resolver.resolve_handler(arg.id);
                if (!name.empty()) {
                    base = ensure_leading_char(name, '&');
                } else {
                    base = "&子程序_" + std::to_string(arg.id & 0xFFFFu);
                }
            } else {
                const std::string name = resolver.resolve_constant(arg.id);
                if (!name.empty()) {
                    base = ensure_leading_char(name, '#');
                } else {
                    base = "#常量_" + std::to_string(arg.id & 0xFFFFu);
                }
            }
            break;
        }

        case Arg::Kind::Variable: {
            if (resolver.is_implicit_form_root(arg.id)) {
                base.clear();
            } else {
                std::string name = resolver.resolve_unit_or_form(arg.id);
                if (name.empty()) {
                    char buf[24]{};
                    std::snprintf(buf, sizeof(buf), "变量_%X", arg.id & 0xFFFFu);
                    name = buf;
                }
                base = std::move(name);
            }
            break;
        }

        case Arg::Kind::Call: {
            const Arg* recv = arg.receiver.empty() ? nullptr : &arg.receiver.front();
            CallFormatResult res = format_call_internal(
                arg.library, arg.command, recv, arg.args, resolver, opts);
            base = std::move(res.text);
            base_is_low_prec = res.is_low_prec;
            break;
        }

        case Arg::Kind::ByteSet:
            base = "{ 字节集(" + std::to_string(arg.text.size()) + "B) }";
            break;

        case Arg::Kind::Other: {
            if (arg.token == TokenByte(Token::ArrayLiteralBegin)) {
                const char* comma = opts.use_fullwidth_comma ? "，" : ", ";
                base = "{ ";
                for (size_t i = 0; i < arg.args.size(); ++i) {
                    if (i > 0u) {
                        base += comma;
                    }
                    base += format_argument(arg.args[i], resolver, opts);
                }
                base += " }";
            } else if (arg.token == TokenByte(Token::SdkTypeElement)) {
                const std::string elem = resolver.resolve_sdk_type_element(arg.owner, arg.id);
                if (!elem.empty()) {
                    base = ensure_leading_char(elem, '#');
                } else {
                    base = "类型成员_" + std::to_string(arg.id & 0xFFFFu);
                }
            } else {
                base = clean_stmt_text(arg.text);
            }
            break;
        }

        case Arg::Kind::Member:
        case Arg::Kind::Index:
        default:
            base = clean_stmt_text(arg.text);
            break;
    }

    if (arg.accessors.empty()) {
        return base;
    }

    uint32_t cur_type = 0u;
    if (arg.kind == Arg::Kind::Variable) {
        cur_type = resolver.resolve_symbol_type(arg.id);
    }
    if (base_is_low_prec && !base.empty()) {
        base = "(" + base + ")";
    }

    for (const auto& acc : arg.accessors) {
        if (acc.kind == Arg::Kind::Member) {
            const uint32_t eff_owner = (acc.owner != 0u) ? acc.owner : cur_type;
            ResolvedMemberDisplay mem = resolver.resolve_property(eff_owner, acc.id);
            cur_type = mem.value_type;
            std::string_view m = mem.name;
            if (!m.empty() && m.front() == '.') {
                m.remove_prefix(1u);
            }
            std::string m_str;
            if (m.empty()) {
                char buf[32]{};
                std::snprintf(buf, sizeof(buf), "成员_%u", acc.id & 0xFFFFu);
                m_str = buf;
            } else {
                m_str.assign(m);
            }
            if (base.empty()) {
                base = std::move(m_str);
            } else {
                base.push_back('.');
                base += m_str;
            }
        } else if (acc.kind == Arg::Kind::Index) {
            base += opts.space_before_index ? " [" : "[";
            if (!acc.args.empty()) {
                base += format_argument(acc.args.front(), resolver, opts);
            }
            base.push_back(']');
        } else if (acc.kind == Arg::Kind::Other) {
            if (!acc.args.empty()) {
                base.push_back('(');
                base += format_argument(acc.args.front(), resolver, opts);
                base.push_back(')');
            } else if (acc.token == TokenByte(Token::CallExpression) ||
                       acc.token == TokenByte(Token::CallExpressionVariant)) {
                const Arg* r = acc.receiver.empty() ? nullptr : &acc.receiver.front();
                base += format_call_expression(acc.library, acc.command, r, acc.args, resolver, opts);
            } else if (!acc.text.empty()) {
                base += clean_stmt_text(acc.text);
            }
        } else {
            base += format_argument(acc, resolver, opts);
        }
    }

    return base;
}

// Single-Statement & Whole-Handler Body Formatters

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
