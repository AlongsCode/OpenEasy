#include "statement_compiler_internal.hpp"

#include "eobjparse/binary_io.hpp"

#include <algorithm>
#include <span>

namespace easy_lang::stmt_detail {

namespace {

// Check if `tokens` (excluding trailing End) is a bare member call chain `a.b` or `a[1].b`
// with no trailing `(...)` and no binary operators.
bool find_bare_member_call_split(const std::vector<StatementToken>& tokens, size_t& out_last_dot) noexcept {
    if (tokens.size() < 4u) return false; // At least: ident '.' ident End
    const size_t end = tokens.size() - 1u;
    if (tokens[0].kind != StatementTokenKind::Ident ||
        tokens[end - 1u].kind != StatementTokenKind::Ident) {
        return false;
    }
    int b_depth = 0;
    size_t last_dot = std::string::npos;
    for (size_t i = 0u; i < end; ++i) {
        const StatementTokenKind k = tokens[i].kind;
        if (k == StatementTokenKind::LBracket) {
            ++b_depth;
            continue;
        }
        if (k == StatementTokenKind::RBracket) {
            if (b_depth <= 0) return false;
            --b_depth;
            continue;
        }
        if (b_depth > 0) continue;
        if (k == StatementTokenKind::Dot) {
            last_dot = i;
        } else if (k != StatementTokenKind::Ident) {
            return false;
        }
    }
    if (b_depth != 0 || last_dot == std::string::npos || last_dot + 2u != end) {
        return false;
    }
    out_last_dot = last_dot;
    return true;
}

} // namespace

// ----------------------------------------------------------------------------
// CompilerEngine Call Resolution, Argument Binding & Call Emission
// ----------------------------------------------------------------------------

std::optional<ResolvedCall> CompilerEngine::lookup_syntax_op(uint16_t syntax_key, const char* fallback_label) {
    std::string env_err;
    auto rc = env.resolve_syntax_call(syntax_key, env_err);
    if (!rc) {
        fail(60, !env_err.empty() ? std::move(env_err)
                                  : (std::string("核心库缺少内置运算/结构命令: ") + fallback_label),
             fallback_label);
        return std::nullopt;
    }
    return rc;
}

bool CompilerEngine::arg_prefers_json(const ResolvedCall* rc, size_t arg_idx) const {
    if (!rc) return false;
    if (rc->library_slot == 0u &&
        (rc->syntax_key == SyntaxKey::kReturn || rc->command_id == 13u)) {
        return env.current_handler_return_type() == edk::abi::kJsonDataType;
    }
    if (!rc->param_types.empty()) {
        const size_t idx = std::min(arg_idx, rc->param_types.size() - 1u);
        if (rc->param_types[idx] == edk::abi::kJsonDataType) return true;
    }
    return false;
}

bool CompilerEngine::emit_call_with_args(uint8_t tag,
                                         const ResolvedCall& rc,
                                         const std::vector<uint8_t>& receiver_chain,
                                         const std::vector<std::optional<ExprVal>>& passed,
                                         std::string_view comment_utf8,
                                         const std::string* raw_comment_override,
                                         std::vector<uint8_t>& out) {
    if (!speculative) {
        if (rc.is_fallible) {
            called_fallibles.push_back(!rc.display_name.empty() ? rc.display_name : std::to_string(rc.command_id));
        }
        if (rc.has_byref_param) {
            called_byref_handlers.push_back(!rc.display_name.empty() ? rc.display_name : std::to_string(rc.command_id));
        }
    }

    if (opts.check_arity_overflow && !rc.varargs && rc.expected_args >= 0 &&
        passed.size() > static_cast<size_t>(rc.expected_args)) {
        const std::string disp = !rc.display_name.empty() ? rc.display_name : "调用";
        return fail(39,
                    disp + "最多接受 " + std::to_string(rc.expected_args) +
                        " 个参数，当前传入了 " + std::to_string(passed.size()) + " 个",
                    rc.display_name);
    }

    if (!speculative && opts.check_missing_required_args && !rc.param_optional.empty()) {
        for (size_t i = 0u; i < rc.param_optional.size(); ++i) {
            if (i < passed.size() && passed[i].has_value()) continue;
            if (!rc.param_optional[i]) {
                const std::string disp = !rc.display_name.empty() ? rc.display_name : "调用";
                const std::string aname = (i < rc.param_names.size() && !rc.param_names[i].empty())
                    ? rc.param_names[i]
                    : ("参数" + std::to_string(i + 1u));
                warnings.push_back({
                    "W1005",
                    disp + "缺少第 " + std::to_string(i + 1u) + " 个必需参数「" + aname + "」",
                });
                break;
            }
        }
    }

    push_call_header_utf8(out, tag, rc.command_id, rc.library_slot, rc.call_flags,
                          {}, comment_utf8, opts.target_charset, raw_comment_override);
    if (receiver_chain.empty()) {
        out.push_back(TokenByte(Token::NoCallTarget));
    } else {
        push_vec(out, receiver_chain);
    }

    const size_t min_count = (rc.expected_args >= 0) ? static_cast<size_t>(rc.expected_args) : 0u;
    const size_t total = std::max(passed.size(), min_count);
    for (size_t i = 0u; i < total; ++i) {
        if (i < passed.size() && passed[i].has_value()) {
            push_vec(out, passed[i]->bytes);
        } else {
            emit_default_arg(rc, i, out);
        }
    }
    out.push_back(TokenByte(Token::ArgumentsEnd));
    return true;
}

bool CompilerEngine::parse_arg_list(std::vector<std::optional<ExprVal>>& out_args,
                                    const ResolvedCall* target_call) {
    out_args.clear();
    if (peek().kind != StatementTokenKind::LParen) {
        return fail(7, "调用缺少左括号 '('");
    }
    ++pos; // '('
    if (peek().kind == StatementTokenKind::RParen) {
        ++pos;
        return true;
    }
    const bool saved_lhs = assignment_lhs;
    assignment_lhs = false;
    for (;;) {
        if (peek().kind == StatementTokenKind::Comma) {
            out_args.push_back(std::nullopt);
            ++pos;
            if (peek().kind == StatementTokenKind::RParen) {
                out_args.push_back(std::nullopt);
                ++pos;
                assignment_lhs = saved_lhs;
                return true;
            }
            continue;
        }
        if (peek().kind == StatementTokenKind::RParen) {
            out_args.push_back(std::nullopt);
            ++pos;
            assignment_lhs = saved_lhs;
            return true;
        }
        const bool saved_pref = prefer_json_brace;
        prefer_json_brace = arg_prefers_json(target_call, out_args.size());
        ExprVal arg;
        const bool ok = parse_or(arg);
        prefer_json_brace = saved_pref;
        if (!ok) {
            assignment_lhs = saved_lhs;
            return false;
        }
        out_args.push_back(std::move(arg));
        if (peek().kind == StatementTokenKind::Comma) {
            ++pos;
            if (peek().kind == StatementTokenKind::RParen) {
                out_args.push_back(std::nullopt);
                ++pos;
                assignment_lhs = saved_lhs;
                return true;
            }
            continue;
        }
        if (peek().kind == StatementTokenKind::RParen) {
            ++pos;
            assignment_lhs = saved_lhs;
            return true;
        }
        assignment_lhs = saved_lhs;
        return fail(peek().kind == StatementTokenKind::End ? 9 : 38,
                    "实参列表缺少逗号或右括号 ')'");
    }
}

// ----------------------------------------------------------------------------
// Executable Statement Compilation (Dispatch Assignments & Call Statements)
// ----------------------------------------------------------------------------

// Compile tokenized non-blank executable statement into a 0x21-tagged call record (without comment).
ExecutableOutcome compile_executable_tokens(StatementCompileEnv& env,
                                            const std::vector<StatementToken>& tokens,
                                            const RawLiteralMap& raw_lit_map,
                                            const StatementCompileOptions& opts,
                                            std::vector<ControlFrame>* block_stack) {
    // 1. Assignments, compound assignments, and increment/decrement statements
    if (auto assign_res = try_compile_assignment_statement(env, tokens, raw_lit_map, opts, block_stack)) {
        return std::move(*assign_res);
    }

    ExecutableOutcome out;
    const bool can_handle_err = opts.handler_is_fallible || in_try_body(block_stack);
    ControlFrame* conc_frame = innermost_concurrent(block_stack);

    auto make_engine = [&](const std::vector<StatementToken>& slice, size_t base_offset) {
        return CompilerEngine(env, opts, slice.data(), slice.size(), base_offset, &raw_lit_map);
    };

    // 2. Detached background spawn statement: `异步 <call>`
    if (tokens.size() >= 2u && tokens[0].kind == StatementTokenKind::Ident &&
        tokens[0].text == "\xE5\xBC\x82\xE6\xAD\xA5" && // 异步
        (opts.enforce_modern_keywords ||
         (tokens.size() >= 3u && tokens[1].kind != StatementTokenKind::LParen &&
          tokens[1].kind != StatementTokenKind::Dot && tokens[1].kind != StatementTokenKind::LBracket))) {
        return compile_async_spawn_statement(env, tokens, raw_lit_map, opts, conc_frame);
    }

    // 3. Bare 0-arg standalone call (`返回`, `跳出循环`, `到循环尾`, `结束`, `信息框`, ...)
    if (tokens.size() == 2u && tokens[0].kind == StatementTokenKind::Ident) {
        const std::string& name = tokens[0].text;
        if (opts.enforce_modern_keywords &&
            (name == "\xE5\xBC\x82\xE6\xAD\xA5" || name == "\xE7\xAD\x89\xE5\xBE\x85")) {
            out.error_code = 14;
            out.error_message = "控制关键字 '" + name + "' 不能单独成行";
            out.error_column = tokens[0].offset + 1u;
            return out;
        }
        CompilerEngine ec = make_engine(tokens, 0u);
        std::string env_err;
        if (auto rc = env.find_call(name, env_err)) {
            if (opts.enforce_flow_rules && rc->library_slot == 0u) {
                const bool is_continue = (rc->syntax_key == SyntaxKey::kContinue || rc->command_id == 11u);
                const bool is_break = (rc->syntax_key == SyntaxKey::kBreak || rc->command_id == 12u);
                const bool is_return = (rc->syntax_key == SyntaxKey::kReturn || rc->command_id == 13u);
                const bool is_ret_err = (rc->syntax_key == SyntaxKey::kReturnError || rc->command_id == 752u);
                if (conc_frame && (is_continue || is_break || is_return || is_ret_err)) {
                    out.error_code = 14;
                    out.error_message = "'.并发' 块内禁止使用 '" + name + "'（防止并发任务未汇合即逃逸）";
                    return out;
                }
                if ((is_continue || is_break) && !has_enclosing_loop(block_stack, true)) {
                    out.error_code = 14;
                    out.error_message = "'" + name + "' 只能位于循环块内部";
                    return out;
                }
                if (is_ret_err && !can_handle_err) {
                    out.error_code = 14;
                    out.error_message = "'返回错误' 只能在 '@可错误, 真' 子程序或 '.尝试' 块内使用";
                    return out;
                }
            }
            std::vector<std::optional<ExprVal>> empty_args;
            if (!ec.emit_call_with_args(TokenByte(Token::CallExpression), *rc, {},
                                        empty_args, {}, nullptr, out.call_bytes)) {
                copy_engine_error(ec, out);
                return out;
            }
            if (!check_engine_flow_rules(ec, opts, block_stack, can_handle_err, out)) return out;
            merge_warnings(out.warnings, ec.warnings);
            out.ok = true;
            out.command_id = rc->command_id;
            out.library_slot = rc->library_slot;
            out.syntax_key = rc->syntax_key;
            out.call_flags = rc->call_flags;
            return out;
        }
        out.error_code = 37;
        out.error_message = !env_err.empty() ? std::move(env_err) : "此行不是有效的赋值或调用语句";
        out.failing_symbol = name;
        out.error_column = tokens[0].offset + 1u;
        return out;
    }

    // 4. Bare 0-arg member call statement (`a.b`, `a[1].b`, `窗口1.销毁`)
    size_t last_dot = std::string::npos;
    if (opts.allow_bare_member_call && find_bare_member_call_split(tokens, last_dot)) {
        std::vector<StatementToken> recv_slice(
            tokens.begin(),
            tokens.begin() + static_cast<std::ptrdiff_t>(last_dot));
        recv_slice.push_back(StatementToken{StatementTokenKind::End, {}, tokens[last_dot].offset, 0u, false});
        const std::string& method_name = tokens[last_dot + 1u].text;
        const size_t method_col = tokens[last_dot + 1u].offset + 1u;

        CompilerEngine ec = make_engine(recv_slice, 0u);
        ExprVal recv_val;
        if (!ec.parse_postfix(recv_val)) {
            copy_engine_error(ec, out);
            return out;
        }
        if (!ec.at_end()) {
            out.error_code = 14;
            out.error_message = "语句包含多余符号: " + ec.peek().text;
            out.error_column = ec.peek().offset + 1u;
            return out;
        }
        std::string env_err;
        std::optional<ResolvedCall> mc;
        if (recv_val.owner_only) {
            mc = env.find_owner_call(recv_val.type, method_name, env_err);
            if (mc) mc->call_flags |= 0x10u;
        } else {
            mc = env.find_member_call(recv_val.type, method_name, env_err);
        }
        if (!mc) {
            out.error_code = 36;
            out.error_message = !env_err.empty() ? std::move(env_err) : "此行不是有效的赋值或调用语句";
            out.failing_symbol = method_name;
            out.error_column = method_col;
            return out;
        }
        std::vector<uint8_t> recv_chain;
        if (!recv_val.owner_only) {
            if (!CompilerEngine::wrap_call_as_chain_if_needed(recv_val)) {
                out.error_code = 33;
                out.error_message = "无效的方法调用接收者";
                return out;
            }
            recv_chain.assign(recv_val.bytes.begin() + 1, recv_val.bytes.end());
        }
        std::vector<std::optional<ExprVal>> empty_args;
        if (!ec.emit_call_with_args(TokenByte(Token::CallExpression), *mc, recv_chain,
                                    empty_args, {}, nullptr, out.call_bytes)) {
            copy_engine_error(ec, out);
            return out;
        }
        if (!check_engine_flow_rules(ec, opts, block_stack, can_handle_err, out)) return out;
        merge_warnings(out.warnings, ec.warnings);
        out.ok = true;
        out.command_id = mc->command_id;
        out.library_slot = mc->library_slot;
        out.syntax_key = mc->syntax_key;
        out.call_flags = mc->call_flags;
        return out;
    }

    // 5. Regular call statement (`func(...)`, `obj.method(...)`, `func().method(...)`)
    CompilerEngine ec = make_engine(tokens, 0u);
    ExprVal expr;
    if (!ec.parse_or(expr)) {
        copy_engine_error(ec, out);
        return out;
    }
    if (!ec.at_end()) {
        out.error_code = 14;
        out.error_message = "语句末尾存在多余符号: " + ec.peek().text;
        out.error_column = ec.peek().offset + 1u;
        return out;
    }
    if (expr.bytes.empty() || expr.bytes[0] != TokenByte(Token::CallExpression)) {
        out.error_code = 25;
        out.error_message = "此行不是有效的赋值或调用语句";
        out.error_column = tokens.front().offset + 1u;
        return out;
    }
    if (opts.enforce_flow_rules && expr.bytes.size() >= 7u) {
        const std::span<const uint8_t> cv(expr.bytes.data(), expr.bytes.size());
        const uint32_t top_cmd = eobjparse::ReadU32At(cv, 1u);
        const uint16_t top_lib = eobjparse::ReadU16At(cv, 5u);
        if (top_lib == 0u) {
            const bool is_continue = (expr.call_syntax_key == SyntaxKey::kContinue || top_cmd == 11u);
            const bool is_break = (expr.call_syntax_key == SyntaxKey::kBreak || top_cmd == 12u);
            const bool is_return = (expr.call_syntax_key == SyntaxKey::kReturn || top_cmd == 13u);
            const bool is_ret_err = (expr.call_syntax_key == SyntaxKey::kReturnError || top_cmd == 752u);
            if (conc_frame && (is_continue || is_break || is_return || is_ret_err)) {
                out.error_code = 14;
                out.error_message = "'.并发' 块内禁止使用流程跳出/返回语句（防止并发任务未汇合即逃逸）";
                return out;
            }
            if ((is_continue || is_break) && !has_enclosing_loop(block_stack, true)) {
                out.error_code = 14;
                out.error_message = "'跳出循环' / '到循环尾' 只能位于循环块内部";
                return out;
            }
            if (is_ret_err && !can_handle_err) {
                out.error_code = 14;
                out.error_message = "'返回错误' 只能在 '@可错误, 真' 子程序或 '.尝试' 块内使用";
                return out;
            }
        }
    }
    if (!check_engine_flow_rules(ec, opts, block_stack, can_handle_err, out)) return out;

    const std::span<const uint8_t> cv(expr.bytes.data(), expr.bytes.size());
    out.command_id = eobjparse::ReadU32At(cv, 1u);
    out.library_slot = eobjparse::ReadU16At(cv, 5u);
    out.call_flags = eobjparse::ReadU16At(cv, 7u);
    out.syntax_key = expr.call_syntax_key;
    out.call_bytes = std::move(expr.bytes);
    merge_warnings(out.warnings, ec.warnings);
    out.ok = true;
    return out;
}

} // namespace easy_lang::stmt_detail
