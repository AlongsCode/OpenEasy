#include "dp1_core.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace edk_lib::dp1 {

namespace {

class BigUInt {
public:
    // 小端 base-2^32 字组；规范零值以 limbs.empty() 表示。
    std::vector<std::uint32_t> limbs;

    BigUInt() = default;
    explicit BigUInt(std::uint32_t v) {
        if (v != 0u) limbs.push_back(v);
    }

    [[nodiscard]] bool is_zero() const noexcept { return limbs.empty(); }
    [[nodiscard]] bool is_one() const noexcept { return limbs.size() == 1 && limbs[0] == 1u; }
    [[nodiscard]] bool is_odd() const noexcept { return !limbs.empty() && ((limbs[0] & 1u) != 0u); }

    void trim() noexcept {
        while (!limbs.empty() && limbs.back() == 0u) {
            limbs.pop_back();
        }
    }

    [[nodiscard]] std::size_t bit_length() const noexcept {
        if (limbs.empty()) return 0;
        return (limbs.size() - 1u) * 32u + static_cast<std::size_t>(32 - std::countl_zero(limbs.back()));
    }

    [[nodiscard]] bool get_bit(std::size_t idx) const noexcept {
        const std::size_t w = idx >> 5;
        if (w >= limbs.size()) return false;
        return ((limbs[w] >> (idx & 31u)) & 1u) != 0u;
    }

    [[nodiscard]] static int cmp(const BigUInt& a, const BigUInt& b) noexcept {
        if (a.limbs.size() != b.limbs.size()) {
            return a.limbs.size() < b.limbs.size() ? -1 : 1;
        }
        for (std::size_t i = a.limbs.size(); i > 0; --i) {
            const std::uint32_t la = a.limbs[i - 1];
            const std::uint32_t lb = b.limbs[i - 1];
            if (la != lb) return la < lb ? -1 : 1;
        }
        return 0;
    }

    [[nodiscard]] static BigUInt add(const BigUInt& a, const BigUInt& b) {
        const std::size_t n = (std::max)(a.limbs.size(), b.limbs.size());
        BigUInt res;
        res.limbs.resize(n, 0);
        std::uint64_t carry = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint64_t av = (i < a.limbs.size()) ? a.limbs[i] : 0u;
            const std::uint64_t bv = (i < b.limbs.size()) ? b.limbs[i] : 0u;
            const std::uint64_t sum = av + bv + carry;
            res.limbs[i] = static_cast<std::uint32_t>(sum);
            carry = sum >> 32;
        }
        if (carry) res.limbs.push_back(static_cast<std::uint32_t>(carry));
        res.trim();
        return res;
    }

    // 要求 a >= b
    [[nodiscard]] static BigUInt sub(const BigUInt& a, const BigUInt& b) {
        BigUInt res;
        res.limbs.resize(a.limbs.size(), 0);
        std::int64_t borrow = 0;
        for (std::size_t i = 0; i < a.limbs.size(); ++i) {
            const std::int64_t av = static_cast<std::int64_t>(a.limbs[i]);
            const std::int64_t bv = (i < b.limbs.size()) ? static_cast<std::int64_t>(b.limbs[i]) : 0;
            std::int64_t diff = av - bv - borrow;
            if (diff < 0) {
                diff += (1LL << 32);
                borrow = 1;
            } else {
                borrow = 0;
            }
            res.limbs[i] = static_cast<std::uint32_t>(diff);
        }
        res.trim();
        return res;
    }

    [[nodiscard]] static BigUInt mul(const BigUInt& a, const BigUInt& b) {
        if (a.is_zero() || b.is_zero()) return {};
        BigUInt res;
        res.limbs.assign(a.limbs.size() + b.limbs.size(), 0u);
        for (std::size_t i = 0; i < a.limbs.size(); ++i) {
            std::uint64_t carry = 0;
            const std::uint64_t ai = a.limbs[i];
            for (std::size_t j = 0; j < b.limbs.size(); ++j) {
                const std::uint64_t prod = ai * b.limbs[j] + res.limbs[i + j] + carry;
                res.limbs[i + j] = static_cast<std::uint32_t>(prod);
                carry = prod >> 32;
            }
            res.limbs[i + b.limbs.size()] = static_cast<std::uint32_t>(carry);
        }
        res.trim();
        return res;
    }

    // Knuth Algorithm D：返回 {商, 余数}；v == 0 时返回 {0, 0}。
    [[nodiscard]] static std::pair<BigUInt, BigUInt> divmod(const BigUInt& u, const BigUInt& v) {
        if (v.is_zero()) return { {}, {} };
        const int c = cmp(u, v);
        if (c < 0) return { {}, u };
        if (c == 0) return { BigUInt(1u), {} };

        if (v.limbs.size() == 1) {
            const std::uint64_t d = v.limbs[0];
            BigUInt q;
            q.limbs.resize(u.limbs.size(), 0u);
            std::uint64_t rem = 0;
            for (std::size_t i = u.limbs.size(); i > 0; --i) {
                const std::uint64_t cur = (rem << 32) | u.limbs[i - 1];
                q.limbs[i - 1] = static_cast<std::uint32_t>(cur / d);
                rem = cur % d;
            }
            q.trim();
            return { std::move(q), BigUInt(static_cast<std::uint32_t>(rem)) };
        }

        const std::size_t n = v.limbs.size();
        const std::size_t m = u.limbs.size() - n;
        const int s = std::countl_zero(v.limbs.back());

        std::vector<std::uint32_t> vn(n, 0u);
        if (s > 0) {
            for (std::size_t i = n - 1; i > 0; --i) {
                vn[i] = (v.limbs[i] << s) | (v.limbs[i - 1] >> (32 - s));
            }
            vn[0] = v.limbs[0] << s;
        } else {
            vn = v.limbs;
        }

        std::vector<std::uint32_t> un(m + n + 1, 0u);
        if (s > 0) {
            un[m + n] = u.limbs[m + n - 1] >> (32 - s);
            for (std::size_t i = m + n - 1; i > 0; --i) {
                un[i] = (u.limbs[i] << s) | (u.limbs[i - 1] >> (32 - s));
            }
            un[0] = u.limbs[0] << s;
        } else {
            std::copy(u.limbs.begin(), u.limbs.end(), un.begin());
        }

        BigUInt q;
        q.limbs.assign(m + 1, 0u);
        constexpr std::uint64_t kBase = 1ULL << 32;

        for (std::size_t j_rev = 0; j_rev <= m; ++j_rev) {
            const std::size_t j = m - j_rev;
            const std::uint64_t num = (static_cast<std::uint64_t>(un[j + n]) << 32) | un[j + n - 1];
            std::uint64_t qhat = num / vn[n - 1];
            std::uint64_t rhat = num % vn[n - 1];

            while (qhat >= kBase ||
                   qhat * vn[n - 2] > (rhat << 32) + un[j + n - 2]) {
                --qhat;
                rhat += vn[n - 1];
                if (rhat >= kBase) break;
            }

            std::int64_t borrow = 0;
            for (std::size_t i = 0; i < n; ++i) {
                const std::uint64_t p = qhat * vn[i];
                const std::int64_t t = static_cast<std::int64_t>(un[j + i]) -
                                       static_cast<std::int64_t>(p & 0xFFFFFFFFull) - borrow;
                un[j + i] = static_cast<std::uint32_t>(t);
                borrow = static_cast<std::int64_t>(p >> 32) - (t >> 32);
            }
            const std::int64_t top = static_cast<std::int64_t>(un[j + n]) - borrow;
            un[j + n] = static_cast<std::uint32_t>(top);

            if (top < 0) {
                --qhat;
                std::uint64_t carry = 0;
                for (std::size_t i = 0; i < n; ++i) {
                    const std::uint64_t sum = static_cast<std::uint64_t>(un[j + i]) + vn[i] + carry;
                    un[j + i] = static_cast<std::uint32_t>(sum);
                    carry = sum >> 32;
                }
                un[j + n] = static_cast<std::uint32_t>(un[j + n] + carry);
            }

            q.limbs[j] = static_cast<std::uint32_t>(qhat);
        }

        BigUInt r;
        r.limbs.resize(n, 0u);
        if (s > 0) {
            for (std::size_t i = 0; i + 1 < n; ++i) {
                r.limbs[i] = (un[i] >> s) | (un[i + 1] << (32 - s));
            }
            r.limbs[n - 1] = un[n - 1] >> s;
        } else {
            for (std::size_t i = 0; i < n; ++i) {
                r.limbs[i] = un[i];
            }
        }

        q.trim();
        r.trim();
        return { std::move(q), std::move(r) };
    }

    [[nodiscard]] static BigUInt mod(const BigUInt& a, const BigUInt& m) {
        return divmod(a, m).second;
    }

    // 模逆元 a^-1 mod m：互质时返回 {true, inv}，否则返回 {false, gcd(a, m)}（与 FreeLIP zinv 一致）。
    [[nodiscard]] static std::pair<bool, BigUInt> modinv(const BigUInt& a, const BigUInt& m) {
        if (m.is_zero() || m.is_one()) return { false, {} };
        BigUInt r0 = m;
        BigUInt r1 = mod(a, m);
        BigUInt t0;
        BigUInt t1(1u);
        bool t0_neg = false;
        bool t1_neg = false;

        while (!r1.is_zero()) {
            auto [q, r2] = divmod(r0, r1);
            BigUInt qt1 = mul(q, t1);
            BigUInt t2;
            bool t2_neg = false;
            if (t0_neg == t1_neg) {
                if (cmp(t0, qt1) >= 0) {
                    t2 = sub(t0, qt1);
                    t2_neg = t0_neg;
                } else {
                    t2 = sub(qt1, t0);
                    t2_neg = !t0_neg;
                }
            } else {
                t2 = add(t0, qt1);
                t2_neg = t0_neg;
            }
            if (t2.is_zero()) t2_neg = false;

            r0 = std::move(r1);
            r1 = std::move(r2);
            t0 = std::move(t1);
            t0_neg = t1_neg;
            t1 = std::move(t2);
            t1_neg = t2_neg;
        }

        if (!r0.is_one()) return { false, std::move(r0) };
        if (t0_neg && !t0.is_zero()) {
            BigUInt rem = mod(t0, m);
            return { true, rem.is_zero() ? BigUInt{} : sub(m, rem) };
        }
        return { true, mod(t0, m) };
    }

    // CIOS Montgomery 模乘（要求模数 n 为奇数，且 a, b < n）。
    [[nodiscard]] static BigUInt mont_mul(
        const BigUInt& a,
        const BigUInt& b,
        const BigUInt& n,
        std::uint32_t n0inv,
        std::vector<std::uint32_t>& scratch) {
        const std::size_t k = n.limbs.size();
        scratch.assign(k + 2, 0u);

        for (std::size_t i = 0; i < k; ++i) {
            const std::uint64_t ai = (i < a.limbs.size()) ? a.limbs[i] : 0u;
            std::uint64_t carry = 0;
            for (std::size_t j = 0; j < k; ++j) {
                const std::uint64_t bj = (j < b.limbs.size()) ? b.limbs[j] : 0u;
                const std::uint64_t prod = ai * bj + scratch[j] + carry;
                scratch[j] = static_cast<std::uint32_t>(prod);
                carry = prod >> 32;
            }
            const std::uint64_t sum = static_cast<std::uint64_t>(scratch[k]) + carry;
            scratch[k] = static_cast<std::uint32_t>(sum);
            scratch[k + 1] = static_cast<std::uint32_t>(sum >> 32);

            const std::uint32_t m = scratch[0] * n0inv;
            std::uint64_t carry2 = (static_cast<std::uint64_t>(m) * n.limbs[0] + scratch[0]) >> 32;
            for (std::size_t j = 1; j < k; ++j) {
                const std::uint64_t prod = static_cast<std::uint64_t>(m) * n.limbs[j] + scratch[j] + carry2;
                scratch[j - 1] = static_cast<std::uint32_t>(prod);
                carry2 = prod >> 32;
            }
            const std::uint64_t sum2 = static_cast<std::uint64_t>(scratch[k]) + carry2;
            scratch[k - 1] = static_cast<std::uint32_t>(sum2);
            scratch[k] = static_cast<std::uint32_t>(scratch[k + 1] + (sum2 >> 32));
            scratch[k + 1] = 0u;
        }

        bool ge = (scratch[k] != 0u);
        if (!ge) {
            ge = true;
            for (std::size_t i = k; i > 0; --i) {
                if (scratch[i - 1] != n.limbs[i - 1]) {
                    ge = scratch[i - 1] > n.limbs[i - 1];
                    break;
                }
            }
        }
        if (ge) {
            std::int64_t borrow = 0;
            for (std::size_t i = 0; i < k; ++i) {
                std::int64_t diff = static_cast<std::int64_t>(scratch[i]) -
                                    static_cast<std::int64_t>(n.limbs[i]) - borrow;
                if (diff < 0) {
                    diff += (1LL << 32);
                    borrow = 1;
                } else {
                    borrow = 0;
                }
                scratch[i] = static_cast<std::uint32_t>(diff);
            }
        }

        BigUInt res;
        res.limbs.assign(scratch.begin(), scratch.begin() + static_cast<std::ptrdiff_t>(k));
        res.trim();
        return res;
    }

    // 计算 (base ^ exp) mod n
    [[nodiscard]] static BigUInt modexp(const BigUInt& base_in, const BigUInt& exp, const BigUInt& n) {
        if (n.is_zero() || n.is_one()) return {};
        const BigUInt base = mod(base_in, n);
        if (exp.is_zero()) return BigUInt(1u);
        if (base.is_zero()) return {};

        if (!n.is_odd()) {
            // 偶数模数回退为平方-乘算法
            BigUInt acc(1u);
            const std::size_t bits = exp.bit_length();
            for (std::size_t i = bits; i > 0; --i) {
                acc = mod(mul(acc, acc), n);
                if (exp.get_bit(i - 1)) {
                    acc = mod(mul(acc, base), n);
                }
            }
            return acc;
        }

        // 奇数模数采用 4-bit 固定窗口 CIOS Montgomery 模幂
        const std::size_t k = n.limbs.size();
        std::uint32_t inv = 1u;
        for (int i = 0; i < 5; ++i) {
            inv *= (2u - n.limbs[0] * inv);
        }
        const std::uint32_t n0inv = 0u - inv;

        BigUInt r2_pow;
        r2_pow.limbs.assign(2u * k + 1u, 0u);
        r2_pow.limbs[2u * k] = 1u;
        const BigUInt r2 = mod(r2_pow, n);

        std::vector<std::uint32_t> scratch;
        scratch.reserve(k + 2);

        const BigUInt one(1u);
        std::array<BigUInt, 16> table{};
        table[0] = mont_mul(one, r2, n, n0inv, scratch);
        table[1] = mont_mul(base, r2, n, n0inv, scratch);
        for (std::size_t i = 2; i < 16; ++i) {
            table[i] = mont_mul(table[i - 1], table[1], n, n0inv, scratch);
        }

        BigUInt acc = table[0];
        const std::size_t total_nibbles = exp.limbs.size() * 8u;
        bool started = false;
        for (std::size_t nib = total_nibbles; nib > 0; --nib) {
            const std::size_t idx = nib - 1u;
            const std::uint32_t win = (exp.limbs[idx >> 3] >> ((idx & 7u) * 4u)) & 0xFu;
            if (!started) {
                if (win == 0u) continue;
                acc = table[win];
                started = true;
            } else {
                acc = mont_mul(acc, acc, n, n0inv, scratch);
                acc = mont_mul(acc, acc, n, n0inv, scratch);
                acc = mont_mul(acc, acc, n, n0inv, scratch);
                acc = mont_mul(acc, acc, n, n0inv, scratch);
                if (win != 0u) {
                    acc = mont_mul(acc, table[win], n, n0inv, scratch);
                }
            }
        }

        return mont_mul(acc, one, n, n0inv, scratch);
    }
};

constexpr std::size_t kMaxRsaHexDigits = 2048u; // 8,192 位（文档规定 4,096 位上限的 2 倍）

struct LipParsedInt {
    bool is_empty = false;
    bool negative = false;
    bool overflow = false;
    BigUInt mag;
};

[[nodiscard]] bool is_ascii_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

[[nodiscard]] std::uint32_t lip_hex_nibble(char c) noexcept {
    if (c >= '0' && c <= '9') return static_cast<std::uint32_t>(c - '0');
    if (c >= 'A' && c <= 'F') return static_cast<std::uint32_t>(c - 'A' + 10);
    if (c >= 'a' && c <= 'f') return static_cast<std::uint32_t>(c - 'a' + 10);
    return 0u; // 与 FreeLIP value(c) 默认行为一致
}

// 与 FreeLIP zhsread() 保持一致：跳过前导空白，取首个词，可选 '-'/'_' 负号与十六进制位；
// 先剔除前导零再按 kMaxRsaHexDigits 限制长度，避免超大输入耗尽内存或 CPU。
[[nodiscard]] LipParsedInt parse_lip_hex(std::string_view sv) {
    std::size_t pos = 0;
    while (pos < sv.size() && is_ascii_space(sv[pos])) {
        ++pos;
    }
    std::size_t end = pos;
    while (end < sv.size() && !is_ascii_space(sv[end])) {
        ++end;
    }
    if (pos == end) {
        return { .is_empty = true, .negative = false, .overflow = false, .mag = {} };
    }

    std::string_view tok = sv.substr(pos, end - pos);
    bool neg = false;
    if (tok.front() == '-' || tok.front() == '_') {
        neg = true;
        tok.remove_prefix(1);
    }

    while (!tok.empty() && lip_hex_nibble(tok.front()) == 0u) {
        tok.remove_prefix(1);
    }
    if (tok.size() > kMaxRsaHexDigits) {
        return { .is_empty = false, .negative = false, .overflow = true, .mag = {} };
    }

    BigUInt mag;
    if (!tok.empty()) {
        const std::size_t num_limbs = (tok.size() + 7u) / 8u;
        mag.limbs.assign(num_limbs, 0u);
        std::size_t limb_idx = 0;
        std::size_t right = tok.size();
        while (right > 0) {
            const std::size_t chunk = (std::min)(right, std::size_t{ 8 });
            const std::size_t left = right - chunk;
            std::uint32_t word = 0;
            for (std::size_t i = left; i < right; ++i) {
                word = (word << 4) | lip_hex_nibble(tok[i]);
            }
            mag.limbs[limb_idx++] = word;
            right = left;
        }
        mag.trim();
    }
    if (mag.is_zero()) {
        neg = false;
    }
    return { .is_empty = false, .negative = neg, .overflow = false, .mag = std::move(mag) };
}

struct LipExpResult {
    bool is_null = false;
    bool negative = false;
    BigUInt mag;
};

[[nodiscard]] LipExpResult lip_expmod(
    const LipParsedInt& a,
    const LipParsedInt& e,
    const LipParsedInt& n) {
    // 与 FreeLIP zexpmod 边界语义一致：
    // 1. N 缺失 -> C 保持 NULL（zhswrite 输出 "00"）
    if (n.is_empty) {
        return { .is_null = true, .negative = false, .mag = {} };
    }
    // 2. E 缺失或 E == 0 -> 结果为 +1
    if (e.is_empty || e.mag.is_zero()) {
        return { .is_null = false, .negative = false, .mag = BigUInt(1u) };
    }
    // 3. A 缺失或 N == 0 -> 结果为 0
    if (a.is_empty || n.mag.is_zero()) {
        return { .is_null = false, .negative = false, .mag = {} };
    }

    BigUInt base = BigUInt::mod(a.mag, n.mag);
    if (a.negative && !base.is_zero()) {
        base = BigUInt::sub(n.mag, base);
    }

    BigUInt res = BigUInt::modexp(base, e.mag, n.mag);
    if (n.negative) {
        if (res.is_zero()) {
            return { .is_null = false, .negative = false, .mag = {} };
        }
        return { .is_null = false, .negative = true, .mag = BigUInt::sub(n.mag, res) };
    }

    if (e.negative && !n.mag.is_one()) {
        auto [ok, inv_or_gcd] = BigUInt::modinv(res, n.mag);
        (void)ok;
        res = std::move(inv_or_gcd);
    }
    return { .is_null = false, .negative = false, .mag = std::move(res) };
}

[[nodiscard]] std::string format_lip_hex(const LipExpResult& val) {
    if (val.is_null) {
        return "00";
    }
    if (val.mag.is_zero()) {
        return "0";
    }
    static constexpr char kHexUpper[16] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'
    };
    std::string out;
    out.reserve(val.mag.limbs.size() * 8u + (val.negative ? 1u : 0u));
    if (val.negative) {
        out.push_back('-');
    }
    const std::uint32_t top = val.mag.limbs.back();
    bool started = false;
    for (int shift = 28; shift >= 0; shift -= 4) {
        const std::uint32_t nib = (top >> shift) & 0xFu;
        if (!started && nib == 0u) continue;
        started = true;
        out.push_back(kHexUpper[nib]);
    }
    for (std::size_t i = val.mag.limbs.size() - 1u; i > 0; --i) {
        const std::uint32_t w = val.mag.limbs[i - 1u];
        for (int shift = 28; shift >= 0; shift -= 4) {
            out.push_back(kHexUpper[(w >> shift) & 0xFu]);
        }
    }
    return out;
}

[[nodiscard]] bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

} // namespace

std::string rsa_sign(
    edk::bytes_view data,
    std::string_view priv_key_hex,
    std::string_view modulus_hex) noexcept {
    try {
        const std::string digest = md5_hex(data);
        const auto m = parse_lip_hex(digest);
        const auto d = parse_lip_hex(priv_key_hex);
        const auto n = parse_lip_hex(modulus_hex);
        if (m.overflow || d.overflow || n.overflow) {
            return {};
        }
        const auto c = lip_expmod(m, d, n);
        return format_lip_hex(c);
    } catch (const std::bad_alloc&) {
        return {};
    } catch (const std::length_error&) {
        return {};
    }
}

bool rsa_verify(
    edk::bytes_view data,
    std::string_view signature_hex,
    std::string_view pub_key_hex,
    std::string_view modulus_hex) noexcept {
    try {
        const auto c = parse_lip_hex(signature_hex);
        const auto e = parse_lip_hex(pub_key_hex);
        const auto n = parse_lip_hex(modulus_hex);
        if (c.overflow || e.overflow || n.overflow) {
            return false;
        }
        const auto m = lip_expmod(c, e, n);
        std::string recovered = format_lip_hex(m);
        if (recovered.size() < 32u) {
            recovered.insert(0, 32u - recovered.size(), '0');
        }
        const std::string digest = md5_hex(data);
        return ascii_iequals(recovered, digest);
    } catch (const std::bad_alloc&) {
        return false;
    } catch (const std::length_error&) {
        return false;
    }
}

} // namespace edk_lib::dp1
