#ifndef EDK_TEXT_HPP
#define EDK_TEXT_HPP

// UTF-8 校验/边界/编解码、Two-Way 子串查找及系统字符串转换辅助。

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <span>
#include <string>
#include <string_view>

#ifdef _WIN32
namespace edk::os::detail::win32_nls {
inline constexpr unsigned int  kCpUtf8            = 65001u;
inline constexpr unsigned long kMbErrInvalidChars = 0x00000008ul;
extern "C" {
__declspec(dllimport) int __stdcall MultiByteToWideChar(
    unsigned int CodePage,
    unsigned long dwFlags,
    const char* lpMultiByteStr,
    int cbMultiByte,
    wchar_t* lpWideCharStr,
    int cchWideChar);
__declspec(dllimport) int __stdcall WideCharToMultiByte(
    unsigned int CodePage,
    unsigned long dwFlags,
    const wchar_t* lpWideCharStr,
    int cchWideChar,
    char* lpMultiByteStr,
    int cbMultiByte,
    const char* lpDefaultChar,
    int* lpUsedDefaultChar);
}
} // namespace edk::os::detail::win32_nls
#endif

namespace edk::text {

inline constexpr std::size_t npos = static_cast<std::size_t>(-1);

// ============================================================================
// 1. Rust-style 256-byte O(1) UTF-8 Width Table & Boundary Helpers
// ============================================================================
// 1: ASCII (0x00..0x7F)
// 0: continuation (0x80..0xBF), overlong leads (0xC0..0xC1), invalid (0xF5..0xFF)
// 2: 2-byte lead (0xC2..0xDF)
// 3: 3-byte lead (0xE0..0xEF)
// 4: 4-byte lead (0xF0..0xF4)
inline constexpr std::array<std::uint8_t, 256> kUtf8CharWidth = {
    // 0x00..0x7F: 1-byte ASCII
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1, 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,
    // 0x80..0xBF: continuation bytes (0 = not a valid lead byte)
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    // 0xC0..0xC1 invalid overlong; 0xC2..0xDF: 2-byte leads
    0,0,2,2,2,2,2,2,2,2,2,2,2,2,2,2, 2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,
    // 0xE0..0xEF: 3-byte leads
    3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,3,
    // 0xF0..0xF4: 4-byte leads; 0xF5..0xFF invalid
    4,4,4,4,4,0,0,0,0,0,0,0,0,0,0,0,
};

[[nodiscard]] inline constexpr std::size_t utf8_lead_width(std::uint8_t lead) noexcept {
    return kUtf8CharWidth[lead];
}

// Rust trick: `(int8_t)b >= -0x40` is true iff `b` is NOT a UTF-8 continuation byte (0x80..0xBF).
[[nodiscard]] inline constexpr bool is_utf8_char_boundary_byte(std::uint8_t b) noexcept {
    return static_cast<std::int8_t>(b) >= -0x40;
}

[[nodiscard]] inline constexpr bool is_char_boundary(std::string_view sv, std::size_t idx) noexcept {
    if (idx == 0 || idx == sv.size()) return true;
    if (idx > sv.size()) return false;
    return is_utf8_char_boundary_byte(static_cast<std::uint8_t>(sv[idx]));
}

// Rounds `idx` down to the nearest UTF-8 character boundary (mirrors Rust `floor_char_boundary`).
[[nodiscard]] inline constexpr std::size_t floor_char_boundary(std::string_view sv, std::size_t idx) noexcept {
    if (idx >= sv.size()) return sv.size();
    std::size_t i = idx;
    while (i > 0 && !is_utf8_char_boundary_byte(static_cast<std::uint8_t>(sv[i])))
        --i;
    return i;
}

// Rounds `idx` up to the nearest UTF-8 character boundary (mirrors Rust `ceil_char_boundary`).
[[nodiscard]] inline constexpr std::size_t ceil_char_boundary(std::string_view sv, std::size_t idx) noexcept {
    if (idx >= sv.size()) return sv.size();
    std::size_t i = idx;
    while (i < sv.size() && !is_utf8_char_boundary_byte(static_cast<std::uint8_t>(sv[i])))
        ++i;
    return i;
}

// Safe byte length of the UTF-8 character at `pos` (falls back to 1 on malformed input).
[[nodiscard]] inline constexpr std::size_t utf8_char_bytes(std::string_view sv, std::size_t pos) noexcept {
    if (pos >= sv.size()) return 0;
    const std::size_t w = kUtf8CharWidth[static_cast<std::uint8_t>(sv[pos])];
    if (w == 1) return 1;
    if (w == 0 || pos + w > sv.size()) return 1;
    for (std::size_t k = 1; k < w; ++k) {
        if ((static_cast<std::uint8_t>(sv[pos + k]) & 0xC0u) != 0x80u)
            return 1;
    }
    return w;
}

// ============================================================================
// 2. SWAR 64-bit ASCII Fast-Path RFC 3629 UTF-8 Validator
// ============================================================================
struct utf8_validation_result {
    bool        valid       = true;
    std::size_t valid_up_to = 0;
};

[[nodiscard]] inline utf8_validation_result validate_utf8(std::string_view sv) noexcept {
    const auto* p = reinterpret_cast<const std::uint8_t*>(sv.data());
    const std::size_t len = sv.size();
    std::size_t i = 0;

    while (i < len) {
        // SWAR fast-path: skip 8 pure-ASCII bytes per iteration
        while (i + 8 <= len) {
            std::uint64_t word = 0;
            std::memcpy(&word, p + i, 8);
            if ((word & 0x8080808080808080ULL) != 0)
                break;
            i += 8;
        }
        while (i < len && p[i] < 0x80u)
            ++i;
        if (i >= len) break;

        const std::uint8_t b0 = p[i];
        const std::size_t w = kUtf8CharWidth[b0];
        if (w < 2 || i + w > len)
            return { false, i };

        if (w == 2) {
            if ((p[i + 1] & 0xC0u) != 0x80u)
                return { false, i };
            i += 2;
        } else if (w == 3) {
            const std::uint8_t b1 = p[i + 1];
            const std::uint8_t b2 = p[i + 2];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u)
                return { false, i };
            // Reject overlong (E0 80..9F) and UTF-16 surrogates (ED A0..BF)
            if ((b0 == 0xE0u && b1 < 0xA0u) || (b0 == 0xEDu && b1 >= 0xA0u))
                return { false, i };
            i += 3;
        } else { // w == 4
            const std::uint8_t b1 = p[i + 1];
            const std::uint8_t b2 = p[i + 2];
            const std::uint8_t b3 = p[i + 3];
            if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u)
                return { false, i };
            // Reject overlong (F0 80..8F) and > U+10FFFF (F4 90..BF)
            if ((b0 == 0xF0u && b1 < 0x90u) || (b0 == 0xF4u && b1 >= 0x90u))
                return { false, i };
            i += 4;
        }
    }
    return { true, len };
}

// ============================================================================
// 3. Codepoint Decode / Encode & Unicode Character Helpers
// ============================================================================
[[nodiscard]] inline char32_t next_code_point(std::string_view sv, std::size_t& pos) noexcept {
    if (pos >= sv.size()) return 0;
    const auto b0 = static_cast<std::uint8_t>(sv[pos]);
    if (b0 < 0x80u) {
        ++pos;
        return static_cast<char32_t>(b0);
    }
    const std::size_t w = kUtf8CharWidth[b0];
    if (w == 2 && pos + 2 <= sv.size()) {
        const auto b1 = static_cast<std::uint8_t>(sv[pos + 1]);
        if ((b1 & 0xC0u) == 0x80u) {
            pos += 2;
            return static_cast<char32_t>(((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu));
        }
    } else if (w == 3 && pos + 3 <= sv.size()) {
        const auto b1 = static_cast<std::uint8_t>(sv[pos + 1]);
        const auto b2 = static_cast<std::uint8_t>(sv[pos + 2]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            pos += 3;
            return static_cast<char32_t>(((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu));
        }
    } else if (w == 4 && pos + 4 <= sv.size()) {
        const auto b1 = static_cast<std::uint8_t>(sv[pos + 1]);
        const auto b2 = static_cast<std::uint8_t>(sv[pos + 2]);
        const auto b3 = static_cast<std::uint8_t>(sv[pos + 3]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
            pos += 4;
            return static_cast<char32_t>(
                ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu));
        }
    }
    ++pos;
    return U'\uFFFD';
}

inline void encode_utf8(char32_t cp, std::string& out) {
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        encode_utf8(U'\uFFFD', out);
    }
}

// Complete Unicode White_Space property (all 25 codepoints in Unicode 16.0)
[[nodiscard]] inline constexpr bool is_whitespace(char32_t cp) noexcept {
    if (cp == U' ' || (cp >= 0x09u && cp <= 0x0Du)) return true;
    if (cp < 0x80u) return false;
    return cp == 0x0085u || cp == 0x00A0u || cp == 0x1680u ||
           (cp >= 0x2000u && cp <= 0x200Au) ||
           cp == 0x2028u || cp == 0x2029u || cp == 0x202Fu ||
           cp == 0x205Fu || cp == 0x3000u;
}

// Pure cross-platform ASCII <-> Fullwidth Unicode conversion
[[nodiscard]] inline std::string to_fullwidth(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size() * 2);
    std::size_t pos = 0;
    while (pos < utf8.size()) {
        const char32_t cp = next_code_point(utf8, pos);
        if (cp == U' ')
            encode_utf8(0x3000u, out);
        else if (cp >= 0x21u && cp <= 0x7Eu && cp != U'\\')
            encode_utf8(cp + 0xFEE0u, out);
        else
            encode_utf8(cp, out);
    }
    return out;
}

[[nodiscard]] inline std::string to_halfwidth(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    std::size_t pos = 0;
    while (pos < utf8.size()) {
        const char32_t cp = next_code_point(utf8, pos);
        if (cp == 0x3000u)
            out.push_back(' ');
        else if (cp >= 0xFF01u && cp <= 0xFF5Eu)
            out.push_back(static_cast<char>(cp - 0xFEE0u));
        else
            encode_utf8(cp, out);
    }
    return out;
}

// Crochemore-Perrin Two-Way 子串查找 + 64 位字节集合快速跳过（O(n+m) 时间、O(1) 栈空间）
namespace detail {

struct factorization {
    std::size_t crit_pos;
    std::size_t period;
};

template<bool ReverseNeedle>
inline factorization maximal_suffix(const std::uint8_t* needle, std::size_t n, bool order_reverse) noexcept {
    auto at = [&](std::size_t idx) noexcept -> std::uint8_t {
        if constexpr (ReverseNeedle) return needle[n - 1 - idx];
        else                         return needle[idx];
    };
    std::size_t left   = static_cast<std::size_t>(-1);
    std::size_t right  = 0;
    std::size_t offset = 1;
    std::size_t period = 1;
    while (right + offset < n) {
        const std::uint8_t a = at(right + offset);
        const std::uint8_t b = at(left + offset);
        const bool less = order_reverse ? (a > b) : (a < b);
        if (less) {
            right += offset;
            offset = 1;
            period = right - left;
        } else if (a == b) {
            if (offset != period) {
                ++offset;
            } else {
                right += period;
                offset = 1;
            }
        } else {
            left   = right;
            right  = left + 1;
            offset = 1;
            period = 1;
        }
    }
    return { left + 1, period };
}

inline std::uint64_t make_byteset(const std::uint8_t* needle, std::size_t n) noexcept {
    std::uint64_t mask = 0;
    for (std::size_t i = 0; i < n; ++i)
        mask |= (1ULL << (needle[i] & 63u));
    return mask;
}

inline bool byteset_contains(std::uint64_t mask, std::uint8_t b) noexcept {
    return (mask & (1ULL << (b & 63u))) != 0;
}

} // namespace detail

// Forward Two-Way byte search (returns 0-based byte index or `npos`)
[[nodiscard]] inline std::size_t two_way_find(
    const std::uint8_t* hay, std::size_t hay_len,
    const std::uint8_t* needle, std::size_t n) noexcept
{
    if (n == 0) return 0;
    if (n > hay_len) return npos;
    if (n == 1) {
        const void* hit = std::memchr(hay, needle[0], hay_len);
        return hit ? static_cast<std::size_t>(static_cast<const std::uint8_t*>(hit) - hay) : npos;
    }

    const auto f1 = detail::maximal_suffix<false>(needle, n, false);
    const auto f2 = detail::maximal_suffix<false>(needle, n, true);
    const std::size_t crit_pos = (f1.crit_pos >= f2.crit_pos) ? f1.crit_pos : f2.crit_pos;
    std::size_t period         = (f1.crit_pos >= f2.crit_pos) ? f1.period   : f2.period;

    const bool is_long_period = !(crit_pos <= n / 2 && std::memcmp(needle, needle + period, crit_pos) == 0);
    if (is_long_period)
        period = std::max(crit_pos, n - crit_pos) + 1;

    const std::uint64_t byteset = detail::make_byteset(needle, n);
    std::size_t pos    = 0;
    std::size_t memory = 0;

    while (pos + n <= hay_len) {
        // 64-bit Bloom-filter quick reject on window's last byte
        if (!detail::byteset_contains(byteset, hay[pos + n - 1])) {
            pos += n;
            memory = 0;
            continue;
        }

        // Match right half [max(crit_pos, memory) .. n)
        std::size_t i = std::max(crit_pos, memory);
        while (i < n && needle[i] == hay[pos + i])
            ++i;
        if (i < n) {
            pos += (i - crit_pos + 1);
            memory = 0;
            continue;
        }

        // Match left half [memory .. crit_pos) from right to left
        std::size_t j = crit_pos;
        while (j > memory && needle[j - 1] == hay[pos + j - 1])
            --j;
        if (j <= memory)
            return pos;

        pos += period;
        memory = is_long_period ? 0u : (n - period);
    }
    return npos;
}

// Reverse Two-Way byte search (mirrored Crochemore-Perrin, O(n+m) worst-case, returns 0-based index or `npos`)
[[nodiscard]] inline std::size_t two_way_rfind(
    const std::uint8_t* hay, std::size_t hay_len,
    const std::uint8_t* needle, std::size_t n) noexcept
{
    if (n == 0) return hay_len;
    if (n > hay_len) return npos;
    if (n == 1) {
        const std::uint8_t target = needle[0];
        for (std::size_t i = hay_len; i-- > 0; ) {
            if (hay[i] == target) return i;
        }
        return npos;
    }

    const auto f1 = detail::maximal_suffix<true>(needle, n, false);
    const auto f2 = detail::maximal_suffix<true>(needle, n, true);
    const std::size_t crit_pos = (f1.crit_pos >= f2.crit_pos) ? f1.crit_pos : f2.crit_pos;
    std::size_t period         = (f1.crit_pos >= f2.crit_pos) ? f1.period   : f2.period;

    auto nat = [&](std::size_t idx) noexcept -> std::uint8_t { return needle[n - 1 - idx]; };
    bool periodic = (crit_pos <= n / 2);
    for (std::size_t k = 0; periodic && k < crit_pos; ++k) {
        if (nat(k) != nat(k + period)) periodic = false;
    }
    const bool is_long_period = !periodic;
    if (is_long_period)
        period = std::max(crit_pos, n - crit_pos) + 1;

    const std::uint64_t byteset = detail::make_byteset(needle, n);
    // `rpos` is distance from the right end of `hay` (0..hay_len - n)
    std::size_t rpos   = 0;
    std::size_t memory = 0;
    auto hat = [&](std::size_t ridx) noexcept -> std::uint8_t { return hay[hay_len - 1 - ridx]; };

    while (rpos + n <= hay_len) {
        if (!detail::byteset_contains(byteset, hat(rpos + n - 1))) {
            rpos += n;
            memory = 0;
            continue;
        }

        std::size_t i = std::max(crit_pos, memory);
        while (i < n && nat(i) == hat(rpos + i))
            ++i;
        if (i < n) {
            rpos += (i - crit_pos + 1);
            memory = 0;
            continue;
        }

        std::size_t j = crit_pos;
        while (j > memory && nat(j - 1) == hat(rpos + j - 1))
            --j;
        if (j <= memory)
            return hay_len - rpos - n;

        rpos += period;
        memory = is_long_period ? 0u : (n - period);
    }
    return npos;
}

// String-view convenience wrappers (UTF-8 self-synchronizing: matches always land on valid char boundaries!)
[[nodiscard]] inline std::size_t find(std::string_view hay, std::string_view needle, std::size_t start = 0) noexcept {
    if (start > hay.size()) return npos;
    const std::size_t rel = two_way_find(
        reinterpret_cast<const std::uint8_t*>(hay.data() + start), hay.size() - start,
        reinterpret_cast<const std::uint8_t*>(needle.data()), needle.size());
    return (rel == npos) ? npos : (start + rel);
}

[[nodiscard]] inline std::size_t rfind(std::string_view hay, std::string_view needle, std::size_t max_start = npos) noexcept {
    if (needle.empty()) return std::min(max_start, hay.size());
    if (needle.size() > hay.size()) return npos;
    const std::size_t capped_end = (max_start == npos || max_start + needle.size() >= hay.size())
        ? hay.size()
        : (max_start + needle.size());
    return two_way_rfind(
        reinterpret_cast<const std::uint8_t*>(hay.data()), capped_end,
        reinterpret_cast<const std::uint8_t*>(needle.data()), needle.size());
}

// ============================================================================
// 5. Pure Cross-Platform UTF-8 <-> UTF-16 Codecs
// ============================================================================
[[nodiscard]] inline std::u16string u8_to_u16(std::string_view utf8) {
    std::u16string out;
    out.reserve(utf8.size());
    std::size_t pos = 0;
    while (pos < utf8.size()) {
        const char32_t cp = next_code_point(utf8, pos);
        if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char16_t>(cp));
        } else if (cp <= 0x10FFFFu) {
            const std::uint32_t v = static_cast<std::uint32_t>(cp) - 0x10000u;
            out.push_back(static_cast<char16_t>(0xD800u | (v >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00u | (v & 0x3FFu)));
        } else {
            out.push_back(static_cast<char16_t>(0xFFFDu));
        }
    }
    return out;
}

[[nodiscard]] inline std::string u16_to_u8(std::u16string_view u16) {
    std::string out;
    out.reserve(u16.size());
    for (std::size_t i = 0; i < u16.size(); ++i) {
        const std::uint16_t u = static_cast<std::uint16_t>(u16[i]);
        if (u >= 0xD800u && u <= 0xDBFFu && i + 1 < u16.size()) {
            const std::uint16_t lo = static_cast<std::uint16_t>(u16[i + 1]);
            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                encode_utf8(static_cast<char32_t>(0x10000u + (((u - 0xD800u) << 10) | (lo - 0xDC00u))), out);
                ++i;
                continue;
            }
        }
        encode_utf8(static_cast<char32_t>(u), out);
    }
    return out;
}

[[nodiscard]] inline std::string u16le_bytes_to_u8(std::span<const std::uint8_t> raw) {
    const std::size_t units = raw.size() / 2;
    std::u16string tmp;
    tmp.reserve(units);
    for (std::size_t i = 0; i < units; ++i) {
        const std::uint16_t u = static_cast<std::uint16_t>(
            raw[i * 2] | (static_cast<std::uint16_t>(raw[i * 2 + 1]) << 8));
        if (u == 0) break;
        tmp.push_back(static_cast<char16_t>(u));
    }
    return u16_to_u8(tmp);
}

} // namespace edk::text

// ============================================================================
// 6. Symmetric OS-String Bridge (edk::os)
// ============================================================================
namespace edk::os {

inline constexpr std::uint32_t utf8_code_page = 65001;

// OpenEasy's internal runtime and all self-developed UTF-8 libraries use pure UTF-8
// regardless of the Windows process active code page (GetACP()).
[[nodiscard]] inline constexpr std::uint32_t runtime_code_page() noexcept {
    return utf8_code_page;
}

[[nodiscard]] inline constexpr bool is_utf8_runtime() noexcept {
    return runtime_code_page() == utf8_code_page;
}

namespace detail {

[[nodiscard]] inline std::string copy_valid_utf8(std::string_view text) {
    return edk::text::validate_utf8(text).valid ? std::string(text) : std::string{};
}

#ifdef _WIN32

[[nodiscard]] inline std::wstring decode_code_page(std::string_view text, std::uint32_t cp, std::uint32_t flags) {
    if (text.empty() || text.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return {};
    const auto size = static_cast<int>(text.size());
    const int need = win32_nls::MultiByteToWideChar(
        static_cast<unsigned int>(cp), static_cast<unsigned long>(flags), text.data(), size, nullptr, 0);
    if (need <= 0) return {};
    std::wstring out(static_cast<std::size_t>(need), L'\0');
    if (win32_nls::MultiByteToWideChar(
            static_cast<unsigned int>(cp), static_cast<unsigned long>(flags), text.data(), size, out.data(), need) != need)
        return {};
    return out;
}

[[nodiscard]] inline std::string encode_code_page(std::wstring_view text, std::uint32_t cp) {
    if (text.empty() || text.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return {};
    const auto size = static_cast<int>(text.size());
    const int need = win32_nls::WideCharToMultiByte(
        static_cast<unsigned int>(cp), 0ul, text.data(), size, nullptr, 0, nullptr, nullptr);
    if (need <= 0) return {};
    std::string out(static_cast<std::size_t>(need), '\0');
    if (win32_nls::WideCharToMultiByte(
            static_cast<unsigned int>(cp), 0ul, text.data(), size, out.data(), need, nullptr, nullptr) != need)
        return {};
    return out;
}
#endif

} // namespace detail

#ifdef _WIN32
using char_type   = wchar_t;
using string      = std::wstring;
using string_view = std::wstring_view;

// Decode UTF-8 text into a wide OS string. Empty input or malformed UTF-8 yields an empty string.
[[nodiscard]] inline string decode_to_ostring(std::string_view text) {
    return detail::decode_code_page(
        text, utf8_code_page, static_cast<std::uint32_t>(detail::win32_nls::kMbErrInvalidChars));
}

[[nodiscard]] inline std::string decode_to_utf8(std::string_view text) {
    return detail::copy_valid_utf8(text);
}

[[nodiscard]] inline string u8_to_os_string(std::string_view text) {
    auto out = detail::decode_code_page(
        text, utf8_code_page, static_cast<std::uint32_t>(detail::win32_nls::kMbErrInvalidChars));
    if (out.empty() && !text.empty())
        return detail::decode_code_page(text, 936u, 0u);
    return out;
}

[[nodiscard]] inline string u16_to_os_string(std::u16string_view u16) {
    string out(u16.size(), L'\0');
    for (std::size_t i = 0; i < u16.size(); ++i)
        out[i] = static_cast<wchar_t>(u16[i]);
    return out;
}

[[nodiscard]] inline std::string os_string_to_u8(string_view native) {
    return detail::encode_code_page(native, utf8_code_page);
}

[[nodiscard]] inline std::u16string os_string_to_u16(string_view native) {
    std::u16string out(native.size(), u'\0');
    for (std::size_t i = 0; i < native.size(); ++i)
        out[i] = static_cast<char16_t>(native[i]);
    return out;
}

[[nodiscard]] inline std::wstring to_wide(std::string_view text) { return u8_to_os_string(text); }
[[nodiscard]] inline std::string from_wide(std::wstring_view wide) { return os_string_to_u8(wide); }

#else
using char_type   = char;
using string      = std::string;
using string_view = std::string_view;

[[nodiscard]] inline string decode_to_ostring(std::string_view text) { return detail::copy_valid_utf8(text); }
[[nodiscard]] inline std::string decode_to_utf8(std::string_view text) { return decode_to_ostring(text); }
[[nodiscard]] inline string u8_to_os_string(std::string_view utf8) { return string(utf8); }
[[nodiscard]] inline string u16_to_os_string(std::u16string_view u16) { return ::edk::text::u16_to_u8(u16); }
[[nodiscard]] inline std::string os_string_to_u8(string_view native) { return std::string(native); }
[[nodiscard]] inline std::u16string os_string_to_u16(string_view native) { return ::edk::text::u8_to_u16(native); }
#endif

[[nodiscard]] inline string to_os_string(std::string_view text) { return u8_to_os_string(text); }
[[nodiscard]] inline std::string from_os_string(string_view native) { return os_string_to_u8(native); }

[[nodiscard]] inline std::filesystem::path to_path(std::string_view text) {
#ifdef _WIN32
    return std::filesystem::path(u8_to_os_string(text));
#else
    return std::filesystem::path(text);
#endif
}

[[nodiscard]] inline std::string from_path(const std::filesystem::path& p) {
#ifdef _WIN32
    return os_string_to_u8(p.wstring());
#else
    return p.string();
#endif
}

} // namespace edk::os

#endif // EDK_TEXT_HPP
