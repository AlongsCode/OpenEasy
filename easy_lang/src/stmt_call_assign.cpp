#include "statement_compiler_internal.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace easy_lang::stmt_detail {

namespace {

std::vector<size_t> collect_top_level_assign_ops(const std::vector<StatementToken>& tokens) {
    std::vector<size_t> out;
    int p_depth = 0;
    int b_depth = 0;
    int c_depth = 0;
    for (size_t i = 0u; i < tokens.size(); ++i) {
        switch (tokens[i].kind) {
            case StatementTokenKind::LParen:   ++p_depth; break;
            case StatementTokenKind::RParen:   if (p_depth > 0) --p_depth; break;
            case StatementTokenKind::LBracket: ++b_depth; break;
            case StatementTokenKind::RBracket: if (b_depth > 0) --b_depth; break;
            case StatementTokenKind::LBrace:   ++c_depth; break;
            case StatementTokenKind::RBrace:   if (c_depth > 0) --c_depth; break;
            case StatementTokenKind::AssignOrEq:
                if (p_depth == 0 && b_depth == 0 && c_depth == 0) {
                    out.push_back(i);
                }
                break;
            default:
                break;
        }
    }
    return out;
}

bool compound_assign_syntax_key(StatementTokenKind k, uint16_t& out_sk, const char*& out_label) noexcept {
    switch (k) {
        case StatementTokenKind::PlusAssign:  out_sk = SyntaxKey::kAdd;      out_label = "相加"; return true;
        case StatementTokenKind::MinusAssign: out_sk = SyntaxKey::kSubtract; out_label = "相减"; return true;
        case StatementTokenKind::MulAssign:   out_sk = SyntaxKey::kMultiply; out_label = "相乘"; return true;
        case StatementTokenKind::DivAssign:   out_sk = SyntaxKey::kDivide;   out_label = "相除"; return true;
        case StatementTokenKind::IDivAssign:  out_sk = SyntaxKey::kIDiv;     out_label = "整除"; return true;
        case StatementTokenKind::ModAssign:   out_sk = SyntaxKey::kMod;      out_label = "求余数"; return true;
        default: return false;
    }
}

size_t find_top_level_compound_assign(const std::vector<StatementToken>& tokens) noexcept {
    int p_depth = 0;
    int b_depth = 0;
    int c_depth = 0;
    for (size_t i = 0u; i < tokens.size(); ++i) {
        switch (tokens[i].kind) {
            case StatementTokenKind::LParen:   ++p_depth; break;
            case StatementTokenKind::RParen:   if (p_depth > 0) --p_depth; break;
            case StatementTokenKind::LBracket: ++b_depth; break;
            case StatementTokenKind::RBracket: if (b_depth > 0) --b_depth; break;
            case StatementTokenKind::LBrace:   ++c_depth; break;
            case StatementTokenKind::RBrace:   if (c_depth > 0) --c_depth; break;
            case StatementTokenKind::PlusAssign:
            case StatementTokenKind::MinusAssign:
            case StatementTokenKind::MulAssign:
            case StatementTokenKind::DivAssign:
            case StatementTokenKind::IDivAssign:
            case StatementTokenKind::ModAssign:
                if (p_depth == 0 && b_depth == 0 && c_depth == 0) {
                    return i;
                }
                break;
            default:
                break;
        }
    }
    return std::string::npos;
}

bool is_lvalue_token_slice(const std::vector<StatementToken>& tokens, size_t begin, size_t end) noexcept {
    if (begin >= end || tokens[begin].kind != StatementTokenKind::Ident) return false;
    int b_depth = 0;
    for (size_t i = begin; i < end; ++i) {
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
        if (k != StatementTokenKind::Ident && k != StatementTokenKind::Dot) return false;
    }
    return b_depth == 0 && tokens[end - 1u].kind != StatementTokenKind::Dot;
}

} // namespace

// ----------------------------------------------------------------------------
// Assignment Statement Compilation (Compound, Inc/Dec, Chained, Single)
// ----------------------------------------------------------------------------

std::optional<ExecutableOutcome> try_compile_assignment_statement(
    StatementCompileEnv& env,
    const std::vector<StatementToken>& tokens,
    const RawLiteralMap& raw_lit_map,
    const StatementCompileOptions& opts,
    std::vector<ControlFrame>* block_stack) {
    ExecutableOutcome out;
    const bool can_handle_err = opts.handler_is_fallible || in_try_body(block_stack);
    ControlFrame* conc_frame = innermost_concurrent(block_stack);

    auto make_engine = [&](const std::vector<StatementToken>& slice, size_t base_offset) {
        return CompilerEngine(env, opts, slice.data(), slice.size(), base_offset, &raw_lit_map);
    };

    // ------------------------------------------------------------------------
    // 1a. Compound Assignment (`lhs += rhs`, `-=`, `*=`, `/=`, `\=`, `%=`)
    //     -> desugars natively to `赋值 (lhs, <op>(lhs, rhs))`
    // ------------------------------------------------------------------------
    const std::vector<size_t> assign_ops = collect_top_level_assign_ops(tokens);
    const size_t compound_pos = find_top_level_compound_assign(tokens);
    if (compound_pos != std::string::npos &&
        (assign_ops.empty() || compound_pos < assign_ops.front())) {
        if (compound_pos == 0u || compound_pos + 1u >= tokens.size() - 1u) {
            out.error_code = 20;
            out.error_message = "复合赋值语句缺少左值或右值表达式";
            out.error_column = tokens[compound_pos].offset + 1u;
            return out;
        }
        uint16_t op_sk = 0u;
        const char* op_label = "";
        (void)compound_assign_syntax_key(tokens[compound_pos].kind, op_sk, op_label);

        std::vector<StatementToken> lhs_slice(
            tokens.begin(),
            tokens.begin() + static_cast<std::ptrdiff_t>(compound_pos));
        lhs_slice.push_back(StatementToken{StatementTokenKind::End, {}, tokens[compound_pos].offset, 0u, false});

        if (lhs_slice.empty() || lhs_slice[0].kind != StatementTokenKind::Ident) {
            out.error_code = 20;
            out.error_message = "复合赋值语句左侧必须是变量、属性或数组元素";
            out.error_column = lhs_slice.empty() ? 1u : (lhs_slice[0].offset + 1u);
            return out;
        }
        if (opts.enforce_modern_keywords &&
            (lhs_slice[0].text == "\xE5\xBC\x82\xE6\xAD\xA5" || lhs_slice[0].text == "\xE7\xAD\x89\xE5\xBE\x85")) {
            out.error_code = 20;
            out.error_message = "复合赋值语句左侧不能使用控制关键字 '" + lhs_slice[0].text + "'";
            out.error_column = lhs_slice[0].offset + 1u;
            return out;
        }

        std::string lhs_scalar_name;
        if (lhs_slice.size() == 2u && lhs_slice[0].kind == StatementTokenKind::Ident) {
            if (opts.enforce_flow_rules && is_readonly_catch_var(block_stack, lhs_slice[0].text)) {
                out.error_code = 20;
                out.error_message = "'.出错' 绑定的错误变量“" + lhs_slice[0].text + "”为只读，禁止修改";
                out.error_column = lhs_slice[0].offset + 1u;
                return out;
            }
            lhs_scalar_name = lhs_slice[0].text;
        }

        CompilerEngine ec_lhs = make_engine(lhs_slice, 0u);
        ec_lhs.assignment_lhs = true;
        ExprVal lhs_val;
        if (!ec_lhs.parse_or(lhs_val)) {
            copy_engine_error(ec_lhs, out);
            return out;
        }
        if (!ec_lhs.at_end()) {
            out.error_code = 20;
            out.error_message = "复合赋值表达式包含多余符号: " + ec_lhs.peek().text;
            out.error_column = ec_lhs.peek().offset + 1u;
            return out;
        }
        if (!is_var_chain(lhs_val.bytes)) {
            out.error_code = 20;
            out.error_message = "复合赋值语句左侧必须是变量、属性或数组元素";
            out.error_column = lhs_slice.front().offset + 1u;
            return out;
        }
        if (!check_engine_flow_rules(ec_lhs, opts, block_stack, can_handle_err, out)) return out;

        std::vector<StatementToken> rhs_slice(
            tokens.begin() + static_cast<std::ptrdiff_t>(compound_pos + 1u),
            tokens.end());
        CompilerEngine ec_rhs = make_engine(rhs_slice, compound_pos + 1u);
        ExprVal rhs_val;
        if (!ec_rhs.parse_or(rhs_val)) {
            copy_engine_error(ec_rhs, out);
            return out;
        }
        if (!ec_rhs.at_end()) {
            out.error_code = 14;
            out.error_message = "复合赋值表达式包含多余符号: " + ec_rhs.peek().text;
            out.error_column = ec_rhs.peek().offset + 1u;
            return out;
        }
        if (!check_engine_flow_rules(ec_rhs, opts, block_stack, can_handle_err, out)) return out;

        if (opts.enforce_flow_rules && conc_frame && !lhs_scalar_name.empty()) {
            if (!conc_frame->concurrent_written_vars.insert(lhs_scalar_name).second) {
                out.error_code = 14;
                out.error_message = "'.并发' 块内禁止多条语句并发写入同一标量变量“" + lhs_scalar_name + "”";
                return out;
            }
        }

        std::string env_err;
        auto op_rc = env.resolve_syntax_call(op_sk, env_err);
        if (!op_rc) {
            out.error_code = 60;
            out.error_message = !env_err.empty() ? std::move(env_err) : (std::string("核心库缺少内置命令: ") + op_label);
            out.failing_symbol = op_label;
            return out;
        }
        auto assign_rc = env.resolve_syntax_call(SyntaxKey::kAssign, env_err);
        if (!assign_rc) {
            out.error_code = 60;
            out.error_message = !env_err.empty() ? std::move(env_err) : "核心库缺少内置命令: 赋值";
            out.failing_symbol = "赋值";
            return out;
        }

        std::vector<uint8_t> op_bytes;
        push_call_header_raw(op_bytes, TokenByte(Token::CallExpression),
                             op_rc->command_id, op_rc->library_slot, op_rc->call_flags, {}, {});
        op_bytes.push_back(TokenByte(Token::NoCallTarget));
        push_vec(op_bytes, lhs_val.bytes);
        push_vec(op_bytes, rhs_val.bytes);
        op_bytes.push_back(TokenByte(Token::ArgumentsEnd));

        push_call_header_raw(out.call_bytes, TokenByte(Token::CallExpression),
                             assign_rc->command_id, assign_rc->library_slot, assign_rc->call_flags, {}, {});
        out.call_bytes.push_back(TokenByte(Token::NoCallTarget));
        push_vec(out.call_bytes, lhs_val.bytes);
        push_vec(out.call_bytes, op_bytes);
        out.call_bytes.push_back(TokenByte(Token::ArgumentsEnd));
        merge_warnings(out.warnings, ec_lhs.warnings);
        merge_warnings(out.warnings, ec_rhs.warnings);
        check_integer_literal_overflow_warning(lhs_val.type, lhs_val.is_array, rhs_val.bytes, out.warnings);
        out.ok = true;
        out.command_id = assign_rc->command_id;
        out.library_slot = assign_rc->library_slot;
        out.syntax_key = assign_rc->syntax_key != 0u ? assign_rc->syntax_key : SyntaxKey::kAssign;
        out.call_flags = assign_rc->call_flags;
        return out;
    }

    // ------------------------------------------------------------------------
    // 1b. Increment / Decrement Statement (`lhs++`, `lhs--`, `++lhs`, `--lhs`)
    //     -> desugars natively to `赋值 (lhs, 相加/相减(lhs, 1))`
    // ------------------------------------------------------------------------
    if (assign_ops.empty() && tokens.size() >= 3u) {
        const size_t last_real = tokens.size() - 2u;
        const bool is_postfix = (tokens[last_real].kind == StatementTokenKind::PlusPlus ||
                                 tokens[last_real].kind == StatementTokenKind::MinusMinus);
        const bool is_prefix = (!is_postfix &&
                                (tokens[0].kind == StatementTokenKind::PlusPlus ||
                                 tokens[0].kind == StatementTokenKind::MinusMinus));
        if (is_postfix || is_prefix) {
            const bool is_inc = is_postfix
                ? (tokens[last_real].kind == StatementTokenKind::PlusPlus)
                : (tokens[0].kind == StatementTokenKind::PlusPlus);
            const size_t slice_begin = is_postfix ? 0u : 1u;
            const size_t slice_end = is_postfix ? last_real : (last_real + 1u);
            if (slice_begin < slice_end && is_lvalue_token_slice(tokens, slice_begin, slice_end)) {
                std::vector<StatementToken> lhs_slice(
                    tokens.begin() + static_cast<std::ptrdiff_t>(slice_begin),
                    tokens.begin() + static_cast<std::ptrdiff_t>(slice_end));
                lhs_slice.push_back(StatementToken{
                    StatementTokenKind::End, {}, tokens[slice_end - 1u].offset + tokens[slice_end - 1u].length, 0u, false});

                std::string lhs_scalar_name;
                if (lhs_slice.size() == 2u && lhs_slice[0].kind == StatementTokenKind::Ident) {
                    if (opts.enforce_modern_keywords &&
                        (lhs_slice[0].text == "\xE5\xBC\x82\xE6\xAD\xA5" || lhs_slice[0].text == "\xE7\xAD\x89\xE5\xBE\x85")) {
                        out.error_code = 20;
                        out.error_message = "自增/自减语句不能作用于控制关键字 '" + lhs_slice[0].text + "'";
                        out.error_column = lhs_slice[0].offset + 1u;
                        return out;
                    }
                    if (opts.enforce_flow_rules && is_readonly_catch_var(block_stack, lhs_slice[0].text)) {
                        out.error_code = 20;
                        out.error_message = "'.出错' 绑定的错误变量“" + lhs_slice[0].text + "”为只读，禁止修改";
                        out.error_column = lhs_slice[0].offset + 1u;
                        return out;
                    }
                    lhs_scalar_name = lhs_slice[0].text;
                }

                CompilerEngine ec_lhs = make_engine(lhs_slice, slice_begin);
                ec_lhs.assignment_lhs = true;
                ExprVal lhs_val;
                if (!ec_lhs.parse_or(lhs_val)) {
                    copy_engine_error(ec_lhs, out);
                    return out;
                }
                if (!ec_lhs.at_end() || !is_var_chain(lhs_val.bytes)) {
                    out.error_code = 20;
                    out.error_message = "自增/自减运算对象必须是变量、属性或数组元素";
                    out.error_column = lhs_slice.front().offset + 1u;
                    return out;
                }
                if (!check_engine_flow_rules(ec_lhs, opts, block_stack, can_handle_err, out)) return out;
                if (opts.enforce_flow_rules && conc_frame && !lhs_scalar_name.empty()) {
                    if (!conc_frame->concurrent_written_vars.insert(lhs_scalar_name).second) {
                        out.error_code = 14;
                        out.error_message = "'.并发' 块内禁止多条语句并发写入同一标量变量“" + lhs_scalar_name + "”";
                        return out;
                    }
                }

                const uint16_t op_sk = is_inc ? SyntaxKey::kAdd : SyntaxKey::kSubtract;
                const char* op_label = is_inc ? "相加" : "相减";
                std::string env_err;
                auto op_rc = env.resolve_syntax_call(op_sk, env_err);
                if (!op_rc) {
                    out.error_code = 60;
                    out.error_message = !env_err.empty() ? std::move(env_err) : (std::string("核心库缺少内置命令: ") + op_label);
                    out.failing_symbol = op_label;
                    return out;
                }
                auto assign_rc = env.resolve_syntax_call(SyntaxKey::kAssign, env_err);
                if (!assign_rc) {
                    out.error_code = 60;
                    out.error_message = !env_err.empty() ? std::move(env_err) : "核心库缺少内置命令: 赋值";
                    out.failing_symbol = "赋值";
                    return out;
                }

                std::vector<uint8_t> op_bytes;
                push_call_header_raw(op_bytes, TokenByte(Token::CallExpression),
                                     op_rc->command_id, op_rc->library_slot, op_rc->call_flags, {}, {});
                op_bytes.push_back(TokenByte(Token::NoCallTarget));
                push_vec(op_bytes, lhs_val.bytes);
                op_bytes.push_back(TokenByte(Token::NumberLiteral));
                push_f64(op_bytes, 1.0);
                op_bytes.push_back(TokenByte(Token::ArgumentsEnd));

                push_call_header_raw(out.call_bytes, TokenByte(Token::CallExpression),
                                     assign_rc->command_id, assign_rc->library_slot, assign_rc->call_flags, {}, {});
                out.call_bytes.push_back(TokenByte(Token::NoCallTarget));
                push_vec(out.call_bytes, lhs_val.bytes);
                push_vec(out.call_bytes, op_bytes);
                out.call_bytes.push_back(TokenByte(Token::ArgumentsEnd));
                merge_warnings(out.warnings, ec_lhs.warnings);
                out.ok = true;
                out.command_id = assign_rc->command_id;
                out.library_slot = assign_rc->library_slot;
                out.syntax_key = assign_rc->syntax_key != 0u ? assign_rc->syntax_key : SyntaxKey::kAssign;
                out.call_flags = assign_rc->call_flags;
                return out;
            }
        }
    }

    // ------------------------------------------------------------------------
    // 1. Assignment (`lhs ＝ rhs`) & Chained Assignment (`a ＝ b ＝ ... ＝ rhs`)
    // ------------------------------------------------------------------------
    if (assign_ops.empty()) {
        return std::nullopt;
    }

    const size_t first_assign = assign_ops.front();
    if (first_assign == 0u || first_assign + 1u >= tokens.size() - 1u) {
        out.error_code = 20;
        out.error_message = "赋值语句缺少左值或右值表达式";
        out.error_column = tokens[first_assign].offset + 1u;
        return out;
    }

    // Try chained assignment `a ＝ b ＝ ... ＝ rhs` -> `连续赋值 (rhs, a, b, ...)`
    if (opts.allow_chained_assignment && assign_ops.size() >= 2u &&
        is_lvalue_token_slice(tokens, 0u, first_assign)) {
        struct TargetSlice {
            size_t begin = 0u;
            size_t end = 0u;
            uint32_t type = 0u;
            bool is_array = false;
        };
        std::vector<TargetSlice> probe_targets;
        probe_targets.reserve(assign_ops.size());
        uint32_t first_target_type = 0u;
        size_t cur_start = 0u;
        size_t rhs_start = 0u;

        for (size_t k = 0u; k < assign_ops.size(); ++k) {
            if (!is_lvalue_token_slice(tokens, cur_start, assign_ops[k])) break;
            std::vector<StatementToken> slice(
                tokens.begin() + static_cast<std::ptrdiff_t>(cur_start),
                tokens.begin() + static_cast<std::ptrdiff_t>(assign_ops[k]));
            slice.push_back(StatementToken{StatementTokenKind::End, {}, tokens[assign_ops[k]].offset, 0u, false});
            CompilerEngine probe = make_engine(slice, cur_start);
            probe.speculative = true;
            probe.assignment_lhs = false; // Read probe only; LHS ReadOnly validated on commit
            ExprVal tv;
            if (!probe.parse_postfix(tv) || !probe.at_end() || !is_var_chain(tv.bytes)) {
                break;
            }
            if (k == 0u) {
                first_target_type = tv.type;
            } else if (first_target_type == edk::abi::sdt_bool && tv.type != edk::abi::sdt_bool) {
                // e.g. `a.加粗 ＝ b.加粗 ＝ 文本数组[3] ＝ "真"`:
                // first non-bool lvalue starts the RHS comparison expression.
                break;
            }
            probe_targets.push_back(TargetSlice{cur_start, assign_ops[k], tv.type, tv.is_array});
            rhs_start = assign_ops[k] + 1u;
            cur_start = rhs_start;
        }

        // Preserve `boolVar ＝ a ＝ b` as single assignment of equality when only 2 '=' ops exist
        // and the leftmost target is 逻辑型 (0x80000002).
        const bool is_bool_compare =
            (assign_ops.size() == 2u && first_target_type == edk::abi::sdt_bool);

        if (probe_targets.size() >= 2u && rhs_start < tokens.size() - 1u && !is_bool_compare) {
            std::vector<ExprVal> committed_targets;
            committed_targets.reserve(probe_targets.size());
            std::vector<std::string> scalar_targets;

            for (const auto& ts : probe_targets) {
                std::vector<StatementToken> slice(
                    tokens.begin() + static_cast<std::ptrdiff_t>(ts.begin),
                    tokens.begin() + static_cast<std::ptrdiff_t>(ts.end));
                slice.push_back(StatementToken{StatementTokenKind::End, {}, tokens[ts.end].offset, 0u, false});

                if (slice.size() == 2u && slice[0].kind == StatementTokenKind::Ident) {
                    if (opts.enforce_modern_keywords &&
                        (slice[0].text == "\xE5\xBC\x82\xE6\xAD\xA5" || slice[0].text == "\xE7\xAD\x89\xE5\xBE\x85")) {
                        out.error_code = 20;
                        out.error_message = "赋值语句左侧不能使用控制关键字 '" + slice[0].text + "'";
                        return out;
                    }
                    if (opts.enforce_flow_rules && is_readonly_catch_var(block_stack, slice[0].text)) {
                        out.error_code = 20;
                        out.error_message = "'.出错' 绑定的错误变量“" + slice[0].text + "”为只读，禁止修改";
                        return out;
                    }
                    scalar_targets.push_back(slice[0].text);
                }

                CompilerEngine ec_t = make_engine(slice, ts.begin);
                ec_t.assignment_lhs = true;
                ExprVal tv;
                if (!ec_t.parse_or(tv) || !ec_t.at_end()) {
                    copy_engine_error(ec_t, out);
                    return out;
                }
                if (!is_var_chain(tv.bytes)) {
                    out.error_code = 20;
                    out.error_message = "赋值语句左侧必须是变量、属性或数组元素";
                    return out;
                }
                if (!check_engine_flow_rules(ec_t, opts, block_stack, can_handle_err, out)) return out;
                merge_warnings(out.warnings, ec_t.warnings);
                committed_targets.push_back(std::move(tv));
            }

            std::vector<StatementToken> rhs_slice(
                tokens.begin() + static_cast<std::ptrdiff_t>(rhs_start),
                tokens.end());
            CompilerEngine ec_rhs = make_engine(rhs_slice, rhs_start);
            if (!committed_targets.empty() &&
                committed_targets.front().type == edk::abi::kJsonDataType &&
                !committed_targets.front().is_array) {
                ec_rhs.prefer_json_brace = true;
            }
            ExprVal rhs_val;
            if (!ec_rhs.parse_or(rhs_val)) {
                copy_engine_error(ec_rhs, out);
                return out;
            }
            if (!ec_rhs.at_end()) {
                out.error_code = 14;
                out.error_message = "赋值表达式包含多余符号: " + ec_rhs.peek().text;
                out.error_column = ec_rhs.peek().offset + 1u;
                return out;
            }
            if (!check_engine_flow_rules(ec_rhs, opts, block_stack, can_handle_err, out)) return out;
            merge_warnings(out.warnings, ec_rhs.warnings);
            for (const auto& tv : committed_targets) {
                check_integer_literal_overflow_warning(tv.type, tv.is_array, rhs_val.bytes, out.warnings);
            }

            if (opts.enforce_flow_rules && conc_frame) {
                for (const auto& sname : scalar_targets) {
                    if (!conc_frame->concurrent_written_vars.insert(sname).second) {
                        out.error_code = 14;
                        out.error_message = "'.并发' 块内禁止多条语句并发写入同一标量变量“" + sname + "”";
                        return out;
                    }
                }
            }

            std::string env_err;
            auto chain_rc = env.resolve_syntax_call(SyntaxKey::kAssignChain, env_err);
            if (!chain_rc) {
                out.error_code = 60;
                out.error_message = !env_err.empty() ? std::move(env_err) : "核心库缺少内置命令: 连续赋值";
                out.failing_symbol = "连续赋值";
                return out;
            }
            push_call_header_raw(out.call_bytes, TokenByte(Token::CallExpression),
                                 chain_rc->command_id, chain_rc->library_slot, chain_rc->call_flags, {}, {});
            out.call_bytes.push_back(TokenByte(Token::NoCallTarget));
            push_vec(out.call_bytes, rhs_val.bytes);
            for (const auto& tv : committed_targets) {
                push_vec(out.call_bytes, tv.bytes);
            }
            out.call_bytes.push_back(TokenByte(Token::ArgumentsEnd));
            out.ok = true;
            out.command_id = chain_rc->command_id;
            out.library_slot = chain_rc->library_slot;
            out.syntax_key = chain_rc->syntax_key != 0u ? chain_rc->syntax_key : SyntaxKey::kAssignChain;
            out.call_flags = chain_rc->call_flags;
            return out;
        }
    }

    // Single assignment: `lhs ＝ rhs` -> `赋值 (lhs, rhs)`
    std::vector<StatementToken> lhs_slice(
        tokens.begin(),
        tokens.begin() + static_cast<std::ptrdiff_t>(first_assign));
    lhs_slice.push_back(StatementToken{StatementTokenKind::End, {}, tokens[first_assign].offset, 0u, false});

    if (lhs_slice.empty() || lhs_slice[0].kind != StatementTokenKind::Ident) {
        out.error_code = 20;
        out.error_message = "赋值语句左侧必须是变量、属性或数组元素";
        out.error_column = lhs_slice.empty() ? 1u : (lhs_slice[0].offset + 1u);
        return out;
    }
    if (opts.enforce_modern_keywords &&
        (lhs_slice[0].text == "\xE5\xBC\x82\xE6\xAD\xA5" || lhs_slice[0].text == "\xE7\xAD\x89\xE5\xBE\x85")) {
        out.error_code = 20;
        out.error_message = "赋值语句左侧不能使用控制关键字 '" + lhs_slice[0].text + "'";
        out.error_column = lhs_slice[0].offset + 1u;
        return out;
    }

    std::string lhs_scalar_name;
    if (lhs_slice.size() == 2u && lhs_slice[0].kind == StatementTokenKind::Ident) {
        if (opts.enforce_flow_rules && is_readonly_catch_var(block_stack, lhs_slice[0].text)) {
            out.error_code = 20;
            out.error_message = "'.出错' 绑定的错误变量“" + lhs_slice[0].text + "”为只读，禁止修改";
            out.error_column = lhs_slice[0].offset + 1u;
            return out;
        }
        lhs_scalar_name = lhs_slice[0].text;
    }

    CompilerEngine ec_lhs = make_engine(lhs_slice, 0u);
    ec_lhs.assignment_lhs = true;
    ExprVal lhs_val;
    if (!ec_lhs.parse_or(lhs_val)) {
        copy_engine_error(ec_lhs, out);
        return out;
    }
    if (!ec_lhs.at_end()) {
        out.error_code = 20;
        out.error_message = "赋值表达式包含多余符号: " + ec_lhs.peek().text;
        out.error_column = ec_lhs.peek().offset + 1u;
        return out;
    }
    if (!is_var_chain(lhs_val.bytes)) {
        out.error_code = 20;
        out.error_message = "赋值语句左侧必须是变量、属性或数组元素";
        out.error_column = lhs_slice.front().offset + 1u;
        return out;
    }
    if (!check_engine_flow_rules(ec_lhs, opts, block_stack, can_handle_err, out)) return out;

    std::vector<StatementToken> rhs_slice(
        tokens.begin() + static_cast<std::ptrdiff_t>(first_assign + 1u),
        tokens.end());
    CompilerEngine ec_rhs = make_engine(rhs_slice, first_assign + 1u);
    if (lhs_val.type == edk::abi::kJsonDataType && !lhs_val.is_array) {
        ec_rhs.prefer_json_brace = true;
    }
    ExprVal rhs_val;
    if (!ec_rhs.parse_or(rhs_val)) {
        copy_engine_error(ec_rhs, out);
        return out;
    }
    if (!ec_rhs.at_end()) {
        out.error_code = 14;
        out.error_message = "赋值表达式包含多余符号: " + ec_rhs.peek().text;
        out.error_column = ec_rhs.peek().offset + 1u;
        return out;
    }
    if (!check_engine_flow_rules(ec_rhs, opts, block_stack, can_handle_err, out)) return out;

    if (opts.enforce_flow_rules && conc_frame && !lhs_scalar_name.empty()) {
        if (!conc_frame->concurrent_written_vars.insert(lhs_scalar_name).second) {
            out.error_code = 14;
            out.error_message = "'.并发' 块内禁止多条语句并发写入同一标量变量“" + lhs_scalar_name + "”";
            return out;
        }
    }

    std::string env_err;
    auto assign_rc = env.resolve_syntax_call(SyntaxKey::kAssign, env_err);
    if (!assign_rc) {
        out.error_code = 60;
        out.error_message = !env_err.empty() ? std::move(env_err) : "核心库缺少内置命令: 赋值";
        out.failing_symbol = "赋值";
        return out;
    }
    push_call_header_raw(out.call_bytes, TokenByte(Token::CallExpression),
                         assign_rc->command_id, assign_rc->library_slot, assign_rc->call_flags, {}, {});
    out.call_bytes.push_back(TokenByte(Token::NoCallTarget));
    push_vec(out.call_bytes, lhs_val.bytes);
    push_vec(out.call_bytes, rhs_val.bytes);
    out.call_bytes.push_back(TokenByte(Token::ArgumentsEnd));
    merge_warnings(out.warnings, ec_lhs.warnings);
    merge_warnings(out.warnings, ec_rhs.warnings);
    check_integer_literal_overflow_warning(lhs_val.type, lhs_val.is_array, rhs_val.bytes, out.warnings);
    out.ok = true;
    out.command_id = assign_rc->command_id;
    out.library_slot = assign_rc->library_slot;
    out.syntax_key = assign_rc->syntax_key != 0u ? assign_rc->syntax_key : SyntaxKey::kAssign;
    out.call_flags = assign_rc->call_flags;
    return out;
}

} // namespace easy_lang::stmt_detail
