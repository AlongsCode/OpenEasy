#include "library.hpp"
#include "ecalc_special.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

namespace edk_lib::ecalc {

namespace special_detail {

namespace {

// Temme Gamma1/Gamma2 在 |x| <= 0.5 区间的切比雪夫多项式求值。
double chebev(const double* c, int n, double t) noexcept {
    double d = 0.0;
    double dd = 0.0;
    const double t2 = 2.0 * t;
    for (int j = n - 1; j >= 1; --j) {
        const double sv = d;
        d = t2 * d - dd + c[j];
        dd = sv;
    }
    return t * d - dd + 0.5 * c[0];
}

void beschb(
    double x, double& gam1, double& gam2, double& gampl, double& gammi) noexcept {
    static constexpr double kC1[7] = {
        -1.142022680371168e0,
         6.5165112670737e-3,
         3.087090173086e-4,
        -3.4706269649e-6,
         6.9437664e-9,
         3.67795e-11,
        -1.356e-13
    };
    static constexpr double kC2[8] = {
         1.843740587300905e0,
        -7.68528408447867e-2,
         1.2719271366546e-3,
        -4.9717367042e-6,
        -3.31261198e-8,
         2.423096e-10,
        -1.702e-13,
        -1.49e-15
    };
    const double xx = 8.0 * x * x - 1.0;
    gam1 = chebev(kC1, 7, xx);
    gam2 = chebev(kC2, 8, xx);
    gampl = gam2 - x * gam1;
    gammi = gam2 + x * gam1;
}

// 大阶数 v >= 5000 时 I_v(x) 与 K_v(x) 的三项一致 Debye 渐近展开（DLMF 10.41.3 / 10.41.4）。
void bessel_ik_debye(double v, double x, double& ri, double& rk) noexcept {
    const double inf = std::numeric_limits<double>::infinity();
    const double z = x / v;
    if (z <= 0.0) {
        ri = 0.0;
        rk = inf;
        return;
    }
    if (std::isinf(z)) {
        ri = inf;
        rk = 0.0;
        return;
    }
    const double s = std::hypot(1.0, z);
    const double t = 1.0 / s;
    const double eta = (z >= 1.0)
        ? (s - std::asinh(1.0 / z))
        : (s + std::log(z / (1.0 + s)));

    const double t2 = t * t;
    const double t3 = t2 * t;
    const double t4 = t2 * t2;
    const double t6 = t4 * t2;
    const double u1 = t * (3.0 - 5.0 * t2) / 24.0;
    const double u2 = t2 * (81.0 - 462.0 * t2 + 385.0 * t4) / 1152.0;
    const double u3 = t3 * (30375.0 - 369603.0 * t2 + 765765.0 * t4 - 425425.0 * t6) / 414720.0;

    const double inv_v = 1.0 / v;
    const double poly_i = 1.0 + inv_v * (u1 + inv_v * (u2 + inv_v * u3));
    const double poly_k = 1.0 + inv_v * (-u1 + inv_v * (u2 - inv_v * u3));
    const double log_pref = -0.5 * std::log(s);

    const double v_eta = v * eta;
    const double log_i = v_eta - 0.5 * std::log(kTwoPi * v) + log_pref + std::log(poly_i);
    const double log_k = -v_eta + 0.5 * std::log(kHalfPi / v) + log_pref + std::log(poly_k);

    ri = (log_i > kMaxLogExp) ? inf : ((log_i < kMinLogExp) ? 0.0 : std::exp(log_i));
    rk = (log_k > kMaxLogExp) ? inf : ((log_k < kMinLogExp) ? 0.0 : std::exp(log_k));
}

// 修正贝塞尔函数 I_v(x) 与 K_v(x)（v >= 0, x > 0）：
//   - v >= 5000 采用一致 Debye 渐近展开；
//   - 0 <= v < 5000 采用带缩放的 Temme 级数（x < 2）与 Steed CF1/CF2 连分式（x >= 2）。
void bessel_ik_pos(double v, double x, double& ri, double& rk) noexcept {
    const double inf = std::numeric_limits<double>::infinity();
    const double qnan = std::numeric_limits<double>::quiet_NaN();
    if (std::isinf(v)) {
        ri = std::isinf(x) ? qnan : 0.0;
        rk = std::isinf(x) ? qnan : inf;
        return;
    }
    if (std::isinf(x)) {
        ri = inf;
        rk = 0.0;
        return;
    }
    if (v >= 5000.0) {
        bessel_ik_debye(v, x, ri, rk);
        return;
    }

    constexpr double kBesEps = 1.0e-16;
    constexpr int kMaxIt = 10000;
    constexpr double kXMin = 2.0;

    const int nl = static_cast<int>(v + 0.5);
    const double xmu = v - static_cast<double>(nl);
    const double xmu2 = xmu * xmu;
    const double xi = 1.0 / x;
    const double xi2 = 2.0 * xi;

    // CF1: I'_v(x) / I_v(x)
    double h = v * xi;
    if (h < kFpMin) {
        h = kFpMin;
    }
    double b = xi2 * v;
    double d = 0.0;
    double c = h;
    for (int i = 1; i <= kMaxIt; ++i) {
        b += xi2;
        d = 1.0 / (b + d);
        c = b + 1.0 / c;
        const double dl = c * d;
        h = dl * h;
        if (!std::isfinite(dl) || !std::isfinite(h)) {
            break;
        }
        if (std::fabs(dl - 1.0) <= kBesEps) {
            break;
        }
    }

    double ril = kFpMin;
    double ripl = h * ril;
    const double ril1 = ril;
    double fact = v * xi;
    double ri_log_scale = 0.0;
    for (int l = nl; l >= 1; --l) {
        const double ritemp = fact * ril + ripl;
        fact -= xi;
        ripl = fact * ritemp + ril;
        ril = ritemp;
        if (std::fabs(ril) > 1.0e100) {
            ril *= 1.0e-100;
            ripl *= 1.0e-100;
            ri_log_scale += kLogScaleStep;
        }
        if (!std::isfinite(ril) || !std::isfinite(ripl)) {
            break;
        }
    }
    const double f = ripl / ril;

    double rkmu = 0.0;
    double rk1 = 0.0;
    double exp_shift = 0.0; // K_true = K_scaled * exp(-exp_shift), I_true = I_scaled * exp(+exp_shift)

    if (x < kXMin) {
        const double x2 = 0.5 * x;
        const double pimu = kPi * xmu;
        const double fact_p = (std::fabs(pimu) < kBesEps) ? 1.0 : (pimu / std::sin(pimu));
        const double d_log = -std::log(x2);
        const double e_arg = xmu * d_log;
        const double fact2 = (std::fabs(e_arg) < kBesEps) ? 1.0 : (std::sinh(e_arg) / e_arg);
        double gam1 = 0.0, gam2 = 0.0, gampl = 0.0, gammi = 0.0;
        beschb(xmu, gam1, gam2, gampl, gammi);
        double ff = fact_p * (gam1 * std::cosh(e_arg) + gam2 * fact2 * d_log);
        double sum = ff;
        const double e_val = std::exp(e_arg);
        double p = 0.5 * e_val / gampl;
        double q = 0.5 / (e_val * gammi);
        double ck = 1.0;
        const double d2 = x2 * x2;
        double sum1 = p;
        for (int i = 1; i <= kMaxIt; ++i) {
            const double di = static_cast<double>(i);
            ff = (di * ff + p + q) / (di * di - xmu2);
            ck *= d2 / di;
            p /= (di - xmu);
            q /= (di + xmu);
            const double del = ck * ff;
            sum += del;
            sum1 += ck * (p - di * ff);
            if (!std::isfinite(del) || !std::isfinite(sum)) {
                break;
            }
            if (std::fabs(del) < std::fabs(sum) * kBesEps) {
                break;
            }
        }
        rkmu = sum;
        rk1 = sum1 * xi2;
        exp_shift = 0.0;
    } else {
        double bb = 2.0 * (1.0 + x);
        double dd = 1.0 / bb;
        double hh = dd;
        double dlh = dd;
        double q1 = 0.0;
        double q2 = 1.0;
        const double a1 = 0.25 - xmu2;
        double q = a1;
        double cc = a1;
        double a = -a1;
        double s = 1.0 + q * dlh;
        for (int i = 2; i <= kMaxIt; ++i) {
            a -= static_cast<double>(2 * (i - 1));
            cc = -a * cc / static_cast<double>(i);
            const double qnew = (q1 - bb * q2) / a;
            q1 = q2;
            q2 = qnew;
            q += cc * qnew;
            bb += 2.0;
            dd = 1.0 / (bb + a * dd);
            dlh = (bb * dd - 1.0) * dlh;
            hh += dlh;
            const double dels = q * dlh;
            s += dels;
            if (!std::isfinite(dels) || !std::isfinite(s)) {
                break;
            }
            if (std::fabs(dels / s) <= kBesEps) {
                break;
            }
        }
        hh = a1 * hh;
        rkmu = std::sqrt(kPi / (2.0 * x)) / s;
        rk1 = rkmu * (xmu + x + 0.5 - hh) * xi;
        exp_shift = x;
    }

    const double rkmup = xmu * xi * rkmu - rk1;
    const double rimu_s = xi / (f * rkmu - rkmup);

    if (ri_log_scale == 0.0 && exp_shift == 0.0) {
        ri = (rimu_s * ril1) / ril;
    } else {
        const double base_i = (rimu_s * ril1) / ril;
        if (base_i <= 0.0) {
            ri = 0.0;
        } else {
            const double log_i = std::log(base_i) + exp_shift - ri_log_scale;
            if (log_i > kMaxLogExp) {
                ri = inf;
            } else if (log_i < kMinLogExp) {
                ri = 0.0;
            } else {
                ri = std::exp(log_i);
            }
        }
    }

    double rk_log_scale = 0.0;
    for (int i = 1; i <= nl; ++i) {
        const double rktemp = (xmu + static_cast<double>(i)) * xi2 * rk1 + rkmu;
        rkmu = rk1;
        rk1 = rktemp;
        if (rk1 > 1.0e100) {
            rkmu *= 1.0e-100;
            rk1 *= 1.0e-100;
            rk_log_scale += kLogScaleStep;
        }
        if (!std::isfinite(rkmu) || !std::isfinite(rk1)) {
            break;
        }
    }

    if (rk_log_scale == 0.0 && exp_shift == 0.0) {
        rk = rkmu;
    } else if (rkmu <= 0.0) {
        rk = 0.0;
    } else {
        const double log_k = std::log(rkmu) + rk_log_scale - exp_shift;
        if (log_k > kMaxLogExp) {
            rk = inf;
        } else if (log_k < kMinLogExp) {
            rk = 0.0;
        } else {
            rk = std::exp(log_k);
        }
    }
}

} // namespace

// 第一类贝塞尔函数 J_v(x)（v >= 0, x > 0）：
//   - x < v 时先用 Debye 下溢界剪枝；
//   - 小自变量或 x^2 < 2*(v+1) 时用直接幂级数；
//   - 超大自变量 x >> v^2 时用 Hankel 渐近展开；
//   - 其余区域用 Steed CF1/CF2 连分式与有界向下递推。
double bessel_j_pos(double v, double x) noexcept {
    if (std::isinf(v)) {
        return std::isinf(x) ? std::numeric_limits<double>::quiet_NaN() : 0.0;
    }
    if (std::isinf(x)) {
        return 0.0;
    }

    if (v > x && v > 10.0) {
        const double r = x / v;
        const double one_minus_r2 = 1.0 - r * r;
        const double s_root = (one_minus_r2 > 0.0) ? std::sqrt(one_minus_r2) : 0.0;
        const double debye = (r > 0.0)
            ? (v * (std::acosh(v / x) - s_root))
            : std::numeric_limits<double>::infinity();
        if (debye > 750.0) {
            return 0.0;
        }
        if ((v - x + 1.5) > 100000.0) {
            if (s_root <= 0.0) {
                return 0.4473073184 / std::cbrt(v);
            }
            return std::exp(-debye) / std::sqrt(2.0 * kPi * v * s_root);
        }
    }

    if (x <= 2.0 || (x < 1.0e150 && x * x < 2.0 * (v + 1.0))) {
        const double log_t0 = v * std::log(0.5 * x) - std::lgamma(v + 1.0);
        if (log_t0 < kMinLogExp) {
            return 0.0;
        }
        double term = std::exp(log_t0);
        double sum = term;
        const double q = -0.25 * x * x;
        for (int k = 1; k <= 500; ++k) {
            const double dk = static_cast<double>(k);
            term *= q / (dk * (v + dk));
            sum += term;
            if (!std::isfinite(term) || !std::isfinite(sum)) {
                break;
            }
            if (std::fabs(term) <= std::fabs(sum) * 1.0e-16) {
                break;
            }
        }
        return sum;
    }

    if (x > 1.0e8 && (x > 1.0e100 ? (x >= v) : (v < 1.0e4 && x > 10.0 * (v * v + 1.0)))) {
        const double phase = x - (0.5 * v + 0.25) * kPi;
        const double amp = std::sqrt(2.0 / (kPi * x));
        const double corr = (v < 1.0e70) ? ((4.0 * v * v - 1.0) / (8.0 * x)) : 0.0;
        return amp * (std::cos(phase) - corr * std::sin(phase));
    }

    constexpr double kBesEps = 1.0e-16;
    constexpr int kMaxIt = 10000;

    const double nl_raw = v - x + 1.5;
    const int nl = (nl_raw > 0.0) ? static_cast<int>(nl_raw) : 0;
    const double xmu = v - static_cast<double>(nl);
    const double xmu2 = xmu * xmu;
    const double xi = 1.0 / x;
    const double xi2 = 2.0 * xi;
    const double w = xi2 / kPi;

    // CF1: J'_v(x) / J_v(x)
    int isign = 1;
    double h = v * xi;
    if (h < kFpMin) {
        h = kFpMin;
    }
    double b = xi2 * v;
    double d = 0.0;
    double c = h;
    for (int i = 1; i <= kMaxIt; ++i) {
        b += xi2;
        d = b - d;
        if (std::fabs(d) < kFpMin) {
            d = kFpMin;
        }
        c = b - 1.0 / c;
        if (std::fabs(c) < kFpMin) {
            c = kFpMin;
        }
        d = 1.0 / d;
        const double dl = d * c;
        h = dl * h;
        if (d < 0.0) {
            isign = -isign;
        }
        if (!std::isfinite(dl) || !std::isfinite(h)) {
            break;
        }
        if (std::fabs(dl - 1.0) <= kBesEps) {
            break;
        }
    }

    double rjl = static_cast<double>(isign) * kFpMin;
    double rjpl = h * rjl;
    const double rjl1 = rjl;
    double fact = v * xi;
    double log_scale = 0.0;
    for (int l = nl; l >= 1; --l) {
        const double rjtemp = fact * rjl + rjpl;
        fact -= xi;
        rjpl = fact * rjtemp - rjl;
        rjl = rjtemp;
        if (std::fabs(rjl) > 1.0e100) {
            rjl *= 1.0e-100;
            rjpl *= 1.0e-100;
            log_scale += kLogScaleStep;
        }
        if (!std::isfinite(rjl) || !std::isfinite(rjpl)) {
            break;
        }
    }
    if (rjl == 0.0) {
        rjl = kBesEps;
    }
    const double f = rjpl / rjl;

    // Steed CF2（x > 2.0）
    double a = 0.25 - xmu2;
    double p = -0.5 * xi;
    double q = 1.0;
    const double br = 2.0 * x;
    double bi = 2.0;
    fact = a * xi / (p * p + q * q);
    double cr = br + q * fact;
    double ci = bi + p * fact;
    double den = br * br + bi * bi;
    double dr = br / den;
    double di = -bi / den;
    double dlr = cr * dr - ci * di;
    double dli = cr * di + ci * dr;
    double temp = p * dlr - q * dli;
    q = p * dli + q * dlr;
    p = temp;
    for (int i = 2; i <= kMaxIt; ++i) {
        a += static_cast<double>(2 * (i - 1));
        bi += 2.0;
        dr = a * dr + br;
        di = a * di + bi;
        if (std::fabs(dr) + std::fabs(di) < kFpMin) {
            dr = kFpMin;
        }
        fact = a / (cr * cr + ci * ci);
        cr = br + cr * fact;
        ci = bi - ci * fact;
        if (std::fabs(cr) + std::fabs(ci) < kFpMin) {
            cr = kFpMin;
        }
        den = dr * dr + di * di;
        dr /= den;
        di = -di / den;
        dlr = cr * dr - ci * di;
        dli = cr * di + ci * dr;
        temp = p * dlr - q * dli;
        q = p * dli + q * dlr;
        p = temp;
        if (!std::isfinite(p) || !std::isfinite(q)) {
            break;
        }
        if (std::fabs(dlr - 1.0) + std::fabs(dli) <= kBesEps) {
            break;
        }
    }

    const double gam = (p - f) / q;
    double rjmu = std::sqrt(w / ((p - f) * gam + q));
    rjmu = std::copysign(rjmu, rjl);
    if (log_scale == 0.0) {
        return rjl1 * (rjmu / rjl);
    }
    const double ratio = rjl1 * (rjmu / rjl);
    if (ratio == 0.0) {
        return 0.0;
    }
    const double log_res = std::log(std::fabs(ratio)) - log_scale;
    if (log_res < kMinLogExp) {
        return 0.0;
    }
    return std::copysign(std::exp(log_res), ratio);
}

} // namespace special_detail

// 命令 50：求贝塞尔 J_v(x)
double calc_bessel(double v, double x, std::int32_t& err) noexcept {
    err = 0;
    if (std::isnan(v) || std::isnan(x)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (v < 0.0) {
        err = 3;
        return x;
    }
    if (std::isinf(v)) {
        if (std::isinf(x)) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        if (x < 0.0) {
            err = 2;
            return x;
        }
        return 0.0;
    }
    if (x == 0.0) {
        return (v == 0.0) ? 1.0 : 0.0;
    }
    if (x < 0.0) {
        if (v != std::floor(v)) {
            err = 2;
            return x;
        }
        if (std::isinf(x)) {
            return 0.0;
        }
        const double j_pos = special_detail::bessel_j_pos(v, -x);
        const bool odd = (std::fmod(v, 2.0) != 0.0);
        return odd ? -j_pos : j_pos;
    }
    return special_detail::bessel_j_pos(v, x);
}

// 命令 51：求第一类修正贝塞尔 I_n(y)
double calc_mod_bessel(double n, double y, std::int32_t& err) noexcept {
    err = 0;
    if (std::isnan(n) || std::isnan(y)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (n < 0.0) {
        err = 3;
        return 0.0;
    }
    if (std::isinf(n)) {
        if (std::isinf(y)) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        if (y < 0.0) {
            err = 2;
            return 0.0;
        }
        return 0.0;
    }
    if (std::fabs(y) < kZeroEps) {
        return (std::fabs(n) < kZeroEps) ? 1.0 : 0.0;
    }
    if (y < 0.0) {
        if (n != std::floor(n)) {
            err = 2;
            return 0.0;
        }
        double ri = 0.0, rk = 0.0;
        special_detail::bessel_ik_pos(n, -y, ri, rk);
        const bool odd = (std::fmod(n, 2.0) != 0.0);
        return odd ? -ri : ri;
    }
    double ri = 0.0, rk = 0.0;
    special_detail::bessel_ik_pos(n, y, ri, rk);
    return ri;
}

// 命令 52：求第二类修正贝塞尔 K_n(y)
double calc_mod_bessel_k(double n, double y, std::int32_t& err) noexcept {
    err = 0;
    if (std::isnan(n) || std::isnan(y)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (n < 0.0) {
        err = 3;
        return 0.0;
    }
    if (y < 0.0) {
        err = 2;
        return 0.0;
    }
    if (std::fabs(y) < kZeroEps) {
        err = 1;
        return 0.0;
    }
    double ri = 0.0, rk = 0.0;
    special_detail::bessel_ik_pos(n, y, ri, rk);
    return rk;
}

} // namespace edk_lib::ecalc
