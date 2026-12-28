#include "easy_lang/statement_compiler.hpp"

#include "edk/ids.hpp"
#include "eobjparse/binary_io.hpp"
#include "eobjparse/program/token.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <utility>

namespace easy_lang {

namespace {

using eobjparse::program::CallLibrary::kPendingText;
using eobjparse::program::kCallResultReferenceId;
using eobjparse::program::Token;
using eobjparse::program::TokenByte;

// Low-level Binary & UTF-8 Helpers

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
                           const std::string* raw_second_override = nullptr) {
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

bool decode_utf8(std::string_view s, size_t offset, uint32_t& out_cp, size_t& out_len) noexcept {
    if (offset >= s.size()) {
        out_cp = 0u;
        out_len = 0u;
        return false;
    }
    const size_t n = s.size();
    const auto b0 = static_cast<unsigned char>(s[offset]);
    if (b0 < 0x80u) {
        out_cp = b0;
        out_len = 1u;
        return true;
    }
    if ((b0 & 0xE0u) == 0xC0u && offset + 1u < n) {
        const auto b1 = static_cast<unsigned char>(s[offset + 1u]);
        if ((b1 & 0xC0u) == 0x80u) {
            out_cp = (static_cast<uint32_t>(b0 & 0x1Fu) << 6u) | static_cast<uint32_t>(b1 & 0x3Fu);
            out_len = 2u;
            return true;
        }
    } else if ((b0 & 0xF0u) == 0xE0u && offset + 2u < n) {
        const auto b1 = static_cast<unsigned char>(s[offset + 1u]);
        const auto b2 = static_cast<unsigned char>(s[offset + 2u]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            out_cp = (static_cast<uint32_t>(b0 & 0x0Fu) << 12u) |
                     (static_cast<uint32_t>(b1 & 0x3Fu) << 6u) |
                     static_cast<uint32_t>(b2 & 0x3Fu);
            out_len = 3u;
            return true;
        }
    } else if ((b0 & 0xF8u) == 0xF0u && offset + 3u < n) {
        const auto b1 = static_cast<unsigned char>(s[offset + 1u]);
        const auto b2 = static_cast<unsigned char>(s[offset + 2u]);
        const auto b3 = static_cast<unsigned char>(s[offset + 3u]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
            out_cp = (static_cast<uint32_t>(b0 & 0x07u) << 18u) |
                     (static_cast<uint32_t>(b1 & 0x3Fu) << 12u) |
                     (static_cast<uint32_t>(b2 & 0x3Fu) << 6u) |
                     static_cast<uint32_t>(b3 & 0x3Fu);
            out_len = 4u;
            return true;
        }
    }
    out_cp = b0;
    out_len = 1u;
    return true;
}

bool is_ascii_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

bool is_ascii_hex(unsigned char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool is_ascii_bin(unsigned char c) noexcept {
    return c == '0' || c == '1';
}

bool is_ascii_letter(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool is_fullwidth_digit_cp(uint32_t cp) noexcept {
    return cp >= 0xFF10u && cp <= 0xFF19u;
}

bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        auto ca = static_cast<unsigned char>(a[i]);
        auto cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca + 32u);
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb + 32u);
        if (ca != cb) return false;
    }
    return true;
}

bool is_non_ident_unicode_punct(uint32_t cp, bool legacy_compat) noexcept {
    if (cp == 0x3000u || cp == 0x3001u || cp == 0x3002u ||
        cp == 0x300Au || cp == 0x300Bu || cp == 0x3010u || cp == 0x3011u) {
        return true;
    }
    if (cp == 0x2018u || cp == 0x2019u || cp == 0x201Cu || cp == 0x201Du) {
        return true;
    }
    if (cp == 0x00D7u || cp == 0x00F7u) { // × ÷
        return true;
    }
    if (cp == 0x2248u || cp == 0x2260u || cp == 0x2264u || cp == 0x2265u) { // ≈ ≠ ≤ ≥
        return true;
    }
    if (legacy_compat && (cp == 0x2605u || cp == 0x2606u)) { // ★ ☆
        return true;
    }
    // Fullwidth ASCII punctuation (excluding fullwidth letters FF21..FF3A / FF41..FF5A,
    // fullwidth digits FF10..FF19, and fullwidth underscore FF3F).
    if ((cp >= 0xFF01u && cp <= 0xFF0Fu) ||
        (cp >= 0xFF1Au && cp <= 0xFF20u) ||
        (cp >= 0xFF3Bu && cp <= 0xFF3Eu) ||
        cp == 0xFF40u ||
        (cp >= 0xFF5Bu && cp <= 0xFF60u)) {
        return true;
    }
    return false;
}

bool is_ident_start_at(std::string_view s, size_t offset, bool legacy_compat) noexcept {
    if (offset >= s.size()) return false;
    const auto c = static_cast<unsigned char>(s[offset]);
    if (c < 0x80u) {
        return is_ascii_letter(c) || c == '_';
    }
    uint32_t cp = 0u;
    size_t len = 0u;
    if (!decode_utf8(s, offset, cp, len)) return false;
    if (is_fullwidth_digit_cp(cp)) return false;
    return !is_non_ident_unicode_punct(cp, legacy_compat);
}

bool is_ident_continue_at(std::string_view s, size_t offset, bool legacy_compat) noexcept {
    if (offset >= s.size()) return false;
    const auto c = static_cast<unsigned char>(s[offset]);
    if (c < 0x80u) {
        return is_ascii_digit(c) || is_ascii_letter(c) || c == '_';
    }
    uint32_t cp = 0u;
    size_t len = 0u;
    if (!decode_utf8(s, offset, cp, len)) return false;
    if (is_fullwidth_digit_cp(cp)) return true;
    return !is_non_ident_unicode_punct(cp, legacy_compat);
}

bool is_space_at(std::string_view s, size_t offset, bool legacy_compat) noexcept {
    if (offset >= s.size()) return false;
    const auto c = static_cast<unsigned char>(s[offset]);
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') return true;
    if (legacy_compat && c > 0u && c < 32u) return true;
    return s.substr(offset).starts_with("\xE3\x80\x80"); // U+3000
}

bool peek_scope_op(std::string_view s, size_t offset, size_t& out_len) noexcept {
    const std::string_view r = s.substr(offset);
    if (r.starts_with("::")) {
        out_len = 2u;
        return true;
    }
    if (r.starts_with("\xEF\xBC\x9A\xEF\xBC\x9A")) { // ：：
        out_len = 6u;
        return true;
    }
    if (r.starts_with(":\xEF\xBC\x9A") || r.starts_with("\xEF\xBC\x9A:")) { // :： or ：:
        out_len = 4u;
        return true;
    }
    return false;
}

std::string_view trim_line_sv(std::string_view sv) noexcept {
    while (!sv.empty()) {
        if (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r') {
            sv.remove_prefix(1u);
        } else if (sv.starts_with("\xE3\x80\x80")) {
            sv.remove_prefix(3u);
        } else {
            break;
        }
    }
    while (!sv.empty()) {
        if (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r') {
            sv.remove_suffix(1u);
        } else if (sv.size() >= 3u && sv.ends_with("\xE3\x80\x80")) {
            sv.remove_suffix(3u);
        } else {
            break;
        }
    }
    return sv;
}

std::string_view trim_ascii_ws(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) {
        sv.remove_prefix(1u);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) {
        sv.remove_suffix(1u);
    }
    return sv;
}

bool starts_with_directive(std::string_view text, std::string_view kw, bool had_dot) noexcept {
    if (!text.starts_with(kw)) return false;
    text.remove_prefix(kw.size());
    if (text.empty()) return true;
    const auto c = static_cast<unsigned char>(text.front());
    const bool valid_delim =
        c == ' ' || c == '\t' || c == '(' || c == '\'' ||
        text.starts_with("\xEF\xBC\x88") || // （
        text.starts_with("\xE3\x80\x80") || // 　
        text.starts_with("//") ||
        text.starts_with("\xE2\x80\x98") || // ‘
        text.starts_with("\xE2\x80\x99");   // ’
    if (!valid_delim) return false;
    if (!had_dot) {
        const std::string_view tail = trim_line_sv(text);
        // Prevent `判断 ＝ 1` / `判断 += 1` / `判断++` (variable assignment) from matching directive `判断`.
        if ((tail.starts_with("=") && !tail.starts_with("==")) ||
            tail.starts_with("\xEF\xBC\x9D") || // ＝
            tail.starts_with("+=") || tail.starts_with("-=") ||
            tail.starts_with("*=") || tail.starts_with("/=") ||
            tail.starts_with("\\=") || tail.starts_with("%=") ||
            tail.starts_with("++") || tail.starts_with("--") ||
            tail.starts_with("\xEF\xBC\x8B\xEF\xBC\x9D") || // ＋＝
            tail.starts_with("\xEF\xBC\x8D\xEF\xBC\x9D") || // －＝
            tail.starts_with("\xEF\xBC\x8B\xEF\xBC\x8B") || // ＋＋
            tail.starts_with("\xEF\xBC\x8D\xEF\xBC\x8D")) { // －－
            return false;
        }
    }
    return true;
}

bool prev_ends_operand(StatementTokenKind kind) noexcept {
    switch (kind) {
        case StatementTokenKind::Ident:
        case StatementTokenKind::Number:
        case StatementTokenKind::Text:
        case StatementTokenKind::DateTime:
        case StatementTokenKind::ConstRef:
        case StatementTokenKind::SubAddr:
        case StatementTokenKind::BoolTrue:
        case StatementTokenKind::BoolFalse:
        case StatementTokenKind::EmptyArg:
        case StatementTokenKind::RParen:
        case StatementTokenKind::RBracket:
        case StatementTokenKind::RBrace:
            return true;
        default:
            return false;
    }
}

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

void check_integer_literal_overflow_warning(uint32_t dst_type, bool dst_is_array,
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

bool looks_like_malformed_date(std::string_view inner) noexcept {
    if (inner.find('"') != std::string_view::npos ||
        inner.find('[') != std::string_view::npos ||
        inner.find('{') != std::string_view::npos ||
        inner.find("\xE2\x80\x9C") != std::string_view::npos || // “
        inner.find("\xEF\xBC\x82") != std::string_view::npos || // ＂
        inner.find("\xEF\xBC\xBB") != std::string_view::npos || // ［
        inner.find("\xEF\xBD\x9B") != std::string_view::npos || // ｛
        inner.find(',') != std::string_view::npos ||
        inner.find("\xEF\xBC\x8C") != std::string_view::npos) { // ，
        return false;
    }
    if (inner.find("\xE5\xB9\xB4") != std::string_view::npos || // 年
        inner.find("\xE6\x9C\x88") != std::string_view::npos || // 月
        inner.find("\xE6\x97\xA5") != std::string_view::npos) { // 日
        return true;
    }
    return false;
}

// Check if `inner` is an ISO/slash/dot date attempt with 3 tight numeric parts
// like `2024-02-30` (so invalid dates aren't misread as arithmetic `[2024 - 2 - 30]`).
bool looks_like_malformed_numeric_date(std::string_view inner) noexcept {
    inner = trim_line_sv(inner);
    if (inner.size() < 8u) return false;
    // Require 4 leading digits followed directly by '-' or '/' and at least 2 separators, no spaces before 3rd part.
    size_t i = 0u;
    int ydigits = 0;
    while (i < inner.size() && is_ascii_digit(static_cast<unsigned char>(inner[i]))) {
        ++i;
        ++ydigits;
    }
    if (ydigits != 4 || i >= inner.size()) return false;
    const char sep = inner[i];
    if (sep != '-' && sep != '/') return false;
    ++i;
    int mdigits = 0;
    while (i < inner.size() && is_ascii_digit(static_cast<unsigned char>(inner[i]))) {
        ++i;
        ++mdigits;
    }
    if (mdigits < 1 || mdigits > 2 || i >= inner.size() || inner[i] != sep) return false;
    ++i;
    int ddigits = 0;
    while (i < inner.size() && is_ascii_digit(static_cast<unsigned char>(inner[i]))) {
        ++i;
        ++ddigits;
    }
    return ddigits >= 1 && ddigits <= 2 &&
           (i == inner.size() || inner[i] == ' ' || inner[i] == 'T' || inner[i] == 't');
}

// ControlFrame Stack Queries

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

} // namespace

// 1. Default Syntax Key Table & `StatementCompileEnv` Base Implementations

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

// 2. OLE Automation Date/Time Parser (UTF-8 Native + e.exe 5.9 Bit-Exact)

bool parse_statement_ole_datetime(std::string_view inner_utf8, double& out_serial) noexcept {
    // Normalize fullwidth ASCII digits/separators/spaces to halfwidth while keeping Chinese units.
    std::string norm;
    norm.reserve(inner_utf8.size());
    for (size_t i = 0u; i < inner_utf8.size();) {
        uint32_t cp = 0u;
        size_t len = 0u;
        if (!decode_utf8(inner_utf8, i, cp, len)) break;
        if (cp == 0x3000u) {
            norm.push_back(' ');
        } else if (cp >= 0xFF01u && cp <= 0xFF5Eu) {
            norm.push_back(static_cast<char>(cp - 0xFF00u + 0x20u));
        } else {
            norm.append(inner_utf8.substr(i, len));
        }
        i += len;
    }

    const std::string_view s = trim_ascii_ws(norm);
    if (s.empty()) return false;

    size_t pos = 0u;
    const size_t n = s.size();
    auto parse_digits = [&](int max_digits, int& out_val) -> bool {
        if (pos >= n || !is_ascii_digit(static_cast<unsigned char>(s[pos]))) return false;
        int val = 0;
        int cnt = 0;
        while (pos < n && is_ascii_digit(static_cast<unsigned char>(s[pos]))) {
            if (++cnt > max_digits) return false;
            val = val * 10 + (s[pos] - '0');
            ++pos;
        }
        out_val = val;
        return true;
    };
    auto skip_ws = [&]() {
        while (pos < n && (s[pos] == ' ' || s[pos] == '\t')) ++pos;
    };

    int year = 0, month = 0, day = 0;
    int hour = 0, minute = 0, second = 0;

    if (!parse_digits(4, year)) return false;

    bool chinese_date = false;
    if (s.substr(pos).starts_with("\xE5\xB9\xB4")) { // 年
        chinese_date = true;
        pos += 3u;
    } else if (pos < n && (s[pos] == '-' || s[pos] == '/' || s[pos] == '.')) {
        ++pos;
    } else {
        return false;
    }

    if (!parse_digits(2, month)) return false;
    if (chinese_date) {
        if (!s.substr(pos).starts_with("\xE6\x9C\x88")) return false; // 月
        pos += 3u;
    } else if (pos < n && (s[pos] == '-' || s[pos] == '/' || s[pos] == '.')) {
        ++pos;
    } else {
        return false;
    }

    if (!parse_digits(2, day)) return false;
    if (chinese_date) {
        if (s.substr(pos).starts_with("\xE6\x97\xA5")) { // 日
            pos += 3u;
        } else if (pos < n) {
            return false;
        }
    }

    skip_ws();
    if (!chinese_date && pos < n && (s[pos] == 'T' || s[pos] == 't')) {
        ++pos;
        skip_ws();
    }

    if (pos < n) {
        if (!parse_digits(2, hour)) return false;
        if (s.substr(pos).starts_with("\xE6\x97\xB6")) { // 时
            pos += 3u;
            skip_ws();
            if (pos < n) {
                if (!parse_digits(2, minute)) return false;
                if (s.substr(pos).starts_with("\xE5\x88\x86")) { // 分
                    pos += 3u;
                    skip_ws();
                    if (pos < n) {
                        if (!parse_digits(2, second)) return false;
                        if (s.substr(pos).starts_with("\xE7\xA7\x92")) { // 秒
                            pos += 3u;
                        }
                    }
                } else if (pos < n) {
                    return false;
                }
            }
        } else if (pos < n && (s[pos] == ':' || s[pos] == '.')) {
            ++pos;
            if (!parse_digits(2, minute)) return false;
            if (pos < n && (s[pos] == ':' || s[pos] == '.')) {
                ++pos;
                if (!parse_digits(2, second)) return false;
            }
        } else {
            return false;
        }
    }

    skip_ws();
    if (pos != n) return false;

    if (year < 100 || year > 9999 || month < 1 || month > 12 || day < 1 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
        return false;
    }

    static constexpr int kMonthDays[13] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
    const int max_day = (month == 2 && leap) ? 29 : kMonthDays[month];
    if (day > max_day) return false;

    // Preserve e.exe 5.9 exact DATE arithmetic (500E50 -> 5238D7) including raw 1/86400 bits.
    static constexpr int kCumulative[14] = {0, 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365};
    static constexpr uint64_t kSecToDayBits = 0x3EE845C8A0CE5129ull;
    double sec_to_day = 0.0;
    std::memcpy(&sec_to_day, &kSecToDayBits, sizeof(double));

    int days_value = kCumulative[month] + day + 365 * year + year / 400 + (year / 4) - year / 100;
    if (month <= 2 && leap) --days_value;
    days_value -= 693959;
    double fraction = static_cast<double>(second + 60 * (minute + 60 * hour)) * sec_to_day;
    if (days_value < 0) fraction = -fraction;
    out_serial = static_cast<double>(days_value) + fraction;
    return true;
}

// 3. Native UTF-8 Statement Lexer

StatementLexResult lex_statement_tokens(std::string_view line_utf8,
                                        const StatementLexOptions& opts) {
    StatementLexResult res;
    if (line_utf8.find('\0') != std::string_view::npos) {
        res.error_code = 14;
        res.error_message = "语句包含非法空字节";
        res.error_column = line_utf8.find('\0') + 1u;
        return res;
    }

    auto fail = [&](int code, std::string msg, size_t offset) -> StatementLexResult {
        res.ok = false;
        res.error_code = code;
        res.error_message = std::move(msg);
        res.error_column = offset + 1u;
        return res;
    };

    const size_t n = line_utf8.size();
    size_t i = 0u;
    bool had_space = false;

    auto emit = [&](StatementTokenKind kind, std::string text, size_t start, size_t len) {
        res.tokens.push_back(StatementToken{kind, std::move(text), start, len, had_space});
        had_space = false;
    };

    auto last_kind = [&]() noexcept -> StatementTokenKind {
        return res.tokens.empty() ? StatementTokenKind::End : res.tokens.back().kind;
    };

    auto peek_qualified_next = [&](size_t pos, size_t& out_next_ident) noexcept -> bool {
        size_t op_len = 0u;
        if (!peek_scope_op(line_utf8, pos, op_len)) return false;
        size_t next = pos + op_len;
        while (next < n) {
            const char ch = line_utf8[next];
            if (ch == ' ' || ch == '\t') {
                ++next;
            } else if (line_utf8.substr(next).starts_with("\xE3\x80\x80")) { // U+3000
                next += 3u;
            } else {
                break;
            }
        }
        if (next < n && is_ident_start_at(line_utf8, next, opts.legacy_compat)) {
            out_next_ident = next;
            return true;
        }
        return false;
    };

    while (i < n) {
        const std::string_view rest = line_utf8.substr(i);
        const auto c = static_cast<unsigned char>(line_utf8[i]);

        // Horizontal whitespace (including fullwidth U+3000 and legacy control chars < 32).
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
            (opts.legacy_compat && c < 32u)) {
            had_space = true;
            ++i;
            continue;
        }
        if (rest.starts_with("\xE3\x80\x80")) { // 　
            had_space = true;
            i += 3u;
            continue;
        }

        // Line-end comments: ', ‘, ’, and optionally //
        if (c == '\'' ||
            rest.starts_with("\xE2\x80\x98") || // ‘
            rest.starts_with("\xE2\x80\x99") || // ’
            (opts.allow_slash_comments && rest.starts_with("//"))) {
            if (c == '\'') i += 1u;
            else if (opts.allow_slash_comments && rest.starts_with("//")) i += 2u;
            else i += 3u;
            std::string_view cmt = line_utf8.substr(i);
            if (opts.trim_comment_trailing) {
                cmt = trim_ascii_ws(cmt);
            } else {
                while (!cmt.empty() && cmt.front() == ' ') cmt.remove_prefix(1u);
                while (!cmt.empty() && cmt.back() == '\r') cmt.remove_suffix(1u);
            }
            res.comment = std::string(cmt);
            break;
        }

        const size_t start = i;

        // Verbatim ASCII string literal: "..."
        if (c == '"') {
            ++i;
            std::string val;
            bool closed = false;
            while (i < n) {
                if (line_utf8[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                }
                val.push_back(line_utf8[i++]);
            }
            if (!closed) return fail(5, "文本字面量缺少闭合双引号", start);
            emit(StatementTokenKind::Text, std::move(val), start, i - start);
            continue;
        }

        // Fullwidth ASCII quote literal: ＂...＂ (U+FF02)
        if (rest.starts_with("\xEF\xBC\x82")) {
            i += 3u;
            std::string val;
            bool closed = false;
            while (i < n) {
                const std::string_view r = line_utf8.substr(i);
                if (r.starts_with("\xEF\xBC\x82")) {
                    i += 3u;
                    closed = true;
                    break;
                }
                if (opts.legacy_compat && line_utf8[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                }
                val.push_back(line_utf8[i++]);
            }
            if (!closed) return fail(5, "文本字面量缺少闭合双引号", start);
            emit(StatementTokenKind::Text, std::move(val), start, i - start);
            continue;
        }

        // Nested Chinese string literal: “...”
        if (rest.starts_with("\xE2\x80\x9C")) { // “
            i += 3u;
            int depth = 1;
            std::string val;
            while (i < n && depth > 0) {
                const std::string_view r = line_utf8.substr(i);
                if (r.starts_with("\xE2\x80\x9C")) { // “
                    ++depth;
                    val += "\xE2\x80\x9C";
                    i += 3u;
                } else if (r.starts_with("\xE2\x80\x9D")) { // ”
                    --depth;
                    if (depth > 0) val += "\xE2\x80\x9D";
                    i += 3u;
                } else {
                    val.push_back(line_utf8[i++]);
                }
            }
            if (depth != 0) return fail(5, "中文文本字面量缺少闭合右引号”", start);
            emit(StatementTokenKind::Text, std::move(val), start, i - start);
            continue;
        }

        // Legacy compatibility: stray ” outside a string toggles quote in classic e.exe
        if (rest.starts_with("\xE2\x80\x9D")) { // ”
            if (!opts.legacy_compat) {
                return fail(5, "意外的中文右引号 ”", start);
            }
            i += 3u;
            std::string val;
            bool closed = false;
            while (i < n) {
                const std::string_view r = line_utf8.substr(i);
                if (r.starts_with("\xE2\x80\x9D") || r.starts_with("\xE2\x80\x9C")) {
                    i += 3u;
                    closed = true;
                    break;
                }
                if (line_utf8[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                }
                val.push_back(line_utf8[i++]);
            }
            if (!closed) return fail(5, "中文文本字面量缺少闭合引号", start);
            emit(StatementTokenKind::Text, std::move(val), start, i - start);
            continue;
        }

        // '[' / '［': prefix OLE DateTime literal vs JSON array vs postfix subscript
        if (c == '[' || rest.starts_with("\xEF\xBC\xBB")) {
            const size_t open_len = (c == '[') ? 1u : 3u;
            if (!prev_ends_operand(last_kind())) {
                size_t close = i + open_len;
                size_t close_len = 0u;
                bool nested_struct = false;
                while (close < n) {
                    const char cc = line_utf8[close];
                    if (cc == ']') {
                        close_len = 1u;
                        break;
                    }
                    if (cc == '[' || cc == '{' || cc == '"') {
                        nested_struct = true;
                        break;
                    }
                    const std::string_view cr = line_utf8.substr(close);
                    if (cr.starts_with("\xEF\xBC\xBD")) { // ］
                        close_len = 3u;
                        break;
                    }
                    if (cr.starts_with("\xEF\xBC\xBB") || cr.starts_with("\xEF\xBD\x9B") ||
                        cr.starts_with("\xE2\x80\x9C") || cr.starts_with("\xEF\xBC\x82")) {
                        nested_struct = true;
                        break;
                    }
                    ++close;
                }
                if (!nested_struct && close_len > 0u) {
                    const std::string_view inner =
                        trim_line_sv(line_utf8.substr(i + open_len, close - (i + open_len)));
                    double serial = 0.0;
                    if (parse_statement_ole_datetime(inner, serial)) {
                        i = close + close_len;
                        emit(StatementTokenKind::DateTime, std::string(inner), start, i - start);
                        continue;
                    }
                    if (!opts.allow_json_literals ||
                        looks_like_malformed_date(inner) ||
                        looks_like_malformed_numeric_date(inner)) {
                        return fail(26, "无效的日期时间常量: [" + std::string(inner) + "]", start);
                    }
                } else if (!opts.allow_json_literals) {
                    return fail(12, "日期时间常量缺少闭合右方括号 ']'", start);
                }
            }
            i += open_len;
            emit(StatementTokenKind::LBracket, "[", start, open_len);
            continue;
        }

        // '#' / '＃': #常量 / #枚举.成员 / #库::枚举.成员
        if (c == '#' || rest.starts_with("\xEF\xBC\x83")) {
            i += (c == '#') ? 1u : 3u;
            std::string cname;
            bool need_segment = true;
            while (i < n) {
                if (need_segment) {
                    if (!is_ident_start_at(line_utf8, i, opts.legacy_compat)) break;
                    while (i < n && is_ident_continue_at(line_utf8, i, opts.legacy_compat)) {
                        uint32_t cp = 0u;
                        size_t clen = 0u;
                        decode_utf8(line_utf8, i, cp, clen);
                        cname.append(line_utf8.substr(i, clen));
                        i += clen;
                    }
                    need_segment = false;
                } else if (line_utf8[i] == '.') {
                    cname.push_back('.');
                    ++i;
                    need_segment = true;
                } else if (line_utf8.substr(i).starts_with("\xEF\xBC\x8E") || // ．
                           (opts.legacy_compat && line_utf8.substr(i).starts_with("\xE3\x80\x82"))) { // 。
                    cname.push_back('.');
                    i += 3u;
                    need_segment = true;
                } else if (size_t next_ident = 0u; peek_qualified_next(i, next_ident)) {
                    cname += "::";
                    i = next_ident;
                    need_segment = true;
                } else {
                    break;
                }
            }
            if (cname.empty() || need_segment) {
                return fail(14, "常量符号 '#' 后缺少有效名称", start);
            }
            emit(StatementTokenKind::ConstRef, std::move(cname), start, i - start);
            continue;
        }

        // '&&' / '＆＆' vs '&子程序' / '＆子程序'
        if (c == '&' || rest.starts_with("\xEF\xBC\x86")) {
            const size_t first_len = (c == '&') ? 1u : 3u;
            const std::string_view after_first = line_utf8.substr(i + first_len);
            if (after_first.starts_with("&")) {
                i += first_len + 1u;
                emit(StatementTokenKind::And, "&&", start, i - start);
                continue;
            }
            if (after_first.starts_with("\xEF\xBC\x86")) {
                i += first_len + 3u;
                emit(StatementTokenKind::And, "&&", start, i - start);
                continue;
            }
            i += first_len;
            std::string sub_name;
            bool need_segment = true;
            while (i < n) {
                if (need_segment) {
                    if (!is_ident_start_at(line_utf8, i, opts.legacy_compat)) break;
                    while (i < n && is_ident_continue_at(line_utf8, i, opts.legacy_compat)) {
                        uint32_t cp = 0u;
                        size_t clen = 0u;
                        decode_utf8(line_utf8, i, cp, clen);
                        sub_name.append(line_utf8.substr(i, clen));
                        i += clen;
                    }
                    need_segment = false;
                } else if (size_t next_ident = 0u; peek_qualified_next(i, next_ident)) {
                    sub_name += "::";
                    i = next_ident;
                    need_segment = true;
                } else {
                    break;
                }
            }
            if (sub_name.empty() || need_segment) {
                return fail(14, "子程序地址符 '&' 后缺少子程序名", start);
            }
            emit(StatementTokenKind::SubAddr, std::move(sub_name), start, i - start);
            continue;
        }

        // '??' / '？？' -> EmptyArgument (0x16)
        if (rest.starts_with("??")) {
            i += 2u;
            emit(StatementTokenKind::EmptyArg, "??", start, 2u);
            continue;
        }
        if (rest.starts_with("\xEF\xBC\x9F\xEF\xBC\x9F")) { // ？？
            i += 6u;
            emit(StatementTokenKind::EmptyArg, "??", start, 6u);
            continue;
        }
        if (rest.starts_with("?\xEF\xBC\x9F") || rest.starts_with("\xEF\xBC\x9F?")) {
            i += 4u;
            emit(StatementTokenKind::EmptyArg, "??", start, 4u);
            continue;
        }

        // Numeric literals: decimal, float, scientific (e/E and legacy d/D), 0x hex, 0b binary,
        // underscore separators, fullwidth digits ０-９, and leading-dot float `.5` in operand pos.
        auto peek_dec_digit = [&](size_t pos, char& out_ascii, size_t& out_len) noexcept -> bool {
            if (pos >= n) return false;
            const auto ch = static_cast<unsigned char>(line_utf8[pos]);
            if (is_ascii_digit(ch)) {
                out_ascii = static_cast<char>(ch);
                out_len = 1u;
                return true;
            }
            if (ch >= 0x80u) {
                uint32_t cp = 0u;
                size_t clen = 0u;
                if (decode_utf8(line_utf8, pos, cp, clen) && is_fullwidth_digit_cp(cp)) {
                    out_ascii = static_cast<char>('0' + (cp - 0xFF10u));
                    out_len = clen;
                    return true;
                }
            }
            return false;
        };

        auto peek_dot = [&](size_t pos, size_t& out_len) noexcept -> bool {
            if (pos >= n) return false;
            if (line_utf8[pos] == '.') {
                out_len = 1u;
                return true;
            }
            if (opts.legacy_compat && line_utf8.substr(pos).starts_with("\xEF\xBC\x8E")) { // ．
                out_len = 3u;
                return true;
            }
            return false;
        };

        char first_digit = 0;
        size_t first_digit_len = 0u;
        size_t leading_dot_len = 0u;
        const bool starts_with_digit = peek_dec_digit(i, first_digit, first_digit_len);
        bool starts_with_leading_dot = false;
        if (!starts_with_digit && opts.legacy_compat && !prev_ends_operand(last_kind()) &&
            peek_dot(i, leading_dot_len)) {
            char after_dot_digit = 0;
            size_t after_dot_len = 0u;
            starts_with_leading_dot = peek_dec_digit(i + leading_dot_len, after_dot_digit, after_dot_len);
        }

        if (starts_with_digit || starts_with_leading_dot) {
            std::string literal;
            auto scan_ascii_digits = [&](bool (*pred)(unsigned char), bool require_one,
                                         const char* empty_err) -> bool {
                size_t digits = 0u;
                while (i < n) {
                    const auto ch = static_cast<unsigned char>(line_utf8[i]);
                    if (pred(ch)) {
                        literal.push_back(static_cast<char>(ch));
                        ++digits;
                        ++i;
                    } else if (ch == '_') {
                        if (digits == 0u || i + 1u >= n ||
                            !pred(static_cast<unsigned char>(line_utf8[i + 1u]))) {
                            res = fail(14, "数字分隔符 _ 必须位于两个数字之间", i);
                            return false;
                        }
                        ++i;
                    } else {
                        break;
                    }
                }
                if (require_one && digits == 0u) {
                    res = fail(14, empty_err, start);
                    return false;
                }
                return true;
            };

            auto scan_dec_digits = [&](bool require_one) -> bool {
                size_t digits = 0u;
                while (i < n) {
                    char dch = 0;
                    size_t dlen = 0u;
                    if (peek_dec_digit(i, dch, dlen)) {
                        literal.push_back(dch);
                        ++digits;
                        i += dlen;
                    } else if (line_utf8[i] == '_') {
                        char next_dch = 0;
                        size_t next_dlen = 0u;
                        if (digits == 0u || !peek_dec_digit(i + 1u, next_dch, next_dlen)) {
                            res = fail(14, "数字分隔符 _ 必须位于两个数字之间", i);
                            return false;
                        }
                        ++i;
                    } else {
                        break;
                    }
                }
                if (require_one && digits == 0u) {
                    res = fail(14, "无效的数值字面量", start);
                    return false;
                }
                return true;
            };

            if (starts_with_digit && first_digit == '0' && first_digit_len == 1u &&
                i + 1u < n && (line_utf8[i + 1u] == 'x' || line_utf8[i + 1u] == 'X')) {
                literal = "0x";
                i += 2u;
                if (!scan_ascii_digits(is_ascii_hex, true, "十六进制字面量缺少有效数字")) return res;
            } else if (starts_with_digit && first_digit == '0' && first_digit_len == 1u &&
                       i + 1u < n && (line_utf8[i + 1u] == 'b' || line_utf8[i + 1u] == 'B')) {
                literal = "0b";
                i += 2u;
                if (!scan_ascii_digits(is_ascii_bin, true, "二进制字面量缺少有效数字")) return res;
                if (i < n && is_ascii_digit(static_cast<unsigned char>(line_utf8[i]))) {
                    return fail(14, "二进制字面量包含非 0/1 数字", i);
                }
            } else {
                // Helper for optional scientific exponent: e/E (and d/D in legacy_compat), including fullwidth
                auto peek_exp = [&](size_t pos, size_t& out_len) noexcept -> bool {
                    if (pos >= n) return false;
                    const char ch = line_utf8[pos];
                    if (ch == 'e' || ch == 'E' || (opts.legacy_compat && (ch == 'd' || ch == 'D'))) {
                        out_len = 1u;
                        return true;
                    }
                    if (opts.legacy_compat && static_cast<unsigned char>(ch) >= 0x80u) {
                        uint32_t cp = 0u;
                        size_t clen = 0u;
                        if (decode_utf8(line_utf8, pos, cp, clen) &&
                            (cp == 0xFF25u || cp == 0xFF45u || cp == 0xFF24u || cp == 0xFF44u)) {
                            out_len = clen;
                            return true;
                        }
                    }
                    return false;
                };

                if (starts_with_leading_dot) {
                    literal = "0.";
                    i += leading_dot_len;
                    if (!scan_dec_digits(true)) return res;
                } else {
                    if (!scan_dec_digits(true)) return res;
                    size_t dot_len = 0u;
                    if (peek_dot(i, dot_len)) {
                        char frac_d = 0;
                        size_t frac_len = 0u;
                        size_t exp_after_dot = 0u;
                        if (peek_dec_digit(i + dot_len, frac_d, frac_len)) {
                            literal.push_back('.');
                            i += dot_len;
                            if (!scan_dec_digits(true)) return res;
                        } else if (opts.legacy_compat &&
                                   (peek_exp(i + dot_len, exp_after_dot) ||
                                    !is_ident_start_at(line_utf8, i + dot_len, opts.legacy_compat))) {
                            literal.push_back('.');
                            i += dot_len;
                        }
                    }
                }
                size_t exp_len = 0u;
                if (peek_exp(i, exp_len)) {
                    size_t j = i + exp_len;
                    char sign_ch = 0;
                    if (j < n) {
                        if (line_utf8[j] == '+' || line_utf8[j] == '-') {
                            sign_ch = line_utf8[j];
                            ++j;
                        } else if (opts.legacy_compat && line_utf8.substr(j).starts_with("\xEF\xBC\x8B")) {
                            sign_ch = '+';
                            j += 3u;
                        } else if (opts.legacy_compat && line_utf8.substr(j).starts_with("\xEF\xBC\x8D")) {
                            sign_ch = '-';
                            j += 3u;
                        }
                    }
                    char exp_d = 0;
                    size_t exp_dlen = 0u;
                    if (peek_dec_digit(j, exp_d, exp_dlen)) {
                        literal.push_back('e');
                        if (sign_ch != 0) literal.push_back(sign_ch);
                        i = j;
                        if (!scan_dec_digits(true)) return res;
                    } else if (j < n && line_utf8[j] == '_') {
                        return fail(14, "数字分隔符 _ 必须位于两个数字之间", j);
                    }
                }
            }
            emit(StatementTokenKind::Number, std::move(literal), start, i - start);
            continue;
        }

        // Operators and delimiters (multi-byte / multi-char before single-char)
        auto match_op = [&](std::string_view lit, StatementTokenKind kind, const char* norm) -> bool {
            if (!rest.starts_with(lit)) return false;
            i += lit.size();
            // Legacy compat: fold binary `+ -` -> `-` and binary `- -` -> `+`
            if (opts.legacy_compat && kind == StatementTokenKind::Minus &&
                res.tokens.size() >= 2u &&
                (res.tokens.back().kind == StatementTokenKind::Plus ||
                 res.tokens.back().kind == StatementTokenKind::Minus) &&
                prev_ends_operand(res.tokens[res.tokens.size() - 2u].kind)) {
                auto& prev = res.tokens.back();
                if (prev.kind == StatementTokenKind::Plus) {
                    prev.kind = StatementTokenKind::Minus;
                    prev.text = "-";
                } else {
                    prev.kind = StatementTokenKind::Plus;
                    prev.text = "+";
                }
                had_space = false;
                return true;
            }
            emit(kind, norm, start, lit.size());
            return true;
        };

        // Multi-char fullwidth / mixed combinations first
        if (match_op("\xEF\xBC\x8B\xEF\xBC\x9D", StatementTokenKind::PlusAssign, "+=")) continue;   // ＋＝
        if (match_op("+\xEF\xBC\x9D", StatementTokenKind::PlusAssign, "+=")) continue;              // +＝
        if (match_op("\xEF\xBC\x8B=", StatementTokenKind::PlusAssign, "+=")) continue;              // ＋=
        if (match_op("\xEF\xBC\x8D\xEF\xBC\x9D", StatementTokenKind::MinusAssign, "-=")) continue;  // －＝
        if (match_op("-\xEF\xBC\x9D", StatementTokenKind::MinusAssign, "-=")) continue;             // -＝
        if (match_op("\xEF\xBC\x8D=", StatementTokenKind::MinusAssign, "-=")) continue;             // －=
        if (match_op("\xC3\x97\xEF\xBC\x9D", StatementTokenKind::MulAssign, "*=")) continue;        // ×＝
        if (match_op("\xC3\x97=", StatementTokenKind::MulAssign, "*=")) continue;                   // ×=
        if (match_op("\xEF\xBC\x8A\xEF\xBC\x9D", StatementTokenKind::MulAssign, "*=")) continue;    // ＊＝
        if (match_op("*\xEF\xBC\x9D", StatementTokenKind::MulAssign, "*=")) continue;               // *＝
        if (match_op("\xEF\xBC\x8A=", StatementTokenKind::MulAssign, "*=")) continue;               // ＊=
        if (match_op("\xC3\xB7\xEF\xBC\x9D", StatementTokenKind::DivAssign, "/=")) continue;        // ÷＝
        if (match_op("\xC3\xB7=", StatementTokenKind::DivAssign, "/=")) continue;                   // ÷=
        if (match_op("\xEF\xBC\x8F\xEF\xBC\x9D", StatementTokenKind::DivAssign, "/=")) continue;    // ／＝
        if (match_op("/\xEF\xBC\x9D", StatementTokenKind::DivAssign, "/=")) continue;               // /＝
        if (match_op("\xEF\xBC\x8F=", StatementTokenKind::DivAssign, "/=")) continue;               // ／=
        if (match_op("\xEF\xBC\xBC\xEF\xBC\x9D", StatementTokenKind::IDivAssign, "\\=")) continue;  // ＼＝
        if (match_op("\\\xEF\xBC\x9D", StatementTokenKind::IDivAssign, "\\=")) continue;            // \＝
        if (match_op("\xEF\xBC\xBC=", StatementTokenKind::IDivAssign, "\\=")) continue;             // ＼=
        if (match_op("\xEF\xBC\x85\xEF\xBC\x9D", StatementTokenKind::ModAssign, "%=")) continue;    // ％＝
        if (match_op("%\xEF\xBC\x9D", StatementTokenKind::ModAssign, "%=")) continue;               // %＝
        if (match_op("\xEF\xBC\x85=", StatementTokenKind::ModAssign, "%=")) continue;               // ％=
        if (match_op("\xEF\xBC\x8B\xEF\xBC\x8B", StatementTokenKind::PlusPlus, "++")) continue;     // ＋＋
        if (match_op("+\xEF\xBC\x8B", StatementTokenKind::PlusPlus, "++")) continue;                // +＋
        if (match_op("\xEF\xBC\x8B+", StatementTokenKind::PlusPlus, "++")) continue;                // ＋+
        if (match_op("\xEF\xBC\x8D\xEF\xBC\x8D", StatementTokenKind::MinusMinus, "--")) continue;   // －－
        if (match_op("-\xEF\xBC\x8D", StatementTokenKind::MinusMinus, "--")) continue;              // -－
        if (match_op("\xEF\xBC\x8D-", StatementTokenKind::MinusMinus, "--")) continue;              // －-
        if (match_op("\xEF\xBC\x9D\xEF\xBC\x9D", StatementTokenKind::EqualEqual, "==")) continue; // ＝＝
        if (match_op("=\xEF\xBC\x9D", StatementTokenKind::EqualEqual, "==")) continue;             // =＝
        if (match_op("\xEF\xBC\x9D=", StatementTokenKind::EqualEqual, "==")) continue;             // ＝=
        if (match_op("\xEF\xBC\x9F\xEF\xBC\x9D", StatementTokenKind::Like, "?=")) continue;        // ？＝
        if (match_op("\xEF\xBC\x9F=", StatementTokenKind::Like, "?=")) continue;                   // ？=
        if (match_op("?\xEF\xBC\x9D", StatementTokenKind::Like, "?=")) continue;                   // ?＝
        if (match_op("\xEF\xBC\x81\xEF\xBC\x9D", StatementTokenKind::Neq, "<>")) continue;         // ！＝
        if (match_op("\xEF\xBC\x81=", StatementTokenKind::Neq, "<>")) continue;                    // ！=
        if (match_op("!\xEF\xBC\x9D", StatementTokenKind::Neq, "<>")) continue;                    // !＝
        if (match_op("\xEF\xBC\x9C\xEF\xBC\x9D", StatementTokenKind::Le, "<=")) continue;          // ＜＝
        if (match_op("\xEF\xBC\x9C=", StatementTokenKind::Le, "<=")) continue;                     // ＜=
        if (match_op("<\xEF\xBC\x9D", StatementTokenKind::Le, "<=")) continue;                     // <＝
        if (match_op("\xEF\xBC\x9E\xEF\xBC\x9D", StatementTokenKind::Ge, ">=")) continue;          // ＞＝
        if (match_op("\xEF\xBC\x9E=", StatementTokenKind::Ge, ">=")) continue;                     // ＞=
        if (match_op(">\xEF\xBC\x9D", StatementTokenKind::Ge, ">=")) continue;                     // >＝
        if (match_op("\xEF\xBC\x9C\xEF\xBC\x9E", StatementTokenKind::Neq, "<>")) continue;         // ＜＞
        if (match_op("\xEF\xBC\x9C>", StatementTokenKind::Neq, "<>")) continue;                    // ＜>
        if (match_op("<\xEF\xBC\x9E", StatementTokenKind::Neq, "<>")) continue;                    // <＞
        if (match_op("\xEF\xBD\x9C\xEF\xBD\x9C", StatementTokenKind::Or, "||")) continue;          // ｜｜
        if (match_op("|\xEF\xBD\x9C", StatementTokenKind::Or, "||")) continue;                     // |｜
        if (match_op("\xEF\xBD\x9C|", StatementTokenKind::Or, "||")) continue;                     // ｜|

        // Single fullwidth operators & punctuation
        if (match_op("\xEF\xBC\x88", StatementTokenKind::LParen, "(")) continue;     // （
        if (match_op("\xEF\xBC\x89", StatementTokenKind::RParen, ")")) continue;     // ）
        if (match_op("\xEF\xBC\xBD", StatementTokenKind::RBracket, "]")) continue;   // ］
        if (match_op("\xEF\xBD\x9B", StatementTokenKind::LBrace, "{")) continue;     // ｛
        if (match_op("\xEF\xBD\x9D", StatementTokenKind::RBrace, "}")) continue;     // ｝
        if (match_op("\xEF\xBC\x8C", StatementTokenKind::Comma, ",")) continue;      // ，
        if (match_op("\xEF\xBC\x9A", StatementTokenKind::Colon, ":")) continue;      // ：
        if (match_op("\xEF\xBC\x8E", StatementTokenKind::Dot, ".")) continue;        // ．
        if (opts.legacy_compat && match_op("\xE3\x80\x82", StatementTokenKind::Dot, ".")) continue; // 。
        if (match_op("\xEF\xBC\x9D", StatementTokenKind::AssignOrEq, "=")) continue; // ＝
        if (match_op("\xE2\x89\xA0", StatementTokenKind::Neq, "<>")) continue;       // ≠
        if (match_op("\xE2\x89\xA4", StatementTokenKind::Le, "<=")) continue;        // ≤
        if (match_op("\xE2\x89\xA5", StatementTokenKind::Ge, ">=")) continue;        // ≥
        if (match_op("\xE2\x89\x88", StatementTokenKind::Like, "?=")) continue;      // ≈
        if (match_op("\xEF\xBC\x9C", StatementTokenKind::Lt, "<")) continue;         // ＜
        if (match_op("\xEF\xBC\x9E", StatementTokenKind::Gt, ">")) continue;         // ＞
        if (match_op("\xEF\xBC\x8B", StatementTokenKind::Plus, "+")) continue;       // ＋
        if (match_op("\xEF\xBC\x8D", StatementTokenKind::Minus, "-")) continue;      // －
        if (match_op("\xC3\x97", StatementTokenKind::Mul, "*") ||                    // × (2B)
            match_op("\xEF\xBC\x8A", StatementTokenKind::Mul, "*")) continue;        // ＊ (3B)
        if (opts.legacy_compat &&
            (match_op("\xE2\x98\x86", StatementTokenKind::Mul, "*") ||               // ☆
             match_op("\xE2\x98\x85", StatementTokenKind::Mul, "*"))) continue;      // ★
        if (match_op("\xC3\xB7", StatementTokenKind::Div, "/") ||                    // ÷ (2B)
            match_op("\xEF\xBC\x8F", StatementTokenKind::Div, "/")) continue;        // ／ (3B)
        if (match_op("\xEF\xBC\xBC", StatementTokenKind::IDiv, "\\")) continue;      // ＼
        if (match_op("\xEF\xBC\x85", StatementTokenKind::Mod, "%")) continue;        // ％
        if (opts.allow_prefix_not && match_op("\xEF\xBC\x81", StatementTokenKind::Not, "!")) continue; // ！

        // Multi-char ASCII operators
        if (match_op("+=", StatementTokenKind::PlusAssign, "+=")) continue;
        if (match_op("-=", StatementTokenKind::MinusAssign, "-=")) continue;
        if (match_op("*=", StatementTokenKind::MulAssign, "*=")) continue;
        if (match_op("/=", StatementTokenKind::DivAssign, "/=")) continue;
        if (match_op("\\=", StatementTokenKind::IDivAssign, "\\=")) continue;
        if (match_op("%=", StatementTokenKind::ModAssign, "%=")) continue;
        if (match_op("++", StatementTokenKind::PlusPlus, "++")) continue;
        if (match_op("--", StatementTokenKind::MinusMinus, "--")) continue;
        if (match_op("==", StatementTokenKind::EqualEqual, "==")) continue;
        if (match_op("<>", StatementTokenKind::Neq, "<>")) continue;
        if (match_op("!=", StatementTokenKind::Neq, "<>")) continue;
        if (match_op("<=", StatementTokenKind::Le, "<=")) continue;
        if (match_op(">=", StatementTokenKind::Ge, ">=")) continue;
        if (match_op("?=", StatementTokenKind::Like, "?=")) continue;
        if (match_op("||", StatementTokenKind::Or, "||")) continue;

        // Single-char ASCII operators & punctuation
        bool matched_single = true;
        StatementTokenKind single_kind = StatementTokenKind::End;
        const char* single_text = "";
        switch (c) {
            case '(':  single_kind = StatementTokenKind::LParen;     single_text = "(";  break;
            case ')':  single_kind = StatementTokenKind::RParen;     single_text = ")";  break;
            case ']':  single_kind = StatementTokenKind::RBracket;   single_text = "]";  break;
            case '{':  single_kind = StatementTokenKind::LBrace;     single_text = "{";  break;
            case '}':  single_kind = StatementTokenKind::RBrace;     single_text = "}";  break;
            case ',':  single_kind = StatementTokenKind::Comma;      single_text = ",";  break;
            case ':':  single_kind = StatementTokenKind::Colon;      single_text = ":";  break;
            case '.':  single_kind = StatementTokenKind::Dot;        single_text = ".";  break;
            case '=':  single_kind = StatementTokenKind::AssignOrEq; single_text = "=";  break;
            case '<':  single_kind = StatementTokenKind::Lt;         single_text = "<";  break;
            case '>':  single_kind = StatementTokenKind::Gt;         single_text = ">";  break;
            case '+':  single_kind = StatementTokenKind::Plus;       single_text = "+";  break;
            case '-':  single_kind = StatementTokenKind::Minus;      single_text = "-";  break;
            case '*':  single_kind = StatementTokenKind::Mul;        single_text = "*";  break;
            case '/':  single_kind = StatementTokenKind::Div;        single_text = "/";  break;
            case '\\': single_kind = StatementTokenKind::IDiv;       single_text = "\\"; break;
            case '%':  single_kind = StatementTokenKind::Mod;        single_text = "%";  break;
            case '!':
                if (opts.allow_prefix_not) {
                    single_kind = StatementTokenKind::Not;
                    single_text = "!";
                } else {
                    matched_single = false;
                }
                break;
            default:
                matched_single = false;
                break;
        }
        if (matched_single) {
            if (match_op(std::string_view(&line_utf8[i], 1u), single_kind, single_text)) continue;
        }

        // Identifiers, qualified names (`a::b`, `a::b::c`), and keywords
        if (is_ident_start_at(line_utf8, i, opts.legacy_compat)) {
            const bool leading_ws = had_space;
            const StatementTokenKind prev_tk = last_kind();
            std::string word;
            bool has_qual = false;
            for (;;) {
                while (i < n && is_ident_continue_at(line_utf8, i, opts.legacy_compat)) {
                    uint32_t cp = 0u;
                    size_t clen = 0u;
                    decode_utf8(line_utf8, i, cp, clen);
                    word.append(line_utf8.substr(i, clen));
                    i += clen;
                }
                if (size_t next_ident = 0u; peek_qualified_next(i, next_ident)) {
                    word += "::";
                    i = next_ident;
                    has_qual = true;
                    continue;
                }
                break;
            }

            // Legacy e.exe single-char member/property selector suffix: @, #, ! (not != / !＝)
            if (opts.legacy_compat && i < n) {
                const char suf = line_utf8[i];
                if (suf == '@' || suf == '#') {
                    word.push_back(suf);
                    ++i;
                } else if (suf == '!' &&
                           !(i + 1u < n && (line_utf8[i + 1u] == '=' ||
                                            line_utf8.substr(i + 1u).starts_with("\xEF\xBC\x9D")))) {
                    word.push_back(suf);
                    ++i;
                }
            }

            const bool trailing_ws = (i < n && is_space_at(line_utf8, i, opts.legacy_compat));
            if (prev_tk != StatementTokenKind::Dot && !has_qual) {
                if (word == "\xE7\x9C\x9F" || (opts.legacy_compat && ascii_iequals(word, "true"))) {
                    emit(StatementTokenKind::BoolTrue, std::move(word), start, i - start);
                    continue;
                }
                if (word == "\xE5\x81\x87" || (opts.legacy_compat && ascii_iequals(word, "false"))) {
                    emit(StatementTokenKind::BoolFalse, std::move(word), start, i - start);
                    continue;
                }
                if (word == "\xE4\xB8\x94") { // 且
                    emit(StatementTokenKind::And, std::move(word), start, i - start);
                    continue;
                }
                if (word == "\xE6\x88\x96") { // 或
                    emit(StatementTokenKind::Or, std::move(word), start, i - start);
                    continue;
                }
                if (opts.allow_prefix_not && word == "\xE9\x9D\x9E") { // 非
                    emit(StatementTokenKind::Not, std::move(word), start, i - start);
                    continue;
                }
                if (opts.legacy_compat && prev_ends_operand(prev_tk) && leading_ws && trailing_ws) {
                    if (ascii_iequals(word, "and") || ascii_iequals(word, "qie") || ascii_iequals(word, "que")) {
                        emit(StatementTokenKind::And, std::move(word), start, i - start);
                        continue;
                    }
                    if (ascii_iequals(word, "or") || ascii_iequals(word, "huo")) {
                        emit(StatementTokenKind::Or, std::move(word), start, i - start);
                        continue;
                    }
                    if (ascii_iequals(word, "mod")) {
                        emit(StatementTokenKind::Mod, std::move(word), start, i - start);
                        continue;
                    }
                }
            }

            emit(StatementTokenKind::Ident, std::move(word), start, i - start);
            continue;
        }

        uint32_t bad_cp = 0u;
        size_t bad_len = 0u;
        decode_utf8(line_utf8, i, bad_cp, bad_len);
        const std::string bad(line_utf8.substr(i, bad_len > 0u ? bad_len : 1u));
        return fail(14, "无法识别的字符: '" + bad + "'", start);
    }

    res.tokens.push_back(StatementToken{StatementTokenKind::End, {}, n, 0u, had_space});
    res.ok = true;
    return res;
}

// 4. Unified Recursive-Descent Expression & Statement Compiler Engine

namespace {

struct ExprVal {
    std::vector<uint8_t> bytes;
    uint32_t             type = 0u;
    bool                 is_array = false;
    uint8_t              array_dims = 0u;
    bool                 owner_only = false;
    uint16_t             call_syntax_key = 0u;
};

struct RawLiteralMap {
    const std::vector<std::string>* literals = nullptr;
    std::vector<size_t>             index_by_token; // Maps token index in original token vector -> literal index
};

struct CompilerEngine {
    StatementCompileEnv&           env;
    const StatementCompileOptions& opts;
    const StatementToken*          tokens = nullptr;
    size_t                         token_count = 0u;
    size_t                         token_base_offset = 0u; // Index in full statement token stream for RawLiteralMap
    const RawLiteralMap*           raw_lit_map = nullptr;

    CompilerEngine(StatementCompileEnv& e,
                   const StatementCompileOptions& o,
                   const StatementToken* toks,
                   size_t count,
                   size_t base_off,
                   const RawLiteralMap* rmap) noexcept
        : env(e),
          opts(o),
          tokens(toks),
          token_count(count),
          token_base_offset(base_off),
          raw_lit_map(rmap) {}

    size_t                         pos = 0u;
    bool                           prefer_json_brace = false;
    bool                           assignment_lhs = false;
    bool                           speculative = false;

    int                            error_code = 0;
    std::string                    error_message;
    std::string                    failing_symbol;
    size_t                         error_column = 0u;

    std::vector<std::string>       called_fallibles;
    std::vector<std::string>       called_byref_handlers;
    std::vector<std::string>       referenced_vars;
    std::vector<StatementWarning>  warnings;

    const StatementToken& peek(size_t offset = 0u) const noexcept {
        static const StatementToken kEndTok{StatementTokenKind::End, {}, 0u, 0u, false};
        if (!tokens || token_count == 0u) return kEndTok;
        const size_t idx = std::min(pos + offset, token_count - 1u);
        return tokens[idx];
    }

    bool at_end() const noexcept {
        return peek().kind == StatementTokenKind::End;
    }

    bool fail(int code, std::string msg, std::string sym = {}, size_t col = 0u) {
        if (error_code == 0) {
            error_code = code;
            error_message = std::move(msg);
            if (!sym.empty()) failing_symbol = std::move(sym);
            error_column = (col > 0u) ? col : (peek().offset + 1u);
        }
        return false;
    }

    void emit_text_token_at(size_t local_tok_idx, std::string_view utf8, std::vector<uint8_t>& out) const {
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

    std::optional<ResolvedCall> lookup_syntax_op(uint16_t syntax_key, const char* fallback_label) {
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

    void emit_default_arg(const ResolvedCall& rc, size_t arg_idx, std::vector<uint8_t>& out) const {
        if (arg_idx < rc.default_tokens.size() && !rc.default_tokens[arg_idx].empty()) {
            push_eobj_bytes(out, rc.default_tokens[arg_idx]);
        } else {
            out.push_back(TokenByte(Token::EmptyArgument));
        }
    }

    bool arg_prefers_json(const ResolvedCall* rc, size_t arg_idx) const {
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

    bool emit_call_with_args(uint8_t tag,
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

    bool parse_arg_list(std::vector<std::optional<ExprVal>>& out_args,
                        const ResolvedCall* target_call = nullptr) {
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

    bool validate_json_literal_value(const ExprVal& v, const std::string& slot_label) {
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

    bool parse_json_value_item(std::optional<ExprVal>& out_item, const std::string& slot_label) {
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

    bool emit_json_ctor_call(bool is_array,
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

    bool emit_binary_op(uint16_t syntax_key,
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

    // Precedence level 9 (loosest expression): || / 或
    bool parse_or(ExprVal& out) {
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
    bool parse_and(ExprVal& out) {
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
    bool parse_compare(ExprVal& out) {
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
    bool parse_add(ExprVal& out) {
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
    bool parse_mod(ExprVal& out) {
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
    bool parse_idiv(ExprVal& out) {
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
    bool parse_mul(ExprVal& out) {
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
    bool parse_unary(ExprVal& out) {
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

    static bool wrap_call_as_chain_if_needed(ExprVal& v) {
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

    // Precedence level 1: Postfix `[...]`, `.member`, `.method(...)`
    bool parse_postfix(ExprVal& out) {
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

    bool parse_primary(ExprVal& out) {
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
};

// Build raw literal index map for exact raw-byte passthrough if opts.raw_text_literals != nullptr.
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

struct ExecutableOutcome {
    bool                          ok = false;
    std::vector<uint8_t>          call_bytes; // Starts with 0x21, header has empty first/second text
    uint32_t                      command_id = 0u;
    uint16_t                      library_slot = kPendingText;
    uint16_t                      syntax_key = 0u;
    uint16_t                      call_flags = 0u;
    int                           error_code = 0;
    std::string                   error_message;
    std::string                   failing_symbol;
    size_t                        error_column = 0u;
    std::vector<StatementWarning> warnings;
};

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

// Compile tokenized non-blank executable statement into a 0x21-tagged call record (without comment).
ExecutableOutcome compile_executable_tokens(StatementCompileEnv& env,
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
    if (!assign_ops.empty()) {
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

    // ------------------------------------------------------------------------
    // 2. Detached background spawn statement: `异步 <call>`
    // ------------------------------------------------------------------------
    if (tokens.size() >= 2u && tokens[0].kind == StatementTokenKind::Ident &&
        tokens[0].text == "\xE5\xBC\x82\xE6\xAD\xA5" && // 异步
        (opts.enforce_modern_keywords ||
         (tokens.size() >= 3u && tokens[1].kind != StatementTokenKind::LParen &&
          tokens[1].kind != StatementTokenKind::Dot && tokens[1].kind != StatementTokenKind::LBracket))) {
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
        CompilerEngine ec = make_engine(sub_toks, 1u);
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

    // ------------------------------------------------------------------------
    // 3. Bare 0-arg standalone call (`返回`, `跳出循环`, `到循环尾`, `结束`, `信息框`, ...)
    // ------------------------------------------------------------------------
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

    // ------------------------------------------------------------------------
    // 4. Bare 0-arg member call statement (`a.b`, `a[1].b`, `窗口1.销毁`)
    // ------------------------------------------------------------------------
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

    // ------------------------------------------------------------------------
    // 5. Regular call statement (`func(...)`, `obj.method(...)`, `func().method(...)`)
    // ------------------------------------------------------------------------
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

// Finalize a 0x21 call record (with empty first/second text) into a statement record
// with `tag`, `flags`, and optional encoded `secondText` comment.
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

} // namespace

// 5. Public Entry Point 1: `compile_statement_record` (EasyCL Saved Statements)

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

// 6. Public Entry Point 2: `compile_statement_line` (IDE Multi-Line & Live)

StatementCompileResult compile_statement_line(StatementCompileEnv& env,
                                              std::string_view source_utf8,
                                              std::vector<ControlFrame>* block_stack,
                                              std::vector<uint8_t>& out_stream,
                                              const StatementCompileOptions& opts) {
    StatementCompileResult res;
    res.pending_row = PendingRowInfo{out_stream.size(), TokenByte(Token::CallStatement), 0u};

    const bool has_stack = (block_stack != nullptr);
    const bool can_handle_err = opts.handler_is_fallible || in_try_body(block_stack);
    ControlFrame* conc_frame = innermost_concurrent(block_stack);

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
                return res;
            }
            if (!block_stack->back().seen_else_or_default) {
                res.error_code = 14;
                res.error_message = "'.尝试' 块缺少配对的 '.出错' 分支";
                return res;
            }
            block_stack->pop_back();
        }
        compile_ctrl_call(TokenByte(Token::CallStatement), SyntaxKey::kTryEnd, 0, body.substr(12u));
        return res;
    }
    if (starts_with_directive(body, "\xE5\xB0\x9D\xE8\xAF\x95", had_dot)) { // 尝试
        if (opts.enforce_flow_rules && conc_frame) {
            res.error_code = 14;
            res.error_message = "'.尝试' 块禁止嵌套在 '.并发' 块内（单任务局部容错请封装到子程序内）";
            return res;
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
        return res;
    }
    if (starts_with_directive(body, "\xE5\x87\xBA\xE9\x94\x99", had_dot)) { // 出错
        if (has_stack) {
            if (block_stack->empty() ||
                block_stack->back().kind != ControlFrame::Kind::Try ||
                block_stack->back().seen_else_or_default) {
                res.error_code = 14;
                res.error_message = "'.出错' 必须位于 '.尝试' 块内且只能出现一次";
                return res;
            }
        }
        const std::string_view tail = body.substr(6u);
        const StatementLexResult lex = lex_statement_tokens(tail, make_lex_options(opts));
        if (!lex.ok) {
            res.error_code = lex.error_code;
            res.error_message = lex.error_message;
            res.error_column = lex.error_column;
            return res;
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
                return res;
            }
            if (had_paren) {
                if (ti >= lex.tokens.size() || lex.tokens[ti].kind != StatementTokenKind::RParen) {
                    res.error_code = 9;
                    res.error_message = "'.出错' 缺少闭合右括号 ')'";
                    return res;
                }
                ++ti;
            }
            if (ti < lex.tokens.size() && lex.tokens[ti].kind != StatementTokenKind::End) {
                res.error_code = 14;
                res.error_message = "'.出错' 后存在多余内容: " + lex.tokens[ti].text;
                return res;
            }
        }

        // Stateless live validation mode: syntax validated, do not synthesize locals.
        if (!has_stack) {
            res.ok = true;
            res.statement_tag = TokenByte(Token::CallStatement);
            res.syntax_key = SyntaxKey::kTryCatch;
            return res;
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
                return res;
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
            return res;
        }
        rc->expected_args = catch_args.empty() ? 0 : 1;
        RawLiteralMap raw_map;
        CompilerEngine ec{env, opts, lex.tokens.data(), lex.tokens.size(), 0u, &raw_map};
        if (!ec.emit_call_with_args(TokenByte(Token::CallStatement), *rc, {},
                                    catch_args, lex.comment, nullptr, out_stream)) {
            res.error_code = ec.error_code;
            res.error_message = ec.error_message;
            return res;
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::CallStatement);
        res.library_slot = rc->library_slot;
        res.command_id = rc->command_id;
        res.syntax_key = SyntaxKey::kTryCatch;
        return res;
    }
    if (starts_with_directive(body, "\xE5\xB9\xB6\xE5\x8F\x91\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 并发结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::Concurrent) {
                res.error_code = 14;
                res.error_message = "多余的 '.并发结束'，找不到匹配的 '.并发'";
                return res;
            }
            block_stack->pop_back();
        }
        compile_ctrl_call(TokenByte(Token::CallStatement), SyntaxKey::kConcurrentEnd, 0, body.substr(12u));
        return res;
    }
    if (starts_with_directive(body, "\xE5\xB9\xB6\xE5\x8F\x91", had_dot)) { // 并发
        if (opts.enforce_flow_rules && conc_frame) {
            res.error_code = 14;
            res.error_message = "'.并发' 块禁止嵌套（请保持单层扁平并发域）";
            return res;
        }
        const std::string_view tail = body.substr(6u);
        if (opts.allow_empty_control_args && is_empty_paren_tail(tail)) {
            res.ok = true;
            res.statement_tag = TokenByte(Token::CallStatement);
            res.syntax_key = SyntaxKey::kConcurrentBegin;
            return res;
        }
        const StatementLexResult lex = lex_statement_tokens(tail, make_lex_options(opts));
        if (!lex.ok) {
            res.error_code = lex.error_code;
            res.error_message = lex.error_message;
            res.error_column = lex.error_column;
            return res;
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
                    return res;
                }
                if (!ec.at_end()) {
                    res.error_code = 14;
                    res.error_message = "'.并发' 括号后存在多余内容: " + ec.peek().text;
                    return res;
                }
            } else {
                ExprVal v;
                if (!ec.parse_or(v)) {
                    res.error_code = ec.error_code;
                    res.error_message = ec.error_message;
                    res.failing_symbol = ec.failing_symbol;
                    res.error_column = ec.error_column;
                    return res;
                }
                if (!ec.at_end()) {
                    res.error_code = 14;
                    res.error_message = "'.并发' 后存在多余内容: " + ec.peek().text;
                    return res;
                }
                parsed_args.push_back(std::move(v));
            }
        }
        if (parsed_args.size() > 1u) {
            res.error_code = 39;
            res.error_message = "'.并发' 至多接受 1 个可选超时毫秒参数";
            return res;
        }
        const bool has_to = (!parsed_args.empty() && parsed_args[0].has_value());
        if (opts.enforce_flow_rules && has_to && !can_handle_err) {
            res.error_code = 14;
            res.error_message = "带超时的 '.并发 (...)' 可能产生超时错误，必须位于 '.尝试/.出错' 块内或 '@可错误, 真' 子程序中";
            return res;
        }
        ExecutableOutcome flow_check;
        if (!check_engine_flow_rules(ec, opts, block_stack, can_handle_err, flow_check)) {
            res.error_code = flow_check.error_code;
            res.error_message = std::move(flow_check.error_message);
            return res;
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
            return res;
        }
        rc->expected_args = has_to ? 1 : 0;
        if (!ec.emit_call_with_args(TokenByte(Token::CallStatement), *rc, {},
                                    parsed_args, lex.comment, nullptr, out_stream)) {
            res.error_code = ec.error_code;
            res.error_message = ec.error_message;
            return res;
        }
        merge_warnings(res.warnings, ec.warnings);
        flush_env_warnings();
        res.ok = true;
        res.statement_tag = TokenByte(Token::CallStatement);
        res.library_slot = rc->library_slot;
        res.command_id = rc->command_id;
        res.syntax_key = SyntaxKey::kConcurrentBegin;
        return res;
    }

    // 3b. Classic control-flow blocks
    if (starts_with_directive(body, "\xE5\xA6\x82\xE6\x9E\x9C\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 如果结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::If) {
                res.error_code = 14;
                res.error_message = "多余的 '.如果结束'，找不到匹配的 '.如果'";
                return res;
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
        return res;
    }
    if (starts_with_directive(body, "\xE5\xA6\x82\xE6\x9E\x9C\xE7\x9C\x9F\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 如果真结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::IfTrue) {
                res.error_code = 14;
                res.error_message = "多余的 '.如果真结束'，找不到匹配的 '.如果真'";
                return res;
            }
            block_stack->pop_back();
            out_stream.push_back(TokenByte(Token::IfTrueBranchEnd));
            out_stream.push_back(TokenByte(Token::IfTrueEnd));
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::IfTrueEnd);
        return res;
    }
    if (starts_with_directive(body, "\xE5\xA6\x82\xE6\x9E\x9C\xE7\x9C\x9F", had_dot)) { // 如果真
        if (has_stack) {
            ControlFrame cf;
            cf.kind = ControlFrame::Kind::IfTrue;
            cf.open_line = opts.line_no;
            block_stack->push_back(std::move(cf));
        }
        compile_ctrl_call(TokenByte(Token::IfTrueStatement), SyntaxKey::kIfTrue, 1, body.substr(9u));
        return res;
    }
    if (starts_with_directive(body, "\xE5\xA6\x82\xE6\x9E\x9C", had_dot)) { // 如果
        if (has_stack) {
            ControlFrame cf;
            cf.kind = ControlFrame::Kind::If;
            cf.open_line = opts.line_no;
            block_stack->push_back(std::move(cf));
        }
        compile_ctrl_call(TokenByte(Token::IfStatement), SyntaxKey::kIf, 1, body.substr(6u));
        return res;
    }
    if (starts_with_directive(body, "\xE5\x90\xA6\xE5\x88\x99", had_dot)) { // 否则
        if (has_stack) {
            if (block_stack->empty() ||
                block_stack->back().kind != ControlFrame::Kind::If ||
                block_stack->back().seen_else_or_default) {
                res.error_code = 14;
                res.error_message = "'.否则' 必须位于 '.如果' 块内且只能出现一次";
                return res;
            }
            block_stack->back().seen_else_or_default = true;
            out_stream.push_back(TokenByte(Token::ElseSeparator));
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::ElseSeparator);
        return res;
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
        return res;
    }
    if (starts_with_directive(body, "\xE5\x88\xA4\xE6\x96\xAD\xE7\xBB\x93\xE6\x9D\x9F", had_dot)) { // 判断结束
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::Switch) {
                res.error_code = 14;
                res.error_message = "多余的 '.判断结束'，找不到匹配的 '.判断开始'";
                return res;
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
        return res;
    }
    if (starts_with_directive(body, "\xE5\x88\xA4\xE6\x96\xAD", had_dot)) { // 判断
        if (has_stack) {
            if (block_stack->empty() || block_stack->back().kind != ControlFrame::Kind::Switch) {
                res.error_code = 14;
                res.error_message = "'.判断' 必须位于 '.判断开始' 块内";
                return res;
            }
            out_stream.push_back(TokenByte(Token::CaseBranchEnd));
        }
        compile_ctrl_call(TokenByte(Token::CaseStatement), SyntaxKey::kSwitch, 1, body.substr(6u));
        return res;
    }
    if (starts_with_directive(body, "\xE9\xBB\x98\xE8\xAE\xA4", had_dot)) { // 默认
        if (has_stack) {
            if (block_stack->empty() ||
                block_stack->back().kind != ControlFrame::Kind::Switch ||
                block_stack->back().seen_else_or_default) {
                res.error_code = 14;
                res.error_message = "'.默认' 必须位于 '.判断开始' 块内且只能出现一次";
                return res;
            }
            block_stack->back().seen_else_or_default = true;
            out_stream.push_back(TokenByte(Token::CaseBranchEnd));
            out_stream.push_back(TokenByte(Token::DefaultSeparator));
        }
        res.ok = true;
        res.statement_tag = TokenByte(Token::DefaultSeparator);
        return res;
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
            return res;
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
                    return res;
                }
                block_stack->pop_back();
                out_stream.push_back(TokenByte(Token::LoopBodyEnd));
            }
            compile_ctrl_call(TokenByte(Token::LoopTail), lp.tail_key, lp.tail_args, body.substr(lp.tail.size()));
            return res;
        }
    }

    if (had_dot) {
        res.error_code = 14;
        res.error_message = "无法识别的控制/声明指令: ." + std::string(body);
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

// 7. Public Entry Point 3: `compile_expression_tokens`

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
