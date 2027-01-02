#include "library.hpp"
#include "ecalc_unlnum.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>

namespace edk_lib::ecalc {

UnlNum UnlNum::one() {
    UnlNum r;
    r.int_[0] = 1u;
    return r;
}

UnlNum UnlNum::from_uint64(std::uint64_t v) {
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

UnlNum UnlNum::from_int64(std::int64_t v) {
    if (v >= 0) {
        return from_uint64(static_cast<std::uint64_t>(v));
    }
    const std::uint64_t mag = ~static_cast<std::uint64_t>(v) + 1u;
    UnlNum r = from_uint64(mag);
    r.neg_ = true;
    return r;
}

void UnlNum::reset_zero() noexcept {
    neg_ = false;
    int_.assign(1u, 0u);
    frac_.clear();
    has_zero_frac_ = false;
}

std::size_t UnlNum::count_digits_u32(std::uint32_t v) noexcept {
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

std::size_t UnlNum::count_frac_limb_sig_digits(std::uint32_t v) noexcept {
    if (v == 0u) return 0u;
    std::size_t digits = kBaseDigits;
    while (digits > 0u && (v % 10u) == 0u) {
        v /= 10u;
        --digits;
    }
    return digits;
}

std::int32_t UnlNum::clamp_to_i32(std::size_t n) noexcept {
    constexpr std::size_t kMax = static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)());
    return static_cast<std::int32_t>(n > kMax ? kMax : n);
}

void UnlNum::append_u32_unpadded(std::string& out, std::uint32_t v) {
    char buf[16];
    auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
    (void)ec;
    out.append(buf, static_cast<std::size_t>(ptr - buf));
}

void UnlNum::append_u32_padded9(std::string& out, std::uint32_t v) {
    char buf[9];
    for (int i = 8; i >= 0; --i) {
        buf[i] = static_cast<char>('0' + (v % 10u));
        v /= 10u;
    }
    out.append(buf, 9u);
}

void UnlNum::trim_int() noexcept {
    while (int_.size() > 1u && int_.back() == 0u) {
        int_.pop_back();
    }
    if (int_.empty()) {
        int_.push_back(0u);
    }
}

void UnlNum::trim_frac() noexcept {
    while (!frac_.empty() && frac_.back() == 0u) {
        frac_.pop_back();
    }
}

std::int32_t UnlNum::int_str_len() const noexcept {
    if (int_.empty()) {
        return 1;
    }
    const std::size_t top_digits = count_digits_u32(int_.back());
    const std::size_t total = (int_.size() - 1u) * kBaseDigits + top_digits;
    return clamp_to_i32(total);
}

std::int32_t UnlNum::float_str_len() const noexcept {
    if (frac_.empty()) {
        return 0;
    }
    const std::size_t last_sig = count_frac_limb_sig_digits(frac_.back());
    const std::size_t total = (frac_.size() - 1u) * kBaseDigits + last_sig;
    return clamp_to_i32(total);
}

std::int32_t UnlNum::str_len() const noexcept {
    std::size_t total = static_cast<std::size_t>(int_str_len());
    if (!frac_.empty()) {
        total += 1u + static_cast<std::size_t>(float_str_len());
    }
    if (neg_) {
        total += 1u;
    }
    return clamp_to_i32(total);
}

// 命令 74「取字符」：按 export_string() 格式做 1 基下标索引，越界返回空格 ' ' (0x20)。
std::uint8_t UnlNum::get_any_char(std::int32_t pos_1based) const noexcept {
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

bool UnlNum::validate_decimal_string(std::string_view sv) noexcept {
    const std::size_t len = sv.size();
    if (len == 0u) return false;

    const char first = sv[0];
    if (first >= '0' && first <= '9') {
        // 非负十进制串
    } else if (first == '-') {
        if (len < 2u) return false;
        const char second = sv[1];
        if (second < '0' || second > '9') return false;
        if (second == '0') {
            // 拒绝 "-0"、"-00"、"-0."、"-00.33"，允许 "-0.0"、"-0.5"。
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

bool UnlNum::parse_validated_decimal(std::string_view sv) {
    neg_ = (!sv.empty() && sv[0] == '-');
    if (neg_) {
        sv.remove_prefix(1u);
    }

    const std::size_t dot = sv.find('.');
    std::string_view int_sv = (dot == std::string_view::npos) ? sv : sv.substr(0u, dot);
    std::string_view frac_sv = (dot == std::string_view::npos) ? std::string_view{} : sv.substr(dot + 1u);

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
        std::string_view sig_frac = frac_sv;
        while (!sig_frac.empty() && sig_frac.back() == '0') {
            sig_frac.remove_suffix(1u);
        }
        if (sig_frac.empty()) {
            has_zero_frac_ = true;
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

bool UnlNum::import_string(std::string_view sv) {
    if (!validate_decimal_string(sv)) {
        reset_zero();
        return false;
    }
    return parse_validated_decimal(sv);
}

std::string UnlNum::export_string() const {
    std::string out;
    out.reserve(static_cast<std::size_t>(str_len()));

    if (neg_) {
        out.push_back('-');
    }

    append_u32_unpadded(out, int_.back());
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

bool UnlNum::import_txt_file(std::string_view path_sv, bool ignore_illegal) {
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

bool UnlNum::export_txt_file(std::string_view path_sv, bool overwrite) const {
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

// 将 std::to_chars 输出的普通或科学计数法字符串展开为精确的 int_ + frac_ 表示。
bool UnlNum::parse_scientific_decimal(std::string_view sv) {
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

template <typename FloatT>
bool UnlNum::import_floating(FloatT v) {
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

bool UnlNum::import_mdata(const abi::mdata_inf* slot) {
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

bool UnlNum::try_int_mag_u64(std::uint64_t& out) const noexcept {
    if (int_.size() > 3u) return false;
    if (int_.size() == 1u) {
        out = int_[0];
        return true;
    }
    if (int_.size() == 2u) {
        out = static_cast<std::uint64_t>(int_[1]) * kBase + int_[0];
        return true;
    }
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

// 提取最高 24 位有效数字做双精度范围转换，超出 [DBL_TRUE_MIN, DBL_MAX] 时返回 false。
bool UnlNum::try_to_double_exact_range(double& out) const noexcept {
    out = 0.0;
    if (is_zero()) {
        return true;
    }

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
        for (std::size_t d = top_len; d-- > 0u && sig_digits < kSigLimit; ) {
            push_digit(static_cast<char>('0' + (int_.back() / kPow10[d]) % 10u));
        }
        for (std::size_t i = int_.size() - 1u; i-- > 0u && sig_digits < kSigLimit; ) {
            const std::uint32_t limb = int_[i];
            for (std::size_t d = kBaseDigits; d-- > 0u && sig_digits < kSigLimit; ) {
                push_digit(static_cast<char>('0' + (limb / kPow10[d]) % 10u));
            }
        }
        for (std::size_t i = 0u; i < frac_.size() && sig_digits < kSigLimit; ++i) {
            const std::uint32_t limb = frac_[i];
            for (std::size_t d = kBaseDigits; d-- > 0u && sig_digits < kSigLimit; ) {
                push_digit(static_cast<char>('0' + (limb / kPow10[d]) % 10u));
            }
        }
    } else {
        std::size_t first_nz = 0u;
        while (first_nz < frac_.size() && frac_[first_nz] == 0u) {
            ++first_nz;
        }
        if (first_nz >= frac_.size()) {
            return true;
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

// 命令 70「取类型」：0 非任何类型，1 字节型，2 短整数型，3 整数型，4 长整数型，5 小数型，6 双精度小数型。
bool UnlNum::is_int8() const noexcept {
    if (has_float()) return false;
    if (is_zero()) return true;
    return !neg_ && int_.size() == 1u && int_[0] <= 255u;
}

bool UnlNum::is_int16() const noexcept {
    if (has_float()) return false;
    if (is_zero()) return true;
    if (int_.size() != 1u) return false;
    return neg_ ? (int_[0] <= 32768u) : (int_[0] <= 32767u);
}

bool UnlNum::is_int32() const noexcept {
    if (has_float()) return false;
    if (is_zero()) return true;
    std::uint64_t mag = 0u;
    if (!try_int_mag_u64(mag)) return false;
    return neg_ ? (mag <= 2147483648ULL) : (mag <= 2147483647ULL);
}

bool UnlNum::is_int64() const noexcept {
    if (has_float()) return false;
    if (is_zero()) return true;
    std::uint64_t mag = 0u;
    if (!try_int_mag_u64(mag)) return false;
    return neg_ ? (mag <= 9223372036854775808ULL) : (mag <= 9223372036854775807ULL);
}

bool UnlNum::is_float32() const noexcept {
    if (is_zero()) return true;
    double d = 0.0;
    if (!try_to_double_exact_range(d)) return false;
    const double ad = std::fabs(d);
    constexpr double kFltMax = static_cast<double>((std::numeric_limits<float>::max)());
    constexpr double kFltTrueMin = static_cast<double>(std::numeric_limits<float>::denorm_min());
    return ad >= kFltTrueMin && ad <= kFltMax;
}

bool UnlNum::is_float64() const noexcept {
    if (is_zero()) return true;
    double d = 0.0;
    return try_to_double_exact_range(d);
}

std::int32_t UnlNum::get_num_format() const noexcept {
    if (is_int8())    return 1;
    if (is_int16())   return 2;
    if (is_int32())   return 3;
    if (is_int64())   return 4;
    if (is_float32()) return 5;
    if (is_float64()) return 6;
    return 0;
}

std::uint8_t UnlNum::export_int8() const noexcept {
    if (!is_int8()) return 0u;
    return static_cast<std::uint8_t>(int_[0]);
}

std::int16_t UnlNum::export_int16() const noexcept {
    if (!is_int16()) return 0;
    if (is_zero()) return 0;
    const std::int32_t v = static_cast<std::int32_t>(int_[0]);
    return static_cast<std::int16_t>(neg_ ? -v : v);
}

std::int32_t UnlNum::export_int32() const noexcept {
    if (!is_int32()) return 0;
    if (is_zero()) return 0;
    std::uint64_t mag = 0u;
    (void)try_int_mag_u64(mag);
    if (!neg_) {
        return static_cast<std::int32_t>(mag);
    }
    return static_cast<std::int32_t>(~mag + 1u);
}

std::int64_t UnlNum::export_int64() const noexcept {
    if (!is_int64()) return 0;
    if (is_zero()) return 0;
    std::uint64_t mag = 0u;
    (void)try_int_mag_u64(mag);
    if (!neg_) {
        return static_cast<std::int64_t>(mag);
    }
    return static_cast<std::int64_t>(~mag + 1u);
}

float UnlNum::export_float() const noexcept {
    if (is_zero()) return 0.0f;
    double d = 0.0;
    if (!try_to_double_exact_range(d)) return 0.0f;
    const double ad = std::fabs(d);
    constexpr double kFltMax = static_cast<double>((std::numeric_limits<float>::max)());
    constexpr double kFltTrueMin = static_cast<double>(std::numeric_limits<float>::denorm_min());
    if (ad < kFltTrueMin || ad > kFltMax) return 0.0f;
    return static_cast<float>(d);
}

double UnlNum::export_double() const noexcept {
    if (is_zero()) return 0.0;
    double d = 0.0;
    return try_to_double_exact_range(d) ? d : 0.0;
}

} // namespace edk_lib::ecalc
