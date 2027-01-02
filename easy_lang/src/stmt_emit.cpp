#include "statement_compiler_internal.hpp"

#include "eobjparse/binary_io.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>

namespace easy_lang::stmt_detail {

// ----------------------------------------------------------------------------
// Low-level Binary & Text Token Encoding Helpers
// ----------------------------------------------------------------------------

void push_u16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

void push_u32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void push_u64(std::vector<uint8_t>& buf, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        buf.push_back(static_cast<uint8_t>((v >> static_cast<unsigned>(i * 8)) & 0xFFu));
    }
}

void push_f64(std::vector<uint8_t>& buf, double v) {
    uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    push_u64(buf, bits);
}

void push_vec(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

void push_eobj_bytes(std::vector<uint8_t>& dst, const eobjparse::bytes& src) {
    if (!src.empty()) {
        dst.insert(dst.end(), src.data(), src.data() + src.size());
    }
}

void push_raw_text_token(std::vector<uint8_t>& buf, std::string_view encoded_bytes) {
    buf.push_back(TokenByte(Token::TextLiteral));
    push_u32(buf, static_cast<uint32_t>(encoded_bytes.size() + 1u));
    if (!encoded_bytes.empty()) {
        const auto* p = reinterpret_cast<const uint8_t*>(encoded_bytes.data());
        buf.insert(buf.end(), p, p + encoded_bytes.size());
    }
    buf.push_back(0u);
}

void push_utf8_text_token(std::vector<uint8_t>& buf,
                          std::string_view utf8,
                          eobjparse::text::Charset cs) {
    const std::string encoded = eobjparse::text::EncodeFromUtf8(utf8, cs);
    push_raw_text_token(buf, encoded);
}

void push_call_header_raw(std::vector<uint8_t>& buf,
                          uint8_t tag,
                          uint32_t cmd_id,
                          uint16_t lib_slot,
                          uint16_t flags,
                          std::string_view first_encoded,
                          std::string_view second_encoded) {
    buf.push_back(tag);
    push_u32(buf, cmd_id);
    push_u16(buf, lib_slot);
    push_u16(buf, flags);

    if (first_encoded.empty()) {
        push_u32(buf, 0u);
    } else {
        push_u32(buf, static_cast<uint32_t>(first_encoded.size() + 1u));
        const auto* p = reinterpret_cast<const uint8_t*>(first_encoded.data());
        buf.insert(buf.end(), p, p + first_encoded.size());
        buf.push_back(0u);
    }

    if (second_encoded.empty()) {
        push_u32(buf, 0u);
    } else {
        push_u32(buf, static_cast<uint32_t>(second_encoded.size() + 1u));
        const auto* p = reinterpret_cast<const uint8_t*>(second_encoded.data());
        buf.insert(buf.end(), p, p + second_encoded.size());
        buf.push_back(0u);
    }
}

void push_call_header_utf8(std::vector<uint8_t>& buf,
                           uint8_t tag,
                           uint32_t cmd_id,
                           uint16_t lib_slot,
                           uint16_t flags,
                           std::string_view first_utf8,
                           std::string_view second_utf8,
                           eobjparse::text::Charset cs,
                           const std::string* raw_second_override) {
    const std::string enc1 = first_utf8.empty()
        ? std::string{}
        : eobjparse::text::EncodeFromUtf8(first_utf8, cs);
    if (raw_second_override != nullptr) {
        push_call_header_raw(buf, tag, cmd_id, lib_slot, flags, enc1, *raw_second_override);
        return;
    }
    const std::string enc2 = second_utf8.empty()
        ? std::string{}
        : eobjparse::text::EncodeFromUtf8(second_utf8, cs);
    push_call_header_raw(buf, tag, cmd_id, lib_slot, flags, enc1, enc2);
}

// ----------------------------------------------------------------------------
// Numeric Literal Encoding & Overflow Warnings
// ----------------------------------------------------------------------------

bool parse_unsigned_literal(std::string_view text, uint64_t& value) noexcept {
    int base = 10;
    if (text.starts_with("0x") || text.starts_with("0X")) {
        base = 16;
        text.remove_prefix(2u);
    } else if (text.starts_with("0b") || text.starts_with("0B")) {
        base = 2;
        text.remove_prefix(2u);
    }
    if (text.empty()) return false;
    const char* const end = text.data() + text.size();
    const auto res = std::from_chars(text.data(), end, value, base);
    return res.ec == std::errc{} && res.ptr == end;
}

bool parse_wide_uint64(std::string_view text, uint64_t& value) noexcept {
    // 0x17 stores binary64; preserve exact integers >= 2^53 in 0x24 UInt64Literal.
    return parse_unsigned_literal(text, value) &&
           value >= (uint64_t{1} << std::numeric_limits<double>::digits);
}

uint32_t encode_number_literal(std::string_view s, std::vector<uint8_t>& out_bytes) {
    uint64_t wide = 0;
    if (parse_wide_uint64(s, wide)) {
        out_bytes.push_back(TokenByte(Token::UInt64Literal));
        push_u64(out_bytes, wide);
        return wide < (uint64_t{1} << 63) ? edk::abi::sdt_int64 : edk::abi::sdt_uint64;
    }
    if (s.starts_with("0x") || s.starts_with("0X") || s.starts_with("0b") || s.starts_with("0B")) {
        uint64_t v = 0;
        if (!parse_unsigned_literal(s, v)) return 0u;
        out_bytes.push_back(TokenByte(Token::NumberLiteral));
        push_f64(out_bytes, static_cast<double>(v));
        return edk::abi::sdt_int;
    }
    if (s.starts_with("-0x") || s.starts_with("-0X") || s.starts_with("-0b") || s.starts_with("-0B")) {
        uint64_t v = 0;
        if (!parse_unsigned_literal(s.substr(1u), v)) return 0u;
        out_bytes.push_back(TokenByte(Token::NumberLiteral));
        push_f64(out_bytes, -static_cast<double>(v));
        return edk::abi::sdt_int;
    }
    const std::string copy(s);
    char* endp = nullptr;
    const double d = std::strtod(copy.c_str(), &endp);
    if (!endp || *endp != '\0') return 0u;
    out_bytes.push_back(TokenByte(Token::NumberLiteral));
    push_f64(out_bytes, d);
    const bool is_float = (s.find('.') != std::string_view::npos) ||
                          (s.find('e') != std::string_view::npos) ||
                          (s.find('E') != std::string_view::npos);
    return is_float ? edk::abi::sdt_double : edk::abi::sdt_int;
}

void check_integer_literal_overflow_warning(uint32_t dst_type,
                                            bool dst_is_array,
                                            const std::vector<uint8_t>& rhs_bytes,
                                            std::vector<StatementWarning>& warnings) {
    if (dst_is_array) return;
    unsigned bits = 0u;
    bool is_unsigned = false;
    const char* type_name = nullptr;
    switch (dst_type) {
        case edk::abi::sdt_byte:     bits = 8u;  is_unsigned = true;  type_name = "字节型"; break;
        case edk::abi::sdt_short:    bits = 16u; is_unsigned = false; type_name = "短整数型"; break;
        case edk::abi::sdt_uint16:   bits = 16u; is_unsigned = true;  type_name = "无符号短整数型"; break;
        case edk::abi::sdt_int:      bits = 32u; is_unsigned = false; type_name = "整数型"; break;
        case edk::abi::sdt_uint32:   bits = 32u; is_unsigned = true;  type_name = "无符号整数型"; break;
        case edk::abi::sdt_int64:    bits = 64u; is_unsigned = false; type_name = "长整数型"; break;
        case edk::abi::sdt_uint64:   bits = 64u; is_unsigned = true;  type_name = "无符号长整数型"; break;
        case edk::abi::sdt_int_ptr:  bits = 64u; is_unsigned = false; type_name = "平台整数型"; break;
        case edk::abi::sdt_ptr:      bits = 64u; is_unsigned = true;  type_name = "平台正整数型"; break;
        default: return;
    }
    bool overflow = false;
    if (rhs_bytes.size() == 9u && rhs_bytes[0] == TokenByte(Token::NumberLiteral)) {
        double d = 0.0;
        std::memcpy(&d, rhs_bytes.data() + 1u, sizeof(d));
        if (!std::isfinite(d)) {
            overflow = true;
        } else {
            const double tv = std::trunc(d);
            if (is_unsigned) {
                overflow = !(tv >= 0.0 && tv < std::ldexp(1.0, static_cast<int>(bits)));
            } else {
                const double limit = std::ldexp(1.0, static_cast<int>(bits) - 1);
                overflow = !(tv >= -limit && tv < limit);
            }
        }
    } else if (rhs_bytes.size() == 9u && rhs_bytes[0] == TokenByte(Token::UInt64Literal)) {
        uint64_t u = 0u;
        std::memcpy(&u, rhs_bytes.data() + 1u, sizeof(u));
        if (is_unsigned) {
            overflow = bits < 64u && u >= (uint64_t{1} << bits);
        } else {
            overflow = u >= (uint64_t{1} << (bits - 1u));
        }
    } else {
        return;
    }
    if (!overflow) return;
    warnings.push_back({
        "W1012",
        std::string("数值字面量超出“") + type_name + "”表示范围，赋值时将发生溢出或截断"
    });
}

// ----------------------------------------------------------------------------
// Operand Classification & Record Finalization Helpers
// ----------------------------------------------------------------------------

bool is_allowed_json_value_type(uint32_t dt) noexcept {
    if (dt == 0u || dt == edk::abi::sdt_all || dt == edk::abi::kJsonDataType) return true;
    switch (dt) {
        case edk::abi::sdt_byte:
        case edk::abi::sdt_short:
        case edk::abi::sdt_int:
        case edk::abi::sdt_int64:
        case edk::abi::sdt_float:
        case edk::abi::sdt_double:
        case edk::abi::sdt_uint16:
        case edk::abi::sdt_uint32:
        case edk::abi::sdt_uint64:
        case edk::abi::sdt_int_ptr:
        case edk::abi::sdt_ptr:
        case edk::abi::sdt_bool:
        case edk::abi::sdt_date_time:
        case edk::abi::sdt_text:
        case edk::abi::sdt_bin:
            return true;
        default:
            return false;
    }
}

bool is_var_chain(const std::vector<uint8_t>& b) noexcept {
    return b.size() >= 7u &&
           b[0] == TokenByte(Token::VariableReference) &&
           b[1] == TokenByte(Token::ReferenceBegin) &&
           b.back() == TokenByte(Token::ReferenceEnd);
}

bool is_call_expr_bytes(const std::vector<uint8_t>& b) noexcept {
    return !b.empty() &&
           (b[0] == TokenByte(Token::CallExpression) ||
            b[0] == TokenByte(Token::CallExpressionVariant));
}

bool build_raw_literal_map(const std::vector<StatementToken>& tokens,
                           const std::vector<std::string>* raw_literals,
                           RawLiteralMap& out_map,
                           int& out_err_code,
                           std::string& out_err_msg) {
    out_map.literals = raw_literals;
    out_map.index_by_token.clear();
    if (!raw_literals) return true;
    out_map.index_by_token.assign(tokens.size(), std::string::npos);
    size_t idx = 0u;
    for (size_t i = 0u; i < tokens.size(); ++i) {
        if (tokens[i].kind != StatementTokenKind::Text) continue;
        if (idx >= raw_literals->size()) {
            out_err_code = 5;
            out_err_msg = "文本字面量数量不匹配";
            return false;
        }
        out_map.index_by_token[i] = idx++;
    }
    if (idx != raw_literals->size()) {
        out_err_code = 5;
        out_err_msg = "文本字面量数量不匹配";
        return false;
    }
    return true;
}

void merge_warnings(std::vector<StatementWarning>& dst, const std::vector<StatementWarning>& src) {
    for (const auto& w : src) {
        const bool dup = std::any_of(dst.begin(), dst.end(), [&](const StatementWarning& e) {
            return e.code == w.code && e.message == w.message;
        });
        if (!dup) dst.push_back(w);
    }
}

void copy_engine_error(const CompilerEngine& ec, ExecutableOutcome& out) {
    out.ok = false;
    out.error_code = ec.error_code != 0 ? ec.error_code : 14;
    out.error_message = ec.error_message;
    out.failing_symbol = ec.failing_symbol;
    out.error_column = ec.error_column;
}

void finalize_statement_record(const std::vector<uint8_t>& call_bytes,
                               uint8_t tag,
                               uint16_t flags,
                               std::string_view comment_utf8,
                               const std::string* raw_comment_override,
                               eobjparse::text::Charset cs,
                               std::vector<uint8_t>& out) {
    const std::span<const uint8_t> cv(call_bytes.data(), call_bytes.size());
    const uint32_t cmd_id = eobjparse::ReadU32At(cv, 1u);
    const uint16_t lib_slot = eobjparse::ReadU16At(cv, 5u);
    push_call_header_utf8(out, tag, cmd_id, lib_slot, flags, {}, comment_utf8, cs, raw_comment_override);
    if (call_bytes.size() > eobjparse::program::kCallFixedHeaderBytes) {
        out.insert(out.end(),
                   call_bytes.begin() + static_cast<std::ptrdiff_t>(eobjparse::program::kCallFixedHeaderBytes),
                   call_bytes.end());
    }
}

StatementLexOptions make_lex_options(const StatementCompileOptions& opts) noexcept {
    StatementLexOptions lo;
    lo.legacy_compat = opts.legacy_compat;
    lo.allow_slash_comments = opts.allow_slash_comments;
    lo.allow_prefix_not = opts.allow_prefix_not;
    lo.allow_json_literals = opts.allow_json_literals;
    lo.trim_comment_trailing = opts.trim_comment_trailing;
    return lo;
}

// ----------------------------------------------------------------------------
// CompilerEngine Bytecode Emission Methods
// ----------------------------------------------------------------------------

void CompilerEngine::emit_text_token_at(size_t local_tok_idx,
                                        std::string_view utf8,
                                        std::vector<uint8_t>& out) const {
    if (raw_lit_map && raw_lit_map->literals) {
        const size_t global_idx = token_base_offset + local_tok_idx;
        if (global_idx < raw_lit_map->index_by_token.size()) {
            const size_t lit_idx = raw_lit_map->index_by_token[global_idx];
            if (lit_idx < raw_lit_map->literals->size()) {
                push_raw_text_token(out, (*raw_lit_map->literals)[lit_idx]);
                return;
            }
        }
    }
    push_utf8_text_token(out, utf8, opts.target_charset);
}

void CompilerEngine::emit_default_arg(const ResolvedCall& rc,
                                      size_t arg_idx,
                                      std::vector<uint8_t>& out) const {
    if (arg_idx < rc.default_tokens.size() && !rc.default_tokens[arg_idx].empty()) {
        push_eobj_bytes(out, rc.default_tokens[arg_idx]);
    } else {
        out.push_back(TokenByte(Token::EmptyArgument));
    }
}

bool CompilerEngine::emit_json_ctor_call(bool is_array,
                                         const std::vector<std::optional<ExprVal>>& args,
                                         ExprVal& out) {
    std::string env_err;
    auto rc = env.resolve_json_ctor(is_array, env_err);
    if (!rc) {
        return fail(37, !env_err.empty() ? std::move(env_err)
                                         : (is_array ? "当前核心库不支持 JSON 数组字面量"
                                                     : "当前核心库不支持 JSON 对象字面量"),
                    is_array ? "_JSON数组" : "_JSON对象");
    }
    rc->expected_args = 0;
    rc->varargs = true;
    out.bytes.clear();
    if (!emit_call_with_args(TokenByte(Token::CallExpression), *rc, {}, args, {}, nullptr, out.bytes)) {
        return false;
    }
    out.type = edk::abi::kJsonDataType;
    out.is_array = false;
    out.array_dims = 0u;
    out.owner_only = false;
    out.call_syntax_key = rc->syntax_key;
    return true;
}

bool CompilerEngine::emit_binary_op(uint16_t syntax_key,
                                    const char* op_label,
                                    const ExprVal& lhs,
                                    const ExprVal& rhs,
                                    ExprVal& out) {
    auto rc = lookup_syntax_op(syntax_key, op_label);
    if (!rc) return false;

    std::vector<uint8_t> header;
    push_call_header_raw(header, TokenByte(Token::CallExpression),
                         rc->command_id, rc->library_slot, rc->call_flags, {}, {});
    header.push_back(TokenByte(Token::NoCallTarget));

    const bool flatten =
        opts.flatten_vararg_ops &&
        rc->varargs &&
        lhs.bytes.size() >= header.size() + 1u &&
        lhs.bytes.back() == TokenByte(Token::ArgumentsEnd) &&
        std::memcmp(lhs.bytes.data(), header.data(), header.size()) == 0;

    out.bytes.clear();
    if (flatten) {
        out.bytes.insert(out.bytes.end(), lhs.bytes.begin(), lhs.bytes.end() - 1);
        push_vec(out.bytes, rhs.bytes);
        out.bytes.push_back(TokenByte(Token::ArgumentsEnd));
    } else {
        push_vec(out.bytes, header);
        push_vec(out.bytes, lhs.bytes);
        push_vec(out.bytes, rhs.bytes);
        out.bytes.push_back(TokenByte(Token::ArgumentsEnd));
    }

    if (syntax_key == SyntaxKey::kEqual || syntax_key == SyntaxKey::kNotEqual ||
        syntax_key == SyntaxKey::kLess || syntax_key == SyntaxKey::kGreater ||
        syntax_key == SyntaxKey::kLessEqual || syntax_key == SyntaxKey::kGreaterEqual ||
        syntax_key == SyntaxKey::kLike || syntax_key == SyntaxKey::kAnd ||
        syntax_key == SyntaxKey::kOr) {
        out.type = edk::abi::sdt_bool;
    } else if (rc->return_type != 0u && rc->return_type != edk::abi::sdt_all) {
        out.type = rc->return_type;
    } else {
        out.type = (lhs.type != 0u) ? lhs.type : edk::abi::sdt_int;
    }
    out.is_array = false;
    out.array_dims = 0u;
    out.owner_only = false;
    out.call_syntax_key = rc->syntax_key != 0u ? rc->syntax_key : syntax_key;
    return true;
}

bool CompilerEngine::wrap_call_as_chain_if_needed(ExprVal& v) {
    if (is_var_chain(v.bytes)) return true;
    if (!is_call_expr_bytes(v.bytes)) return false;
    std::vector<uint8_t> wrapped;
    wrapped.reserve(v.bytes.size() + 8u);
    wrapped.push_back(TokenByte(Token::VariableReference));
    wrapped.push_back(TokenByte(Token::ReferenceBegin));
    push_u32(wrapped, kCallResultReferenceId);
    wrapped.push_back(TokenByte(Token::ArrayIndexBegin));
    push_vec(wrapped, v.bytes);
    wrapped.push_back(TokenByte(Token::ReferenceEnd));
    v.bytes = std::move(wrapped);
    return true;
}

} // namespace easy_lang::stmt_detail
