#include "library.hpp"
#include "ecalc_special.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>

namespace edk_lib::ecalc {

namespace {

using special_detail::kEps;
using special_detail::kFpMin;
using special_detail::kMaxLogExp;
using special_detail::kMinLogExp;

// 正则化不完全伽玛函数级数展开 P(a, x) 与连分式展开 Q(a, x) = 1 - P(a, x)。
double inc_gamma_series(double a, double x, double gln) noexcept {
    double ap = a;
    double del = 1.0 / a;
    double sum = del;
    for (int n = 1; n <= 10000; ++n) {
        ap += 1.0;
        del *= x / ap;
        sum += del;
        if (!std::isfinite(del) || !std::isfinite(sum)) {
            break;
        }
        if (std::fabs(del) <= std::fabs(sum) * kEps) {
            break;
        }
    }
    const double p = sum * std::exp(a * std::log(x) - x - gln);
    if (std::isnan(p)) {
        return p;
    }
    return std::clamp(p, 0.0, 1.0);
}

double inc_gamma_cf(double a, double x, double gln) noexcept {
    double b = x + 1.0 - a;
    double c = 1.0 / kFpMin;
    double d = 1.0 / b;
    double h = d;
    for (int i = 1; i <= 10000; ++i) {
        const double di = static_cast<double>(i);
        const double an = -di * (di - a);
        b += 2.0;
        d = an * d + b;
        if (std::fabs(d) < kFpMin) {
            d = kFpMin;
        }
        c = b + an / c;
        if (std::fabs(c) < kFpMin) {
            c = kFpMin;
        }
        d = 1.0 / d;
        const double del = d * c;
        h *= del;
        if (!std::isfinite(del) || !std::isfinite(h)) {
            break;
        }
        if (std::fabs(del - 1.0) <= kEps) {
            break;
        }
    }
    const double q = std::exp(a * std::log(x) - x - gln) * h;
    if (std::isnan(q)) {
        return q;
    }
    return std::clamp(q, 0.0, 1.0);
}

// 不完全贝它函数修正 Lentz 连分式。
double beta_cf(double a, double b, double x) noexcept {
    constexpr double kBetaEps = 3.0e-15;
    const double qab = a + b;
    const double qap = a + 1.0;
    const double qam = a - 1.0;

    double c = 1.0;
    double d = 1.0 - qab * x / qap;
    if (std::fabs(d) < kFpMin) {
        d = kFpMin;
    }
    d = 1.0 / d;
    double h = d;

    for (int m = 1; m <= 10000; ++m) {
        const double dm = static_cast<double>(m);
        const double m2 = 2.0 * dm;

        double aa = dm * (b - dm) * x / ((qam + m2) * (a + m2));
        d = 1.0 + aa * d;
        if (std::fabs(d) < kFpMin) {
            d = kFpMin;
        }
        c = 1.0 + aa / c;
        if (std::fabs(c) < kFpMin) {
            c = kFpMin;
        }
        d = 1.0 / d;
        h *= d * c;

        aa = -(a + dm) * (qab + dm) * x / ((a + m2) * (qap + m2));
        d = 1.0 + aa * d;
        if (std::fabs(d) < kFpMin) {
            d = kFpMin;
        }
        c = 1.0 + aa / c;
        if (std::fabs(c) < kFpMin) {
            c = kFpMin;
        }
        d = 1.0 / d;
        const double del = d * c;
        h *= del;
        if (!std::isfinite(del) || !std::isfinite(h)) {
            break;
        }
        if (std::fabs(del - 1.0) <= kBetaEps) {
            break;
        }
    }
    return h;
}

// 复误差函数 erf(x + i*y)：|z| <= 30 使用通用步长 Salzer/Poisson 求和，|z| > 30 使用复数 Laplace 连分式。
std::complex<double> complex_erf(double x, double y) noexcept {
    const double qnan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    if (std::isnan(x) || std::isnan(y)) {
        return { qnan, qnan };
    }
    if (y == 0.0) {
        return { std::erf(x), 0.0 };
    }

    const double ax = std::fabs(x);
    const double ay = std::fabs(y);

    if (std::isinf(ax)) {
        if (std::isinf(ay)) {
            return { qnan, qnan };
        }
        return { (x > 0.0) ? 1.0 : -1.0, 0.0 };
    }
    if (std::isinf(ay)) {
        if (ax == 0.0) {
            return { 0.0, (y > 0.0) ? inf : -inf };
        }
        return { qnan, qnan };
    }

    const double x2 = ax * ax;
    const double y2 = ay * ay;
    const double x2_minus_y2 = (ax == ay) ? 0.0 : ((ax - ay) * (ax + ay));
    const double diff = -x2_minus_y2; // y^2 - x^2

    double re = 0.0;
    double im = 0.0;

    if (ax > 6.5 && ax > ay && (std::isinf(x2) || x2_minus_y2 > 45.0)) {
        re = 1.0;
        im = 0.0;
    } else if ((ax > 30.0 || ay > 30.0 || (x2 + y2) > 900.0) && ax > 0.0) {
        const double two_xy = 2.0 * ax * ay;
        if (std::isinf(two_xy)) {
            if (x2_minus_y2 >= 0.0 && diff <= 0.0) {
                re = 1.0;
                im = 0.0;
            } else {
                return { qnan, qnan };
            }
        } else {
            const std::complex<double> z(ax, ay);
            std::complex<double> cf(0.0, 0.0);
            for (int k = 40; k >= 1; --k) {
                cf = (0.5 * static_cast<double>(k)) / (z + cf);
            }
            const std::complex<double> frac = (1.0 / std::sqrt(kPi)) / (z + cf);
            const double mag = (diff > 715.0) ? inf : ((diff < kMinLogExp) ? 0.0 : std::exp(diff));
            const std::complex<double> exp_neg_z2(mag * std::cos(two_xy), -mag * std::sin(two_xy));
            const std::complex<double> erf_q1 = std::complex<double>(1.0, 0.0) - exp_neg_z2 * frac;
            re = erf_q1.real();
            im = erf_q1.imag();
        }
    } else {
        if (ax == 0.0 && (ay > 26.8 || y2 > 715.0)) {
            re = 0.0;
            im = inf;
        } else {
            const double h = kPi / (ay + 6.5);
            const double two_xy = 2.0 * ax * ay;
            const double c2 = std::cos(two_xy);
            const double s2 = std::sin(two_xy);

            double re0 = 0.0;
            double im0 = 0.0;
            if (ax < 1.0e-8) {
                const double ex2 = std::exp(-x2);
                const double xy = ax * ay;
                re0 = std::erf(ax) + (h / kPi) * ex2 * 2.0 * ax * y2 * (1.0 - (xy * xy) / 3.0);
                im0 = (h / kPi) * ex2 * 2.0 * ay * (1.0 - (two_xy * two_xy) / 6.0);
            } else {
                const double ex2 = std::exp(-x2);
                const double s_xy = std::sin(ax * ay);
                re0 = std::erf(ax) + (h / kPi) * ex2 * (2.0 * s_xy * s_xy) / ax;
                im0 = (h / kPi) * ex2 * s2 / ax;
            }

            const int n_a_end = static_cast<int>(std::ceil(6.5 / h)) + 1;
            const int n_b_start = (std::floor((ay - 6.5) / h) - 1.0 > 1.0)
                ? static_cast<int>(std::floor((ay - 6.5) / h)) - 1
                : 1;
            const int n_b_end = static_cast<int>(std::ceil((ay + 6.5) / h)) + 1;

            int ranges[2][2]{};
            int range_count = 0;
            if (n_b_start <= n_a_end + 1) {
                ranges[0][0] = 1;
                ranges[0][1] = (n_a_end > n_b_end) ? n_a_end : n_b_end;
                range_count = 1;
            } else {
                ranges[0][0] = 1;
                ranges[0][1] = n_a_end;
                ranges[1][0] = n_b_start;
                ranges[1][1] = n_b_end;
                range_count = 2;
            }

            double re_sum = 0.0;
            double im_sum = 0.0;
            for (int r = 0; r < range_count; ++r) {
                for (int n = ranges[r][0]; n <= ranges[r][1]; ++n) {
                    const double k = static_cast<double>(n) * h;
                    const double k2 = k * k;
                    const double denom = k2 + x2;
                    const double e0 = ((x2 + k2) < 700.0) ? std::exp(-(x2 + k2)) : 0.0;
                    const double dm = k - ay;
                    const double dp = k + ay;
                    const double d_minus = diff - dm * dm;
                    const double d_plus = diff - dp * dp;
                    const double ep = (d_minus > -700.0) ? (0.5 * std::exp(d_minus)) : 0.0;
                    const double em = (d_plus > -700.0) ? (0.5 * std::exp(d_plus)) : 0.0;
                    const double ech = ep + em;
                    const double esh = ep - em;

                    re_sum += (ax * e0 - ax * ech * c2 + k * esh * s2) / denom;
                    im_sum += (ax * ech * s2 + k * esh * c2) / denom;
                }
            }

            const double scale = 2.0 * h / kPi;
            re = re0 + scale * re_sum;
            im = im0 + scale * im_sum;
        }
    }

    if (x < 0.0) {
        re = -re;
    } else if (x == 0.0) {
        re = 0.0;
    }
    if (y < 0.0) {
        im = -im;
    }
    return { re, im };
}

// 广义二项式系数 C(n + alpha, n) = Gamma(n + alpha + 1) / (n! * Gamma(alpha + 1))。
double generalized_binom(double n, double alpha) noexcept {
    const double log_val = std::lgamma(n + alpha + 1.0) - std::lgamma(n + 1.0) - std::lgamma(alpha + 1.0);
    if (log_val > kMaxLogExp) {
        return std::numeric_limits<double>::infinity();
    }
    if (log_val < kMinLogExp) {
        return 0.0;
    }
    return std::exp(log_val);
}

} // namespace

// 命令 39..43：双曲函数
double calc_tanh(double x) noexcept {
    return std::tanh(x);
}

double calc_cosh(double x) noexcept {
    return std::cosh(x);
}

double calc_sinh(double x) noexcept {
    return std::sinh(x);
}

double calc_sech(double x) noexcept {
    return 1.0 / std::cosh(x);
}

double calc_arctanh(double x) noexcept {
    return std::atanh(x);
}

// 命令 44..49：伽玛函数与贝它函数
double calc_gamma(double x, std::int32_t& err) noexcept {
    err = 0;
    if (std::fabs(x) < kZeroEps) {
        err = 1;
        return x;
    }
    if (x < 0.0) {
        err = 2;
        return x;
    }
    return std::tgamma(x);
}

double calc_log_gamma(double x) noexcept {
    return std::lgamma(x);
}

double calc_inc_gamma(double a, double x) noexcept {
    if (std::isnan(a) || std::isnan(x)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (a <= 0.0 || x <= 0.0) {
        return 0.0;
    }
    if (std::isinf(a)) {
        return std::isinf(x) ? std::numeric_limits<double>::quiet_NaN() : 0.0;
    }
    if (std::isinf(x)) {
        return 1.0;
    }
    const double gln = std::lgamma(a);
    if (x < a + 1.0) {
        return inc_gamma_series(a, x, gln);
    }
    return 1.0 - inc_gamma_cf(a, x, gln);
}

double calc_inc_gamma_comp(double a, double x) noexcept {
    if (std::isnan(a) || std::isnan(x)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (a <= 0.0 || x <= 0.0) {
        return 1.0;
    }
    if (std::isinf(a)) {
        return std::isinf(x) ? std::numeric_limits<double>::quiet_NaN() : 1.0;
    }
    if (std::isinf(x)) {
        return 0.0;
    }
    const double gln = std::lgamma(a);
    if (x < a + 1.0) {
        return 1.0 - inc_gamma_series(a, x, gln);
    }
    return inc_gamma_cf(a, x, gln);
}

double calc_beta(double x, double y, std::int32_t& err) noexcept {
    err = 0;
    return std::exp(std::lgamma(x) + std::lgamma(y) - std::lgamma(x + y));
}

double calc_inc_beta(double a, double b, double x) noexcept {
    if (std::isnan(a) || std::isnan(b) || std::isnan(x)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (a <= 0.0 || b <= 0.0 || x < 0.0 || x > 1.0) {
        return 0.0;
    }
    if (x == 0.0) {
        return 0.0;
    }
    if (x == 1.0) {
        return 1.0;
    }
    if (std::isinf(a) && std::isinf(b)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (std::isinf(a)) {
        return 0.0;
    }
    if (std::isinf(b)) {
        return 1.0;
    }
    const double bt = std::exp(
        std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b)
        + a * std::log(x) + b * std::log1p(-x));
    if (x < (a + 1.0) / (a + b + 2.0)) {
        return std::clamp(bt * beta_cf(a, b, x) / a, 0.0, 1.0);
    }
    return std::clamp(1.0 - bt * beta_cf(b, a, 1.0 - x) / b, 0.0, 1.0);
}

// 命令 53..56：误差函数
double calc_err_func(double x, std::int32_t& err) noexcept {
    err = 0;
    if (std::fabs(x) < kZeroEps) {
        err = 1;
        return 0.0;
    }
    return std::erf(x);
}

double calc_err_func_comp(double x, std::int32_t& err) noexcept {
    err = 0;
    if (std::fabs(x) < kZeroEps) {
        err = 1;
        return 1.0;
    }
    return std::erfc(x);
}

double calc_err_func_r(double x, double y, std::int32_t& err) noexcept {
    err = 0;
    if (std::fabs(x) < kZeroEps) {
        err = 1;
        return 0.0;
    }
    return complex_erf(x, y).real();
}

double calc_err_func_i(double x, double y) noexcept {
    return complex_erf(x, y).imag();
}

// 命令 57：物理学厄密多项式 H_n(x)
double calc_hermite(std::int32_t n, double x, std::int32_t& err) noexcept {
    err = 0;
    if (n < 0) {
        err = 3;
        return 0.0;
    }
    if (std::isnan(x)) {
        return x;
    }
    if (n == 0) {
        return 1.0;
    }
    if (n == 1) {
        return 2.0 * x;
    }
    if (x == 0.0) {
        if ((n & 1) != 0) {
            return 0.0;
        }
        if (n >= 272) {
            const double inf = std::numeric_limits<double>::infinity();
            return (((n / 2) & 1) != 0) ? -inf : inf;
        }
    }
    if (std::isinf(x)) {
        const double inf = std::numeric_limits<double>::infinity();
        return (x < 0.0 && (n & 1) != 0) ? -inf : inf;
    }

    double h_prev2 = 1.0;
    double h_prev1 = 2.0 * x;
    const std::int64_t n64 = static_cast<std::int64_t>(n);
    const std::int64_t limit = (n64 < 2000) ? n64 : 2000;
    for (std::int64_t k = 2; k <= limit; ++k) {
        const double h_cur = 2.0 * x * h_prev1 - 2.0 * static_cast<double>(k - 1) * h_prev2;
        if (!std::isfinite(h_cur) && (!std::isfinite(h_prev1) || std::isnan(h_cur))) {
            return h_cur;
        }
        h_prev2 = h_prev1;
        h_prev1 = h_cur;
    }
    return h_prev1;
}

// 命令 58：勒让德多项式 P_n(x)
double calc_legend(std::int32_t n, double x, std::int32_t& err) noexcept {
    err = 0;
    if (n < 0) {
        err = 3;
        return 0.0;
    }
    if (std::isnan(x)) {
        return x;
    }
    if (n == 0) {
        return 1.0;
    }
    if (n == 1) {
        return x;
    }
    if (x == 1.0) {
        return 1.0;
    }
    if (x == -1.0) {
        return ((n & 1) != 0) ? -1.0 : 1.0;
    }
    if (x == 0.0) {
        if ((n & 1) != 0) {
            return 0.0;
        }
        if (n > 10000) {
            const double m = static_cast<double>(n / 2);
            const double val = std::exp(std::lgamma(m + 0.5) - std::lgamma(m + 1.0) - 0.5 * std::log(kPi));
            return (((n / 2) & 1) != 0) ? -val : val;
        }
    }
    if (std::isinf(x)) {
        const double inf = std::numeric_limits<double>::infinity();
        return (x < 0.0 && (n & 1) != 0) ? -inf : inf;
    }

    if (n > 100000) {
        const double dn = static_cast<double>(n);
        const double ax = std::fabs(x);
        if (ax > 1.0) {
            const double alpha = std::acosh(ax);
            const double log_mag = (dn + 0.5) * alpha - 0.5 * std::log(kTwoPi * dn * std::sinh(alpha));
            const double mag = (log_mag > kMaxLogExp)
                ? std::numeric_limits<double>::infinity()
                : std::exp(log_mag);
            return (x < 0.0 && (n & 1) != 0) ? -mag : mag;
        }
        const double theta = std::acos(ax);
        const double st = std::sin(theta);
        double val = 0.0;
        if (dn * st < 20.0) {
            val = std::sqrt(theta / st) * special_detail::bessel_j_pos(0.0, (dn + 0.5) * theta);
        } else {
            const double arg = (dn + 0.5) * theta - 0.25 * kPi;
            val = std::sqrt(2.0 / (kPi * dn * st))
                * (std::cos(arg) + (ax / (8.0 * dn * st)) * std::sin(arg));
        }
        return (x < 0.0 && (n & 1) != 0) ? -val : val;
    }

    double p_prev2 = 1.0;
    double p_prev1 = x;
    const std::int64_t n64 = static_cast<std::int64_t>(n);
    for (std::int64_t k = 2; k <= n64; ++k) {
        const double dk = static_cast<double>(k);
        const double p_cur = ((2.0 * dk - 1.0) * x * p_prev1 - (dk - 1.0) * p_prev2) / dk;
        if (!std::isfinite(p_cur) && (!std::isfinite(p_prev1) || std::isnan(p_cur))) {
            return p_cur;
        }
        p_prev2 = p_prev1;
        p_prev1 = p_cur;
    }
    return p_prev1;
}

// 命令 59：广义拉盖尔多项式 L_n^(a)(x)
double calc_laguerre(
    std::int32_t n, double a, double x, std::int32_t& err) noexcept {
    err = 0;
    if (n < 0) {
        err = 3;
        return 0.0;
    }
    if (!(a > -1.0)) {
        err = 4;
        return 0.0;
    }
    if (std::isnan(x)) {
        return x;
    }
    if (n == 0) {
        return 1.0;
    }
    const double l1 = 1.0 + a - x;
    if (n == 1) {
        return l1;
    }
    if (std::isinf(a)) {
        return std::numeric_limits<double>::infinity();
    }
    if (std::isinf(x)) {
        const double inf = std::numeric_limits<double>::infinity();
        return (x > 0.0 && (n & 1) != 0) ? -inf : inf;
    }
    if (x == 0.0) {
        return generalized_binom(static_cast<double>(n), a);
    }

    if (n > 100000) {
        const double dn = static_cast<double>(n);
        if (x < 0.0) {
            const double ax = -x;
            const double log_mag = 0.5 * x + 2.0 * std::sqrt(dn * ax)
                + (0.5 * a - 0.25) * std::log(dn)
                - (0.5 * a + 0.25) * std::log(ax)
                - 0.5 * std::log(4.0 * kPi);
            if (log_mag > kMaxLogExp) {
                return std::numeric_limits<double>::infinity();
            }
            if (log_mag < kMinLogExp) {
                return 0.0;
            }
            return std::exp(log_mag);
        }
        const double log_amp = 0.5 * x
            + (0.5 * a - 0.25) * std::log(dn)
            - (0.5 * a + 0.25) * std::log(x)
            - 0.5 * std::log(kPi);
        const double amp = (log_amp > kMaxLogExp)
            ? std::numeric_limits<double>::infinity()
            : ((log_amp < kMinLogExp) ? 0.0 : std::exp(log_amp));
        return amp * std::cos(2.0 * std::sqrt(dn * x) - (0.5 * a + 0.25) * kPi);
    }

    double l_prev2 = 1.0;
    double l_prev1 = l1;
    const std::int64_t n64 = static_cast<std::int64_t>(n);
    for (std::int64_t k = 2; k <= n64; ++k) {
        const double dk = static_cast<double>(k);
        const double l_cur = ((2.0 * dk - 1.0 + a - x) * l_prev1 - (dk - 1.0 + a) * l_prev2) / dk;
        if (!std::isfinite(l_cur) && (!std::isfinite(l_prev1) || std::isnan(l_cur))) {
            return l_cur;
        }
        l_prev2 = l_prev1;
        l_prev1 = l_cur;
    }
    return l_prev1;
}

// 命令 60：雅各比多项式 P_n^(a, b)(x)
double calc_jacobi(
    std::int32_t n, double a, double b, double x, std::int32_t& err) noexcept {
    err = 0;
    if (n < 0) {
        err = 3;
        return 0.0;
    }
    if (n == 0) {
        err = 1;
        return 0.0;
    }
    if (!(a > -1.0) || !(b > -1.0)) {
        err = 4;
        return 0.0;
    }
    if (std::isnan(x)) {
        return x;
    }
    const double ab = a + b;
    const double p1 = 0.5 * ((a - b) + (ab + 2.0) * x);
    if (n == 1) {
        return p1;
    }
    if (std::isinf(a) || std::isinf(b)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (x == 1.0) {
        return generalized_binom(static_cast<double>(n), a);
    }
    if (x == -1.0) {
        const double val = generalized_binom(static_cast<double>(n), b);
        return ((n & 1) != 0) ? -val : val;
    }
    if (std::isinf(x)) {
        const double inf = std::numeric_limits<double>::infinity();
        return (x < 0.0 && (n & 1) != 0) ? -inf : inf;
    }

    const double p2 = 0.125 * (
        (ab + 3.0) * (ab + 4.0) * x * x
        + 2.0 * (a - b) * (ab + 3.0) * x
        + (a - b) * (a - b) - (ab + 4.0));
    if (n == 2) {
        return p2;
    }

    if (n > 100000) {
        const double dn = static_cast<double>(n);
        const double ax = std::fabs(x);
        if (ax > 1.0) {
            const double alpha = std::acosh(ax);
            const double log_mag = (dn + 0.5 * (ab + 1.0)) * alpha - 0.5 * std::log(kTwoPi * dn * std::sinh(alpha));
            const double mag = (log_mag > kMaxLogExp)
                ? std::numeric_limits<double>::infinity()
                : std::exp(log_mag);
            return (x < 0.0 && (n & 1) != 0) ? -mag : mag;
        }
        const double theta = std::acos(x);
        const double half_theta = 0.5 * theta;
        const double denom = std::sqrt(kPi * dn)
            * std::pow(std::sin(half_theta), a + 0.5)
            * std::pow(std::cos(half_theta), b + 0.5);
        const double phase = (dn + 0.5 * (ab + 1.0)) * theta - (a + 0.5) * kHalfPi;
        return std::cos(phase) / denom;
    }

    double p_prev2 = p1;
    double p_prev1 = p2;
    const double a2_b2 = a * a - b * b;
    const std::int64_t n64 = static_cast<std::int64_t>(n);
    for (std::int64_t k = 3; k <= n64; ++k) {
        const double dk = static_cast<double>(k);
        const double two_k_ab = 2.0 * dk + ab;
        const double c1 = 2.0 * dk * (dk + ab) * (two_k_ab - 2.0);
        const double c2 = (two_k_ab - 1.0) * (two_k_ab * (two_k_ab - 2.0) * x + a2_b2);
        const double c3 = 2.0 * (dk + a - 1.0) * (dk + b - 1.0) * two_k_ab;
        const double p_cur = (c2 * p_prev1 - c3 * p_prev2) / c1;
        if (!std::isfinite(p_cur) && (!std::isfinite(p_prev1) || std::isnan(p_cur))) {
            return p_cur;
        }
        p_prev2 = p_prev1;
        p_prev1 = p_cur;
    }
    return p_prev1;
}

// 命令 61：第一类切比雪夫多项式 T_n(x)
double calc_tcheb(std::int32_t n, double x, std::int32_t& err) noexcept {
    err = 0;
    if (n < 0) {
        err = 3;
        return 0.0;
    }
    if (std::isnan(x)) {
        return x;
    }
    if (n == 0) {
        return 1.0;
    }
    if (n == 1) {
        return x;
    }
    if (std::isinf(x)) {
        const double inf = std::numeric_limits<double>::infinity();
        return (x < 0.0 && (n & 1) != 0) ? -inf : inf;
    }

    if (n > 10000) {
        const double dn = static_cast<double>(n);
        if (x >= -1.0 && x <= 1.0) {
            return std::cos(dn * std::acos(x));
        }
        const double mag = std::cosh(dn * std::acosh(std::fabs(x)));
        return (x < 0.0 && (n & 1) != 0) ? -mag : mag;
    }

    double t_prev2 = 1.0;
    double t_prev1 = x;
    const std::int64_t n64 = static_cast<std::int64_t>(n);
    for (std::int64_t k = 2; k <= n64; ++k) {
        const double t_cur = 2.0 * x * t_prev1 - t_prev2;
        if (!std::isfinite(t_cur) && (!std::isfinite(t_prev1) || std::isnan(t_cur))) {
            return t_cur;
        }
        t_prev2 = t_prev1;
        t_prev1 = t_cur;
    }
    return t_prev1;
}

} // namespace edk_lib::ecalc
