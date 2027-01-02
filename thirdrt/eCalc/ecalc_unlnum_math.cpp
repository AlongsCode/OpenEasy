#include "library.hpp"
#include "ecalc_unlnum.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

void UnlNum::add_one_to_int() {
    add_one_at_int_limb(0u);
}

void UnlNum::add_one_at_int_limb(std::size_t start_idx) {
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

void UnlNum::propagate_frac_carry(std::size_t len) {
    for (std::size_t i = len; i-- > 0u; ) {
        if (++frac_[i] < kBase) {
            return;
        }
        frac_[i] = 0u;
    }
    add_one_to_int();
}

// 命令 98「求次方」：取指数整数部分做快速幂；x^0 = 1，负整数指数按默认 20 位小数精度求倒数。
UnlNum UnlNum::pow(const UnlNum& exp) const {
    const bool exp_int_zero = (exp.int_.size() == 1u && exp.int_[0] == 0u);
    if (exp_int_zero) {
        return one();
    }
    const bool exp_neg = exp.neg_;
    if (is_zero()) {
        return zero();
    }
    if (frac_.empty() && int_.size() == 1u && int_[0] == 1u) {
        UnlNum r = one();
        if (neg_ && ((exp.int_[0] & 1u) != 0u)) {
            r.neg_ = true;
        }
        return r;
    }

    std::uint64_t e_abs = 0u;
    if (!exp.try_int_mag_u64(e_abs)) {
        return zero();
    }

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

// 命令 101「四舍五入」：半值远离零舍入；pos > 0 保留小数位，pos == 0 取整，pos < 0 向小数点左侧整数位舍入。
UnlNum UnlNum::round(std::int32_t pos) const {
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

    const std::uint64_t k = static_cast<std::uint64_t>(-static_cast<std::int64_t>(pos));
    const std::uint64_t ilen = static_cast<std::uint64_t>(r.int_str_len());
    if (k >= ilen) {
        // |pos| >= 整数位数时按约定保持原值不变。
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

// 角度制高精度三角函数与定点 pi / Taylor 级数辅助实现
std::pair<std::uint32_t, bool> UnlNum::reduce_int_deg_mod360() const noexcept {
    std::uint64_t rem = 0u;
    for (std::size_t i = int_.size(); i-- > 0u; ) {
        rem = (rem * kBase + int_[i]) % 360u;
    }
    const bool int_is_zero = (int_.size() == 1u && int_[0] == 0u);
    return { static_cast<std::uint32_t>(rem), neg_ && !int_is_zero };
}

std::size_t UnlNum::trig_work_limbs(std::size_t prec, std::size_t guard_digits) noexcept {
    const std::size_t total_digits = prec + guard_digits;
    return (total_digits + kBaseDigits - 1u) / kBaseDigits + 1u;
}

UnlNum::Big UnlNum::arctan_inv_scaled(std::uint32_t inv_m, std::size_t W) {
    Big one_scaled(W + 1u, 0u);
    one_scaled[W] = 1u;

    Big term = big_div_u32(one_scaled, inv_m);
    Big sum = term;
    const std::uint32_t m2 = inv_m * inv_m;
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

// 计算 floor(pi * (10^9)^W)：W <= 25 直接查 225 位常量表，更高精度采用 Machin 公式 pi = 16*atan(1/5) - 4*atan(1/239)。
UnlNum::Big UnlNum::compute_pi_scaled(std::size_t W) {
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

// 计算 [0, 90] 度第一象限内的定点 sin(deg) / cos(deg)（按余角归约至 [0, 45] 度后展开 Taylor 级数）。
std::pair<UnlNum::Big, UnlNum::Big> UnlNum::compute_sin_cos_q1(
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

UnlNum UnlNum::sin_deg(std::int32_t prec) const {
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

UnlNum UnlNum::cos_deg(std::int32_t prec) const {
    if (prec < 0 || prec > kMaxTrigPrec) return zero();
    const auto [rem, orig_neg] = reduce_int_deg_mod360();
    (void)orig_neg;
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

UnlNum UnlNum::tan_deg(std::int32_t prec) const {
    if (prec < 0 || prec > kMaxTrigPrec) return zero();
    const auto [rem, orig_neg] = reduce_int_deg_mod360();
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

// 命令 108「求余切」（英文命令名 Atn，符号 ecalc_fnUnlNumATan，实际计算角度余切 cot(deg)）
UnlNum UnlNum::cot_deg(std::int32_t prec) const {
    if (prec < 0 || prec > kMaxTrigPrec) return zero();
    const auto [rem, orig_neg] = reduce_int_deg_mod360();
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

} // namespace edk_lib::ecalc
