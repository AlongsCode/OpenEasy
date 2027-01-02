#include "statement_formatter_internal.hpp"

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

namespace fmt_detail {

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

} // namespace fmt_detail

namespace {

using Arg = eobjparse::program::Argument;
using Token = eobjparse::program::Token;
using eobjparse::program::TokenByte;
namespace CallLibrary = eobjparse::program::CallLibrary;
using namespace fmt_detail;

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


} // namespace

using namespace fmt_detail;
using Arg = eobjparse::program::Argument;
using Token = eobjparse::program::Token;
using eobjparse::program::TokenByte;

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


} // namespace easy_lang
