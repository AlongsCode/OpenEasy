#include "library.hpp"
#include "commobj_internal.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace commobj_detail {

namespace {

// 256-byte ASCII lowercase table (non-ASCII bytes map to themselves).
constexpr std::array<std::uint8_t, 256> make_ascii_lower_table() noexcept {
    std::array<std::uint8_t, 256> tbl{};
    for (std::size_t i = 0; i < 256; ++i) {
        if (i >= static_cast<std::size_t>('A') && i <= static_cast<std::size_t>('Z')) {
            tbl[i] = static_cast<std::uint8_t>(i + 32u);
        } else {
            tbl[i] = static_cast<std::uint8_t>(i);
        }
    }
    return tbl;
}

inline constexpr auto kAsciiLower = make_ascii_lower_table();

[[nodiscard]] bool gbk_eq_ci(const std::uint8_t* a, const std::uint8_t* b, std::size_t n) noexcept {
    std::size_t k = 0u;
    while (k < n) {
        const std::uint8_t ca = a[k];
        const std::uint8_t cb = b[k];
        if (ca >= 0x80u && k + 1u < n) {
            if (ca != cb || a[k + 1u] != b[k + 1u]) {
                return false;
            }
            k += 2u;
        } else {
            if (kAsciiLower[ca] != kAsciiLower[cb]) {
                return false;
            }
            ++k;
        }
    }
    return true;
}

[[nodiscard]] std::size_t find_ci_utf8(
    const std::uint8_t* hay, std::size_t hay_len,
    std::size_t start,
    const std::uint8_t* needle, std::size_t nlen) noexcept
{
    if (nlen == 0u || start > hay_len || nlen > hay_len - start) {
        return edk::text::npos;
    }
    const std::uint8_t last_lo = kAsciiLower[needle[nlen - 1u]];
    if (nlen == 1u) {
        for (std::size_t i = start; i < hay_len; ++i) {
            if (kAsciiLower[hay[i]] == last_lo) {
                return i;
            }
        }
        return edk::text::npos;
    }

    // Boyer-Moore-Horspool on ASCII-lowercased bytes (UTF-8 self-synchronizing).
    std::array<std::size_t, 256> skip{};
    skip.fill(nlen);
    for (std::size_t i = 0u; i + 1u < nlen; ++i) {
        skip[kAsciiLower[needle[i]]] = nlen - 1u - i;
    }

    const std::size_t limit = hay_len - nlen;
    std::size_t pos = start;
    while (pos <= limit) {
        const std::uint8_t tail_lo = kAsciiLower[hay[pos + nlen - 1u]];
        if (tail_lo == last_lo) {
            std::size_t k = nlen - 1u;
            while (k > 0u && kAsciiLower[hay[pos + k - 1u]] == kAsciiLower[needle[k - 1u]]) {
                --k;
            }
            if (k == 0u) {
                return pos;
            }
        }
        pos += skip[tail_lo];
    }
    return edk::text::npos;
}

[[nodiscard]] std::size_t rfind_ci_utf8(
    const std::uint8_t* hay, std::size_t end_excl,
    const std::uint8_t* needle, std::size_t nlen) noexcept
{
    if (nlen == 0u || nlen > end_excl) {
        return edk::text::npos;
    }
    const std::uint8_t first_lo = kAsciiLower[needle[0]];
    if (nlen == 1u) {
        for (std::size_t i = end_excl; i-- > 0u; ) {
            if (kAsciiLower[hay[i]] == first_lo) {
                return i;
            }
        }
        return edk::text::npos;
    }

    // Mirrored Boyer-Moore-Horspool scanning right-to-left.
    std::array<std::size_t, 256> skip{};
    skip.fill(nlen);
    for (std::size_t i = nlen - 1u; i > 0u; --i) {
        skip[kAsciiLower[needle[i]]] = i;
    }

    std::size_t pos = end_excl - nlen;
    for (;;) {
        const std::uint8_t head_lo = kAsciiLower[hay[pos]];
        if (head_lo == first_lo) {
            std::size_t k = 1u;
            while (k < nlen && kAsciiLower[hay[pos + k]] == kAsciiLower[needle[k]]) {
                ++k;
            }
            if (k == nlen) {
                return pos;
            }
        }
        const std::size_t step = skip[head_lo];
        if (pos < step) {
            return edk::text::npos;
        }
        pos -= step;
    }
}

[[nodiscard]] std::size_t find_ci_gbk(
    const std::uint8_t* hay, std::size_t hay_len,
    std::size_t start,
    const std::uint8_t* needle, std::size_t nlen) noexcept
{
    if (nlen == 0u || start > hay_len || nlen > hay_len - start) {
        return edk::text::npos;
    }
    const std::size_t limit = hay_len - nlen;
    const std::uint8_t n0 = needle[0];
    const std::uint8_t n0_lo = kAsciiLower[n0];

    std::size_t p = start;
    while (p <= limit) {
        const std::uint8_t c = hay[p];
        if (c >= 0x80u && p + 1u < hay_len) {
            if (c == n0 && gbk_eq_ci(hay + p, needle, nlen)) {
                return p;
            }
            p += 2u;
        } else {
            if (kAsciiLower[c] == n0_lo && gbk_eq_ci(hay + p, needle, nlen)) {
                return p;
            }
            ++p;
        }
    }
    return edk::text::npos;
}

[[nodiscard]] std::size_t rfind_ci_gbk(
    const std::uint8_t* hay, std::size_t end_excl,
    const std::uint8_t* needle, std::size_t nlen) noexcept
{
    if (nlen == 0u || nlen > end_excl) {
        return edk::text::npos;
    }
    const std::size_t limit = end_excl - nlen;
    const std::uint8_t n0 = needle[0];
    const std::uint8_t n0_lo = kAsciiLower[n0];

    std::size_t last_hit = edk::text::npos;
    std::size_t p = 0u;
    while (p <= limit) {
        const std::uint8_t c = hay[p];
        if (c >= 0x80u && p + 1u < end_excl) {
            if (c == n0 && gbk_eq_ci(hay + p, needle, nlen)) {
                last_hit = p;
            }
            p += 2u;
        } else {
            if (kAsciiLower[c] == n0_lo && gbk_eq_ci(hay + p, needle, nlen)) {
                last_hit = p;
            }
            ++p;
        }
    }
    return last_hit;
}

} // namespace

// ============================================================================
// High-Speed Forward & Reverse Search (Case-Sensitive & Case-Insensitive)
// ============================================================================
std::size_t find_bytes(
    const std::uint8_t* hay, std::size_t hay_len,
    std::size_t start,
    const std::uint8_t* needle, std::size_t nlen,
    bool case_sensitive) noexcept
{
    if (nlen == 0u || start > hay_len || nlen > hay_len - start) {
        return edk::text::npos;
    }
    if (case_sensitive) {
        const std::size_t rel = edk::text::two_way_find(hay + start, hay_len - start, needle, nlen);
        return (rel == edk::text::npos) ? edk::text::npos : (start + rel);
    }
    if (edk::os::is_utf8_runtime()) {
        return find_ci_utf8(hay, hay_len, start, needle, nlen);
    }
    return find_ci_gbk(hay, hay_len, start, needle, nlen);
}

std::size_t rfind_bytes(
    const std::uint8_t* hay, std::size_t end_excl,
    const std::uint8_t* needle, std::size_t nlen,
    bool case_sensitive) noexcept
{
    if (nlen == 0u || nlen > end_excl) {
        return edk::text::npos;
    }
    if (case_sensitive) {
        return edk::text::two_way_rfind(hay, end_excl, needle, nlen);
    }
    if (edk::os::is_utf8_runtime()) {
        return rfind_ci_utf8(hay, end_excl, needle, nlen);
    }
    return rfind_ci_gbk(hay, end_excl, needle, nlen);
}

// ============================================================================
// Single-Pass O(n) ReplaceSub Engine (shared by RapidString & RapidBinary)
// ============================================================================
template <bool IsString>
std::int32_t replace_sub_impl(
    RapidBuffer<IsString>& obj,
    std::span<const std::uint8_t> needle,
    std::span<const std::uint8_t> replacement,
    std::int32_t start_idx,
    std::int32_t max_count,
    bool case_sensitive)
{
    if (needle.empty() || obj.len <= 0 || start_idx < 0 || start_idx >= obj.len || max_count == 0) {
        return 0;
    }

    const auto hay_len = static_cast<std::size_t>(obj.len);
    const std::size_t nlen = needle.size();
    const std::size_t rlen = replacement.size();

    // First match check: zero allocations if nothing matches.
    std::size_t first = find_bytes(obj.data, hay_len, static_cast<std::size_t>(start_idx),
                                   needle.data(), nlen, case_sensitive);
    if (first == edk::text::npos) {
        return 0;
    }

    // Guard aliasing of needle / replacement into obj.data.
    std::vector<std::uint8_t> needle_copy;
    if (obj.is_aliased(needle.data(), nlen)) {
        needle_copy.assign(needle.begin(), needle.end());
        needle = needle_copy;
    }
    std::vector<std::uint8_t> rep_copy;
    if (rlen > 0u && obj.is_aliased(replacement.data(), rlen)) {
        rep_copy.assign(replacement.begin(), replacement.end());
        replacement = rep_copy;
    }

    // Fast path: equal-length replacement mutates strictly in-place, 0 allocations.
    if (nlen == rlen) {
        std::int32_t count = 0;
        std::size_t pos = first;
        while (pos != edk::text::npos) {
            if (rlen > 0u) {
                std::memcpy(obj.data + pos, replacement.data(), rlen);
            }
            ++count;
            if (max_count > 0 && count >= max_count) {
                break;
            }
            pos = find_bytes(obj.data, hay_len, pos + nlen, needle.data(), nlen, case_sensitive);
        }
        return count;
    }

    // Collect match offsets in a single forward pass.
    std::vector<std::size_t> hits;
    hits.reserve(16u);
    std::size_t pos = first;
    while (pos != edk::text::npos) {
        hits.push_back(pos);
        if (max_count > 0 && static_cast<std::int32_t>(hits.size()) >= max_count) {
            break;
        }
        pos = find_bytes(obj.data, hay_len, pos + nlen, needle.data(), nlen, case_sensitive);
    }

    const std::size_t num_hits = hits.size();
    std::size_t new_len = hay_len;
    if (rlen > nlen) {
        const std::size_t delta = rlen - nlen;
        if (hay_len > kHardMaxBytes || num_hits > (kHardMaxBytes - hay_len) / delta) {
            return 0;
        }
        new_len = hay_len + num_hits * delta;
    } else {
        new_len = hay_len - num_hits * (nlen - rlen);
    }

    // Fast path: shrinking replacement can compact strictly in-place!
    if (rlen < nlen) {
        std::size_t read_pos  = hits[0];
        std::size_t write_pos = hits[0];
        for (std::size_t i = 0; i < num_hits; ++i) {
            const std::size_t h = hits[i];
            const std::size_t gap = h - read_pos;
            if (gap > 0u) {
                std::memmove(obj.data + write_pos, obj.data + read_pos, gap);
                write_pos += gap;
            }
            if (rlen > 0u) {
                std::memcpy(obj.data + write_pos, replacement.data(), rlen);
                write_pos += rlen;
            }
            read_pos = h + nlen;
        }
        const std::size_t tail = hay_len - read_pos;
        if (tail > 0u) {
            std::memmove(obj.data + write_pos, obj.data + read_pos, tail);
            write_pos += tail;
        }
        obj.len = static_cast<std::int32_t>(write_pos);
        if constexpr (IsString) {
            obj.data[write_pos] = 0u;
        }
        return static_cast<std::int32_t>(num_hits);
    }

    // Growing replacement: stream into a fresh buffer, then swap into obj.
    std::vector<std::uint8_t> out(new_len);
    std::size_t read_pos  = 0u;
    std::size_t write_pos = 0u;
    for (std::size_t h : hits) {
        const std::size_t gap = h - read_pos;
        if (gap > 0u) {
            std::memcpy(out.data() + write_pos, obj.data + read_pos, gap);
            write_pos += gap;
        }
        if (rlen > 0u) {
            std::memcpy(out.data() + write_pos, replacement.data(), rlen);
            write_pos += rlen;
        }
        read_pos = h + nlen;
    }
    const std::size_t tail = hay_len - read_pos;
    if (tail > 0u) {
        std::memcpy(out.data() + write_pos, obj.data + read_pos, tail);
        write_pos += tail;
    }

    if (!obj.assign_bytes(out.data(), write_pos)) {
        return 0;
    }
    return static_cast<std::int32_t>(num_hits);
}

template std::int32_t replace_sub_impl<true>(
    RapidBuffer<true>& obj,
    std::span<const std::uint8_t> needle,
    std::span<const std::uint8_t> replacement,
    std::int32_t start_idx,
    std::int32_t max_count,
    bool case_sensitive);

template std::int32_t replace_sub_impl<false>(
    RapidBuffer<false>& obj,
    std::span<const std::uint8_t> needle,
    std::span<const std::uint8_t> replacement,
    std::int32_t start_idx,
    std::int32_t max_count,
    bool case_sensitive);

} // namespace commobj_detail
