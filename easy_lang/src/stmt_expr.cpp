#include "statement_compiler_internal.hpp"

#include "edk/ids.hpp"

#include <cmath>
#include <cstring>

namespace easy_lang::stmt_detail {

// ----------------------------------------------------------------------------
// JSON Literal Value Parsing & Validation
// ----------------------------------------------------------------------------

bool CompilerEngine::validate_json_literal_value(const ExprVal& v, const std::string& slot_label) {
    if (!opts.validate_json_value_types) return true;
    if (!is_allowed_json_value_type(v.type)) {
        std::string msg = "JSON 字面量" + slot_label + "的值类型为" +
                          env.describe_type(v.type, v.is_array) +
                          "，仅支持基础数据类型和 JSON";
        if (edk::ids::KindByte(v.type) == 0x41u && !v.is_array) {
            msg += "（如需转换结构体请使用 JSON.从结构）";
        }
        return fail(14, std::move(msg));
    }
    return true;
}

bool CompilerEngine::parse_json_value_item(std::optional<ExprVal>& out_item, const std::string& slot_label) {
    const bool saved_pref = prefer_json_brace;
    prefer_json_brace = true;
    if (peek().kind == StatementTokenKind::Ident &&
        (peek().text == "\xE7\xA9\xBA" || peek().text == "null" || peek().text == "NULL") &&
        peek(1u).kind != StatementTokenKind::LParen &&
        peek(1u).kind != StatementTokenKind::Dot &&
        peek(1u).kind != StatementTokenKind::LBracket) {
        std::string probe_err;
        if (!env.find_reference(peek().text, false, true, probe_err)) {
            ++pos;
            out_item = std::nullopt;
            prefer_json_brace = saved_pref;
            return true;
        }
    }
    ExprVal v;
    const bool ok = parse_or(v);
    prefer_json_brace = saved_pref;
    if (!ok) return false;
    if (!validate_json_literal_value(v, slot_label)) return false;
    out_item = std::move(v);
    return true;
}

// ----------------------------------------------------------------------------
// Recursive-Descent Operator Precedence Hierarchy
// ----------------------------------------------------------------------------

// Precedence level 9 (loosest expression): || / 或
bool CompilerEngine::parse_or(ExprVal& out) {
    if (!parse_and(out)) return false;
    while (peek().kind == StatementTokenKind::Or) {
        ++pos;
        if (at_end()) return fail(24, "逻辑运算符 '或' 缺少右操作数");
        ExprVal rhs;
        if (!parse_and(rhs)) return false;
        ExprVal combined;
        if (!emit_binary_op(SyntaxKey::kOr, "或者", out, rhs, combined)) return false;
        out = std::move(combined);
    }
    return true;
}

// Precedence level 8: && / 且
bool CompilerEngine::parse_and(ExprVal& out) {
    if (!parse_compare(out)) return false;
    while (peek().kind == StatementTokenKind::And) {
        ++pos;
        if (at_end()) return fail(24, "逻辑运算符 '且' 缺少右操作数");
        ExprVal rhs;
        if (!parse_compare(rhs)) return false;
        ExprVal combined;
        if (!emit_binary_op(SyntaxKey::kAnd, "并且", out, rhs, combined)) return false;
        out = std::move(combined);
    }
    return true;
}

// Precedence level 7: = / == / <> / < / > / <= / >= / ?=
bool CompilerEngine::parse_compare(ExprVal& out) {
    if (!parse_add(out)) return false;
    for (;;) {
        uint16_t sk = 0u;
        const char* label = "";
        switch (peek().kind) {
            case StatementTokenKind::AssignOrEq:
            case StatementTokenKind::EqualEqual: sk = SyntaxKey::kEqual;        label = "等于"; break;
            case StatementTokenKind::Neq:        sk = SyntaxKey::kNotEqual;     label = "不等于"; break;
            case StatementTokenKind::Lt:         sk = SyntaxKey::kLess;         label = "小于"; break;
            case StatementTokenKind::Gt:         sk = SyntaxKey::kGreater;      label = "大于"; break;
            case StatementTokenKind::Le:         sk = SyntaxKey::kLessEqual;    label = "小于或等于"; break;
            case StatementTokenKind::Ge:         sk = SyntaxKey::kGreaterEqual; label = "大于或等于"; break;
            case StatementTokenKind::Like:       sk = SyntaxKey::kLike;         label = "近似等于"; break;
            default: return true;
        }
        ++pos;
        if (at_end()) return fail(24, std::string("比较运算符缺少右操作数: ") + label);
        ExprVal rhs;
        if (!parse_add(rhs)) return false;
        ExprVal combined;
        if (!emit_binary_op(sk, label, out, rhs, combined)) return false;
        out = std::move(combined);
    }
}

// Precedence level 6: + / -
bool CompilerEngine::parse_add(ExprVal& out) {
    if (!parse_mod(out)) return false;
    while (peek().kind == StatementTokenKind::Plus || peek().kind == StatementTokenKind::Minus ||
           (opts.legacy_compat &&
            (peek().kind == StatementTokenKind::PlusPlus || peek().kind == StatementTokenKind::MinusMinus))) {
        const bool is_plus = (peek().kind != StatementTokenKind::Minus);
        ++pos;
        if (at_end()) return fail(24, is_plus ? "运算符 '+' 缺少右操作数" : "运算符 '-' 缺少右操作数");
        ExprVal rhs;
        if (!parse_mod(rhs)) return false;
        ExprVal combined;
        if (!emit_binary_op(is_plus ? SyntaxKey::kAdd : SyntaxKey::kSubtract,
                            is_plus ? "相加" : "相减", out, rhs, combined)) {
            return false;
        }
        out = std::move(combined);
    }
    return true;
}

// Precedence level 5: % / MOD (classic E-language Group 3, strictly below \)
bool CompilerEngine::parse_mod(ExprVal& out) {
    if (!parse_idiv(out)) return false;
    while (peek().kind == StatementTokenKind::Mod) {
        ++pos;
        if (at_end()) return fail(24, "求余运算符 '%' 缺少右操作数");
        ExprVal rhs;
        if (!parse_idiv(rhs)) return false;
        ExprVal combined;
        if (!emit_binary_op(SyntaxKey::kMod, "求余数", out, rhs, combined)) return false;
        out = std::move(combined);
    }
    return true;
}

// Precedence level 4: \ (classic E-language Group 2, strictly below * /)
bool CompilerEngine::parse_idiv(ExprVal& out) {
    if (!parse_mul(out)) return false;
    while (peek().kind == StatementTokenKind::IDiv) {
        ++pos;
        if (at_end()) return fail(24, "整除运算符 '\\' 缺少右操作数");
        ExprVal rhs;
        if (!parse_mul(rhs)) return false;
        ExprVal combined;
        if (!emit_binary_op(SyntaxKey::kIDiv, "整除", out, rhs, combined)) return false;
        out = std::move(combined);
    }
    return true;
}

// Precedence level 3: * / (classic E-language Group 1)
bool CompilerEngine::parse_mul(ExprVal& out) {
    if (!parse_unary(out)) return false;
    while (peek().kind == StatementTokenKind::Mul || peek().kind == StatementTokenKind::Div) {
        const bool is_mul = (peek().kind == StatementTokenKind::Mul);
        ++pos;
        if (at_end()) return fail(24, is_mul ? "乘法运算符 '*' 缺少右操作数" : "除法运算符 '/' 缺少右操作数");
        ExprVal rhs;
        if (!parse_unary(rhs)) return false;
        ExprVal combined;
        if (!emit_binary_op(is_mul ? SyntaxKey::kMultiply : SyntaxKey::kDivide,
                            is_mul ? "相乘" : "相除", out, rhs, combined)) {
            return false;
        }
        out = std::move(combined);
    }
    return true;
}

// Precedence level 2: Unary +, -, (optional prefix ! / 非 / NOT / 取反)
bool CompilerEngine::parse_unary(ExprVal& out) {
    if (peek().kind == StatementTokenKind::Plus ||
        (opts.legacy_compat &&
         (peek().kind == StatementTokenKind::PlusPlus || peek().kind == StatementTokenKind::MinusMinus))) {
        ++pos;
        return parse_unary(out);
    }

    if (peek().kind == StatementTokenKind::Minus) {
        const size_t minus_col = peek().offset + 1u;
        ++pos;
        const StatementTokenKind next_k = peek().kind;
        if (next_k == StatementTokenKind::End ||
            next_k == StatementTokenKind::RParen ||
            next_k == StatementTokenKind::RBracket ||
            next_k == StatementTokenKind::RBrace ||
            next_k == StatementTokenKind::Comma ||
            next_k == StatementTokenKind::Text ||
            next_k == StatementTokenKind::DateTime ||
            next_k == StatementTokenKind::LBrace ||
            next_k == StatementTokenKind::LBracket ||
            next_k == StatementTokenKind::SubAddr ||
            next_k == StatementTokenKind::BoolTrue ||
            next_k == StatementTokenKind::BoolFalse) {
            return fail(6, "负号 '-' 位置非法", {}, minus_col);
        }

        // Keep sign separate for wide integers in [2^53, 2^63] (including INT64_MIN).
        uint64_t magnitude = 0u;
        if (next_k == StatementTokenKind::Number &&
            !(parse_wide_uint64(peek().text, magnitude) && magnitude <= (uint64_t{1} << 63))) {
            const std::string neg = "-" + peek().text;
            const size_t num_col = peek().offset + 1u;
            ++pos;
            out.bytes.clear();
            const uint32_t num_type = encode_number_literal(neg, out.bytes);
            if (num_type == 0u) {
                return fail(14, "无效的数值字面量: " + neg, neg, num_col);
            }
            out.type = num_type;
            out.is_array = false;
            out.array_dims = 0u;
            out.owner_only = false;
            out.call_syntax_key = 0u;
            return true;
        }

        ExprVal inner;
        if (!parse_unary(inner)) return false;
        auto neg_rc = lookup_syntax_op(SyntaxKey::kNegate, "负");
        if (!neg_rc) return false;
        out.bytes.clear();
        push_call_header_raw(out.bytes, TokenByte(Token::CallExpression),
                             neg_rc->command_id, neg_rc->library_slot, neg_rc->call_flags, {}, {});
        out.bytes.push_back(TokenByte(Token::NoCallTarget));
        push_vec(out.bytes, inner.bytes);
        out.bytes.push_back(TokenByte(Token::ArgumentsEnd));
        out.type = (magnitude == (uint64_t{1} << 63))
            ? edk::abi::sdt_int64
            : (inner.type != 0u ? inner.type : edk::abi::sdt_int);
        out.is_array = false;
        out.array_dims = 0u;
        out.owner_only = false;
        out.call_syntax_key = neg_rc->syntax_key != 0u ? neg_rc->syntax_key : SyntaxKey::kNegate;
        return true;
    }

    if (opts.allow_prefix_not) {
        bool is_not = (peek().kind == StatementTokenKind::Not);
        if (!is_not && peek().kind == StatementTokenKind::Ident &&
            peek(1u).kind != StatementTokenKind::LParen &&
            (ascii_iequals(peek().text, "not") || peek().text == "\xE5\x8F\x96\xE5\x8F\x8D")) {
            std::string probe_err;
            if (!env.find_reference(peek().text, false, true, probe_err)) {
                is_not = true;
            }
        }
        if (is_not) {
            ++pos;
            ExprVal inner;
            if (!parse_unary(inner)) return false;
            auto not_rc = lookup_syntax_op(SyntaxKey::kNot, "取反");
            if (!not_rc) return false;
            out.bytes.clear();
            push_call_header_raw(out.bytes, TokenByte(Token::CallExpression),
                                 not_rc->command_id, not_rc->library_slot, not_rc->call_flags, {}, {});
            out.bytes.push_back(TokenByte(Token::NoCallTarget));
            push_vec(out.bytes, inner.bytes);
            out.bytes.push_back(TokenByte(Token::ArgumentsEnd));
            out.type = edk::abi::sdt_bool;
            out.is_array = false;
            out.array_dims = 0u;
            out.owner_only = false;
            out.call_syntax_key = not_rc->syntax_key != 0u ? not_rc->syntax_key : SyntaxKey::kNot;
            return true;
        }
    }

    return parse_postfix(out);
}

// ----------------------------------------------------------------------------
// Postfix Member / Method / Subscript Access
// ----------------------------------------------------------------------------

// Precedence level 1: Postfix `[...]`, `.member`, `.method(...)`
bool CompilerEngine::parse_postfix(ExprVal& out) {
    if (!parse_primary(out)) return false;

    for (;;) {
        if (peek().kind == StatementTokenKind::LBracket) {
            const size_t bracket_col = peek().offset + 1u;
            if (out.owner_only || !wrap_call_as_chain_if_needed(out)) {
                return fail(15, "下标运算符 '[' 前必须是变量、成员或调用表达式", {}, bracket_col);
            }
            ++pos; // '['
            const bool saved_lhs = assignment_lhs;
            assignment_lhs = false;
            ExprVal idx_expr;
            const bool idx_ok = parse_or(idx_expr);
            assignment_lhs = saved_lhs;
            if (!idx_ok) return false;
            if (peek().kind != StatementTokenKind::RBracket) {
                return fail(18, "数组下标缺少右方括号 ']'");
            }
            ++pos; // ']'

            const bool is_json_target = (out.type == edk::abi::kJsonDataType && !out.is_array);
            out.bytes.pop_back(); // Pop trailing 0x37
            out.bytes.push_back(TokenByte(Token::ArrayIndexBegin));

            if (idx_expr.bytes.size() == 9u && idx_expr.bytes[0] == TokenByte(Token::NumberLiteral)) {
                double d = 0.0;
                std::memcpy(&d, idx_expr.bytes.data() + 1u, sizeof(d));
                if (d < -2147483648.0 || d > 2147483647.0 || std::floor(d) != d) {
                    return fail(32, "下标数值必须为整数", {}, bracket_col);
                }
                if (d == 0.0 || (!is_json_target && d < 0.0)) {
                    return fail(43,
                                is_json_target
                                    ? "JSON 数组下标不能为 0（正数从 1 起，负数从 -1 起）"
                                    : "数组成员引用下标必须大于或等于 1",
                                {}, bracket_col);
                }
                if (d > 0.0) {
                    out.bytes.push_back(TokenByte(Token::IntegerArrayIndex));
                    push_u32(out.bytes, static_cast<uint32_t>(d));
                } else {
                    push_vec(out.bytes, idx_expr.bytes);
                }
            } else if (is_var_chain(idx_expr.bytes)) {
                out.bytes.insert(out.bytes.end(), idx_expr.bytes.begin() + 1, idx_expr.bytes.end());
            } else if (is_call_expr_bytes(idx_expr.bytes)) {
                push_vec(out.bytes, idx_expr.bytes);
            } else if (is_json_target && !idx_expr.bytes.empty() &&
                       (idx_expr.bytes[0] == TokenByte(Token::TextLiteral) ||
                        idx_expr.bytes[0] == TokenByte(Token::UInt64Literal) ||
                        idx_expr.bytes[0] == TokenByte(Token::ProjectConstant) ||
                        idx_expr.bytes[0] == TokenByte(Token::LibraryConstant))) {
                push_vec(out.bytes, idx_expr.bytes);
            } else {
                return fail(31,
                            is_json_target
                                ? "无效的 JSON 下标表达式"
                                : "非 JSON 类型不允许使用文本或非数值字面量作为数组下标",
                            {}, bracket_col);
            }

            out.bytes.push_back(TokenByte(Token::ReferenceEnd));
            out.call_syntax_key = 0u;
            if (out.is_array) {
                if (out.array_dims > 0u) {
                    --out.array_dims;
                    if (out.array_dims == 0u) out.is_array = false;
                } else {
                    out.is_array = false;
                }
            }
            continue;
        }

        if (peek().kind == StatementTokenKind::Dot) {
            const size_t dot_col = peek().offset + 1u;
            if (!out.owner_only && !wrap_call_as_chain_if_needed(out)) {
                return fail(19, "成员运算符 '.' 前必须是变量、成员或调用表达式", {}, dot_col);
            }
            ++pos; // '.'
            if (peek().kind != StatementTokenKind::Ident) {
                return fail(33, "成员运算符 '.' 后缺少成员或方法名称", {}, peek().offset + 1u);
            }
            const std::string member_name = peek().text;
            const size_t member_col = peek().offset + 1u;
            ++pos;

            if (peek().kind == StatementTokenKind::LParen) {
                std::string env_err;
                std::optional<ResolvedCall> mc;
                if (out.owner_only) {
                    mc = env.find_owner_call(out.type, member_name, env_err);
                    if (!mc) {
                        return fail(37, !env_err.empty() ? std::move(env_err) : ("未找到方法: " + member_name),
                                    member_name, member_col);
                    }
                    mc->call_flags |= 0x10u;
                } else {
                    mc = env.find_member_call(out.type, member_name, env_err);
                    if (!mc) {
                        return fail(36, !env_err.empty() ? std::move(env_err) : ("未找到方法: " + member_name),
                                    member_name, member_col);
                    }
                }

                std::vector<std::optional<ExprVal>> args;
                if (!parse_arg_list(args, &*mc)) return false;

                std::vector<uint8_t> recv_chain;
                if (!out.owner_only) {
                    recv_chain.assign(out.bytes.begin() + 1, out.bytes.end()); // Strip leading 0x1D
                }
                std::vector<uint8_t> call_bytes;
                if (!emit_call_with_args(TokenByte(Token::CallExpression), *mc, recv_chain,
                                         args, {}, nullptr, call_bytes)) {
                    return false;
                }
                out.bytes = std::move(call_bytes);
                out.type = mc->return_type;
                out.is_array = mc->returns_array;
                out.array_dims = mc->returns_array ? 1u : 0u;
                out.owner_only = false;
                out.call_syntax_key = mc->syntax_key;
                continue;
            }

            if (out.owner_only) {
                return fail(33, "隐式对象不能访问成员属性: " + member_name, member_name, member_col);
            }

            const bool is_lhs_leaf = assignment_lhs && at_end();
            std::string env_err;
            auto mp = env.find_member(out.type, member_name, is_lhs_leaf, speculative, env_err);
            if (!mp) {
                return fail(34, !env_err.empty() ? std::move(env_err) : ("未找到成员或属性: " + member_name),
                            member_name, member_col);
            }
            const uint32_t encoded_owner = (mp->encoded_owner_type != 0u) ? mp->encoded_owner_type : out.type;
            out.bytes.pop_back(); // Pop trailing 0x37
            out.bytes.push_back(TokenByte(Token::MemberAccess));
            push_u32(out.bytes, mp->member_id);
            push_u32(out.bytes, encoded_owner);
            out.bytes.push_back(TokenByte(Token::ReferenceEnd));
            out.type = mp->value_type;
            out.is_array = mp->is_array;
            out.array_dims = mp->array_dims;
            out.call_syntax_key = 0u;
            continue;
        }

        if (peek().kind == StatementTokenKind::LParen) {
            return fail(7, "调用左括号 '(' 前必须是命令、子程序或方法名称");
        }

        break;
    }

    if (out.owner_only) {
        return fail(35, "隐式对象缺少方法调用");
    }
    return true;
}

// ----------------------------------------------------------------------------
// Primary Expressions: Literals, JSON/Array Literals, Calls, Variable Refs
// ----------------------------------------------------------------------------

bool CompilerEngine::parse_primary(ExprVal& out) {
    out.bytes.clear();
    out.type = 0u;
    out.is_array = false;
    out.array_dims = 0u;
    out.owner_only = false;
    out.call_syntax_key = 0u;

    const size_t tok_idx = pos;
    const StatementToken& tk = peek();
    const size_t tok_col = tk.offset + 1u;

    switch (tk.kind) {
        case StatementTokenKind::Number:
            out.type = encode_number_literal(tk.text, out.bytes);
            if (out.type == 0u) {
                return fail(14, "无效的数值字面量: " + tk.text, tk.text, tok_col);
            }
            ++pos;
            return true;

        case StatementTokenKind::BoolTrue:
            out.bytes.push_back(TokenByte(Token::BooleanLiteral));
            push_u16(out.bytes, 0xFFFFu);
            out.type = edk::abi::sdt_bool;
            ++pos;
            return true;

        case StatementTokenKind::BoolFalse:
            out.bytes.push_back(TokenByte(Token::BooleanLiteral));
            push_u16(out.bytes, 0x0000u);
            out.type = edk::abi::sdt_bool;
            ++pos;
            return true;

        case StatementTokenKind::Text:
            emit_text_token_at(tok_idx, tk.text, out.bytes);
            out.type = edk::abi::sdt_text;
            ++pos;
            return true;

        case StatementTokenKind::DateTime: {
            double serial = 0.0;
            if (!parse_statement_ole_datetime(tk.text, serial)) {
                return fail(26, "无效的日期时间常量: [" + tk.text + "]", tk.text, tok_col);
            }
            out.bytes.push_back(TokenByte(Token::DateTimeLiteral));
            push_f64(out.bytes, serial);
            out.type = edk::abi::sdt_date_time;
            ++pos;
            return true;
        }

        case StatementTokenKind::EmptyArg:
            out.bytes.push_back(TokenByte(Token::EmptyArgument));
            ++pos;
            return true;

        case StatementTokenKind::SubAddr: {
            const std::string sub_name = tk.text;
            ++pos;
            std::string env_err;
            auto sub_id = env.resolve_subprogram_address(sub_name, env_err);
            if (!sub_id || *sub_id == 0u) {
                return fail(27, !env_err.empty() ? std::move(env_err) : ("未找到子程序地址目标: &" + sub_name),
                            sub_name, tok_col);
            }
            out.bytes.push_back(TokenByte(Token::SubprogramAddress));
            push_u32(out.bytes, *sub_id);
            out.type = edk::abi::sdt_sub_ptr;
            return true;
        }

        case StatementTokenKind::ConstRef: {
            const std::string cname = tk.text;
            ++pos;
            std::string env_err;
            auto rc = env.resolve_constant(cname, env_err);
            if (!rc) {
                return fail(55, !env_err.empty() ? std::move(env_err) : ("未找到常量: #" + cname),
                            cname, tok_col);
            }
            out.bytes.push_back(static_cast<uint8_t>(rc->kind));
            if (rc->kind == ResolvedConstant::Kind::SdkTypeElement) {
                push_u32(out.bytes, rc->owner_type);
                push_u32(out.bytes, rc->id);
            } else {
                push_u32(out.bytes, rc->id);
            }
            out.type = rc->value_type;
            return true;
        }

        case StatementTokenKind::LBrace: {
            ++pos; // '{'
            // 1) Empty `{}`: JSON object when context prefers JSON, else classic empty byte-set/array (0x1F 0x20)
            if (peek().kind == StatementTokenKind::RBrace) {
                ++pos;
                if (prefer_json_brace && opts.allow_json_literals) {
                    return emit_json_ctor_call(false, {}, out);
                }
                out.bytes.push_back(TokenByte(Token::ArrayLiteralBegin));
                out.bytes.push_back(TokenByte(Token::ArrayLiteralEnd));
                return true;
            }
            // 2) JSON object literal: `{ "key": val, ... }` or `{ key: val, ... }`
            const bool is_json_obj =
                opts.allow_json_literals &&
                (peek(0u).kind == StatementTokenKind::Text ||
                 peek(0u).kind == StatementTokenKind::Ident ||
                 peek(0u).kind == StatementTokenKind::BoolTrue ||
                 peek(0u).kind == StatementTokenKind::BoolFalse) &&
                peek(1u).kind == StatementTokenKind::Colon;
            if (is_json_obj) {
                std::vector<std::optional<ExprVal>> kv_args;
                for (;;) {
                    const size_t ktok_idx = pos;
                    const StatementToken& ktok = peek();
                    if (ktok.kind != StatementTokenKind::Text &&
                        ktok.kind != StatementTokenKind::Ident &&
                        ktok.kind != StatementTokenKind::BoolTrue &&
                        ktok.kind != StatementTokenKind::BoolFalse) {
                        return fail(14, "JSON 对象键名必须为文本或标识符，遇到: '" + ktok.text + "'");
                    }
                    const std::string key_str = ktok.text;
                    const bool key_is_text_tok = (ktok.kind == StatementTokenKind::Text);
                    ++pos;
                    if (peek().kind != StatementTokenKind::Colon) {
                        return fail(14, "JSON 对象键“" + key_str + "”后缺少冒号 ':'");
                    }
                    ++pos; // ':'
                    ExprVal key_val;
                    if (key_is_text_tok) {
                        emit_text_token_at(ktok_idx, key_str, key_val.bytes);
                    } else {
                        push_utf8_text_token(key_val.bytes, key_str, opts.target_charset);
                    }
                    key_val.type = edk::abi::sdt_text;
                    kv_args.push_back(std::move(key_val));

                    std::optional<ExprVal> val_item;
                    if (!parse_json_value_item(val_item, "键“" + key_str + "”")) return false;
                    kv_args.push_back(std::move(val_item));

                    if (peek().kind == StatementTokenKind::Comma) {
                        ++pos;
                        if (peek().kind == StatementTokenKind::RBrace) break; // Allow trailing comma
                        continue;
                    }
                    break;
                }
                if (peek().kind != StatementTokenKind::RBrace) {
                    return fail(40, "JSON 对象字面量缺少闭合右花括号 '}'");
                }
                ++pos; // '}'
                return emit_json_ctor_call(false, kv_args, out);
            }
            // 3) Contextual JSON array `{ a, b }` when prefer_json_brace
            if (prefer_json_brace && opts.allow_json_literals) {
                std::vector<std::optional<ExprVal>> items;
                for (;;) {
                    std::optional<ExprVal> el;
                    if (!parse_json_value_item(el, "数组第 " + std::to_string(items.size() + 1u) + " 项")) {
                        return false;
                    }
                    items.push_back(std::move(el));
                    if (peek().kind == StatementTokenKind::Comma) {
                        ++pos;
                        if (peek().kind == StatementTokenKind::RBrace) break;
                        continue;
                    }
                    break;
                }
                if (peek().kind != StatementTokenKind::RBrace) {
                    return fail(40, "JSON 数组字面量缺少闭合右花括号 '}'");
                }
                ++pos; // '}'
                return emit_json_ctor_call(true, items, out);
            }
            // 4) Classic E-language array / byte-set literal (0x1F ... 0x20)
            out.bytes.push_back(TokenByte(Token::ArrayLiteralBegin));
            int family = 0; // 1 = non-bool, 2 = bool (checked if strict_array_literal_elements)
            for (;;) {
                if (peek().kind == StatementTokenKind::Comma ||
                    peek().kind == StatementTokenKind::RBrace) {
                    return fail(50, "数组/字节集字面量元素缺失");
                }
                ExprVal el;
                if (!parse_or(el)) return false;
                if (opts.strict_array_literal_elements && !el.bytes.empty()) {
                    const uint8_t t0 = el.bytes[0];
                    const bool is_const_atom =
                        t0 == TokenByte(Token::NumberLiteral) ||
                        t0 == TokenByte(Token::BooleanLiteral) ||
                        t0 == TokenByte(Token::DateTimeLiteral) ||
                        t0 == TokenByte(Token::TextLiteral) ||
                        t0 == TokenByte(Token::ProjectConstant) ||
                        t0 == TokenByte(Token::LibraryConstant) ||
                        t0 == TokenByte(Token::SubprogramAddress) ||
                        t0 == TokenByte(Token::SdkTypeElement) ||
                        t0 == TokenByte(Token::UInt64Literal);
                    if (!is_const_atom) {
                        return fail(42, "数组/字节集字面量元素必须为常量");
                    }
                    if (t0 != TokenByte(Token::ProjectConstant) &&
                        t0 != TokenByte(Token::LibraryConstant) &&
                        t0 != TokenByte(Token::SdkTypeElement)) {
                        const int cur_fam = (t0 == TokenByte(Token::BooleanLiteral)) ? 2 : 1;
                        if (family != 0 && family != cur_fam) {
                            return fail(51, "数组字面量中不能混用逻辑型与非逻辑型常量");
                        }
                        family = cur_fam;
                    }
                }
                push_vec(out.bytes, el.bytes);
                if (peek().kind == StatementTokenKind::Comma) {
                    ++pos;
                    continue;
                }
                break;
            }
            if (peek().kind != StatementTokenKind::RBrace) {
                return fail(40, "数组/字节集字面量缺少闭合右花括号 '}'");
            }
            ++pos; // '}'
            out.bytes.push_back(TokenByte(Token::ArrayLiteralEnd));
            return true;
        }

        case StatementTokenKind::LBracket: {
            if (!opts.allow_json_literals) {
                return fail(14, "意外的左方括号 '['", "[", tok_col);
            }
            ++pos; // '['
            std::vector<std::optional<ExprVal>> items;
            if (peek().kind != StatementTokenKind::RBracket) {
                for (;;) {
                    std::optional<ExprVal> el;
                    if (!parse_json_value_item(el, "数组第 " + std::to_string(items.size() + 1u) + " 项")) {
                        return false;
                    }
                    items.push_back(std::move(el));
                    if (peek().kind == StatementTokenKind::Comma) {
                        ++pos;
                        if (peek().kind == StatementTokenKind::RBracket) break; // Allow trailing comma
                        continue;
                    }
                    break;
                }
            }
            if (peek().kind != StatementTokenKind::RBracket) {
                return fail(18, "JSON 数组字面量缺少闭合右方括号 ']'");
            }
            ++pos; // ']'
            return emit_json_ctor_call(true, items, out);
        }

        case StatementTokenKind::LParen: {
            ++pos; // '('
            const bool saved_lhs = assignment_lhs;
            assignment_lhs = false;
            const bool ok = parse_or(out);
            assignment_lhs = saved_lhs;
            if (!ok) return false;
            if (peek().kind != StatementTokenKind::RParen) {
                return fail(29, "括号表达式缺少闭合右括号 ')'");
            }
            ++pos; // ')'
            return true;
        }

        case StatementTokenKind::Ident: {
            const std::string name = tk.text;
            if (opts.enforce_modern_keywords) {
                if (name == "\xE5\xBC\x82\xE6\xAD\xA5") { // 异步
                    return fail(14,
                                "关键字 '异步' 只能作为独立语句行首使用（示例：异步 后台任务 ()）；如需并发获取返回值请使用 '.并发 ... .并发结束'",
                                name, tok_col);
                }
                if (name == "\xE7\xAD\x89\xE5\xBE\x85") { // 等待
                    return fail(14,
                                "无需再写 '等待'：调用 '@异步' 子程序或异步库命令时会自动挂起并返回真实结果，并发汇合请使用 '.并发 ... .并发结束'",
                                name, tok_col);
                }
            }
            ++pos;
            if (peek().kind == StatementTokenKind::LParen) {
                std::string env_err;
                auto rc = env.find_call(name, env_err);
                if (!rc) {
                    return fail(37, !env_err.empty() ? std::move(env_err) : ("未找到命令或子程序: " + name),
                                name, tok_col);
                }
                std::vector<std::optional<ExprVal>> args;
                if (!parse_arg_list(args, &*rc)) return false;
                if (!emit_call_with_args(TokenByte(Token::CallExpression), *rc, {}, args,
                                         {}, nullptr, out.bytes)) {
                    return false;
                }
                out.type = rc->return_type;
                out.is_array = rc->returns_array;
                out.array_dims = rc->returns_array ? 1u : 0u;
                out.call_syntax_key = rc->syntax_key;
                return true;
            }

            const bool is_lhs_leaf = assignment_lhs && at_end();
            std::string env_err;
            auto rv = env.find_reference(name, is_lhs_leaf, speculative, env_err);
            if (!rv) {
                return fail(30, !env_err.empty() ? std::move(env_err) : ("未定义的变量或组件: " + name),
                            name, tok_col);
            }
            if (!speculative && !is_lhs_leaf) {
                referenced_vars.push_back(name);
            }
            if (!rv->custom_operand.empty()) {
                push_eobj_bytes(out.bytes, rv->custom_operand);
            } else if (rv->implicit_member_id != 0u) {
                out.bytes.push_back(TokenByte(Token::VariableReference));
                out.bytes.push_back(TokenByte(Token::ReferenceBegin));
                push_u32(out.bytes, rv->id);
                out.bytes.push_back(TokenByte(Token::MemberAccess));
                push_u32(out.bytes, rv->implicit_member_id);
                push_u32(out.bytes, rv->implicit_owner_type);
                out.bytes.push_back(TokenByte(Token::ReferenceEnd));
            } else if (!rv->owner_only) {
                out.bytes.push_back(TokenByte(Token::VariableReference));
                out.bytes.push_back(TokenByte(Token::ReferenceBegin));
                push_u32(out.bytes, rv->id);
                out.bytes.push_back(TokenByte(Token::ReferenceEnd));
            }
            out.type = rv->type;
            out.is_array = rv->is_array;
            out.array_dims = rv->array_dims;
            out.owner_only = rv->owner_only;
            return true;
        }

        case StatementTokenKind::RParen:
            return fail(8, "意外的右括号 ')'", ")", tok_col);

        case StatementTokenKind::Comma:
            return fail(11, "意外的逗号 ','", ",", tok_col);

        default:
            return fail(14, "意外的表达式符号: '" + tk.text + "'", tk.text, tok_col);
    }
}

} // namespace easy_lang::stmt_detail
