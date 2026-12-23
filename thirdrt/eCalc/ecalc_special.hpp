#pragma once

#include "ecalc_core.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>

namespace edk_lib::ecalc {

// Required scalar argument readers for `ArgState::None` parameters:
// tolerate legacy callers that leave `m_dtDataType == 0` while populating the union.
[[nodiscard]] inline double special_req_double_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return 0.0;
    }
    return args[idx].m_double;
}

[[nodiscard]] inline std::int32_t special_req_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return 0;
    }
    return args[idx].m_int;
}

namespace special_detail {

inline constexpr double kFpMin = 1.0e-300;
inline constexpr double kEps   = 1.0e-15;
inline constexpr double kLogScaleStep = 230.25850929940456840; // 100 * ln(10)
inline constexpr double kMaxLogExp    = 709.782712893384;
inline constexpr double kMinLogExp    = -745.0;

// ============================================================================
// Incomplete Gamma helpers: regularized P(a, x) and Q(a, x) = 1 - P(a, x)
// ============================================================================

inline double inc_gamma_series(double a, double x, double gln) noexcept {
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

inline double inc_gamma_cf(double a, double x, double gln) noexcept {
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

// ============================================================================
// Incomplete Beta continued fraction (Modified Lentz)
// ============================================================================

inline double beta_cf(double a, double b, double x) noexcept {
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

        // Even step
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

        // Odd step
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

// ============================================================================
// Chebyshev evaluation for Temme's Gamma1/Gamma2 on |x| <= 0.5
// ============================================================================

inline double chebev(const double* c, int n, double t) noexcept {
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

inline void beschb(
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

// ============================================================================
// Bessel J_v(x) for v >= 0, x > 0
//   - Debye underflow bound for x < v (prevents huge downward recurrences & UB)
//   - Direct power series for small x or x^2 < 2*(v+1)
//   - Hankel asymptotic for huge x >> v^2 (prevents br*br overflow)
//   - Steed CF1 + bounded downward recurrence + CF2 elsewhere
// ============================================================================

inline double bessel_j_pos(double v, double x) noexcept {
    if (std::isinf(v)) {
        return std::isinf(x) ? std::numeric_limits<double>::quiet_NaN() : 0.0;
    }
    if (std::isinf(x)) {
        return 0.0;
    }

    // Debye exponential underflow bound when 0 < x < v:
    //   0 < J_v(x) <= exp(-v * (acosh(v/x) - sqrt(1 - (x/v)^2))) / sqrt(2*pi*v)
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
        // Guard against huge downward recurrence steps (only reachable when v > 1.5e9 and x ~ v)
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

    // Hankel asymptotic for very large x (avoids (2*x)^2 overflow in CF2 for x > 1e150)
    if (x > 1.0e8 && (x > 1.0e100 ? (x >= v) : (v < 1.0e4 && x > 10.0 * (v * v + 1.0)))) {
        const double phase = x - (0.5 * v + 0.25) * kPi;
        const double amp = std::sqrt(2.0 / (kPi * x));
        const double corr = (v < 1.0e70) ? ((4.0 * v * v - 1.0) / (8.0 * x)) : 0.0;
        return amp * (std::cos(phase) - corr * std::sin(phase));
    }

    constexpr double kBesEps = 1.0e-16;
    constexpr int kMaxIt = 10000;

    // Guaranteed <= 100000 by the Debye/transition guard above (zero int overflow UB).
    const double nl_raw = v - x + 1.5;
    const int nl = (nl_raw > 0.0) ? static_cast<int>(nl_raw) : 0;
    const double xmu = v - static_cast<double>(nl);
    const double xmu2 = xmu * xmu;
    const double xi = 1.0 / x;
    const double xi2 = 2.0 * xi;
    const double w = xi2 / kPi;

    // CF1: J'_v(x) / J_v(x) via modified Lentz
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

    // Steed's CF2 for x > 2.0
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

// ============================================================================
// Uniform 3-term Debye asymptotic for I_v(x) and K_v(x) at large v >= 5000
// (NIST DLMF 10.41.3 & 10.41.4: error O(v^-4) < 2e-15, O(1) time, zero UB)
// ============================================================================

inline void bessel_ik_debye(double v, double x, double& ri, double& rk) noexcept {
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

// ============================================================================
// Modified Bessel I_v(x) and K_v(x) for v >= 0, x > 0
//   - Uniform Debye asymptotic for v >= 5000 (O(1), prevents int overflow & hangs)
//   - Scaled Temme (x < 2) + Steed CF1/CF2 (x >= 2) for 0 <= v < 5000
// ============================================================================

inline void bessel_ik_pos(double v, double x, double& ri, double& rk) noexcept {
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

    // Guaranteed 0 <= nl <= 5000 (zero int overflow UB, < 0.05 ms).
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
        // Keep exp(-x) separated in exp_shift so large x never underflows rkmu
        rkmu = std::sqrt(kPi / (2.0 * x)) / s;
        rk1 = rkmu * (xmu + x + 0.5 - hh) * xi;
        exp_shift = x;
    }

    const double rkmup = xmu * xi * rkmu - rk1;
    const double rimu_s = xi / (f * rkmu - rkmup);

    // Reconstruct I_v(x) = (rimu_s * ril1 / ril) * exp(exp_shift - ri_log_scale)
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

    // Upward recurrence for K_v(x) with overflow rescaling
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

// ============================================================================
// Complex Error Function erf(x + i*y)
//   - Overflow-safe (ax - ay) * (ax + ay) discriminant for huge finite inputs
//   - General-h Salzer/Poisson summation for |z| <= 30 (relative error < 4e-15)
//   - Complex Laplace continued fraction for |z| > 30
// ============================================================================

inline std::complex<double> complex_erf(double x, double y) noexcept {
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
    // Overflow-safe computation of x^2 - y^2 (avoids Inf - Inf = NaN when ax, ay > 1e154)
    const double x2_minus_y2 = (ax == ay) ? 0.0 : ((ax - ay) * (ax + ay));
    const double diff = -x2_minus_y2; // y^2 - x^2

    double re = 0.0;
    double im = 0.0;

    if (ax > 6.5 && ax > ay && (std::isinf(x2) || x2_minus_y2 > 45.0)) {
        re = 1.0;
        im = 0.0;
    } else if ((ax > 30.0 || ay > 30.0 || (x2 + y2) > 900.0) && ax > 0.0) {
        // Large |z| > 30 with Re(z) > 0: erfc(z) = exp(-z^2) / sqrt(pi) * CF(z)
        const double two_xy = 2.0 * ax * ay;
        if (std::isinf(two_xy)) {
            // Huge x, y on or above the diagonal where phase 2xy overflows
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
        // General-h Salzer formula: h = pi / (|y| + 6.5) guarantees aliasing < exp(-42.25) < 5e-19
        // For ax == 0 and ay > 26.8, erfi(ay) overflows double to +inf.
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

// Helper: generalized binomial coefficient C(n + alpha, n) = Gamma(n + alpha + 1) / (n! * Gamma(alpha + 1))
inline double generalized_binom(double n, double alpha) noexcept {
    const double log_val = std::lgamma(n + alpha + 1.0) - std::lgamma(n + 1.0) - std::lgamma(alpha + 1.0);
    if (log_val > kMaxLogExp) {
        return std::numeric_limits<double>::infinity();
    }
    if (log_val < kMinLogExp) {
        return 0.0;
    }
    return std::exp(log_val);
}

} // namespace special_detail

// ============================================================================
// Public OtherCalc (`其他计算`) Special Functions (Commands 39..61)
// Error code conventions:
//   0 = 无错误
//   1 = 参数必须是一个不为0的数字
//   2 = 参数不能为负数
//   3 = 多项式序号必须大于0 (also used for negative order in Bessel/polynomials)
//   4 = 参数必须大于-1
// ============================================================================

// Cmd 39: 求双曲正切
[[nodiscard]] inline double calc_tanh(double x) noexcept {
    return std::tanh(x);
}

// Cmd 40: 求双曲余弦
[[nodiscard]] inline double calc_cosh(double x) noexcept {
    return std::cosh(x);
}

// Cmd 41: 求双曲正弦
[[nodiscard]] inline double calc_sinh(double x) noexcept {
    return std::sinh(x);
}

// Cmd 42: 求双曲正割
[[nodiscard]] inline double calc_sech(double x) noexcept {
    return 1.0 / std::cosh(x);
}

// Cmd 43: 求反双曲正切
[[nodiscard]] inline double calc_arctanh(double x) noexcept {
    return std::atanh(x);
}

// Cmd 44: 求伽玛
[[nodiscard]] inline double calc_gamma(double x, std::int32_t& err) noexcept {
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

// Cmd 45: 求伽玛对数
[[nodiscard]] inline double calc_log_gamma(double x) noexcept {
    return std::lgamma(x);
}

// Cmd 46: 求不完全伽玛 — regularized lower incomplete gamma P(a, x)
[[nodiscard]] inline double calc_inc_gamma(double a, double x) noexcept {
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
        return special_detail::inc_gamma_series(a, x, gln);
    }
    return 1.0 - special_detail::inc_gamma_cf(a, x, gln);
}

// Cmd 47: 求不完全伽玛2 — regularized upper incomplete gamma Q(a, x) = 1 - P(a, x)
[[nodiscard]] inline double calc_inc_gamma_comp(double a, double x) noexcept {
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
        return 1.0 - special_detail::inc_gamma_series(a, x, gln);
    }
    return special_detail::inc_gamma_cf(a, x, gln);
}

// Cmd 48: 求贝它 — B(x, y) = Gamma(x) * Gamma(y) / Gamma(x + y)
[[nodiscard]] inline double calc_beta(double x, double y, std::int32_t& err) noexcept {
    err = 0;
    return std::exp(std::lgamma(x) + std::lgamma(y) - std::lgamma(x + y));
}

// Cmd 49: 求不完全贝它 — regularized incomplete beta I_x(a, b)
[[nodiscard]] inline double calc_inc_beta(double a, double b, double x) noexcept {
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
        return std::clamp(bt * special_detail::beta_cf(a, b, x) / a, 0.0, 1.0);
    }
    return std::clamp(1.0 - bt * special_detail::beta_cf(b, a, 1.0 - x) / b, 0.0, 1.0);
}

// Cmd 50: 求贝塞尔 — Bessel function of the first kind J_v(x)
[[nodiscard]] inline double calc_bessel(double v, double x, std::int32_t& err) noexcept {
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

// Cmd 51: 求修正贝塞尔 — Modified Bessel function of the first kind I_n(y)
[[nodiscard]] inline double calc_mod_bessel(double n, double y, std::int32_t& err) noexcept {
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

// Cmd 52: 求修正贝塞尔R — Modified Bessel function of the second kind K_n(y)
[[nodiscard]] inline double calc_mod_bessel_k(double n, double y, std::int32_t& err) noexcept {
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

// Cmd 53: 求高斯误差 — erf(x)
[[nodiscard]] inline double calc_err_func(double x, std::int32_t& err) noexcept {
    err = 0;
    if (std::fabs(x) < kZeroEps) {
        err = 1;
        return 0.0;
    }
    return std::erf(x);
}

// Cmd 54: 求误差余 — erfc(x) = 1 - erf(x)
[[nodiscard]] inline double calc_err_func_comp(double x, std::int32_t& err) noexcept {
    err = 0;
    if (std::fabs(x) < kZeroEps) {
        err = 1;
        return 1.0;
    }
    return std::erfc(x);
}

// Cmd 55: 求误差实部 — Re[erf(x + i*y)]
[[nodiscard]] inline double calc_err_func_r(double x, double y, std::int32_t& err) noexcept {
    err = 0;
    if (std::fabs(x) < kZeroEps) {
        err = 1;
        return 0.0;
    }
    return special_detail::complex_erf(x, y).real();
}

// Cmd 56: 求误差虚部 — Im[erf(x + i*y)]
[[nodiscard]] inline double calc_err_func_i(double x, double y) noexcept {
    return special_detail::complex_erf(x, y).imag();
}

// Cmd 57: 求厄密多项式 — Physicist's Hermite polynomial H_n(x)
[[nodiscard]] inline double calc_hermite(std::int32_t n, double x, std::int32_t& err) noexcept {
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
        // |H_{2m}(0)| = (2m)!/m! overflows double for 2m >= 272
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

// Cmd 58: 求勒让德方程系数 — Legendre polynomial P_n(x)
[[nodiscard]] inline double calc_legend(std::int32_t n, double x, std::int32_t& err) noexcept {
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

    // Asymptotic O(1) path for huge n > 100000 (avoids billion-iteration DoS & int32 overflow)
    if (n > 100000) {
        const double dn = static_cast<double>(n);
        const double ax = std::fabs(x);
        if (ax > 1.0) {
            const double alpha = std::acosh(ax);
            const double log_mag = (dn + 0.5) * alpha - 0.5 * std::log(kTwoPi * dn * std::sinh(alpha));
            const double mag = (log_mag > special_detail::kMaxLogExp)
                ? std::numeric_limits<double>::infinity()
                : std::exp(log_mag);
            return (x < 0.0 && (n & 1) != 0) ? -mag : mag;
        }
        const double theta = std::acos(ax);
        const double st = std::sin(theta);
        double val = 0.0;
        if (dn * st < 20.0) {
            // Hilb's Bessel asymptotic near endpoints
            val = std::sqrt(theta / st) * special_detail::bessel_j_pos(0.0, (dn + 0.5) * theta);
        } else {
            // 2-term Laplace/Szego asymptotic (error O(n^-5/2) < 3e-13 for n > 1e5)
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

// Cmd 59: 求拉格尔 — Generalized Laguerre polynomial L_n^(a)(x)
[[nodiscard]] inline double calc_laguerre(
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
        return special_detail::generalized_binom(static_cast<double>(n), a);
    }

    // Asymptotic O(1) path for huge n > 100000 (avoids billion-iteration DoS & int32 overflow)
    if (n > 100000) {
        const double dn = static_cast<double>(n);
        if (x < 0.0) {
            // Perron's formula for x < 0
            const double ax = -x;
            const double log_mag = 0.5 * x + 2.0 * std::sqrt(dn * ax)
                + (0.5 * a - 0.25) * std::log(dn)
                - (0.5 * a + 0.25) * std::log(ax)
                - 0.5 * std::log(4.0 * kPi);
            if (log_mag > special_detail::kMaxLogExp) {
                return std::numeric_limits<double>::infinity();
            }
            if (log_mag < special_detail::kMinLogExp) {
                return 0.0;
            }
            return std::exp(log_mag);
        }
        // Fejer's formula for x > 0
        const double log_amp = 0.5 * x
            + (0.5 * a - 0.25) * std::log(dn)
            - (0.5 * a + 0.25) * std::log(x)
            - 0.5 * std::log(kPi);
        const double amp = (log_amp > special_detail::kMaxLogExp)
            ? std::numeric_limits<double>::infinity()
            : ((log_amp < special_detail::kMinLogExp) ? 0.0 : std::exp(log_amp));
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

// Cmd 60: 求雅各比方程 — Jacobi polynomial P_n^(a, b)(x)
[[nodiscard]] inline double calc_jacobi(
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
        return special_detail::generalized_binom(static_cast<double>(n), a);
    }
    if (x == -1.0) {
        const double val = special_detail::generalized_binom(static_cast<double>(n), b);
        return ((n & 1) != 0) ? -val : val;
    }
    if (std::isinf(x)) {
        const double inf = std::numeric_limits<double>::infinity();
        return (x < 0.0 && (n & 1) != 0) ? -inf : inf;
    }

    // Closed-form P_2 avoids division by (a + b + 2) when a, b are very close to -1.
    const double p2 = 0.125 * (
        (ab + 3.0) * (ab + 4.0) * x * x
        + 2.0 * (a - b) * (ab + 3.0) * x
        + (a - b) * (a - b) - (ab + 4.0));
    if (n == 2) {
        return p2;
    }

    // Darboux O(1) asymptotic for huge n > 100000 (avoids billion-iteration DoS & int32 overflow)
    if (n > 100000) {
        const double dn = static_cast<double>(n);
        const double ax = std::fabs(x);
        if (ax > 1.0) {
            const double alpha = std::acosh(ax);
            const double log_mag = (dn + 0.5 * (ab + 1.0)) * alpha - 0.5 * std::log(kTwoPi * dn * std::sinh(alpha));
            const double mag = (log_mag > special_detail::kMaxLogExp)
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

// Cmd 61: 求车切多项式 — Chebyshev polynomial of the first kind T_n(x)
[[nodiscard]] inline double calc_tcheb(std::int32_t n, double x, std::int32_t& err) noexcept {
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

    // Exact closed-form O(1) evaluation for large n > 10000 (incl. n == INT32_MAX)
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
