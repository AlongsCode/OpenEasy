#include "library.hpp"
#include "ecalc_unlnum.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

int UnlNum::compare_abs(const UnlNum& a, const UnlNum& b) noexcept {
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

int UnlNum::compare(const UnlNum& rhs) const noexcept {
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

UnlNum UnlNum::int_part() const {
    UnlNum r;
    r.int_ = int_;
    r.neg_ = neg_ && !(int_.size() == 1u && int_[0] == 0u);
    return r;
}

UnlNum UnlNum::float_part() const {
    if (frac_.empty()) {
        return zero();
    }
    UnlNum r;
    r.int_.assign(1u, 0u);
    r.frac_ = frac_;
    r.neg_ = neg_;
    return r;
}

UnlNum UnlNum::abs() const {
    UnlNum r = *this;
    r.neg_ = false;
    return r;
}

bool UnlNum::negate_inplace() noexcept {
    if (is_zero()) {
        neg_ = false;
    } else {
        neg_ = !neg_;
    }
    return true;
}

bool UnlNum::kill_float_inplace() noexcept {
    frac_.clear();
    has_zero_frac_ = false;
    if (is_zero()) {
        neg_ = false;
    }
    return true;
}

bool UnlNum::kill_int_inplace() noexcept {
    int_.assign(1u, 0u);
    if (is_zero()) {
        neg_ = false;
    }
    return true;
}

bool UnlNum::kill_back_zero_inplace() noexcept {
    trim_frac();
    has_zero_frac_ = false;
    if (is_zero()) {
        neg_ = false;
    }
    return true;
}

UnlNum UnlNum::add_abs(const UnlNum& a, const UnlNum& b) {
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

// 假定 |a| >= |b|。
UnlNum UnlNum::sub_abs(const UnlNum& a, const UnlNum& b) {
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

UnlNum UnlNum::add(const UnlNum& rhs) const {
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

UnlNum UnlNum::sub(const UnlNum& rhs) const {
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

UnlNum UnlNum::mul(const UnlNum& rhs) const {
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

UnlNum UnlNum::div(const UnlNum& rhs, std::int32_t prec) const {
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

UnlNum UnlNum::div_exact(const UnlNum& rhs) const {
    return div(rhs, 0);
}

UnlNum UnlNum::mod(const UnlNum& rhs) const {
    if (is_zero()) {
        return zero();
    }
    if (rhs.is_zero()) {
        // 除数为 0 时按 a - 0*0 返回 a 本身。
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

// 无符号 10^9 基数大整数基础运算（Karatsuba 乘法 + Knuth Algorithm D 除法）
void UnlNum::big_trim(Big& a) noexcept {
    while (!a.empty() && a.back() == 0u) {
        a.pop_back();
    }
}

int UnlNum::big_cmp(const Big& a, const Big& b) noexcept {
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

UnlNum::Big UnlNum::big_add(const Big& a, const Big& b) {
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

// 假定 a >= b。
UnlNum::Big UnlNum::big_sub(const Big& a, const Big& b) {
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

UnlNum::Big UnlNum::big_mul_u32(const Big& a, std::uint32_t m) {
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

UnlNum::Big UnlNum::big_div_u32(const Big& a, std::uint32_t d, std::uint32_t* out_rem) {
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

UnlNum::Big UnlNum::big_lshift_limbs(const Big& a, std::size_t limbs) {
    if (a.empty() || limbs == 0u) return a;
    Big out(limbs + a.size(), 0u);
    std::copy(a.begin(), a.end(), out.begin() + static_cast<std::ptrdiff_t>(limbs));
    return out;
}

UnlNum::Big UnlNum::big_rshift_limbs(const Big& a, std::size_t limbs) {
    if (limbs >= a.size()) return {};
    Big out(a.begin() + static_cast<std::ptrdiff_t>(limbs), a.end());
    big_trim(out);
    return out;
}

UnlNum::Big UnlNum::big_mul_pow10(const Big& a, std::size_t k) {
    if (a.empty() || k == 0u) return a;
    const std::size_t whole_limbs = k / kBaseDigits;
    const std::size_t rem_digits = k % kBaseDigits;
    Big scaled = (rem_digits > 0u) ? big_mul_u32(a, kPow10[rem_digits]) : a;
    return big_lshift_limbs(scaled, whole_limbs);
}

UnlNum::Big UnlNum::big_mul_schoolbook(const Big& a, const Big& b) {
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

void UnlNum::big_add_shifted_inplace(Big& dst, const Big& src, std::size_t shift) {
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

UnlNum::Big UnlNum::big_mul(const Big& a, const Big& b) {
    if (a.empty() || b.empty()) return {};
    constexpr std::size_t kKaratsubaThreshold = 48u;
    if (a.size() <= kKaratsubaThreshold || b.size() <= kKaratsubaThreshold) {
        return big_mul_schoolbook(a, b);
    }

    const std::size_t n = (a.size() > b.size()) ? a.size() : b.size();
    const std::size_t m = n / 2u;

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

// 10^9 基数下的 Knuth Algorithm D 长除法，返回 {商, 余数}。
std::pair<UnlNum::Big, UnlNum::Big> UnlNum::big_divmod(const Big& u, const Big& v) {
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

    const std::uint32_t norm = static_cast<std::uint32_t>(
        static_cast<std::uint64_t>(kBase) / (static_cast<std::uint64_t>(v[n - 1u]) + 1ULL));

    Big un = big_mul_u32(u, norm);
    un.resize(u.size() + 1u, 0u);
    Big vn = big_mul_u32(v, norm);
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

UnlNum::Big UnlNum::to_scaled_big(const UnlNum& x) {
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

UnlNum UnlNum::from_scaled_big(Big val, std::size_t frac_limbs, bool neg) {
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

UnlNum UnlNum::from_decimal_scaled_big(Big val, std::size_t dec_digits, bool neg) {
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

} // namespace edk_lib::ecalc
