#include "stmt_lexer_internal.hpp"

#include <cmath>
#include <cstdint>

namespace easy_lang {

namespace stmt_detail {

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


} // namespace stmt_detail

using namespace stmt_detail;

// ----------------------------------------------------------------------------
// OLE Automation Date/Time Parser (UTF-8 Native + e.exe 5.9 Bit-Exact)
// ----------------------------------------------------------------------------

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


} // namespace easy_lang
