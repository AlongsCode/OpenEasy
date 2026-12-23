#pragma once

#include "ecalc_core.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

// ============================================================================
// Arbitrary-Precision Decimal Engine (`UnlNum` / 类型 9「大数」)
// ============================================================================
// Internal representation:
//   - Base B = 10^9 limbs (`uint32_t`, 9 decimal digits per limb).
//   - `int_`:  LSB-first base-10^9 limbs; invariant: non-empty, no high 0 limbs
//              except `{0}` when the integer part is zero.
//   - `frac_`: MSB-first base-10^9 limbs (`frac_[0]` holds 10^-1..10^-9, etc.);
//              invariant: no trailing zero limbs (`!frac_.empty() => frac_.back() != 0`).
//   - `has_zero_frac_`: tracks explicit all-zero fractional part (e.g., `"0.0"`,
//              `"1.000"`) so `HasFloat()` returns true until `KillBackZero()` /
//              `KillFloatNum()` is called, while comparisons remain mathematically exact.
//   - Multiplication uses cache-friendly schoolbook for small operands and
//     Karatsuba O(n^1.585) for large operands.
//   - Division & modulo use base-10^9 Knuth Algorithm D (O(n*m) in limbs).
//   - Power uses O(log e) binary exponentiation.
//   - Trigonometry uses degree reduction mod 360 -> [0, 45] deg + arbitrary-precision
//     pi (constexpr 220-digit fast table + Machin's formula) + fixed-point Taylor series.
// ============================================================================

class UnlNum {
public:
    static constexpr std::uint32_t kBase       = 1'000'000'000u;
    static constexpr std::size_t   kBaseDigits = 9u;
    static constexpr std::array<std::uint32_t, 10> kPow10 = {
        1u,
        10u,
        100u,
        1'000u,
        10'000u,
        100'000u,
        1'000'000u,
        10'000'000u,
        100'000'000u,
        1'000'000'000u,
    };

    // Safety caps to guard against accidental OOM or CPU-DoS on hostile arguments.
    static constexpr std::size_t  kMaxPowDigits       = 10'000'000u;
    static constexpr std::int32_t kNegPowDefaultPrec  = 20;
    static constexpr std::int32_t kMaxDivPrec         = 1'000'000;
    static constexpr std::int32_t kMaxTrigPrec        = 50'000;
    static constexpr std::size_t  kMaxImportFileBytes = 64u * 1024u * 1024u;

    UnlNum() : neg_(false), int_(1u, 0u), frac_{}, has_zero_frac_(false) {}

    [[nodiscard]] static UnlNum zero() { return UnlNum{}; }

    [[nodiscard]] static UnlNum one() {
        UnlNum r;
        r.int_[0] = 1u;
        return r;
    }

    [[nodiscard]] static UnlNum from_uint64(std::uint64_t v) {
        UnlNum r;
        r.int_.clear();
        if (v == 0u) {
            r.int_.push_back(0u);
            return r;
        }
        while (v > 0u) {
            r.int_.push_back(static_cast<std::uint32_t>(v % kBase));
            v /= kBase;
        }
        return r;
    }

    [[nodiscard]] static UnlNum from_int64(std::int64_t v) {
        if (v >= 0) {
            return from_uint64(static_cast<std::uint64_t>(v));
        }
        // Safe unsigned negation for INT64_MIN.
        const std::uint64_t mag = ~static_cast<std::uint64_t>(v) + 1u;
        UnlNum r = from_uint64(mag);
        r.neg_ = true;
        return r;
    }

    void reset_zero() noexcept {
        neg_ = false;
        int_.assign(1u, 0u);
        frac_.clear();
        has_zero_frac_ = false;
    }

    // ------------------------------------------------------------------------
    // Predicates & Inspection (70..74, 82..84)
    // ------------------------------------------------------------------------

    [[nodiscard]] bool is_zero() const noexcept {
        return int_.size() == 1u && int_[0] == 0u && frac_.empty();
    }

    // Command 82「取符号」: true for positive or 0, false for negative.
    [[nodiscard]] bool get_signal() const noexcept {
        return !neg_;
    }

    // Command 83「是否有小数」
    [[nodiscard]] bool has_float() const noexcept {
        return !frac_.empty() || has_zero_frac_;
    }

    // Command 72「取整数长度」
    [[nodiscard]] std::int32_t int_str_len() const noexcept {
        if (int_.empty()) {
            return 1;
        }
        const std::size_t top_digits = count_digits_u32(int_.back());
        const std::size_t total = (int_.size() - 1u) * kBaseDigits + top_digits;
        return clamp_to_i32(total);
    }

    // Command 73「取小数长度」(trailing zeros excluded)
    [[nodiscard]] std::int32_t float_str_len() const noexcept {
        if (frac_.empty()) {
            return 0;
        }
        const std::size_t last_sig = count_frac_limb_sig_digits(frac_.back());
        const std::size_t total = (frac_.size() - 1u) * kBaseDigits + last_sig;
        return clamp_to_i32(total);
    }

    // Command 71「取长度」: exact length of `export_string()`
    [[nodiscard]] std::int32_t str_len() const noexcept {
        std::size_t total = static_cast<std::size_t>(int_str_len());
        if (!frac_.empty()) {
            total += 1u + static_cast<std::size_t>(float_str_len());
        }
        if (neg_) {
            total += 1u;
        }
        return clamp_to_i32(total);
    }

    // Command 74「取字符」: 1-based index into canonical `export_string()`.
    // Out-of-range returns ASCII space `' '` (0x20), matching original `GetAnyChar`.
    [[nodiscard]] std::uint8_t get_any_char(std::int32_t pos_1based) const noexcept {
        if (pos_1based < 1) {
            return static_cast<std::uint8_t>(' ');
        }
        std::size_t idx = static_cast<std::size_t>(pos_1based - 1);
        if (neg_) {
            if (idx == 0u) {
                return static_cast<std::uint8_t>('-');
            }
            --idx;
        }

        const std::size_t ilen = static_cast<std::size_t>(int_str_len());
        if (idx < ilen) {
            const std::size_t top_digits = count_digits_u32(int_.back());
            if (idx < top_digits) {
                const std::size_t shift = top_digits - 1u - idx;
                return static_cast<std::uint8_t>('0' + (int_.back() / kPow10[shift]) % 10u);
            }
            const std::size_t rem = idx - top_digits;
            const std::size_t limb_from_top = 1u + rem / kBaseDigits;
            const std::size_t digit_in_limb = rem % kBaseDigits;
            const std::uint32_t limb = int_[int_.size() - 1u - limb_from_top];
            return static_cast<std::uint8_t>('0' + (limb / kPow10[kBaseDigits - 1u - digit_in_limb]) % 10u);
        }

        if (frac_.empty()) {
            return static_cast<std::uint8_t>(' ');
        }
        idx -= ilen;
        if (idx == 0u) {
            return static_cast<std::uint8_t>('.');
        }
        --idx;

        const std::size_t flen = static_cast<std::size_t>(float_str_len());
        if (idx >= flen) {
            return static_cast<std::uint8_t>(' ');
        }
        const std::size_t limb_idx = idx / kBaseDigits;
        const std::size_t digit_in_limb = idx % kBaseDigits;
        const std::uint32_t limb = frac_[limb_idx];
        return static_cast<std::uint8_t>('0' + (limb / kPow10[kBaseDigits - 1u - digit_in_limb]) % 10u);
    }

    // ------------------------------------------------------------------------
    // Import / Export (65..69, 70, 75..80)
    // ------------------------------------------------------------------------

    // Command 67「导入文本」
    bool import_string(std::string_view sv) {
        if (!validate_decimal_string(sv)) {
            reset_zero();
            return false;
        }
        return parse_validated_decimal(sv);
    }

    // Command 68「导出文本」
    [[nodiscard]] std::string export_string() const {
        std::string out;
        out.reserve(static_cast<std::size_t>(str_len()));

        if (neg_) {
            out.push_back('-');
        }

        // Most-significant integer limb without leading zeros.
        append_u32_unpadded(out, int_.back());
        // Lower integer limbs, 9 zero-padded digits each.
        for (std::size_t i = int_.size() - 1u; i-- > 0u; ) {
            append_u32_padded9(out, int_[i]);
        }

        if (!frac_.empty()) {
            out.push_back('.');
            const std::size_t n = frac_.size();
            for (std::size_t i = 0u; i + 1u < n; ++i) {
                append_u32_padded9(out, frac_[i]);
            }
            append_u32_padded9(out, frac_.back());
            while (!out.empty() && out.back() == '0') {
                out.pop_back();
            }
            if (!out.empty() && out.back() == '.') {
                out.pop_back();
            }
        }
        return out;
    }

    // Command 65「导入文本文件」
    bool import_txt_file(std::string_view path_sv, bool ignore_illegal) {
        if (path_sv.empty()) {
            reset_zero();
            return false;
        }
        const std::filesystem::path p = edk::os::to_path(path_sv);
        std::ifstream ifs(p, std::ios::binary);
        if (!ifs.is_open()) {
            reset_zero();
            return false;
        }

        std::string filtered;
        std::array<char, 65536> buf{};
        std::size_t total_read = 0u;
        int dot_count = 0;
        int minus_count = 0;

        while (ifs) {
            ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
            const std::streamsize got = ifs.gcount();
            if (got <= 0) {
                break;
            }
            const std::size_t chunk = static_cast<std::size_t>(got);
            if (chunk > kMaxImportFileBytes - total_read) {
                reset_zero();
                return false;
            }
            total_read += chunk;
            for (std::streamsize i = 0; i < got; ++i) {
                const char c = buf[static_cast<std::size_t>(i)];
                if (c >= '0' && c <= '9') {
                    filtered.push_back(c);
                } else if (c == '.') {
                    if (++dot_count > 1) {
                        reset_zero();
                        return false;
                    }
                    filtered.push_back(c);
                } else if (c == '-') {
                    if (++minus_count > 1) {
                        reset_zero();
                        return false;
                    }
                    filtered.push_back(c);
                } else if (!ignore_illegal) {
                    reset_zero();
                    return false;
                }
            }
        }
        if (ifs.bad()) {
            reset_zero();
            return false;
        }
        return import_string(filtered);
    }

    // Command 66「导出文本文件」
    [[nodiscard]] bool export_txt_file(std::string_view path_sv, bool overwrite) const {
        if (path_sv.empty()) {
            return false;
        }
        const std::filesystem::path p = edk::os::to_path(path_sv);
        if (!overwrite) {
            std::error_code ec;
            if (std::filesystem::exists(p, ec) && !ec) {
                return false;
            }
        }
        std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        const std::string text = export_string();
        if (!text.empty()) {
            ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
        }
        ofs.flush();
        return ofs.good();
    }

    // Command 69「导入数字」: supports all Easy Language numeric types & scientific float/double.
    bool import_mdata(const abi::mdata_inf* slot) {
        if (!slot) {
            reset_zero();
            return false;
        }
        const abi::data_type_t raw_dt = slot->m_dtDataType;
        const bool is_var = (raw_dt & abi::dt_is_var) != 0u;
        const abi::data_type_t base_dt = raw_dt & ~abi::dt_is_var;

        switch (base_dt) {
        case abi::sdt_byte: {
            const std::uint8_t v = is_var ? (slot->m_pByte ? *slot->m_pByte : 0u) : slot->m_byte;
            *this = from_uint64(v);
            return true;
        }
        case abi::sdt_short: {
            const std::int16_t v = is_var ? (slot->m_pShort ? *slot->m_pShort : 0) : slot->m_short;
            *this = from_int64(v);
            return true;
        }
        case abi::sdt_uint16: {
            const std::uint16_t v = is_var ? (slot->m_pUInt16 ? *slot->m_pUInt16 : 0u) : slot->m_uint16;
            *this = from_uint64(v);
            return true;
        }
        case abi::sdt_int: {
            const std::int32_t v = is_var ? (slot->m_pInt ? *slot->m_pInt : 0) : slot->m_int;
            *this = from_int64(v);
            return true;
        }
        case abi::sdt_uint32: {
            const std::uint32_t v = is_var ? (slot->m_pUInt ? *slot->m_pUInt : 0u) : slot->m_uint;
            *this = from_uint64(v);
            return true;
        }
        case abi::sdt_int64: {
            const std::int64_t v = is_var ? (slot->m_pInt64 ? *slot->m_pInt64 : 0) : slot->m_int64;
            *this = from_int64(v);
            return true;
        }
        case abi::sdt_uint64: {
            const std::uint64_t v = is_var ? (slot->m_pUInt64 ? *slot->m_pUInt64 : 0u) : slot->m_uint64;
            *this = from_uint64(v);
            return true;
        }
        case abi::sdt_float: {
            const float v = is_var ? (slot->m_pFloat ? *slot->m_pFloat : 0.0f) : slot->m_float;
            return import_floating(v);
        }
        case abi::sdt_double: {
            const double v = is_var ? (slot->m_pDouble ? *slot->m_pDouble : 0.0) : slot->m_double;
            return import_floating(v);
        }
        default:
            reset_zero();
            return false;
        }
    }

    // Exact type classification (Command 70「取类型」) & typed exports (75..80)
    // 0: 非任何类型, 1: 字节型, 2: 短整数型, 3: 整数型, 4: 长整数型, 5: 小数型, 6: 双精度小数型
    [[nodiscard]] bool is_int8() const noexcept {
        if (has_float()) return false;
        if (is_zero()) return true;
        return !neg_ && int_.size() == 1u && int_[0] <= 255u;
    }

    [[nodiscard]] bool is_int16() const noexcept {
        if (has_float()) return false;
        if (is_zero()) return true;
        if (int_.size() != 1u) return false;
        return neg_ ? (int_[0] <= 32768u) : (int_[0] <= 32767u);
    }

    [[nodiscard]] bool is_int32() const noexcept {
        if (has_float()) return false;
        if (is_zero()) return true;
        std::uint64_t mag = 0u;
        if (!try_int_mag_u64(mag)) return false;
        return neg_ ? (mag <= 2147483648ULL) : (mag <= 2147483647ULL);
    }

    [[nodiscard]] bool is_int64() const noexcept {
        if (has_float()) return false;
        if (is_zero()) return true;
        std::uint64_t mag = 0u;
        if (!try_int_mag_u64(mag)) return false;
        return neg_ ? (mag <= 9223372036854775808ULL) : (mag <= 9223372036854775807ULL);
    }

    [[nodiscard]] bool is_float32() const noexcept {
        if (is_zero()) return true;
        double d = 0.0;
        if (!try_to_double_exact_range(d)) return false;
        const double ad = std::fabs(d);
        constexpr double kFltMax = static_cast<double>((std::numeric_limits<float>::max)());
        constexpr double kFltTrueMin = static_cast<double>(std::numeric_limits<float>::denorm_min());
        return ad >= kFltTrueMin && ad <= kFltMax;
    }

    [[nodiscard]] bool is_float64() const noexcept {
        if (is_zero()) return true;
        double d = 0.0;
        return try_to_double_exact_range(d);
    }

    [[nodiscard]] std::int32_t get_num_format() const noexcept {
        if (is_int8())    return 1;
        if (is_int16())   return 2;
        if (is_int32())   return 3;
        if (is_int64())   return 4;
        if (is_float32()) return 5;
        if (is_float64()) return 6;
        return 0;
    }

    [[nodiscard]] std::uint8_t export_int8() const noexcept {
        if (!is_int8()) return 0u;
        return static_cast<std::uint8_t>(int_[0]);
    }

    [[nodiscard]] std::int16_t export_int16() const noexcept {
        if (!is_int16()) return 0;
        if (is_zero()) return 0;
        const std::int32_t v = static_cast<std::int32_t>(int_[0]);
        return static_cast<std::int16_t>(neg_ ? -v : v);
    }

    [[nodiscard]] std::int32_t export_int32() const noexcept {
        if (!is_int32()) return 0;
        if (is_zero()) return 0;
        std::uint64_t mag = 0u;
        (void)try_int_mag_u64(mag);
        if (!neg_) {
            return static_cast<std::int32_t>(mag);
        }
        return static_cast<std::int32_t>(~mag + 1u);
    }

    [[nodiscard]] std::int64_t export_int64() const noexcept {
        if (!is_int64()) return 0;
        if (is_zero()) return 0;
        std::uint64_t mag = 0u;
        (void)try_int_mag_u64(mag);
        if (!neg_) {
            return static_cast<std::int64_t>(mag);
        }
        return static_cast<std::int64_t>(~mag + 1u);
    }

    [[nodiscard]] float export_float() const noexcept {
        if (is_zero()) return 0.0f;
        double d = 0.0;
        if (!try_to_double_exact_range(d)) return 0.0f;
        const double ad = std::fabs(d);
        constexpr double kFltMax = static_cast<double>((std::numeric_limits<float>::max)());
        constexpr double kFltTrueMin = static_cast<double>(std::numeric_limits<float>::denorm_min());
        if (ad < kFltTrueMin || ad > kFltMax) return 0.0f;
        return static_cast<float>(d);
    }

    [[nodiscard]] double export_double() const noexcept {
        if (is_zero()) return 0.0;
        double d = 0.0;
        return try_to_double_exact_range(d) ? d : 0.0;
    }

    // ------------------------------------------------------------------------
    // Comparisons (85..89): exact mathematical order (-10 < -5, 1.5 == 1.50, -0 == +0)
    // ------------------------------------------------------------------------

    [[nodiscard]] int compare(const UnlNum& rhs) const noexcept {
        const bool lz = is_zero();
        const bool rz = rhs.is_zero();
        if (lz && rz) return 0;
        if (lz) return rhs.neg_ ? 1 : -1;
        if (rz) return neg_ ? -1 : 1;
        if (neg_ != rhs.neg_) {
            return neg_ ? -1 : 1;
        }
        const int mag_cmp = compare_abs(*this, rhs);
        return neg_ ? -mag_cmp : mag_cmp;
    }

    [[nodiscard]] bool operator==(const UnlNum& rhs) const noexcept { return compare(rhs) == 0; }
    [[nodiscard]] bool operator>(const UnlNum& rhs) const noexcept  { return compare(rhs) > 0; }
    [[nodiscard]] bool operator<(const UnlNum& rhs) const noexcept  { return compare(rhs) < 0; }
    [[nodiscard]] bool operator>=(const UnlNum& rhs) const noexcept { return compare(rhs) >= 0; }
    [[nodiscard]] bool operator<=(const UnlNum& rhs) const noexcept { return compare(rhs) <= 0; }

    // ------------------------------------------------------------------------
    // Part Extraction & In-Place Modifiers (90, 91, 99, 100, 102..104)
    // ------------------------------------------------------------------------

    // Command 90「取整数」
    [[nodiscard]] UnlNum int_part() const {
        UnlNum r;
        r.int_ = int_;
        r.neg_ = neg_ && !(int_.size() == 1u && int_[0] == 0u);
        return r;
    }

    // Command 91「取小数」: never mutates *this; preserves sign when frac non-zero.
    [[nodiscard]] UnlNum float_part() const {
        if (frac_.empty()) {
            return zero();
        }
        UnlNum r;
        r.int_.assign(1u, 0u);
        r.frac_ = frac_;
        r.neg_ = neg_;
        return r;
    }

    // Command 99「取绝对值」
    [[nodiscard]] UnlNum abs() const {
        UnlNum r = *this;
        r.neg_ = false;
        return r;
    }

    // Command 100「负」: mutates in place and returns true.
    bool negate_inplace() noexcept {
        if (is_zero()) {
            neg_ = false;
        } else {
            neg_ = !neg_;
        }
        return true;
    }

    // Command 102「清除小数」
    bool kill_float_inplace() noexcept {
        frac_.clear();
        has_zero_frac_ = false;
        if (is_zero()) {
            neg_ = false;
        }
        return true;
    }

    // Command 103「清除整数」
    bool kill_int_inplace() noexcept {
        int_.assign(1u, 0u);
        if (is_zero()) {
            neg_ = false;
        }
        return true;
    }

    // Command 104「清除尾导零」
    bool kill_back_zero_inplace() noexcept {
        trim_frac();
        has_zero_frac_ = false;
        if (is_zero()) {
            neg_ = false;
        }
        return true;
    }

    // ------------------------------------------------------------------------
    // Arithmetic (92..98, 101)
    // ------------------------------------------------------------------------

    // Command 92「加」
    [[nodiscard]] UnlNum add(const UnlNum& rhs) const {
        if (is_zero()) {
            UnlNum r = rhs;
            r.has_zero_frac_ = false;
            if (r.is_zero()) r.neg_ = false;
            return r;
        }
        if (rhs.is_zero()) {
            UnlNum r = *this;
            r.has_zero_frac_ = false;
            if (r.is_zero()) r.neg_ = false;
            return r;
        }
        if (neg_ == rhs.neg_) {
            UnlNum r = add_abs(*this, rhs);
            r.neg_ = neg_ && !r.is_zero();
            return r;
        }
        const int c = compare_abs(*this, rhs);
        if (c == 0) {
            return zero();
        }
        if (c > 0) {
            UnlNum r = sub_abs(*this, rhs);
            r.neg_ = neg_ && !r.is_zero();
            return r;
        }
        UnlNum r = sub_abs(rhs, *this);
        r.neg_ = rhs.neg_ && !r.is_zero();
        return r;
    }

    // Command 93「减」
    [[nodiscard]] UnlNum sub(const UnlNum& rhs) const {
        if (rhs.is_zero()) {
            UnlNum r = *this;
            r.has_zero_frac_ = false;
            if (r.is_zero()) r.neg_ = false;
            return r;
        }
        if (is_zero()) {
            UnlNum r = rhs;
            r.has_zero_frac_ = false;
            r.neg_ = !rhs.neg_;
            return r;
        }
        if (neg_ != rhs.neg_) {
            UnlNum r = add_abs(*this, rhs);
            r.neg_ = neg_ && !r.is_zero();
            return r;
        }
        const int c = compare_abs(*this, rhs);
        if (c == 0) {
            return zero();
        }
        if (c > 0) {
            UnlNum r = sub_abs(*this, rhs);
            r.neg_ = neg_ && !r.is_zero();
            return r;
        }
        UnlNum r = sub_abs(rhs, *this);
        r.neg_ = !neg_ && !r.is_zero();
        return r;
    }

    // Command 94「乘」
    [[nodiscard]] UnlNum mul(const UnlNum& rhs) const {
        if (is_zero() || rhs.is_zero()) {
            return zero();
        }
        const std::size_t fa = frac_.size();
        const std::size_t fb = rhs.frac_.size();
        Big a_big = to_scaled_big(*this);
        Big b_big = to_scaled_big(rhs);
        Big prod = big_mul(a_big, b_big);
        return from_scaled_big(std::move(prod), fa + fb, neg_ != rhs.neg_);
    }

    // Command 95「除」: truncates quotient toward zero to `prec` decimal places.
    [[nodiscard]] UnlNum div(const UnlNum& rhs, std::int32_t prec) const {
        if (prec < 0 || prec > kMaxDivPrec || is_zero() || rhs.is_zero()) {
            return zero();
        }
        const std::size_t p = static_cast<std::size_t>(prec);
        const std::size_t fa = frac_.size();
        const std::size_t fb = rhs.frac_.size();
        const std::int64_t shift = static_cast<std::int64_t>(p)
            + static_cast<std::int64_t>(kBaseDigits)
                * (static_cast<std::int64_t>(fb) - static_cast<std::int64_t>(fa));
        const std::uint64_t abs_shift = (shift >= 0)
            ? static_cast<std::uint64_t>(shift)
            : static_cast<std::uint64_t>(-shift);
        if (abs_shift > kMaxPowDigits) {
            return zero();
        }

        Big a_big = to_scaled_big(*this);
        Big b_big = to_scaled_big(rhs);

        Big q;
        if (shift >= 0) {
            Big num = big_mul_pow10(a_big, static_cast<std::size_t>(shift));
            q = big_divmod(num, b_big).first;
        } else {
            Big den = big_mul_pow10(b_big, static_cast<std::size_t>(-shift));
            q = big_divmod(a_big, den).first;
        }
        return from_decimal_scaled_big(std::move(q), p, neg_ != rhs.neg_);
    }

    // Command 96「整除」: truncates quotient toward zero.
    [[nodiscard]] UnlNum div_exact(const UnlNum& rhs) const {
        return div(rhs, 0);
    }

    // Command 97「求余」: `a - div_exact(a, b) * b` computed in one division.
    [[nodiscard]] UnlNum mod(const UnlNum& rhs) const {
        if (is_zero()) {
            return zero();
        }
        if (rhs.is_zero()) {
            // Parity with original `UnlNumMod`: `a - 0*0 == a`.
            UnlNum r = *this;
            r.has_zero_frac_ = false;
            return r;
        }
        const std::size_t fa = frac_.size();
        const std::size_t fb = rhs.frac_.size();
        const std::size_t fmax = (fa > fb) ? fa : fb;

        Big a_big = to_scaled_big(*this);
        Big b_big = to_scaled_big(rhs);
        if (fa < fmax) {
            a_big = big_lshift_limbs(a_big, fmax - fa);
        } else if (fb < fmax) {
            b_big = big_lshift_limbs(b_big, fmax - fb);
        }

        Big rem = big_divmod(a_big, b_big).second;
        return from_scaled_big(std::move(rem), fmax, neg_);
    }

    // Command 98「求次方」: binary exponentiation using integer part of `exp`.
    // `x^0 = 1`; for negative integer exp: `0` if base==0 else `1 / base^|exp|` (20-digit default prec).
    [[nodiscard]] UnlNum pow(const UnlNum& exp) const {
        const bool exp_int_zero = (exp.int_.size() == 1u && exp.int_[0] == 0u);
        if (exp_int_zero) {
            return one();
        }
        const bool exp_neg = exp.neg_;
        if (is_zero()) {
            return zero();
        }
        // Fast paths for base == +1 or -1 (handles arbitrarily large exponents in O(1)).
        if (frac_.empty() && int_.size() == 1u && int_[0] == 1u) {
            UnlNum r = one();
            if (neg_ && ((exp.int_[0] & 1u) != 0u)) {
                r.neg_ = true;
            }
            return r;
        }

        std::uint64_t e_abs = 0u;
        if (!exp.try_int_mag_u64(e_abs)) {
            return zero(); // Exponent astronomically large -> cannot fit in memory.
        }

        // Guard against runaway output size (`eff_digits * e_abs > kMaxPowDigits`).
        // Note: `0` and `±1` already returned above, so single-digit bases `2..9` are guarded too.
        const std::size_t base_digits = static_cast<std::size_t>(int_str_len())
            + static_cast<std::size_t>(float_str_len());
        const std::size_t eff_digits = (base_digits > 1u) ? base_digits : 1u;
        if (e_abs > kMaxPowDigits / eff_digits) {
            return zero();
        }

        UnlNum result = one();
        UnlNum cur = *this;
        cur.has_zero_frac_ = false;
        std::uint64_t n = e_abs;
        while (n > 0u) {
            if ((n & 1u) != 0u) {
                result = result.mul(cur);
            }
            n >>= 1u;
            if (n > 0u) {
                cur = cur.mul(cur);
            }
        }

        if (exp_neg) {
            return one().div(result, kNegPowDefaultPrec);
        }
        return result;
    }

    // Command 101「四舍五入」: half away from zero.
    // pos > 0: keep `pos` frac digits; pos == 0: integer; pos < 0: round left of dot.
    [[nodiscard]] UnlNum round(std::int32_t pos) const {
        UnlNum r = *this;
        r.has_zero_frac_ = false;

        if (pos == 0) {
            if (r.frac_.empty()) {
                if (r.is_zero()) r.neg_ = false;
                return r;
            }
            const bool up = (r.frac_[0] >= (kBase / 2u));
            r.frac_.clear();
            if (up) {
                r.add_one_to_int();
            }
            if (r.is_zero()) r.neg_ = false;
            return r;
        }

        if (pos > 0) {
            const std::size_t keep = static_cast<std::size_t>(pos);
            const std::size_t flen = static_cast<std::size_t>(r.float_str_len());
            if (keep >= flen) {
                if (r.is_zero()) r.neg_ = false;
                return r;
            }
            const std::size_t limb_idx = keep / kBaseDigits;
            const std::size_t digit_in_limb = keep % kBaseDigits;

            if (digit_in_limb == 0u) {
                const bool up = (r.frac_[limb_idx] >= (kBase / 2u));
                r.frac_.resize(limb_idx);
                if (up) {
                    r.propagate_frac_carry(limb_idx);
                }
            } else {
                const std::uint32_t scale = kPow10[kBaseDigits - digit_in_limb];
                const std::uint32_t rem = r.frac_[limb_idx] % scale;
                const bool up = (rem >= (scale / 2u));
                r.frac_.resize(limb_idx + 1u);
                r.frac_[limb_idx] -= rem;
                if (up) {
                    r.frac_[limb_idx] += scale;
                    if (r.frac_[limb_idx] >= kBase) {
                        r.frac_[limb_idx] -= kBase;
                        r.propagate_frac_carry(limb_idx);
                    }
                }
            }
            r.trim_frac();
            if (r.is_zero()) r.neg_ = false;
            return r;
        }

        // pos < 0: round at `k = -pos` places to the left of the decimal point.
        const std::uint64_t k = static_cast<std::uint64_t>(-static_cast<std::int64_t>(pos));
        const std::uint64_t ilen = static_cast<std::uint64_t>(r.int_str_len());
        if (k >= ilen) {
            // Parity with original `RoundUnlNum`: unchanged when `|pos| >= int_str_len()`.
            if (r.is_zero()) r.neg_ = false;
            return r;
        }

        r.frac_.clear();
        const std::size_t d_idx = static_cast<std::size_t>(k - 1u);
        const std::size_t limb_idx = d_idx / kBaseDigits;
        const std::size_t digit_in_limb = d_idx % kBaseDigits;
        const std::uint32_t dropped_digit = (r.int_[limb_idx] / kPow10[digit_in_limb]) % 10u;
        const bool up = (dropped_digit >= 5u);

        for (std::size_t i = 0u; i < limb_idx; ++i) {
            r.int_[i] = 0u;
        }
        if (digit_in_limb + 1u == kBaseDigits) {
            r.int_[limb_idx] = 0u;
            if (up) {
                r.add_one_at_int_limb(limb_idx + 1u);
            }
        } else {
            const std::uint32_t scale = kPow10[digit_in_limb + 1u];
            r.int_[limb_idx] -= (r.int_[limb_idx] % scale);
            if (up) {
                r.int_[limb_idx] += scale;
                if (r.int_[limb_idx] >= kBase) {
                    r.int_[limb_idx] -= kBase;
                    r.add_one_at_int_limb(limb_idx + 1u);
                }
            }
        }
        r.trim_int();
        if (r.is_zero()) r.neg_ = false;
        return r;
    }

    // ------------------------------------------------------------------------
    // High-Precision Trigonometry in Degrees (105..108)
    // Integer part only (fractional part ignored per specification & original).
    // ------------------------------------------------------------------------

    // Command 105「求正弦」
    [[nodiscard]] UnlNum sin_deg(std::int32_t prec) const {
        if (prec < 0 || prec > kMaxTrigPrec) return zero();
        const auto [rem, orig_neg] = reduce_int_deg_mod360();
        if (rem == 0u || rem == 180u) return zero();
        if (rem == 90u) {
            UnlNum r = one();
            r.neg_ = orig_neg;
            return r;
        }
        if (rem == 270u) {
            UnlNum r = one();
            r.neg_ = !orig_neg;
            return r;
        }
        std::uint32_t q_deg = 0u;
        bool sign_neg = false;
        if (rem < 90u) {
            q_deg = rem;
            sign_neg = false;
        } else if (rem < 180u) {
            q_deg = 180u - rem;
            sign_neg = false;
        } else if (rem < 270u) {
            q_deg = rem - 180u;
            sign_neg = true;
        } else {
            q_deg = 360u - rem;
            sign_neg = true;
        }
        sign_neg = (sign_neg != orig_neg);

        if (q_deg == 30u) {
            UnlNum half;
            half.frac_.push_back(500'000'000u);
            half.neg_ = sign_neg;
            return half.round(prec);
        }

        const std::size_t work_limbs = trig_work_limbs(static_cast<std::size_t>(prec), 18u);
        Big s_scaled = compute_sin_cos_q1(q_deg, work_limbs, true, false).first;
        return from_scaled_big(std::move(s_scaled), work_limbs, sign_neg).round(prec);
    }

    // Command 106「求余弦」
    [[nodiscard]] UnlNum cos_deg(std::int32_t prec) const {
        if (prec < 0 || prec > kMaxTrigPrec) return zero();
        const auto [rem, orig_neg] = reduce_int_deg_mod360();
        (void)orig_neg; // cos(-x) == cos(x)
        if (rem == 90u || rem == 270u) return zero();
        if (rem == 0u) return one();
        if (rem == 180u) {
            UnlNum r = one();
            r.neg_ = true;
            return r;
        }
        std::uint32_t q_deg = 0u;
        bool sign_neg = false;
        if (rem < 90u) {
            q_deg = rem;
            sign_neg = false;
        } else if (rem < 180u) {
            q_deg = 180u - rem;
            sign_neg = true;
        } else if (rem < 270u) {
            q_deg = rem - 180u;
            sign_neg = true;
        } else {
            q_deg = 360u - rem;
            sign_neg = false;
        }

        if (q_deg == 60u) {
            UnlNum half;
            half.frac_.push_back(500'000'000u);
            half.neg_ = sign_neg;
            return half.round(prec);
        }

        const std::size_t work_limbs = trig_work_limbs(static_cast<std::size_t>(prec), 18u);
        Big c_scaled = compute_sin_cos_q1(q_deg, work_limbs, false, true).second;
        return from_scaled_big(std::move(c_scaled), work_limbs, sign_neg).round(prec);
    }

    // Command 107「求正切」
    [[nodiscard]] UnlNum tan_deg(std::int32_t prec) const {
        if (prec < 0 || prec > kMaxTrigPrec) return zero();
        const auto [rem, orig_neg] = reduce_int_deg_mod360();
        // Zero at 0/180; pole at 90/270 returns 0 (matching original).
        if (rem == 0u || rem == 90u || rem == 180u || rem == 270u) {
            return zero();
        }
        std::uint32_t q_deg = 0u;
        bool sign_neg = false;
        if (rem < 90u) {
            q_deg = rem;
            sign_neg = false;
        } else if (rem < 180u) {
            q_deg = 180u - rem;
            sign_neg = true;
        } else if (rem < 270u) {
            q_deg = rem - 180u;
            sign_neg = false;
        } else {
            q_deg = 360u - rem;
            sign_neg = true;
        }
        sign_neg = (sign_neg != orig_neg);

        if (q_deg == 45u) {
            UnlNum r = one();
            r.neg_ = sign_neg;
            return r;
        }

        const std::size_t work_limbs = trig_work_limbs(static_cast<std::size_t>(prec), 27u);
        auto [s_scaled, c_scaled] = compute_sin_cos_q1(q_deg, work_limbs, true, true);
        if (c_scaled.empty()) return zero();
        Big num = big_lshift_limbs(s_scaled, work_limbs);
        Big q = big_divmod(num, c_scaled).first;
        return from_scaled_big(std::move(q), work_limbs, sign_neg).round(prec);
    }

    // Command 108「求余切」(EgName "Atn", C symbol `ecalc_fnUnlNumATan`, computes cot(deg))
    [[nodiscard]] UnlNum cot_deg(std::int32_t prec) const {
        if (prec < 0 || prec > kMaxTrigPrec) return zero();
        const auto [rem, orig_neg] = reduce_int_deg_mod360();
        // Pole at 0/180 returns 0 (matching original); zero at 90/270.
        if (rem == 0u || rem == 90u || rem == 180u || rem == 270u) {
            return zero();
        }
        std::uint32_t q_deg = 0u;
        bool sign_neg = false;
        if (rem < 90u) {
            q_deg = rem;
            sign_neg = false;
        } else if (rem < 180u) {
            q_deg = 180u - rem;
            sign_neg = true;
        } else if (rem < 270u) {
            q_deg = rem - 180u;
            sign_neg = false;
        } else {
            q_deg = 360u - rem;
            sign_neg = true;
        }
        sign_neg = (sign_neg != orig_neg);

        if (q_deg == 45u) {
            UnlNum r = one();
            r.neg_ = sign_neg;
            return r;
        }

        const std::size_t work_limbs = trig_work_limbs(static_cast<std::size_t>(prec), 27u);
        auto [s_scaled, c_scaled] = compute_sin_cos_q1(q_deg, work_limbs, true, true);
        if (s_scaled.empty()) return zero();
        Big num = big_lshift_limbs(c_scaled, work_limbs);
        Big q = big_divmod(num, s_scaled).first;
        return from_scaled_big(std::move(q), work_limbs, sign_neg).round(prec);
    }

private:
    using Big = std::vector<std::uint32_t>; // LSB-first unsigned base-10^9 limbs; 0 is empty `{}`.

    bool neg_ = false;
    std::vector<std::uint32_t> int_;
    std::vector<std::uint32_t> frac_;
    bool has_zero_frac_ = false;

    // ------------------------------------------------------------------------
    // Small Utilities
    // ------------------------------------------------------------------------

    static constexpr std::size_t count_digits_u32(std::uint32_t v) noexcept {
        if (v < 10u)           return 1u;
        if (v < 100u)          return 2u;
        if (v < 1'000u)        return 3u;
        if (v < 10'000u)       return 4u;
        if (v < 100'000u)      return 5u;
        if (v < 1'000'000u)    return 6u;
        if (v < 10'000'000u)   return 7u;
        if (v < 100'000'000u)  return 8u;
        return 9u;
    }

    static constexpr std::size_t count_frac_limb_sig_digits(std::uint32_t v) noexcept {
        if (v == 0u) return 0u;
        std::size_t digits = kBaseDigits;
        while (digits > 0u && (v % 10u) == 0u) {
            v /= 10u;
            --digits;
        }
        return digits;
    }

    static constexpr std::int32_t clamp_to_i32(std::size_t n) noexcept {
        constexpr std::size_t kMax = static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)());
        return static_cast<std::int32_t>(n > kMax ? kMax : n);
    }

    static void append_u32_unpadded(std::string& out, std::uint32_t v) {
        char buf[16];
        auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
        (void)ec;
        out.append(buf, static_cast<std::size_t>(ptr - buf));
    }

    static void append_u32_padded9(std::string& out, std::uint32_t v) {
        char buf[9];
        for (int i = 8; i >= 0; --i) {
            buf[i] = static_cast<char>('0' + (v % 10u));
            v /= 10u;
        }
        out.append(buf, 9u);
    }

    void trim_int() noexcept {
        while (int_.size() > 1u && int_.back() == 0u) {
            int_.pop_back();
        }
        if (int_.empty()) {
            int_.push_back(0u);
        }
    }

    void trim_frac() noexcept {
        while (!frac_.empty() && frac_.back() == 0u) {
            frac_.pop_back();
        }
    }

    void add_one_to_int() {
        add_one_at_int_limb(0u);
    }

    void add_one_at_int_limb(std::size_t start_idx) {
        std::size_t i = start_idx;
        while (i < int_.size()) {
            if (++int_[i] < kBase) {
                return;
            }
            int_[i] = 0u;
            ++i;
        }
        int_.push_back(1u);
    }

    void propagate_frac_carry(std::size_t len) {
        for (std::size_t i = len; i-- > 0u; ) {
            if (++frac_[i] < kBase) {
                return;
            }
            frac_[i] = 0u;
        }
        add_one_to_int();
    }

    // ------------------------------------------------------------------------
    // String & Floating-Point Parsing
    // ------------------------------------------------------------------------

    static bool validate_decimal_string(std::string_view sv) noexcept {
        const std::size_t len = sv.size();
        if (len == 0u) return false;

        const char first = sv[0];
        if (first >= '0' && first <= '9') {
            // Positive digits: matches live `eCalc.fne` `IsStringDigital`.
        } else if (first == '-') {
            if (len < 2u) return false;
            const char second = sv[1];
            if (second < '0' || second > '9') return false;
            if (second == '0') {
                // Reject "-0", "-00", "-0.", "-00.33"; accept "-0.0", "-0.5".
                if (len < 4u || sv[2] != '.') return false;
            }
        } else {
            return false;
        }

        int dots = 0;
        for (std::size_t i = 0u; i < len; ++i) {
            const char c = sv[i];
            if (c >= '0' && c <= '9') {
                continue;
            }
            if (c == '.') {
                if (++dots > 1) return false;
                continue;
            }
            if (c == '-') {
                if (i != 0u) return false;
                continue;
            }
            return false;
        }
        return true;
    }

    bool parse_validated_decimal(std::string_view sv) {
        neg_ = (!sv.empty() && sv[0] == '-');
        if (neg_) {
            sv.remove_prefix(1u);
        }

        const std::size_t dot = sv.find('.');
        std::string_view int_sv = (dot == std::string_view::npos) ? sv : sv.substr(0u, dot);
        std::string_view frac_sv = (dot == std::string_view::npos) ? std::string_view{} : sv.substr(dot + 1u);

        // Strip leading zeros from integer part.
        while (int_sv.size() > 1u && int_sv.front() == '0') {
            int_sv.remove_prefix(1u);
        }

        int_.clear();
        if (int_sv.empty()) {
            int_.push_back(0u);
        } else {
            const std::size_t n_limbs = (int_sv.size() + kBaseDigits - 1u) / kBaseDigits;
            int_.reserve(n_limbs);
            std::size_t end = int_sv.size();
            while (end > 0u) {
                const std::size_t start = (end > kBaseDigits) ? (end - kBaseDigits) : 0u;
                std::uint32_t val = 0u;
                for (std::size_t k = start; k < end; ++k) {
                    val = val * 10u + static_cast<std::uint32_t>(int_sv[k] - '0');
                }
                int_.push_back(val);
                end = start;
            }
            trim_int();
        }

        frac_.clear();
        has_zero_frac_ = false;
        if (!frac_sv.empty()) {
            const bool had_digits = true;
            // Strip trailing zeros for canonical storage; remember if all-zero fractional digits were given.
            std::string_view sig_frac = frac_sv;
            while (!sig_frac.empty() && sig_frac.back() == '0') {
                sig_frac.remove_suffix(1u);
            }
            if (sig_frac.empty()) {
                has_zero_frac_ = had_digits;
            } else {
                const std::size_t n_limbs = (sig_frac.size() + kBaseDigits - 1u) / kBaseDigits;
                frac_.reserve(n_limbs);
                std::size_t pos = 0u;
                while (pos < sig_frac.size()) {
                    std::uint32_t val = 0u;
                    std::size_t count = 0u;
                    while (count < kBaseDigits && pos < sig_frac.size()) {
                        val = val * 10u + static_cast<std::uint32_t>(sig_frac[pos] - '0');
                        ++pos;
                        ++count;
                    }
                    if (count < kBaseDigits) {
                        val *= kPow10[kBaseDigits - count];
                    }
                    frac_.push_back(val);
                }
                trim_frac();
            }
        }
        return true;
    }

    template <typename FloatT>
    bool import_floating(FloatT v) {
        if (!std::isfinite(v)) {
            reset_zero();
            return false;
        }
        if (v == static_cast<FloatT>(0.0)) {
            reset_zero();
            return true;
        }
        char buf[64];
        auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
        if (ec != std::errc{}) {
            reset_zero();
            return false;
        }
        return parse_scientific_decimal(std::string_view(buf, static_cast<std::size_t>(ptr - buf)));
    }

    // Expands shortest-roundtrip `std::to_chars` decimal/scientific string (e.g. "1e+20", "-1.5e-06", "3.14")
    // into exact `int_` + `frac_` representation.
    bool parse_scientific_decimal(std::string_view sv) {
        if (sv.empty()) {
            reset_zero();
            return false;
        }
        bool is_neg = false;
        if (sv[0] == '-') {
            is_neg = true;
            sv.remove_prefix(1u);
        } else if (sv[0] == '+') {
            sv.remove_prefix(1u);
        }

        std::int32_t exp10 = 0;
        const std::size_t epos = sv.find_first_of("eE");
        std::string_view mant = sv;
        if (epos != std::string_view::npos) {
            mant = sv.substr(0u, epos);
            std::string_view exp_sv = sv.substr(epos + 1u);
            if (!exp_sv.empty() && exp_sv[0] == '+') {
                exp_sv.remove_prefix(1u);
            }
            auto [p, ec] = std::from_chars(exp_sv.data(), exp_sv.data() + exp_sv.size(), exp10);
            if (ec != std::errc{} || p != exp_sv.data() + exp_sv.size()) {
                reset_zero();
                return false;
            }
        }

        std::string digits;
        digits.reserve(mant.size());
        std::int32_t frac_digits = 0;
        bool seen_dot = false;
        for (char c : mant) {
            if (c == '.') {
                if (seen_dot) {
                    reset_zero();
                    return false;
                }
                seen_dot = true;
            } else if (c >= '0' && c <= '9') {
                digits.push_back(c);
                if (seen_dot) {
                    ++frac_digits;
                }
            } else {
                reset_zero();
                return false;
            }
        }
        if (digits.empty()) {
            reset_zero();
            return false;
        }

        // Value = digits * 10^(exp10 - frac_digits), where decimal point sits at `dot_pos`.
        const std::int32_t dot_pos = static_cast<std::int32_t>(digits.size()) + exp10 - frac_digits;

        std::string plain;
        if (is_neg) {
            plain.push_back('-');
        }
        if (dot_pos <= 0) {
            plain.append("0.");
            plain.append(static_cast<std::size_t>(-dot_pos), '0');
            plain.append(digits);
        } else if (dot_pos >= static_cast<std::int32_t>(digits.size())) {
            plain.append(digits);
            plain.append(static_cast<std::size_t>(dot_pos - static_cast<std::int32_t>(digits.size())), '0');
        } else {
            plain.append(digits, 0u, static_cast<std::size_t>(dot_pos));
            plain.push_back('.');
            plain.append(digits, static_cast<std::size_t>(dot_pos), std::string::npos);
        }

        parse_validated_decimal(plain);
        if (is_zero()) {
            neg_ = false;
            has_zero_frac_ = false;
        }
        return true;
    }

    // ------------------------------------------------------------------------
    // Fast Range/Scalar Extraction Helpers
    // ------------------------------------------------------------------------

    [[nodiscard]] bool try_int_mag_u64(std::uint64_t& out) const noexcept {
        if (int_.size() > 3u) return false;
        if (int_.size() == 1u) {
            out = int_[0];
            return true;
        }
        if (int_.size() == 2u) {
            out = static_cast<std::uint64_t>(int_[1]) * kBase + int_[0];
            return true;
        }
        // 3 limbs: max uint64 is 18,446,744,073,709,551,615 -> [18][446744073][709551615]
        if (int_[2] > 18u) return false;
        const std::uint64_t hi = static_cast<std::uint64_t>(int_[2]) * kBase + int_[1];
        constexpr std::uint64_t kMaxDivBase = (std::numeric_limits<std::uint64_t>::max)() / kBase;
        constexpr std::uint64_t kMaxModBase = (std::numeric_limits<std::uint64_t>::max)() % kBase;
        if (hi > kMaxDivBase || (hi == kMaxDivBase && int_[0] > kMaxModBase)) {
            return false;
        }
        out = hi * kBase + int_[0];
        return true;
    }

    // Converts non-zero *this to `double` in O(1) time (reads only top ~24 significant digits).
    // Returns false if `|x| > DBL_MAX` or `0 < |x| < DBL_TRUE_MIN`.
    [[nodiscard]] bool try_to_double_exact_range(double& out) const noexcept {
        out = 0.0;
        if (is_zero()) {
            return true;
        }

        // Compute base-10 exponent of most significant non-zero digit and extract up to 24 sig digits.
        char buf[64];
        std::size_t pos = 0u;
        if (neg_) {
            buf[pos++] = '-';
        }

        std::int64_t exp10 = 0;
        std::size_t sig_digits = 0u;
        constexpr std::size_t kSigLimit = 24u;

        auto push_digit = [&](char d) noexcept {
            if (sig_digits < kSigLimit) {
                buf[pos++] = d;
                ++sig_digits;
            }
        };

        const bool int_nonzero = !(int_.size() == 1u && int_[0] == 0u);
        if (int_nonzero) {
            const std::size_t top_len = count_digits_u32(int_.back());
            exp10 = static_cast<std::int64_t>((int_.size() - 1u) * kBaseDigits + top_len - 1u);
            if (exp10 > 309) {
                return false;
            }
            // Extract digits from integer limbs MSB -> LSB
            for (std::size_t d = top_len; d-- > 0u && sig_digits < kSigLimit; ) {
                push_digit(static_cast<char>('0' + (int_.back() / kPow10[d]) % 10u));
            }
            for (std::size_t i = int_.size() - 1u; i-- > 0u && sig_digits < kSigLimit; ) {
                const std::uint32_t limb = int_[i];
                for (std::size_t d = kBaseDigits; d-- > 0u && sig_digits < kSigLimit; ) {
                    push_digit(static_cast<char>('0' + (limb / kPow10[d]) % 10u));
                }
            }
            // Continue into fractional limbs if we still need significant digits
            for (std::size_t i = 0u; i < frac_.size() && sig_digits < kSigLimit; ++i) {
                const std::uint32_t limb = frac_[i];
                for (std::size_t d = kBaseDigits; d-- > 0u && sig_digits < kSigLimit; ) {
                    push_digit(static_cast<char>('0' + (limb / kPow10[d]) % 10u));
                }
            }
        } else {
            // Integer part is 0; find first non-zero fractional limb.
            std::size_t first_nz = 0u;
            while (first_nz < frac_.size() && frac_[first_nz] == 0u) {
                ++first_nz;
            }
            if (first_nz >= frac_.size()) {
                return true; // Zero
            }
            const std::uint32_t first_limb = frac_[first_nz];
            const std::size_t first_len = count_digits_u32(first_limb);
            const std::size_t lead_zeros_in_limb = kBaseDigits - first_len;
            exp10 = -static_cast<std::int64_t>(first_nz * kBaseDigits + lead_zeros_in_limb + 1u);
            if (exp10 < -325) {
                return false;
            }
            for (std::size_t d = first_len; d-- > 0u && sig_digits < kSigLimit; ) {
                push_digit(static_cast<char>('0' + (first_limb / kPow10[d]) % 10u));
            }
            for (std::size_t i = first_nz + 1u; i < frac_.size() && sig_digits < kSigLimit; ++i) {
                const std::uint32_t limb = frac_[i];
                for (std::size_t d = kBaseDigits; d-- > 0u && sig_digits < kSigLimit; ) {
                    push_digit(static_cast<char>('0' + (limb / kPow10[d]) % 10u));
                }
            }
        }

        // Insert decimal point after the first significant digit: d.ddd...e<exp10>
        const std::size_t first_digit_pos = neg_ ? 1u : 0u;
        if (sig_digits > 1u) {
            std::memmove(buf + first_digit_pos + 2u, buf + first_digit_pos + 1u, sig_digits - 1u);
            buf[first_digit_pos + 1u] = '.';
            ++pos;
        }
        buf[pos++] = 'e';
        auto [ep, ec_e] = std::to_chars(buf + pos, buf + sizeof(buf), exp10);
        if (ec_e != std::errc{}) return false;
        pos = static_cast<std::size_t>(ep - buf);

        double val = 0.0;
        if (!parse_decimal(buf, buf + pos, val) || val == 0.0) {
            return false;
        }
        out = val;
        return true;
    }

    // ------------------------------------------------------------------------
    // Magnitude Comparison & Decimal Add/Sub
    // ------------------------------------------------------------------------

    [[nodiscard]] static int compare_abs(const UnlNum& a, const UnlNum& b) noexcept {
        if (a.int_.size() != b.int_.size()) {
            return (a.int_.size() > b.int_.size()) ? 1 : -1;
        }
        for (std::size_t i = a.int_.size(); i-- > 0u; ) {
            if (a.int_[i] != b.int_[i]) {
                return (a.int_[i] > b.int_[i]) ? 1 : -1;
            }
        }
        const std::size_t min_f = (a.frac_.size() < b.frac_.size()) ? a.frac_.size() : b.frac_.size();
        for (std::size_t i = 0u; i < min_f; ++i) {
            if (a.frac_[i] != b.frac_[i]) {
                return (a.frac_[i] > b.frac_[i]) ? 1 : -1;
            }
        }
        if (a.frac_.size() != b.frac_.size()) {
            return (a.frac_.size() > b.frac_.size()) ? 1 : -1;
        }
        return 0;
    }

    [[nodiscard]] static UnlNum add_abs(const UnlNum& a, const UnlNum& b) {
        UnlNum r;
        const std::size_t max_f = (a.frac_.size() > b.frac_.size()) ? a.frac_.size() : b.frac_.size();
        std::uint64_t carry = 0u;

        if (max_f > 0u) {
            r.frac_.resize(max_f, 0u);
            for (std::size_t i = max_f; i-- > 0u; ) {
                const std::uint64_t fa = (i < a.frac_.size()) ? a.frac_[i] : 0u;
                const std::uint64_t fb = (i < b.frac_.size()) ? b.frac_[i] : 0u;
                const std::uint64_t sum = fa + fb + carry;
                if (sum >= kBase) {
                    r.frac_[i] = static_cast<std::uint32_t>(sum - kBase);
                    carry = 1u;
                } else {
                    r.frac_[i] = static_cast<std::uint32_t>(sum);
                    carry = 0u;
                }
            }
            r.trim_frac();
        }

        const std::size_t max_i = (a.int_.size() > b.int_.size()) ? a.int_.size() : b.int_.size();
        r.int_.resize(max_i, 0u);
        for (std::size_t i = 0u; i < max_i; ++i) {
            const std::uint64_t ia = (i < a.int_.size()) ? a.int_[i] : 0u;
            const std::uint64_t ib = (i < b.int_.size()) ? b.int_[i] : 0u;
            const std::uint64_t sum = ia + ib + carry;
            if (sum >= kBase) {
                r.int_[i] = static_cast<std::uint32_t>(sum - kBase);
                carry = 1u;
            } else {
                r.int_[i] = static_cast<std::uint32_t>(sum);
                carry = 0u;
            }
        }
        if (carry > 0u) {
            r.int_.push_back(static_cast<std::uint32_t>(carry));
        }
        r.trim_int();
        return r;
    }

    // Assumes |a| >= |b|.
    [[nodiscard]] static UnlNum sub_abs(const UnlNum& a, const UnlNum& b) {
        UnlNum r;
        const std::size_t max_f = (a.frac_.size() > b.frac_.size()) ? a.frac_.size() : b.frac_.size();
        std::int64_t borrow = 0;

        if (max_f > 0u) {
            r.frac_.resize(max_f, 0u);
            for (std::size_t i = max_f; i-- > 0u; ) {
                const std::int64_t fa = (i < a.frac_.size()) ? static_cast<std::int64_t>(a.frac_[i]) : 0;
                const std::int64_t fb = (i < b.frac_.size()) ? static_cast<std::int64_t>(b.frac_[i]) : 0;
                std::int64_t diff = fa - fb - borrow;
                if (diff < 0) {
                    diff += static_cast<std::int64_t>(kBase);
                    borrow = 1;
                } else {
                    borrow = 0;
                }
                r.frac_[i] = static_cast<std::uint32_t>(diff);
            }
            r.trim_frac();
        }

        r.int_.resize(a.int_.size(), 0u);
        for (std::size_t i = 0u; i < a.int_.size(); ++i) {
            const std::int64_t ia = static_cast<std::int64_t>(a.int_[i]);
            const std::int64_t ib = (i < b.int_.size()) ? static_cast<std::int64_t>(b.int_[i]) : 0;
            std::int64_t diff = ia - ib - borrow;
            if (diff < 0) {
                diff += static_cast<std::int64_t>(kBase);
                borrow = 1;
            } else {
                borrow = 0;
            }
            r.int_[i] = static_cast<std::uint32_t>(diff);
        }
        r.trim_int();
        return r;
    }

    // ------------------------------------------------------------------------
    // Unsigned Base-10^9 BigInt Primitives (Karatsuba Mul + Knuth Alg D Div)
    // ------------------------------------------------------------------------

    static void big_trim(Big& a) noexcept {
        while (!a.empty() && a.back() == 0u) {
            a.pop_back();
        }
    }

    [[nodiscard]] static int big_cmp(const Big& a, const Big& b) noexcept {
        if (a.size() != b.size()) {
            return (a.size() > b.size()) ? 1 : -1;
        }
        for (std::size_t i = a.size(); i-- > 0u; ) {
            if (a[i] != b[i]) {
                return (a[i] > b[i]) ? 1 : -1;
            }
        }
        return 0;
    }

    [[nodiscard]] static Big big_add(const Big& a, const Big& b) {
        const std::size_t n = (a.size() > b.size()) ? a.size() : b.size();
        Big out;
        out.resize(n, 0u);
        std::uint64_t carry = 0u;
        for (std::size_t i = 0u; i < n; ++i) {
            const std::uint64_t va = (i < a.size()) ? a[i] : 0u;
            const std::uint64_t vb = (i < b.size()) ? b[i] : 0u;
            const std::uint64_t s = va + vb + carry;
            if (s >= kBase) {
                out[i] = static_cast<std::uint32_t>(s - kBase);
                carry = 1u;
            } else {
                out[i] = static_cast<std::uint32_t>(s);
                carry = 0u;
            }
        }
        if (carry > 0u) {
            out.push_back(static_cast<std::uint32_t>(carry));
        }
        big_trim(out);
        return out;
    }

    // Assumes a >= b.
    [[nodiscard]] static Big big_sub(const Big& a, const Big& b) {
        Big out(a.size(), 0u);
        std::int64_t borrow = 0;
        for (std::size_t i = 0u; i < a.size(); ++i) {
            const std::int64_t va = static_cast<std::int64_t>(a[i]);
            const std::int64_t vb = (i < b.size()) ? static_cast<std::int64_t>(b[i]) : 0;
            std::int64_t d = va - vb - borrow;
            if (d < 0) {
                d += static_cast<std::int64_t>(kBase);
                borrow = 1;
            } else {
                borrow = 0;
            }
            out[i] = static_cast<std::uint32_t>(d);
        }
        big_trim(out);
        return out;
    }

    [[nodiscard]] static Big big_mul_u32(const Big& a, std::uint32_t m) {
        if (a.empty() || m == 0u) return {};
        if (m == 1u) return a;
        Big out(a.size(), 0u);
        std::uint64_t carry = 0u;
        for (std::size_t i = 0u; i < a.size(); ++i) {
            const std::uint64_t cur = static_cast<std::uint64_t>(a[i]) * m + carry;
            out[i] = static_cast<std::uint32_t>(cur % kBase);
            carry = cur / kBase;
        }
        while (carry > 0u) {
            out.push_back(static_cast<std::uint32_t>(carry % kBase));
            carry /= kBase;
        }
        big_trim(out);
        return out;
    }

    [[nodiscard]] static Big big_div_u32(const Big& a, std::uint32_t d, std::uint32_t* out_rem = nullptr) {
        if (a.empty() || d == 0u) {
            if (out_rem) *out_rem = 0u;
            return {};
        }
        Big q(a.size(), 0u);
        std::uint64_t rem = 0u;
        for (std::size_t i = a.size(); i-- > 0u; ) {
            const std::uint64_t cur = rem * kBase + a[i];
            q[i] = static_cast<std::uint32_t>(cur / d);
            rem = cur % d;
        }
        if (out_rem) {
            *out_rem = static_cast<std::uint32_t>(rem);
        }
        big_trim(q);
        return q;
    }

    [[nodiscard]] static Big big_lshift_limbs(const Big& a, std::size_t limbs) {
        if (a.empty() || limbs == 0u) return a;
        Big out(limbs + a.size(), 0u);
        std::copy(a.begin(), a.end(), out.begin() + static_cast<std::ptrdiff_t>(limbs));
        return out;
    }

    [[nodiscard]] static Big big_rshift_limbs(const Big& a, std::size_t limbs) {
        if (limbs >= a.size()) return {};
        Big out(a.begin() + static_cast<std::ptrdiff_t>(limbs), a.end());
        big_trim(out);
        return out;
    }

    [[nodiscard]] static Big big_mul_pow10(const Big& a, std::size_t k) {
        if (a.empty() || k == 0u) return a;
        const std::size_t whole_limbs = k / kBaseDigits;
        const std::size_t rem_digits = k % kBaseDigits;
        Big scaled = (rem_digits > 0u) ? big_mul_u32(a, kPow10[rem_digits]) : a;
        return big_lshift_limbs(scaled, whole_limbs);
    }

    [[nodiscard]] static Big big_mul_schoolbook(const Big& a, const Big& b) {
        if (a.empty() || b.empty()) return {};
        Big out(a.size() + b.size(), 0u);
        for (std::size_t i = 0u; i < a.size(); ++i) {
            const std::uint64_t ai = a[i];
            if (ai == 0u) continue;
            std::uint64_t carry = 0u;
            for (std::size_t j = 0u; j < b.size(); ++j) {
                const std::uint64_t cur = out[i + j] + ai * b[j] + carry;
                out[i + j] = static_cast<std::uint32_t>(cur % kBase);
                carry = cur / kBase;
            }
            std::size_t pos = i + b.size();
            while (carry > 0u) {
                const std::uint64_t cur = out[pos] + carry;
                out[pos] = static_cast<std::uint32_t>(cur % kBase);
                carry = cur / kBase;
                ++pos;
            }
        }
        big_trim(out);
        return out;
    }

    static void big_add_shifted_inplace(Big& dst, const Big& src, std::size_t shift) {
        if (src.empty()) return;
        if (dst.size() < shift + src.size()) {
            dst.resize(shift + src.size(), 0u);
        }
        std::uint64_t carry = 0u;
        std::size_t i = 0u;
        for (; i < src.size(); ++i) {
            const std::uint64_t s = static_cast<std::uint64_t>(dst[shift + i]) + src[i] + carry;
            if (s >= kBase) {
                dst[shift + i] = static_cast<std::uint32_t>(s - kBase);
                carry = 1u;
            } else {
                dst[shift + i] = static_cast<std::uint32_t>(s);
                carry = 0u;
            }
        }
        std::size_t pos = shift + i;
        while (carry > 0u) {
            if (pos >= dst.size()) {
                dst.push_back(static_cast<std::uint32_t>(carry));
                break;
            }
            const std::uint64_t s = static_cast<std::uint64_t>(dst[pos]) + carry;
            if (s >= kBase) {
                dst[pos] = static_cast<std::uint32_t>(s - kBase);
                carry = 1u;
            } else {
                dst[pos] = static_cast<std::uint32_t>(s);
                carry = 0u;
            }
            ++pos;
        }
    }

    [[nodiscard]] static Big big_mul(const Big& a, const Big& b) {
        if (a.empty() || b.empty()) return {};
        constexpr std::size_t kKaratsubaThreshold = 48u;
        if (a.size() <= kKaratsubaThreshold || b.size() <= kKaratsubaThreshold) {
            return big_mul_schoolbook(a, b);
        }

        const std::size_t n = (a.size() > b.size()) ? a.size() : b.size();
        const std::size_t m = n / 2u;

        // Asymmetric shortcut: avoid redundant work if one operand fits in low half.
        if (a.size() <= m) {
            Big b0(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(m));
            Big b1(b.begin() + static_cast<std::ptrdiff_t>(m), b.end());
            big_trim(b0);
            big_trim(b1);
            Big res = big_mul(a, b0);
            big_add_shifted_inplace(res, big_mul(a, b1), m);
            big_trim(res);
            return res;
        }
        if (b.size() <= m) {
            return big_mul(b, a);
        }

        Big a0(a.begin(), a.begin() + static_cast<std::ptrdiff_t>(m));
        Big a1(a.begin() + static_cast<std::ptrdiff_t>(m), a.end());
        Big b0(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(m));
        Big b1(b.begin() + static_cast<std::ptrdiff_t>(m), b.end());
        big_trim(a0);
        big_trim(a1);
        big_trim(b0);
        big_trim(b1);

        Big z0 = big_mul(a0, b0);
        Big z2 = big_mul(a1, b1);
        Big a01 = big_add(a0, a1);
        Big b01 = big_add(b0, b1);
        Big z1 = big_sub(big_sub(big_mul(a01, b01), z0), z2);

        Big res;
        res.reserve(a.size() + b.size());
        res = std::move(z0);
        big_add_shifted_inplace(res, z1, m);
        big_add_shifted_inplace(res, z2, 2u * m);
        big_trim(res);
        return res;
    }

    // Knuth Algorithm D in base 10^9: returns {quotient, remainder}.
    [[nodiscard]] static std::pair<Big, Big> big_divmod(const Big& u, const Big& v) {
        if (v.empty()) return { {}, u };
        const int cmp = big_cmp(u, v);
        if (cmp < 0) return { {}, u };
        if (cmp == 0) return { Big{1u}, {} };

        if (v.size() == 1u) {
            std::uint32_t rem = 0u;
            Big q = big_div_u32(u, v[0], &rem);
            Big r;
            if (rem != 0u) r.push_back(rem);
            return { std::move(q), std::move(r) };
        }

        const std::size_t n = v.size();
        const std::size_t m = u.size() - n;

        // Normalize so vn[n-1] >= kBase / 2.
        const std::uint32_t norm = static_cast<std::uint32_t>(
            static_cast<std::uint64_t>(kBase) / (static_cast<std::uint64_t>(v[n - 1u]) + 1ULL));

        Big un = big_mul_u32(u, norm);
        un.resize(u.size() + 1u, 0u);
        Big vn = big_mul_u32(v, norm);
        // Guaranteed `vn.size() == n` because `v * norm < B^n`.
        vn.resize(n, 0u);

        Big q(m + 1u, 0u);
        const std::uint64_t vn_hi = vn[n - 1u];
        const std::uint64_t vn_lo = vn[n - 2u];

        for (std::size_t j = m + 1u; j-- > 0u; ) {
            const std::uint64_t top = static_cast<std::uint64_t>(un[j + n]) * kBase + un[j + n - 1u];
            std::uint64_t qhat = top / vn_hi;
            std::uint64_t rhat = top % vn_hi;

            while (qhat >= kBase || (rhat < kBase && qhat * vn_lo > rhat * kBase + un[j + n - 2u])) {
                --qhat;
                rhat += vn_hi;
                if (qhat < kBase && rhat >= kBase) {
                    break;
                }
            }

            // Multiply-subtract: un[j .. j+n] -= qhat * vn[0 .. n-1]
            std::int64_t carry = 0;
            for (std::size_t i = 0u; i < n; ++i) {
                const std::uint64_t p = qhat * vn[i];
                std::int64_t t = static_cast<std::int64_t>(un[j + i])
                    - static_cast<std::int64_t>(p % kBase) + carry;
                std::int64_t borrow_hi = static_cast<std::int64_t>(p / kBase);
                while (t < 0) {
                    t += static_cast<std::int64_t>(kBase);
                    ++borrow_hi;
                }
                un[j + i] = static_cast<std::uint32_t>(t);
                carry = -borrow_hi;
            }
            const std::int64_t last = static_cast<std::int64_t>(un[j + n]) + carry;

            if (last < 0) {
                // Rare add-back step (probability < 2 / 10^9).
                --qhat;
                std::uint64_t add_carry = 0u;
                for (std::size_t i = 0u; i < n; ++i) {
                    const std::uint64_t s = static_cast<std::uint64_t>(un[j + i]) + vn[i] + add_carry;
                    if (s >= kBase) {
                        un[j + i] = static_cast<std::uint32_t>(s - kBase);
                        add_carry = 1u;
                    } else {
                        un[j + i] = static_cast<std::uint32_t>(s);
                        add_carry = 0u;
                    }
                }
                un[j + n] = static_cast<std::uint32_t>(last + static_cast<std::int64_t>(add_carry));
            } else {
                un[j + n] = static_cast<std::uint32_t>(last);
            }

            q[j] = static_cast<std::uint32_t>(qhat);
        }

        un.resize(n);
        big_trim(un);
        Big rem = big_div_u32(un, norm);
        big_trim(q);
        return { std::move(q), std::move(rem) };
    }

    // ------------------------------------------------------------------------
    // UnlNum <-> Scaled Base-10^9 BigInt Conversion
    // ------------------------------------------------------------------------

    [[nodiscard]] static Big to_scaled_big(const UnlNum& x) {
        const std::size_t f = x.frac_.size();
        const std::size_t ni = x.int_.size();
        Big out;
        out.reserve(f + ni);
        for (std::size_t i = f; i-- > 0u; ) {
            out.push_back(x.frac_[i]);
        }
        for (std::size_t i = 0u; i < ni; ++i) {
            out.push_back(x.int_[i]);
        }
        big_trim(out);
        return out;
    }

    // Builds UnlNum representing `val * (10^9)^(-frac_limbs)`.
    [[nodiscard]] static UnlNum from_scaled_big(Big val, std::size_t frac_limbs, bool neg) {
        big_trim(val);
        if (val.empty()) {
            return zero();
        }
        UnlNum r;
        r.int_.clear();
        if (val.size() > frac_limbs) {
            r.int_.assign(val.begin() + static_cast<std::ptrdiff_t>(frac_limbs), val.end());
            r.trim_int();
        } else {
            r.int_.push_back(0u);
        }
        if (frac_limbs > 0u) {
            r.frac_.resize(frac_limbs, 0u);
            const std::size_t copy_n = (val.size() < frac_limbs) ? val.size() : frac_limbs;
            for (std::size_t i = 0u; i < copy_n; ++i) {
                r.frac_[frac_limbs - 1u - i] = val[i];
            }
            r.trim_frac();
        }
        r.neg_ = neg && !r.is_zero();
        return r;
    }

    // Builds UnlNum representing `val * 10^(-dec_digits)`.
    [[nodiscard]] static UnlNum from_decimal_scaled_big(Big val, std::size_t dec_digits, bool neg) {
        big_trim(val);
        if (val.empty()) {
            return zero();
        }
        if (dec_digits == 0u) {
            return from_scaled_big(std::move(val), 0u, neg);
        }
        const std::size_t frac_limbs = (dec_digits + kBaseDigits - 1u) / kBaseDigits;
        const std::size_t pad = frac_limbs * kBaseDigits - dec_digits;
        if (pad > 0u) {
            val = big_mul_u32(val, kPow10[pad]);
        }
        return from_scaled_big(std::move(val), frac_limbs, neg);
    }

    // ------------------------------------------------------------------------
    // Fixed-Point Pi & Trig Helpers
    // ------------------------------------------------------------------------

    [[nodiscard]] std::pair<std::uint32_t, bool> reduce_int_deg_mod360() const noexcept {
        std::uint64_t rem = 0u;
        for (std::size_t i = int_.size(); i-- > 0u; ) {
            rem = (rem * kBase + int_[i]) % 360u;
        }
        const bool int_is_zero = (int_.size() == 1u && int_[0] == 0u);
        return { static_cast<std::uint32_t>(rem), neg_ && !int_is_zero };
    }

    static std::size_t trig_work_limbs(std::size_t prec, std::size_t guard_digits) noexcept {
        const std::size_t total_digits = prec + guard_digits;
        return (total_digits + kBaseDigits - 1u) / kBaseDigits + 1u;
    }

    // Fixed-point `arctan(1 / inv_m) * (10^9)^W` using only 1-limb divisions.
    [[nodiscard]] static Big arctan_inv_scaled(std::uint32_t inv_m, std::size_t W) {
        Big one_scaled(W + 1u, 0u);
        one_scaled[W] = 1u;

        Big term = big_div_u32(one_scaled, inv_m);
        Big sum = term;
        const std::uint32_t m2 = inv_m * inv_m; // 25 or 57121
        bool sub = true;

        for (std::uint32_t k = 3u; ; k += 2u) {
            term = big_div_u32(term, m2);
            if (term.empty()) {
                break;
            }
            Big q = big_div_u32(term, k);
            if (q.empty()) {
                break;
            }
            if (sub) {
                sum = big_sub(sum, q);
            } else {
                sum = big_add(sum, q);
            }
            sub = !sub;
        }
        return sum;
    }

    // Returns `floor(pi * (10^9)^W)`. Uses constexpr 225-digit table for `W <= 25`,
    // and Machin's formula `pi = 16*atan(1/5) - 4*atan(1/239)` for arbitrary precision.
    [[nodiscard]] static Big compute_pi_scaled(std::size_t W) {
        // 225 fractional digits of pi (verified to 225 places).
        static constexpr std::string_view kPiFrac225 =
            "141592653" "589793238" "462643383" "279502884" "197169399"
            "375105820" "974944592" "307816406" "286208998" "628034825"
            "342117067" "982148086" "513282306" "647093844" "609550582"
            "231725359" "408128481" "117450284" "102701938" "521105559"
            "644622948" "954930381" "964428810" "975665933" "446128475";

        if (W <= 25u) {
            Big out(W + 1u, 0u);
            out[W] = 3u;
            for (std::size_t i = 0u; i < W; ++i) {
                std::uint32_t limb = 0u;
                const std::size_t off = i * kBaseDigits;
                for (std::size_t d = 0u; d < kBaseDigits; ++d) {
                    limb = limb * 10u + static_cast<std::uint32_t>(kPiFrac225[off + d] - '0');
                }
                out[W - 1u - i] = limb;
            }
            big_trim(out);
            return out;
        }

        const std::size_t W_work = W + 2u;
        Big a5 = arctan_inv_scaled(5u, W_work);
        Big a239 = arctan_inv_scaled(239u, W_work);
        Big pi_full = big_sub(big_mul_u32(a5, 16u), big_mul_u32(a239, 4u));
        return big_rshift_limbs(pi_full, 2u);
    }

    // Computes fixed-point `sin(deg)` and/or `cos(deg)` scaled by `(10^9)^W` for `deg in [0, 90]`.
    // Reduces to `[0, 45]` deg (`x <= pi/4 < 0.786`) for super-exponential Taylor convergence.
    [[nodiscard]] static std::pair<Big, Big> compute_sin_cos_q1(
        std::uint32_t deg, std::size_t W, bool want_sin, bool want_cos) {
        bool swapped = false;
        if (deg > 45u) {
            deg = 90u - deg;
            swapped = true;
            std::swap(want_sin, want_cos);
        }

        Big pi = compute_pi_scaled(W);
        Big x = big_div_u32(big_mul_u32(pi, deg), 180u);
        Big x2 = big_rshift_limbs(big_mul(x, x), W);

        Big sin_val;
        if (want_sin) {
            sin_val = x;
            Big term = x;
            bool sub = true;
            for (std::uint32_t n = 2u; ; n += 2u) {
                term = big_rshift_limbs(big_mul(term, x2), W);
                term = big_div_u32(term, n);
                term = big_div_u32(term, n + 1u);
                if (term.empty()) {
                    break;
                }
                sin_val = sub ? big_sub(sin_val, term) : big_add(sin_val, term);
                sub = !sub;
            }
        }

        Big cos_val;
        if (want_cos) {
            Big one_scaled(W + 1u, 0u);
            one_scaled[W] = 1u;
            cos_val = one_scaled;
            Big term = one_scaled;
            bool sub = true;
            for (std::uint32_t n = 1u; ; n += 2u) {
                term = big_rshift_limbs(big_mul(term, x2), W);
                term = big_div_u32(term, n);
                term = big_div_u32(term, n + 1u);
                if (term.empty()) {
                    break;
                }
                cos_val = sub ? big_sub(cos_val, term) : big_add(cos_val, term);
                sub = !sub;
            }
        }

        if (swapped) {
            return { std::move(cos_val), std::move(sin_val) };
        }
        return { std::move(sin_val), std::move(cos_val) };
    }
};

// Exception-safe raw-command return wrapper: prevents C++ exceptions (e.g. std::bad_alloc)
// from unwinding across `extern "C"` ABI boundaries in `EDK_DEFINE_NAMED_RAW_CMD` commands.
template <typename Fn>
inline void return_unlnum_safe(abi::mdata_inf* result, Fn&& compute) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    try {
        UnlNum value = compute();
        return_boxed_object<UnlNum>(result, std::move(value));
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        return_boxed_object<UnlNum>(result);
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in eCalc UnlNum command");
        return_boxed_object<UnlNum>(result);
    }
}

} // namespace edk_lib::ecalc
