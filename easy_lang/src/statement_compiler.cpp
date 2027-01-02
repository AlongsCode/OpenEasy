#include "easy_lang/statement_compiler.hpp"
#include "statement_compiler_internal.hpp"

#include "edk/ids.hpp"

#include <cstdio>

namespace easy_lang {

using namespace stmt_detail;

// ----------------------------------------------------------------------------
// 1. Default Syntax Key Table & `StatementCompileEnv` Base Implementations
// ----------------------------------------------------------------------------

std::optional<ResolvedCall> default_core_call_for_syntax_key(uint16_t syntax_key) {
    auto make = [&](uint32_t cmd_id,
                    uint32_t ret_type,
                    int32_t expected_args,
                    bool varargs) -> ResolvedCall {
        ResolvedCall rc;
        rc.command_id = cmd_id;
        rc.library_slot = 0u;
        rc.syntax_key = syntax_key;
        rc.return_type = ret_type;
        rc.expected_args = expected_args;
        rc.varargs = varargs;
        return rc;
    };

    switch (syntax_key) {
        case SyntaxKey::kIf:              return make(0u, 0u, 1, false);
        case SyntaxKey::kIfTrue:          return make(1u, 0u, 1, false);
        case SyntaxKey::kSwitch:          return make(2u, 0u, 1, false);
        case SyntaxKey::kWhile:           return make(3u, 0u, 1, false);
        case SyntaxKey::kWhileTail:       return make(4u, 0u, 0, false);
        case SyntaxKey::kDoWhile:         return make(5u, 0u, 0, false);
        case SyntaxKey::kDoWhileTail:     return make(6u, 0u, 1, false);
        case SyntaxKey::kCounter:         return make(7u, 0u, 2, false);
        case SyntaxKey::kCounterTail:     return make(8u, 0u, 0, false);
        case SyntaxKey::kFor:             return make(9u, 0u, 4, false);
        case SyntaxKey::kForTail:         return make(10u, 0u, 0, false);
        case SyntaxKey::kContinue:        return make(11u, 0u, 0, false);
        case SyntaxKey::kBreak:           return make(12u, 0u, 0, false);
        case SyntaxKey::kReturn:          return make(13u, 0u, 1, false);
        case SyntaxKey::kEnd:             return make(14u, 0u, 0, false);
        case SyntaxKey::kNegate:          return make(21u, edk::abi::sdt_double, 1, false);
        case SyntaxKey::kMultiply:        return make(15u, edk::abi::sdt_double, 2, true);
        case SyntaxKey::kDivide:          return make(16u, edk::abi::sdt_double, 2, true);
        case SyntaxKey::kIDiv:            return make(17u, edk::abi::sdt_int, 2, false);
        case SyntaxKey::kMod:             return make(18u, edk::abi::sdt_int, 2, false);
        case SyntaxKey::kAdd:             return make(19u, edk::abi::sdt_all, 2, true);
        case SyntaxKey::kSubtract:        return make(20u, edk::abi::sdt_double, 2, true);
        case SyntaxKey::kEqual:           return make(38u, edk::abi::sdt_bool, 2, false);
        case SyntaxKey::kNotEqual:        return make(39u, edk::abi::sdt_bool, 2, false);
        case SyntaxKey::kLess:            return make(40u, edk::abi::sdt_bool, 2, false);
        case SyntaxKey::kGreater:         return make(41u, edk::abi::sdt_bool, 2, false);
        case SyntaxKey::kLessEqual:       return make(42u, edk::abi::sdt_bool, 2, false);
        case SyntaxKey::kGreaterEqual:    return make(43u, edk::abi::sdt_bool, 2, false);
        case SyntaxKey::kLike:            return make(44u, edk::abi::sdt_bool, 2, false);
        case SyntaxKey::kAnd:             return make(45u, edk::abi::sdt_bool, 2, true);
        case SyntaxKey::kOr:              return make(46u, edk::abi::sdt_bool, 2, true);
        case SyntaxKey::kNot:             return make(47u, edk::abi::sdt_bool, 1, false);
        case SyntaxKey::kAssign:          return make(52u, 0u, 2, false);
        case SyntaxKey::kAssignChain:     return make(53u, 0u, 2, true);
        case SyntaxKey::kAsyncSpawn:      return make(745u, edk::abi::sdt_int64, 1, false);
        case SyntaxKey::kReturnError:     return make(752u, 0u, 2, false);
        case SyntaxKey::kTryBegin:        return make(753u, 0u, 0, false);
        case SyntaxKey::kTryCatch:        return make(754u, 0u, 1, false);
        case SyntaxKey::kTryEnd:          return make(755u, 0u, 0, false);
        case SyntaxKey::kConcurrentBegin: return make(756u, 0u, 1, false);
        case SyntaxKey::kConcurrentEnd:   return make(757u, 0u, 0, false);
        default:                          return std::nullopt;
    }
}

std::optional<ResolvedCall> StatementCompileEnv::resolve_syntax_call(uint16_t syntax_key,
                                                                     std::string& out_error) {
    (void)out_error;
    return default_core_call_for_syntax_key(syntax_key);
}

std::optional<ResolvedCall> StatementCompileEnv::resolve_json_ctor(bool is_array,
                                                                   std::string& out_error) {
    (void)out_error;
    ResolvedCall rc;
    rc.command_id = is_array ? 751u : 750u;
    rc.library_slot = 0u;
    rc.return_type = edk::abi::kJsonDataType;
    rc.expected_args = 0;
    rc.varargs = true;
    return rc;
}

std::optional<ResolvedCall> StatementCompileEnv::find_owner_call(uint32_t,
                                                                 std::string_view,
                                                                 std::string&) {
    return std::nullopt;
}

std::optional<uint32_t> StatementCompileEnv::declare_catch_local(std::string_view,
                                                                 std::string& out_error) {
    out_error = "当前编译环境不支持 '.出错' 局部错误变量绑定";
    return std::nullopt;
}

uint32_t StatementCompileEnv::current_handler_return_type() const {
    return 0u;
}

std::string StatementCompileEnv::describe_type(uint32_t type_id, bool is_array) const {
    std::string label;
    if (type_id == edk::abi::sdt_sub_ptr) {
        label = "“子程序指针”";
    } else if (edk::ids::KindByte(type_id) == 0x41u) {
        label = "自定义数据类型";
    } else {
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "0x%08X", type_id);
        label = std::string("非基础类型(") + buf + ")";
    }
    if (is_array) label += "数组";
    return label;
}

void StatementCompileEnv::take_env_warnings(std::vector<StatementWarning>&) {}

// ----------------------------------------------------------------------------
// 2. Public Entry Point 1: `compile_statement_record` (EasyCL Saved Statements)
// ----------------------------------------------------------------------------

StatementCompileResult compile_statement_record(StatementCompileEnv& env,
                                                std::string_view source_utf8,
                                                const StatementCompileOptions& opts) {
    StatementCompileResult res;
    const StatementLexResult lex = lex_statement_tokens(source_utf8, make_lex_options(opts));
    if (!lex.ok) {
        res.error_code = lex.error_code;
        res.error_message = lex.error_message;
        res.error_column = lex.error_column;
        return res;
    }

    RawLiteralMap raw_map;
    if (!build_raw_literal_map(lex.tokens, opts.raw_text_literals, raw_map,
                               res.error_code, res.error_message)) {
        return res;
    }

    const std::string_view comment_utf8 = lex.comment;
    const bool has_comment = opts.raw_comment ? !opts.raw_comment->empty() : !comment_utf8.empty();

    // Blank line or pure comment line
    if (lex.tokens.size() <= 1u) {
        std::vector<uint8_t> buf;
        const uint16_t blank_flags = has_comment
            ? static_cast<uint16_t>(opts.preserved_flags & opts.flags_preserve_mask)
            : 0u;
        push_call_header_utf8(buf, TokenByte(Token::CallStatement), 0u, kPendingText,
                              blank_flags, {}, comment_utf8, opts.target_charset, opts.raw_comment);
        buf.push_back(TokenByte(Token::NoCallTarget));
        buf.push_back(TokenByte(Token::ArgumentsEnd));
        res.record.assign(buf.data(), buf.size());
        res.statement_tag = TokenByte(Token::CallStatement);
        res.library_slot = kPendingText;
        res.command_id = 0u;
        res.syntax_key = 0u;
        env.take_env_warnings(res.warnings);
        res.ok = true;
        return res;
    }

    ExecutableOutcome exec = compile_executable_tokens(env, lex.tokens, raw_map, opts, nullptr);
    if (!exec.ok) {
        res.error_code = exec.error_code;
        res.error_message = std::move(exec.error_message);
        res.failing_symbol = std::move(exec.failing_symbol);
        res.error_column = exec.error_column;
        return res;
    }

    const uint8_t tag = (exec.library_slot == 0u)
        ? statement_tag_for_syntax_key(exec.syntax_key)
        : TokenByte(Token::CallStatement);
    const uint16_t keep_flags = static_cast<uint16_t>(
        (opts.preserved_flags & opts.flags_preserve_mask) | (exec.call_flags & 0x10u));

    std::vector<uint8_t> final_buf;
    final_buf.reserve(exec.call_bytes.size() + comment_utf8.size() + 8u);
    finalize_statement_record(exec.call_bytes, tag, keep_flags, comment_utf8, opts.raw_comment,
                              opts.target_charset, final_buf);

    res.record.assign(final_buf.data(), final_buf.size());
    res.statement_tag = tag;
    res.library_slot = exec.library_slot;
    res.command_id = exec.command_id;
    res.syntax_key = exec.syntax_key;
    res.warnings = std::move(exec.warnings);
    env.take_env_warnings(res.warnings);
    res.ok = true;
    return res;
}

// ----------------------------------------------------------------------------
// 3. Public Entry Point 2: `compile_statement_line` (IDE Multi-Line & Live)
// ----------------------------------------------------------------------------

StatementCompileResult compile_statement_line(StatementCompileEnv& env,
                                              std::string_view source_utf8,
                                              std::vector<ControlFrame>* block_stack,
                                              std::vector<uint8_t>& out_stream,
                                              const StatementCompileOptions& opts) {
    StatementCompileResult res;
    res.pending_row = PendingRowInfo{out_stream.size(), TokenByte(Token::CallStatement), 0u};

    auto flush_env_warnings = [&]() {
        std::vector<StatementWarning> ew;
        env.take_env_warnings(ew);
        merge_warnings(res.warnings, ew);
    };

    const std::string_view trimmed = trim_line_sv(source_utf8);

    // 1. Empty line -> standard empty statement (0x6A, lib=0xFFFF, flags=1)
    if (trimmed.empty()) {
        push_call_header_utf8(out_stream, TokenByte(Token::CallStatement), 0u, kPendingText,
                              1u, {}, {}, opts.target_charset);
        out_stream.push_back(TokenByte(Token::NoCallTarget));
        out_stream.push_back(TokenByte(Token::ArgumentsEnd));
        res.ok = true;
        res.statement_tag = TokenByte(Token::CallStatement);
        res.library_slot = kPendingText;
        return res;
    }

    // 2. Pure comment line
    if (trimmed.front() == '\'' ||
        (opts.allow_slash_comments && trimmed.starts_with("//")) ||
        trimmed.starts_with("\xE2\x80\x98") || // ‘
        trimmed.starts_with("\xE2\x80\x99")) { // ’
        std::string_view cmt = trimmed;
        if (cmt.front() == '\'') cmt.remove_prefix(1u);
        else if (opts.allow_slash_comments && cmt.starts_with("//")) cmt.remove_prefix(2u);
        else cmt.remove_prefix(3u);
        push_call_header_utf8(out_stream, TokenByte(Token::CallStatement), 0u, kPendingText,
                              0u, {}, trim_ascii_ws(cmt), opts.target_charset);
        out_stream.push_back(TokenByte(Token::NoCallTarget));
        out_stream.push_back(TokenByte(Token::ArgumentsEnd));
        res.ok = true;
        res.statement_tag = TokenByte(Token::CallStatement);
        res.library_slot = kPendingText;
        return res;
    }

    // 3. Control-flow directives (optional leading '.')
    if (try_compile_control_directive_line(env, trimmed, block_stack, out_stream, opts, res)) {
        return res;
    }

    // 4. Executable statement (assignment / chained assignment / async / bare call / call)
    const StatementLexResult lex = lex_statement_tokens(trimmed, make_lex_options(opts));
    if (!lex.ok) {
        res.error_code = lex.error_code;
        res.error_message = lex.error_message;
        res.error_column = lex.error_column;
        return res;
    }

    if (lex.tokens.size() <= 1u) {
        push_call_header_utf8(out_stream, TokenByte(Token::CallStatement), 0u, kPendingText,
                              0u, {}, lex.comment, opts.target_charset);
        out_stream.push_back(TokenByte(Token::NoCallTarget));
        out_stream.push_back(TokenByte(Token::ArgumentsEnd));
        res.ok = true;
        res.statement_tag = TokenByte(Token::CallStatement);
        res.library_slot = kPendingText;
        return res;
    }

    RawLiteralMap raw_map;
    if (!build_raw_literal_map(lex.tokens, opts.raw_text_literals, raw_map,
                               res.error_code, res.error_message)) {
        return res;
    }

    ExecutableOutcome exec = compile_executable_tokens(env, lex.tokens, raw_map, opts, block_stack);
    if (!exec.ok) {
        res.error_code = exec.error_code;
        res.error_message = std::move(exec.error_message);
        res.failing_symbol = std::move(exec.failing_symbol);
        res.error_column = exec.error_column;
        return res;
    }

    finalize_statement_record(exec.call_bytes, TokenByte(Token::CallStatement),
                              exec.call_flags, lex.comment, opts.raw_comment,
                              opts.target_charset, out_stream);
    res.ok = true;
    res.statement_tag = TokenByte(Token::CallStatement);
    res.library_slot = exec.library_slot;
    res.command_id = exec.command_id;
    res.syntax_key = exec.syntax_key;
    res.warnings = std::move(exec.warnings);
    flush_env_warnings();
    return res;
}

StatementCompileResult compile_statement_line(StatementCompileEnv& env,
                                              std::string_view source_utf8,
                                              std::vector<ControlFrame>* block_stack,
                                              eobjparse::bytes& out_stream,
                                              const StatementCompileOptions& opts) {
    const size_t base_offset = out_stream.size();
    std::vector<uint8_t> tmp;
    StatementCompileResult res = compile_statement_line(env, source_utf8, block_stack, tmp, opts);
    res.pending_row.start += base_offset;
    if (!tmp.empty()) {
        out_stream.append(tmp.data(), tmp.size());
    }
    return res;
}

// ----------------------------------------------------------------------------
// 4. Public Entry Point 3: `compile_expression_tokens`
// ----------------------------------------------------------------------------

ExpressionCompileResult compile_expression_tokens(StatementCompileEnv& env,
                                                  std::string_view expr_utf8,
                                                  const StatementCompileOptions& opts,
                                                  bool prefer_json_brace) {
    ExpressionCompileResult res;
    const StatementLexResult lex = lex_statement_tokens(expr_utf8, make_lex_options(opts));
    if (!lex.ok) {
        res.error_code = lex.error_code;
        res.error_message = lex.error_message;
        res.error_column = lex.error_column;
        return res;
    }
    if (lex.tokens.size() <= 1u) {
        res.error_code = 14;
        res.error_message = "空表达式";
        return res;
    }

    RawLiteralMap raw_map;
    if (!build_raw_literal_map(lex.tokens, opts.raw_text_literals, raw_map,
                               res.error_code, res.error_message)) {
        return res;
    }

    CompilerEngine ec{env, opts, lex.tokens.data(), lex.tokens.size(), 0u, &raw_map};
    ec.prefer_json_brace = prefer_json_brace;
    ExprVal val;
    if (!ec.parse_or(val)) {
        res.error_code = ec.error_code != 0 ? ec.error_code : 14;
        res.error_message = std::move(ec.error_message);
        res.failing_symbol = std::move(ec.failing_symbol);
        res.error_column = ec.error_column;
        return res;
    }
    if (!ec.at_end()) {
        res.error_code = 14;
        res.error_message = "表达式末尾存在多余符号: " + ec.peek().text;
        res.error_column = ec.peek().offset + 1u;
        return res;
    }

    res.tokens.assign(val.bytes.data(), val.bytes.size());
    res.type = val.type;
    res.is_array = val.is_array;
    res.array_dims = val.array_dims;
    res.warnings = std::move(ec.warnings);
    env.take_env_warnings(res.warnings);
    res.ok = true;
    return res;
}

} // namespace easy_lang
