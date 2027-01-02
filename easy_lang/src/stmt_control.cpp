#include "statement_compiler_internal.hpp"

#include "eobjparse/binary_io.hpp"

#include <span>

namespace easy_lang::stmt_detail {

// ----------------------------------------------------------------------------
// ControlFrame Stack Queries
// ----------------------------------------------------------------------------

bool in_try_body(const std::vector<ControlFrame>* stack) noexcept {
    if (!stack) return false;
    for (auto it = stack->rbegin(); it != stack->rend(); ++it) {
        if (it->kind == ControlFrame::Kind::Try && !it->seen_else_or_default) return true;
    }
    return false;
}

ControlFrame* innermost_concurrent(std::vector<ControlFrame>* stack) noexcept {
    if (!stack) return nullptr;
    for (auto it = stack->rbegin(); it != stack->rend(); ++it) {
        if (it->kind == ControlFrame::Kind::Concurrent) return &(*it);
    }
    return nullptr;
}

bool is_readonly_catch_var(const std::vector<ControlFrame>* stack, std::string_view name) noexcept {
    if (!stack || name.empty()) return false;
    for (const auto& f : *stack) {
        if (f.kind == ControlFrame::Kind::Try && f.seen_else_or_default && f.catch_var_name == name) {
            return true;
        }
    }
    return false;
}

bool has_enclosing_loop(const std::vector<ControlFrame>* stack, bool stop_at_concurrent) noexcept {
    if (!stack) return false;
    for (auto it = stack->rbegin(); it != stack->rend(); ++it) {
        if (stop_at_concurrent && it->kind == ControlFrame::Kind::Concurrent) return false;
        if (it->kind == ControlFrame::Kind::Loop) return true;
    }
    return false;
}

bool is_empty_paren_tail(std::string_view tail) noexcept {
    tail = trim_line_sv(tail);
    if (tail.empty()) return true;
    if (tail.starts_with("(") && tail.ends_with(")") &&
        trim_line_sv(tail.substr(1u, tail.size() - 2u)).empty()) {
        return true;
    }
    if (tail.starts_with("\xEF\xBC\x88") && tail.ends_with("\xEF\xBC\x89") && tail.size() >= 6u &&
        trim_line_sv(tail.substr(3u, tail.size() - 6u)).empty()) {
        return true;
    }
    return false;
}

// ----------------------------------------------------------------------------
// Structured Flow Rules (`@可错误`, `.并发` race/byref checks)
// ----------------------------------------------------------------------------

bool check_engine_flow_rules(const CompilerEngine& ec,
                             const StatementCompileOptions& opts,
                             std::vector<ControlFrame>* block_stack,
                             bool allow_fallible_here,
                             ExecutableOutcome& out) {
    if (!opts.enforce_flow_rules) return true;
    if (!ec.called_fallibles.empty() && !allow_fallible_here) {
        out.error_code = 14;
        out.error_message = "调用 '@可错误' 子程序“" + ec.called_fallibles.front() +
                            "”必须位于 '.尝试/.出错' 块内，或将当前子程序标记为 '.属性 可错误, 真'";
        return false;
    }
    if (ControlFrame* conc = innermost_concurrent(block_stack)) {
        if (!ec.called_byref_handlers.empty()) {
            out.error_code = 14;
            out.error_message = "'.并发' 块内调用“" + ec.called_byref_handlers.front() +
                                "”包含 '参考' 参数，禁止多协程并发传址竞争";
            return false;
        }
        for (const auto& rv : ec.referenced_vars) {
            if (conc->concurrent_written_vars.count(rv) != 0u) {
                out.error_code = 14;
                out.error_message = "'.并发' 块内不能在 '.并发结束' 汇合前读取并发目标变量“" + rv + "”";
                return false;
            }
        }
    }
    return true;
}

// ----------------------------------------------------------------------------
// Detached Background Spawn Statement (`异步 <call>`)
// ----------------------------------------------------------------------------

ExecutableOutcome compile_async_spawn_statement(StatementCompileEnv& env,
                                                const std::vector<StatementToken>& tokens,
                                                const RawLiteralMap& raw_lit_map,
                                                const StatementCompileOptions& opts,
                                                ControlFrame* conc_frame) {
    ExecutableOutcome out;
    if (opts.enforce_flow_rules && conc_frame) {
        out.error_code = 14;
        out.error_message = "'.并发' 块内直接写调用即可自动并发执行，无需再加 '异步' 关键字";
        return out;
    }
    if (tokens.size() == 2u) {
        out.error_code = 14;
        out.error_message = "语句关键字 '异步' 后缺少目标调用表达式（示例：异步 后台任务 ()）";
        return out;
    }
    if (tokens[1].kind == StatementTokenKind::LParen) {
        out.error_code = 14;
        out.error_message = "关键字 '异步' 为独立语句头空格写法，请勿添加外层括号（示例：异步 后台任务 ()）";
        return out;
    }
    std::vector<StatementToken> sub_toks(tokens.begin() + 1, tokens.end());
    CompilerEngine ec(env, opts, sub_toks.data(), sub_toks.size(), 1u, &raw_lit_map);
    ExprVal inner;
    if (!ec.parse_postfix(inner)) {
        copy_engine_error(ec, out);
        return out;
    }
    if (!ec.at_end()) {
        out.error_code = 14;
        out.error_message = "'异步' 语句末尾存在多余符号: " + ec.peek().text;
        out.error_column = ec.peek().offset + 1u;
        return out;
    }
    const bool is_call = (!inner.bytes.empty() && inner.bytes[0] == TokenByte(Token::CallExpression));
    bool is_literal_ctor = false;
    if (is_call && inner.bytes.size() >= 7u) {
        const std::span<const uint8_t> cv(inner.bytes.data(), inner.bytes.size());
        const uint32_t icmd = eobjparse::ReadU32At(cv, 1u);
        const uint16_t ilib = eobjparse::ReadU16At(cv, 5u);
        is_literal_ctor = (ilib == 0u && (icmd == 750u || icmd == 751u));
    }
    if (!is_call || is_literal_ctor) {
        out.error_code = 25;
        out.error_message = "关键字 '异步' 后必须接子程序或方法调用表达式（示例：异步 后台任务 ()）";
        return out;
    }
    if (opts.enforce_flow_rules) {
        if (!ec.called_fallibles.empty()) {
            out.error_code = 14;
            out.error_message = "后台脱手语句 '异步 ...' 不能调用 '@可错误' 子程序“" +
                                ec.called_fallibles.front() +
                                "”（无人接收错误），请在目标内部用 '.尝试/.出错' 消化或改用 '.并发'";
            return out;
        }
        if (!ec.called_byref_handlers.empty()) {
            out.error_code = 14;
            out.error_message = "后台脱手语句 '异步 ...' 禁止调用含 '参考' 参数的子程序“" +
                                ec.called_byref_handlers.front() + "”";
            return out;
        }
    }
    std::string env_err;
    auto async_rc = env.resolve_syntax_call(SyntaxKey::kAsyncSpawn, env_err);
    if (!async_rc) {
        async_rc = env.find_call("\xE5\xBC\x82\xE6\xAD\xA5", env_err);
    }
    if (!async_rc) {
        out.error_code = 60;
        out.error_message = !env_err.empty() ? std::move(env_err) : "核心库缺少内置命令: 异步";
        out.failing_symbol = "异步";
        return out;
    }
    std::vector<std::optional<ExprVal>> arg_list;
    arg_list.push_back(std::move(inner));
    if (!ec.emit_call_with_args(TokenByte(Token::CallExpression), *async_rc, {},
                                arg_list, {}, nullptr, out.call_bytes)) {
        copy_engine_error(ec, out);
        return out;
    }
    merge_warnings(out.warnings, ec.warnings);
    out.ok = true;
    out.command_id = async_rc->command_id;
    out.library_slot = async_rc->library_slot;
    out.syntax_key = async_rc->syntax_key != 0u ? async_rc->syntax_key : SyntaxKey::kAsyncSpawn;
    out.call_flags = async_rc->call_flags;
    return out;
}

// ----------------------------------------------------------------------------
// Control-Flow Directives (.尝试/.并发/.如果/.判断/Loops)
// ----------------------------------------------------------------------------

bool try_compile_control_directive_line(StatementCompileEnv& env,
                                        std::string_view trimmed,
                                        std::vector<ControlFrame>* block_stack,
                                        std::vector<uint8_t>& out_stream,
                                        const StatementCompileOptions& opts,
                                        StatementCompileResult& res) {
    const bool has_stack = (block_stack != nullptr);
    const bool can_handle_err = opts.handler_is_fallible || in_try_body(block_stack);
    ControlFrame* conc_frame = innermost_concurrent(block_stack);

    auto flush_env_warnings = [&]() {
        std::vector<StatementWarning> ew;
        env.take_env_warnings(ew);
        merge_warnings(res.warnings, ew);
    };

    std::string_view body = trimmed;
    const bool had_dot = (!body.empty() && body.front() == '.');
    if (had_dot) body.remove_prefix(1u);

    auto compile_ctrl_call = [&](uint8_t tag,
                                 uint16_t syntax_key,
                                 int32_t expected_args_override,
                                 std::string_view args_tail) -> bool {
        std::string env_err;
        auto rc = env.resolve_syntax_call(syntax_key, env_err);
        if (!rc) {
            res.error_code = 60;
            res.error_message = !env_err.empty() ? std::move(env_err) : "核心库缺少流程控制命令";
            return false;
        }
        if (expected_args_override >= 0) {
            rc->expected_args = expected_args_override;
        }
        if (tag != TokenByte(Token::CallStatement)) {
            res.pending_row = PendingRowInfo{out_stream.size(), tag, rc->command_id};
        }

        if (opts.allow_empty_control_args && is_empty_paren_tail(args_tail)) {
            res.ok = true;
            res.statement_tag = tag;
            res.library_slot = rc->library_slot;
            res.command_id = rc->command_id;
            res.syntax_key = syntax_key;
            return true;
        }

        const StatementLexResult lex = lex_statement_tokens(args_tail, make_lex_options(opts));
        if (!lex.ok) {
            res.error_code = lex.error_code;
            res.error_message = lex.error_message;
            res.error_column = lex.error_column;
            return false;
        }

        RawLiteralMap raw_map;
        CompilerEngine ec{env, opts, lex.tokens.data(), lex.tokens.size(), 0u, &raw_map};
        std::vector<std::optional<ExprVal>> parsed_args;
        if (!ec.at_end()) {
            if (ec.peek().kind == StatementTokenKind::LParen) {
                if (!ec.parse_arg_list(parsed_args, &*rc)) {
                    res.error_code = ec.error_code;
                    res.error_message = ec.error_message;
                    res.failing_symbol = ec.failing_symbol;
                    res.error_column = ec.error_column;
                    return false;
                }
                if (!ec.at_end()) {
                    res.error_code = 14;
                    res.error_message = "控制语句括号后存在多余内容: " + ec.peek().text;
                    res.error_column = ec.peek().offset + 1u;
                    return false;
                }
            } else {
                // Allow unparenthesized single condition expression, e.g. `.如果 a > 0`
                ExprVal v;
                if (!ec.parse_or(v)) {
                    res.error_code = ec.error_code;
                    res.error_message = ec.error_message;
                    res.failing_symbol = ec.failing_symbol;
                    res.error_column = ec.error_column;
                    return false;
                }
                if (!ec.at_end()) {
                    res.error_code = 14;
                    res.error_message = "控制语句后存在多余内容: " + ec.peek().text;
                    res.error_column = ec.peek().offset + 1u;
                    return false;
                }
                parsed_args.push_back(std::move(v));
            }
        }

        ExecutableOutcome flow_check;
        if (!check_engine_flow_rules(ec, opts, block_stack, can_handle_err, flow_check)) {
            res.error_code = flow_check.error_code;
            res.error_message = std::move(flow_check.error_message);
            return false;
        }

        if (!ec.emit_call_with_args(tag, *rc, {}, parsed_args, lex.comment, nullptr, out_stream)) {
            res.error_code = ec.error_code;
            res.error_message = ec.error_message;
            res.failing_symbol = ec.failing_symbol;
            res.error_column = ec.error_column;
            return false;
        }

        merge_warnings(res.warnings, ec.warnings);
        flush_env_warnings();
        res.ok = true;
        res.statement_tag = tag;
        res.library_slot = rc->library_slot;
        res.command_id = rc->command_id;
        res.syntax_key = syntax_key;
        return true;
    };

    // 3a. Modern structured flow: .尝试 / .出错 / .尝试结束 / .并发 / .并发结束
    if (starts_with_directive(body, "\xE5\xB0\x9D\xE8\xAF\x95\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 尝试结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::Try) {
                res.error_code = 14;
                res.error_message = "多余的 '.尝试结束'，找不到匹配的 '.尝试'";
                return true;
            }
            if (!block_stack->back().seen_else_or_default) {
                res.error_code = 14;
                res.error_message = "'.尝试' 块缺少配对的 '.出错' 分支";
                return true;
            }
            block_stack->pop_back();
        }
        compile_ctrl_call(TokenByte(Token::CallStatement), SyntaxKey::kTryEnd, 0, body.substr(12u));
        return true;
    }
    if (starts_with_directive(body, "\xE5\xB0\x9D\xE8\xAF\x95", had_dot)) { // 尝试
        if (opts.enforce_flow_rules && conc_frame) {
            res.error_code = 14;
            res.error_message = "'.尝试' 块禁止嵌套在 '.并发' 块内（单任务局部容错请封装到子程序内）";
            return true;
        }
        if (has_stack) {
            ControlFrame tf;
            tf.kind = ControlFrame::Kind::Try;
            tf.open_line = opts.line_no;
            tf.expected_tail_cmd = 755u;
            tf.expected_tail_syntax_key = SyntaxKey::kTryEnd;
            block_stack->push_back(std::move(tf));
        }
        compile_ctrl_call(TokenByte(Token::CallStatement), SyntaxKey::kTryBegin, 0, body.substr(6u));
        return true;
    }
    if (starts_with_directive(body, "\xE5\x87\xBA\xE9\x94\x99", had_dot)) { // 出错
        if (has_stack) {
            if (block_stack->empty() ||
                block_stack->back().kind != ControlFrame::Kind::Try ||
                block_stack->back().seen_else_or_default) {
                res.error_code = 14;
                res.error_message = "'.出错' 必须位于 '.尝试' 块内且只能出现一次";
                return true;
            }
        }
        const std::string_view tail = body.substr(6u);
        const StatementLexResult lex = lex_statement_tokens(tail, make_lex_options(opts));
        if (!lex.ok) {
            res.error_code = lex.error_code;
            res.error_message = lex.error_message;
            res.error_column = lex.error_column;
            return true;
        }
        std::string var_name;
        if (lex.tokens.size() > 1u) {
            size_t ti = 0u;
            bool had_paren = false;
            if (lex.tokens[ti].kind == StatementTokenKind::LParen) {
                had_paren = true;
                ++ti;
            }
            if (ti < lex.tokens.size() && lex.tokens[ti].kind == StatementTokenKind::Ident) {
                var_name = lex.tokens[ti].text;
                ++ti;
            } else if (!(had_paren && ti < lex.tokens.size() &&
                         lex.tokens[ti].kind == StatementTokenKind::RParen)) {
                res.error_code = 14;
                res.error_message = "'.出错' 参数必须为错误变量名（示例：.出错 (错误) 或 .出错）";
                return true;
            }
            if (had_paren) {
                if (ti >= lex.tokens.size() || lex.tokens[ti].kind != StatementTokenKind::RParen) {
                    res.error_code = 9;
                    res.error_message = "'.出错' 缺少闭合右括号 ')'";
                    return true;
                }
                ++ti;
            }
            if (ti < lex.tokens.size() && lex.tokens[ti].kind != StatementTokenKind::End) {
                res.error_code = 14;
                res.error_message = "'.出错' 后存在多余内容: " + lex.tokens[ti].text;
                return true;
            }
        }

        // Stateless live validation mode: syntax validated, do not synthesize locals.
        if (!has_stack) {
            res.ok = true;
            res.statement_tag = TokenByte(Token::CallStatement);
            res.syntax_key = SyntaxKey::kTryCatch;
            return true;
        }

        std::vector<std::optional<ExprVal>> catch_args;
        if (!var_name.empty()) {
            std::string decl_err;
            auto var_id = env.declare_catch_local(var_name, decl_err);
            if (!var_id || *var_id == 0u) {
                res.error_code = 30;
                res.error_message = !decl_err.empty() ? std::move(decl_err)
                                                      : ("无法绑定 '.出错' 变量“" + var_name + "”");
                res.failing_symbol = var_name;
                return true;
            }
            block_stack->back().catch_var_name = var_name;
            block_stack->back().catch_var_id = *var_id;
            ExprVal ev;
            ev.type = edk::abi::kErrorInfoDataType;
            ev.bytes.push_back(TokenByte(Token::VariableReference));
            ev.bytes.push_back(TokenByte(Token::ReferenceBegin));
            push_u32(ev.bytes, *var_id);
            ev.bytes.push_back(TokenByte(Token::ReferenceEnd));
            catch_args.push_back(std::move(ev));
        }
        block_stack->back().seen_else_or_default = true;

        std::string env_err;
        auto rc = env.resolve_syntax_call(SyntaxKey::kTryCatch, env_err);
        if (!rc) {
            res.error_code = 60;
            res.error_message = !env_err.empty() ? std::move(env_err) : "核心库缺少内置命令: 出错";
            return true;
        }
        rc->expected_args = catch_args.empty() ? 0 : 1;
        RawLiteralMap raw_map;
        CompilerEngine ec{env, opts, lex.tokens.data(), lex.tokens.size(), 0u, &raw_map};
        if (!ec.emit_call_with_args(TokenByte(Token::CallStatement), *rc, {},
                                    catch_args, lex.comment, nullptr, out_stream)) {
            res.error_code = ec.error_code;
            res.error_message = ec.error_message;
            return true;
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::CallStatement);
        res.library_slot = rc->library_slot;
        res.command_id = rc->command_id;
        res.syntax_key = SyntaxKey::kTryCatch;
        return true;
    }
    if (starts_with_directive(body, "\xE5\xB9\xB6\xE5\x8F\x91\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 并发结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::Concurrent) {
                res.error_code = 14;
                res.error_message = "多余的 '.并发结束'，找不到匹配的 '.并发'";
                return true;
            }
            block_stack->pop_back();
        }
        compile_ctrl_call(TokenByte(Token::CallStatement), SyntaxKey::kConcurrentEnd, 0, body.substr(12u));
        return true;
    }
    if (starts_with_directive(body, "\xE5\xB9\xB6\xE5\x8F\x91", had_dot)) { // 并发
        if (opts.enforce_flow_rules && conc_frame) {
            res.error_code = 14;
            res.error_message = "'.并发' 块禁止嵌套（请保持单层扁平并发域）";
            return true;
        }
        const std::string_view tail = body.substr(6u);
        if (opts.allow_empty_control_args && is_empty_paren_tail(tail)) {
            res.ok = true;
            res.statement_tag = TokenByte(Token::CallStatement);
            res.syntax_key = SyntaxKey::kConcurrentBegin;
            return true;
        }
        const StatementLexResult lex = lex_statement_tokens(tail, make_lex_options(opts));
        if (!lex.ok) {
            res.error_code = lex.error_code;
            res.error_message = lex.error_message;
            res.error_column = lex.error_column;
            return true;
        }
        RawLiteralMap raw_map;
        CompilerEngine ec{env, opts, lex.tokens.data(), lex.tokens.size(), 0u, &raw_map};
        std::vector<std::optional<ExprVal>> parsed_args;
        if (!ec.at_end()) {
            if (ec.peek().kind == StatementTokenKind::LParen) {
                if (!ec.parse_arg_list(parsed_args)) {
                    res.error_code = ec.error_code;
                    res.error_message = ec.error_message;
                    res.failing_symbol = ec.failing_symbol;
                    res.error_column = ec.error_column;
                    return true;
                }
                if (!ec.at_end()) {
                    res.error_code = 14;
                    res.error_message = "'.并发' 括号后存在多余内容: " + ec.peek().text;
                    return true;
                }
            } else {
                ExprVal v;
                if (!ec.parse_or(v)) {
                    res.error_code = ec.error_code;
                    res.error_message = ec.error_message;
                    res.failing_symbol = ec.failing_symbol;
                    res.error_column = ec.error_column;
                    return true;
                }
                if (!ec.at_end()) {
                    res.error_code = 14;
                    res.error_message = "'.并发' 后存在多余内容: " + ec.peek().text;
                    return true;
                }
                parsed_args.push_back(std::move(v));
            }
        }
        if (parsed_args.size() > 1u) {
            res.error_code = 39;
            res.error_message = "'.并发' 至多接受 1 个可选超时毫秒参数";
            return true;
        }
        const bool has_to = (!parsed_args.empty() && parsed_args[0].has_value());
        if (opts.enforce_flow_rules && has_to && !can_handle_err) {
            res.error_code = 14;
            res.error_message = "带超时的 '.并发 (...)' 可能产生超时错误，必须位于 '.尝试/.出错' 块内或 '@可错误, 真' 子程序中";
            return true;
        }
        ExecutableOutcome flow_check;
        if (!check_engine_flow_rules(ec, opts, block_stack, can_handle_err, flow_check)) {
            res.error_code = flow_check.error_code;
            res.error_message = std::move(flow_check.error_message);
            return true;
        }
        if (has_stack) {
            ControlFrame cf;
            cf.kind = ControlFrame::Kind::Concurrent;
            cf.open_line = opts.line_no;
            cf.expected_tail_cmd = 757u;
            cf.expected_tail_syntax_key = SyntaxKey::kConcurrentEnd;
            cf.has_timeout = has_to;
            block_stack->push_back(std::move(cf));
        }
        std::string env_err;
        auto rc = env.resolve_syntax_call(SyntaxKey::kConcurrentBegin, env_err);
        if (!rc) {
            res.error_code = 60;
            res.error_message = !env_err.empty() ? std::move(env_err) : "核心库缺少内置命令: 并发";
            return true;
        }
        rc->expected_args = has_to ? 1 : 0;
        if (!ec.emit_call_with_args(TokenByte(Token::CallStatement), *rc, {},
                                    parsed_args, lex.comment, nullptr, out_stream)) {
            res.error_code = ec.error_code;
            res.error_message = ec.error_message;
            return true;
        }
        merge_warnings(res.warnings, ec.warnings);
        flush_env_warnings();
        res.ok = true;
        res.statement_tag = TokenByte(Token::CallStatement);
        res.library_slot = rc->library_slot;
        res.command_id = rc->command_id;
        res.syntax_key = SyntaxKey::kConcurrentBegin;
        return true;
    }

    // 3b. Classic control-flow blocks
    if (starts_with_directive(body, "\xE5\xA6\x82\xE6\x9E\x9C\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 如果结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::If) {
                res.error_code = 14;
                res.error_message = "多余的 '.如果结束'，找不到匹配的 '.如果'";
                return true;
            }
            if (!block_stack->back().seen_else_or_default) {
                out_stream.push_back(TokenByte(Token::ElseSeparator));
            }
            block_stack->pop_back();
            out_stream.push_back(TokenByte(Token::IfBranchEnd));
            out_stream.push_back(TokenByte(Token::IfEnd));
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::IfEnd);
        return true;
    }
    if (starts_with_directive(body, "\xE5\xA6\x82\xE6\x9E\x9C\xE7\x9C\x9F\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 如果真结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::IfTrue) {
                res.error_code = 14;
                res.error_message = "多余的 '.如果真结束'，找不到匹配的 '.如果真'";
                return true;
            }
            block_stack->pop_back();
            out_stream.push_back(TokenByte(Token::IfTrueBranchEnd));
            out_stream.push_back(TokenByte(Token::IfTrueEnd));
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::IfTrueEnd);
        return true;
    }
    if (starts_with_directive(body, "\xE5\xA6\x82\xE6\x9E\x9C\xE7\x9C\x9F", had_dot)) { // 如果真
        if (has_stack) {
            ControlFrame cf;
            cf.kind = ControlFrame::Kind::IfTrue;
            cf.open_line = opts.line_no;
            block_stack->push_back(std::move(cf));
        }
        compile_ctrl_call(TokenByte(Token::IfTrueStatement), SyntaxKey::kIfTrue, 1, body.substr(9u));
        return true;
    }
    if (starts_with_directive(body, "\xE5\xA6\x82\xE6\x9E\x9C", had_dot)) { // 如果
        if (has_stack) {
            ControlFrame cf;
            cf.kind = ControlFrame::Kind::If;
            cf.open_line = opts.line_no;
            block_stack->push_back(std::move(cf));
        }
        compile_ctrl_call(TokenByte(Token::IfStatement), SyntaxKey::kIf, 1, body.substr(6u));
        return true;
    }
    if (starts_with_directive(body, "\xE5\x90\xA6\xE5\x88\x99", had_dot)) { // 否则
        if (has_stack) {
            if (block_stack->empty() ||
                block_stack->back().kind != ControlFrame::Kind::If ||
                block_stack->back().seen_else_or_default) {
                res.error_code = 14;
                res.error_message = "'.否则' 必须位于 '.如果' 块内且只能出现一次";
                return true;
            }
            block_stack->back().seen_else_or_default = true;
            out_stream.push_back(TokenByte(Token::ElseSeparator));
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::ElseSeparator);
        return true;
    }
    if (starts_with_directive(body, "\xE5\x88\xA4\xE6\x96\xAD\xE5\xBC\x80\xE5\xA7\x8B", had_dot)) { // 判断开始
        if (has_stack) {
            ControlFrame cf;
            cf.kind = ControlFrame::Kind::Switch;
            cf.open_line = opts.line_no;
            block_stack->push_back(std::move(cf));
            out_stream.push_back(TokenByte(Token::SwitchBegin));
        }
        compile_ctrl_call(TokenByte(Token::CaseStatement), SyntaxKey::kSwitch, 1, body.substr(12u));
        return true;
    }
    if (starts_with_directive(body, "\xE5\x88\xA4\xE6\x96\xAD\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 判断结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::Switch) {
                res.error_code = 14;
                res.error_message = "多余的 '.判断结束'，找不到匹配的 '.判断开始'";
                return true;
            }
            if (!block_stack->back().seen_else_or_default) {
                out_stream.push_back(TokenByte(Token::CaseBranchEnd));
                out_stream.push_back(TokenByte(Token::DefaultSeparator));
            }
            block_stack->pop_back();
            out_stream.push_back(TokenByte(Token::DefaultBranchEnd));
            out_stream.push_back(TokenByte(Token::SwitchEnd));
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::SwitchEnd);
        return true;
    }
    if (starts_with_directive(body, "\xE5\x88\xA4\xE6\x96\xAD", had_dot)) { // 判断
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::Switch) {
                res.error_code = 14;
                res.error_message = "'.判断' 必须位于 '.判断开始' 块内";
                return true;
            }
            out_stream.push_back(TokenByte(Token::CaseBranchEnd));
        }
        compile_ctrl_call(TokenByte(Token::CaseStatement), SyntaxKey::kSwitch, 1, body.substr(6u));
        return true;
    }
    if (starts_with_directive(body, "\xE9\xBB\x98\xE8\xAE\xA4", had_dot)) { // 默认
        if (has_stack) {
            if (block_stack->empty() ||
                block_stack->back().kind != ControlFrame::Kind::Switch ||
                block_stack->back().seen_else_or_default) {
                res.error_code = 14;
                res.error_message = "'.默认' 必须位于 '.判断开始' 块内且只能出现一次";
                return true;
            }
            block_stack->back().seen_else_or_default = true;
            out_stream.push_back(TokenByte(Token::CaseBranchEnd));
            out_stream.push_back(TokenByte(Token::DefaultSeparator));
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::DefaultSeparator);
        return true;
    }

    // 4 classic loop head/tail pairs
    struct LoopSpec {
        std::string_view head;
        std::string_view tail;
        uint16_t         head_key;
        int32_t          head_args;
        uint16_t         tail_key;
        uint32_t         tail_cmd_default;
        int32_t          tail_args;
    };
    static constexpr LoopSpec kLoops[] = {
        {"\xE8\xAE\xA1\xE6\xAC\xA1\xE5\xBE\xAA\xE7\x8E\xAF\xE9\xA6\x96", // 计次循环首
         "\xE8\xAE\xA1\xE6\xAC\xA1\xE5\xBE\xAA\xE7\x8E\xAF\xE5\xB0\xBE", // 计次循环尾
         SyntaxKey::kCounter, 2, SyntaxKey::kCounterTail, 8u, 0},
        {"\xE5\x88\xA4\xE6\x96\xAD\xE5\xBE\xAA\xE7\x8E\xAF\xE9\xA6\x96", // 判断循环首
         "\xE5\x88\xA4\xE6\x96\xAD\xE5\xBE\xAA\xE7\x8E\xAF\xE5\xB0\xBE", // 判断循环尾
         SyntaxKey::kWhile, 1, SyntaxKey::kWhileTail, 4u, 0},
        {"\xE5\xBE\xAA\xE7\x8E\xAF\xE5\x88\xA4\xE6\x96\xAD\xE9\xA6\x96", // 循环判断首
         "\xE5\xBE\xAA\xE7\x8E\xAF\xE5\x88\xA4\xE6\x96\xAD\xE5\xB0\xBE", // 循环判断尾
         SyntaxKey::kDoWhile, 0, SyntaxKey::kDoWhileTail, 6u, 1},
        {"\xE5\x8F\x98\xE9\x87\x8F\xE5\xBE\xAA\xE7\x8E\xAF\xE9\xA6\x96", // 变量循环首
         "\xE5\x8F\x98\xE9\x87\x8F\xE5\xBE\xAA\xE7\x8E\xAF\xE5\xB0\xBE", // 变量循环尾
         SyntaxKey::kFor, 4, SyntaxKey::kForTail, 10u, 0},
    };
    for (const auto& lp : kLoops) {
        if (starts_with_directive(body, lp.head, had_dot)) {
            if (has_stack) {
                ControlFrame lf;
                lf.kind = ControlFrame::Kind::Loop;
                lf.open_line = opts.line_no;
                lf.expected_tail_cmd = lp.tail_cmd_default;
                lf.expected_tail_syntax_key = lp.tail_key;
                block_stack->push_back(std::move(lf));
            }
            compile_ctrl_call(TokenByte(Token::LoopBegin), lp.head_key, lp.head_args, body.substr(lp.head.size()));
            return true;
        }
        if (starts_with_directive(body, lp.tail, had_dot)) {
            if (has_stack) {
                if (block_stack->empty() ||
                    block_stack->back().kind != ControlFrame::Kind::Loop ||
                    (block_stack->back().expected_tail_syntax_key != 0u
                         ? block_stack->back().expected_tail_syntax_key != lp.tail_key
                         : block_stack->back().expected_tail_cmd != lp.tail_cmd_default)) {
                    res.error_code = 14;
                    res.error_message = "循环尾 '." + std::string(lp.tail) + "' 与当前循环首不匹配";
                    return true;
                }
                block_stack->pop_back();
                out_stream.push_back(TokenByte(Token::LoopBodyEnd));
            }
            compile_ctrl_call(TokenByte(Token::LoopTail), lp.tail_key, lp.tail_args, body.substr(lp.tail.size()));
            return true;
        }
    }

    if (had_dot) {
        res.error_code = 14;
        res.error_message = "无法识别的控制/声明指令: ." + std::string(body);
        return true;
    }

    return false;
}

} // namespace easy_lang::stmt_detail
