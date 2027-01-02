#pragma once

#include "ecalc_core.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

// 类型 9「大数」（UnlNum）任意精度十进制数：
//   - 采用 B = 10^9 基数（每个 uint32_t 分段存 9 位十进制数）。
//   - int_：低位在前（LSB-first）的整数分段，非空，除零值 {0} 外无高位零分段。
//   - frac_：高位在前（MSB-first）的小数分段（frac_[0] 对应 10^-1..10^-9），无尾部零分段。
//   - has_zero_frac_：记录显式输入的全零小数部分（如 "0.0"、"1.000"），在调用清除尾导零或清除小数前使 has_float() 返回真，数值比较仍保持数学等价。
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

    // 运算规模与导入体积上限。
    static constexpr std::size_t  kMaxPowDigits       = 10'000'000u;
    static constexpr std::int32_t kNegPowDefaultPrec  = 20;
    static constexpr std::int32_t kMaxDivPrec         = 1'000'000;
    static constexpr std::int32_t kMaxTrigPrec        = 50'000;
    static constexpr std::size_t  kMaxImportFileBytes = 64u * 1024u * 1024u;

    UnlNum() : neg_(false), int_(1u, 0u), frac_{}, has_zero_frac_(false) {}

    [[nodiscard]] static UnlNum zero() { return UnlNum{}; }
    [[nodiscard]] static UnlNum one();
    [[nodiscard]] static UnlNum from_uint64(std::uint64_t v);
    [[nodiscard]] static UnlNum from_int64(std::int64_t v);

    void reset_zero() noexcept;

    // 状态查询与字符提取（命令 71..74, 82..84）
    [[nodiscard]] bool is_zero() const noexcept {
        return int_.size() == 1u && int_[0] == 0u && frac_.empty();
    }

    [[nodiscard]] bool get_signal() const noexcept { return !neg_; }
    [[nodiscard]] bool has_float() const noexcept { return !frac_.empty() || has_zero_frac_; }

    [[nodiscard]] std::int32_t int_str_len() const noexcept;
    [[nodiscard]] std::int32_t float_str_len() const noexcept;
    [[nodiscard]] std::int32_t str_len() const noexcept;
    [[nodiscard]] std::uint8_t get_any_char(std::int32_t pos_1based) const noexcept;

    // 导入、导出与数值类型判定（命令 65..70, 75..80）
    bool import_string(std::string_view sv);
    [[nodiscard]] std::string export_string() const;
    bool import_txt_file(std::string_view path_sv, bool ignore_illegal);
    [[nodiscard]] bool export_txt_file(std::string_view path_sv, bool overwrite) const;
    bool import_mdata(const abi::mdata_inf* slot);

    [[nodiscard]] bool is_int8() const noexcept;
    [[nodiscard]] bool is_int16() const noexcept;
    [[nodiscard]] bool is_int32() const noexcept;
    [[nodiscard]] bool is_int64() const noexcept;
    [[nodiscard]] bool is_float32() const noexcept;
    [[nodiscard]] bool is_float64() const noexcept;
    [[nodiscard]] std::int32_t get_num_format() const noexcept;

    [[nodiscard]] std::uint8_t export_int8() const noexcept;
    [[nodiscard]] std::int16_t export_int16() const noexcept;
    [[nodiscard]] std::int32_t export_int32() const noexcept;
    [[nodiscard]] std::int64_t export_int64() const noexcept;
    [[nodiscard]] float export_float() const noexcept;
    [[nodiscard]] double export_double() const noexcept;

    // 大小比较（命令 85..89）
    [[nodiscard]] int compare(const UnlNum& rhs) const noexcept;
    [[nodiscard]] bool operator==(const UnlNum& rhs) const noexcept { return compare(rhs) == 0; }
    [[nodiscard]] bool operator>(const UnlNum& rhs) const noexcept  { return compare(rhs) > 0; }
    [[nodiscard]] bool operator<(const UnlNum& rhs) const noexcept  { return compare(rhs) < 0; }
    [[nodiscard]] bool operator>=(const UnlNum& rhs) const noexcept { return compare(rhs) >= 0; }
    [[nodiscard]] bool operator<=(const UnlNum& rhs) const noexcept { return compare(rhs) <= 0; }

    // 整数/小数部分提取与原地修改（命令 90, 91, 99, 100, 102..104）
    [[nodiscard]] UnlNum int_part() const;
    [[nodiscard]] UnlNum float_part() const;
    [[nodiscard]] UnlNum abs() const;
    bool negate_inplace() noexcept;
    bool kill_float_inplace() noexcept;
    bool kill_int_inplace() noexcept;
    bool kill_back_zero_inplace() noexcept;

    // 四则运算、乘方与四舍五入（命令 92..98, 101）
    [[nodiscard]] UnlNum add(const UnlNum& rhs) const;
    [[nodiscard]] UnlNum sub(const UnlNum& rhs) const;
    [[nodiscard]] UnlNum mul(const UnlNum& rhs) const;
    [[nodiscard]] UnlNum div(const UnlNum& rhs, std::int32_t prec) const;
    [[nodiscard]] UnlNum div_exact(const UnlNum& rhs) const;
    [[nodiscard]] UnlNum mod(const UnlNum& rhs) const;
    [[nodiscard]] UnlNum pow(const UnlNum& exp) const;
    [[nodiscard]] UnlNum round(std::int32_t pos) const;

    // 角度制高精度三角函数（命令 105..108，仅取整数部分角度计算）
    [[nodiscard]] UnlNum sin_deg(std::int32_t prec) const;
    [[nodiscard]] UnlNum cos_deg(std::int32_t prec) const;
    [[nodiscard]] UnlNum tan_deg(std::int32_t prec) const;
    [[nodiscard]] UnlNum cot_deg(std::int32_t prec) const;

private:
    using Big = std::vector<std::uint32_t>; // LSB-first 无符号 10^9 基数大整数，空向量表示 0。

    bool neg_ = false;
    std::vector<std::uint32_t> int_;
    std::vector<std::uint32_t> frac_;
    bool has_zero_frac_ = false;

    static std::size_t count_digits_u32(std::uint32_t v) noexcept;
    static std::size_t count_frac_limb_sig_digits(std::uint32_t v) noexcept;
    static std::int32_t clamp_to_i32(std::size_t n) noexcept;
    static void append_u32_unpadded(std::string& out, std::uint32_t v);
    static void append_u32_padded9(std::string& out, std::uint32_t v);

    void trim_int() noexcept;
    void trim_frac() noexcept;
    void add_one_to_int();
    void add_one_at_int_limb(std::size_t start_idx);
    void propagate_frac_carry(std::size_t len);

    static bool validate_decimal_string(std::string_view sv) noexcept;
    bool parse_validated_decimal(std::string_view sv);
    template <typename FloatT>
    bool import_floating(FloatT v);
    bool parse_scientific_decimal(std::string_view sv);

    [[nodiscard]] bool try_int_mag_u64(std::uint64_t& out) const noexcept;
    [[nodiscard]] bool try_to_double_exact_range(double& out) const noexcept;

    [[nodiscard]] static int compare_abs(const UnlNum& a, const UnlNum& b) noexcept;
    [[nodiscard]] static UnlNum add_abs(const UnlNum& a, const UnlNum& b);
    [[nodiscard]] static UnlNum sub_abs(const UnlNum& a, const UnlNum& b);

    static void big_trim(Big& a) noexcept;
    [[nodiscard]] static int big_cmp(const Big& a, const Big& b) noexcept;
    [[nodiscard]] static Big big_add(const Big& a, const Big& b);
    [[nodiscard]] static Big big_sub(const Big& a, const Big& b);
    [[nodiscard]] static Big big_mul_u32(const Big& a, std::uint32_t m);
    [[nodiscard]] static Big big_div_u32(const Big& a, std::uint32_t d, std::uint32_t* out_rem = nullptr);
    [[nodiscard]] static Big big_lshift_limbs(const Big& a, std::size_t limbs);
    [[nodiscard]] static Big big_rshift_limbs(const Big& a, std::size_t limbs);
    [[nodiscard]] static Big big_mul_pow10(const Big& a, std::size_t k);
    [[nodiscard]] static Big big_mul_schoolbook(const Big& a, const Big& b);
    static void big_add_shifted_inplace(Big& dst, const Big& src, std::size_t shift);
    [[nodiscard]] static Big big_mul(const Big& a, const Big& b);
    [[nodiscard]] static std::pair<Big, Big> big_divmod(const Big& u, const Big& v);

    [[nodiscard]] static Big to_scaled_big(const UnlNum& x);
    [[nodiscard]] static UnlNum from_scaled_big(Big val, std::size_t frac_limbs, bool neg);
    [[nodiscard]] static UnlNum from_decimal_scaled_big(Big val, std::size_t dec_digits, bool neg);

    [[nodiscard]] std::pair<std::uint32_t, bool> reduce_int_deg_mod360() const noexcept;
    static std::size_t trig_work_limbs(std::size_t prec, std::size_t guard_digits) noexcept;
    [[nodiscard]] static Big arctan_inv_scaled(std::uint32_t inv_m, std::size_t W);
    [[nodiscard]] static Big compute_pi_scaled(std::size_t W);
    [[nodiscard]] static std::pair<Big, Big> compute_sin_cos_q1(
        std::uint32_t deg, std::size_t W, bool want_sin, bool want_cos);
};

// 大数返回值异常隔离封装，防止 C++ 异常跨越 extern "C" 命令边界。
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
