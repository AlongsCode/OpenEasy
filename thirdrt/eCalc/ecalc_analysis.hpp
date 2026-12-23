#pragma once

#include "ecalc_core.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

// Direct readers for required (non-optional) parameters: tolerate callers
// that leave `m_dtDataType == 0` while populating the union payload, matching
// original `eCalc.fne` ABI behavior.
[[nodiscard]] inline double req_double_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, double fallback = 0.0) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return fallback;
    }
    return args[idx].m_double;
}

[[nodiscard]] inline std::int32_t req_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t fallback = 0) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return fallback;
    }
    return args[idx].m_int;
}

[[nodiscard]] inline std::string_view req_text_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_pText) {
        return {};
    }
    return std::string_view(args[idx].m_pText);
}

// ============================================================================
// 1. Calculous (Commands 29..31: IntegrateVector, IntegrateFunction, RungeKutta)
// ============================================================================

// Command 29: Composite Simpson 1/3 + Simpson 3/8 numerical integration on
// discrete equally spaced samples `v[low .. high]` with spacing `h`.
// Fixes original 1-based/0-based indexing & OOB heap read bugs while preserving
// exact 0-based bounds `[0 .. v.size() - 1]` and error behavior.
inline bool integrate_vector(
    std::span<const double> v,
    double h,
    std::int32_t low,
    std::int32_t high,
    double& out) noexcept {
    out = 0.0;
    if (v.empty() || low < 0 || high < low) {
        return false;
    }
    if (static_cast<std::size_t>(high) >= v.size()) {
        return false;
    }

    const std::int32_t intervals = high - low;
    if (intervals == 0) {
        out = 0.0;
        return true;
    }
    if (intervals == 1) {
        out = 0.5 * h * (v[static_cast<std::size_t>(low)] + v[static_cast<std::size_t>(high)]);
        return true;
    }

    double area = 0.0;
    std::int32_t simpson13_end = high;
    if ((intervals & 1) != 0) {
        // Odd number of intervals (>= 3): apply Simpson 3/8 on the final 3 intervals.
        const auto h3 = static_cast<std::size_t>(high - 3);
        const auto h2 = static_cast<std::size_t>(high - 2);
        const auto h1 = static_cast<std::size_t>(high - 1);
        const auto h0 = static_cast<std::size_t>(high);
        area += 0.375 * h * (v[h3] + 3.0 * (v[h2] + v[h1]) + v[h0]);
        simpson13_end = high - 3;
    }

    // Remaining intervals `[low .. simpson13_end]` are even: composite Simpson 1/3.
    for (std::int32_t i = low; i + 2 <= simpson13_end; i += 2) {
        const auto i0 = static_cast<std::size_t>(i);
        const auto i1 = static_cast<std::size_t>(i + 1);
        const auto i2 = static_cast<std::size_t>(i + 2);
        area += (v[i0] + 4.0 * v[i1] + v[i2]) * h * (1.0 / 3.0);
    }

    out = area;
    return true;
}

// Command 30: Numerical integration of textbook integrand `IFunction(x) = exp(x)`
// on `[low, high]` with `n` intervals using Simpson 1/3 + Simpson 3/8
// (and trapezoidal rule for `n == 1`, fixing original out-of-interval 3/8 bug).
inline bool integrate_function(
    std::int32_t n,
    double low,
    double high,
    double& out) noexcept {
    out = 0.0;
    if (n <= 0 || !(low < high)) {
        return false;
    }

    auto integrand = [](double x) noexcept -> double {
        return std::exp(x);
    };

    const double h = (high - low) / static_cast<double>(n);
    if (n == 1) {
        out = 0.5 * h * (integrand(low) + integrand(high));
        return true;
    }

    double area = 0.0;
    std::int32_t simpson13_n = n;
    if ((n & 1) != 0) {
        const double x_hi3 = high - 3.0 * h;
        const double x_hi2 = high - 2.0 * h;
        const double x_hi1 = high - h;
        area += 0.375 * h * (
            integrand(x_hi3)
            + 3.0 * (integrand(x_hi2) + integrand(x_hi1))
            + integrand(high));
        simpson13_n = n - 3;
    }

    for (std::int32_t i = 0; i + 2 <= simpson13_n; i += 2) {
        const double x0 = low + static_cast<double>(i) * h;
        const double x1 = low + static_cast<double>(i + 1) * h;
        const double x2 = low + static_cast<double>(i + 2) * h;
        area += (integrand(x0) + 4.0 * integrand(x1) + integrand(x2)) * h * (1.0 / 3.0);
    }

    out = area;
    return true;
}

// Command 31: Adaptive Runge-Kutta-Fehlberg (RKF45) ODE solver for textbook
// equation `y' = exp(2*x) + y` from `(x0, y0)` to `xtarget`.
// Fixes original missing `fabs(err)` in step-error test and guards degenerate steps.
inline bool runge_kutta_solve(
    double x0,
    double y0,
    double xtarget,
    double et,
    double h0,
    double hmin,
    double& yest,
    bool& status) noexcept {
    status = false;
    if (!(hmin > 0.0)
        || !std::isfinite(x0) || !std::isfinite(y0)
        || !std::isfinite(xtarget) || !std::isfinite(et)
        || !std::isfinite(h0) || !std::isfinite(hmin)) {
        return false;
    }

    yest = y0;
    const double total_dist = std::fabs(xtarget - x0);
    if (total_dist <= kZeroEps) {
        status = true;
        return true;
    }
    if (!(h0 > 0.0)) {
        return false;
    }

    auto yprime = [](double x, double y) noexcept -> double {
        return std::exp(2.0 * x) + y;
    };

    const double dir = (xtarget >= x0) ? 1.0 : -1.0;
    double step_mag = h0;
    if (step_mag > total_dist) {
        step_mag = total_dist;
    }

    double x = x0;
    double y = y0;
    const double et32 = et * 0.03125; // et / 32.0

    constexpr std::int32_t kMaxSteps = 10'000'000;
    for (std::int32_t iter = 0; iter < kMaxSteps; ++iter) {
        const double h = dir * step_mag;

        const double k1 = yprime(x, y);
        const double k2 = yprime(
            x + 0.25 * h,
            y + h * (0.25 * k1));
        const double k3 = yprime(
            x + 0.375 * h,
            y + h * ((3.0 / 32.0) * k1 + (9.0 / 32.0) * k2));
        const double k4 = yprime(
            x + (12.0 / 13.0) * h,
            y + h * ((1932.0 / 2197.0) * k1 - (7200.0 / 2197.0) * k2 + (7296.0 / 2197.0) * k3));
        const double k5 = yprime(
            x + h,
            y + h * ((439.0 / 216.0) * k1 - 8.0 * k2 + (3680.0 / 513.0) * k3 - (845.0 / 4104.0) * k4));
        const double k6 = yprime(
            x + 0.5 * h,
            y + h * ((-8.0 / 27.0) * k1 + 2.0 * k2 - (3544.0 / 2565.0) * k3
                + (1859.0 / 4104.0) * k4 - (11.0 / 40.0) * k5));

        const double err = std::fabs(
            h * ((1.0 / 360.0) * k1
                - (128.0 / 4275.0) * k3
                - (2197.0 / 75240.0) * k4
                + (1.0 / 50.0) * k5
                + (2.0 / 55.0) * k6));

        if (!std::isfinite(err)) {
            yest = y;
            status = false;
            return false;
        }

        if (err < et * step_mag) {
            x += h;
            y += h * ((25.0 / 216.0) * k1
                + (1408.0 / 2565.0) * k3
                + (2197.0 / 4104.0) * k4
                - 0.2 * k5);

            if (!std::isfinite(y)) {
                yest = y;
                status = false;
                return false;
            }

            const double rem = std::fabs(xtarget - x);
            if (rem <= kZeroEps) {
                yest = y;
                status = true;
                return true;
            }

            if (err <= et32 * step_mag) {
                step_mag *= 2.0;
            }
            if (step_mag > rem) {
                step_mag = rem;
            }
        } else {
            step_mag *= 0.5;
            if (step_mag < hmin) {
                yest = y;
                status = false;
                return false;
            }
        }
    }

    yest = y;
    status = false;
    return false;
}

// ============================================================================
// 2. SummaryStats (Command 32)
// ============================================================================

// Original 2D memory layout (`eImplement_Summary.obj`):
//   hdr[1] = raw.rows = n_vars (matches the 1D output array length)
//   hdr[2] = raw.cols = n_obs  (observations per variable)
//   sample (obs, var) is stored at `raw.data[obs * n_vars + var]`.
// Fixes original `CalculateMode` even-n off-by-one (`s[n/2]+s[n/2+1]`) to exact
// median `0.5 * (s[n/2 - 1] + s[n/2])` with zero OOB read.
inline bool summary_stats_compute(
    const Array2DView& raw,
    double* out_min,
    double* out_max,
    double* out_range,
    double* out_sum,
    double* out_mean,
    double* out_var,
    double* out_std,
    double* out_stderr,
    double* out_mode) {
    if (!raw.valid()
        || !out_min || !out_max || !out_range || !out_sum || !out_mean
        || !out_var || !out_std || !out_stderr || !out_mode) {
        return false;
    }

    const auto n_vars = static_cast<std::size_t>(raw.rows);
    const auto n_obs  = static_cast<std::size_t>(raw.cols);
    std::vector<double> col(n_obs);

    const double inv_n = 1.0 / static_cast<double>(n_obs);
    const double sqrt_n = std::sqrt(static_cast<double>(n_obs));

    for (std::size_t v = 0; v < n_vars; ++v) {
        for (std::size_t i = 0; i < n_obs; ++i) {
            col[i] = raw.data[i * n_vars + v];
        }
        std::sort(col.begin(), col.end(), [](double a, double b) noexcept {
            if (std::isnan(a)) {
                return false;
            }
            if (std::isnan(b)) {
                return true;
            }
            return a < b;
        });

        if ((n_obs & 1u) == 0u) {
            out_mode[v] = 0.5 * (col[n_obs / 2u - 1u] + col[n_obs / 2u]);
        } else {
            out_mode[v] = col[n_obs / 2u];
        }

        const double mn = col.front();
        const double mx = col.back();
        out_min[v] = mn;
        out_max[v] = mx;
        out_range[v] = mx - mn;

        double sum = 0.0;
        for (double x : col) {
            sum += x;
        }
        const double mean = sum * inv_n;
        out_sum[v] = sum;
        out_mean[v] = mean;

        if (n_obs > 1u) {
            double sq_diff = 0.0;
            for (double x : col) {
                const double d = x - mean;
                sq_diff += d * d;
            }
            const double var = sq_diff / static_cast<double>(n_obs - 1u);
            const double sd = std::sqrt(std::fabs(var));
            out_var[v] = var;
            out_std[v] = sd;
            out_stderr[v] = sd / sqrt_n;
        } else {
            out_var[v] = 0.0;
            out_std[v] = 0.0;
            out_stderr[v] = 0.0;
        }
    }

    return true;
}

// ============================================================================
// 3. Multiple Regression & Polynomial Curve Fit (Commands 35..36)
// ============================================================================

namespace detail {

[[nodiscard]] inline bool checked_double_matrix_elems(
    std::size_t rows, std::size_t cols, std::size_t& out) noexcept {
    constexpr std::size_t kMaxDoubles =
        (std::numeric_limits<std::size_t>::max)() / sizeof(double);
    if (rows != 0u && cols > kMaxDoubles / rows) {
        out = 0u;
        return false;
    }
    out = rows * cols;
    return true;
}

} // namespace detail

// Full-pivoting Gauss-Jordan solver fixing original `eImplement_GaussJordan.obj`'s
// 3 OCR typos (`1` vs `l`). Solves `A * x = b` and computes `inv = A^-1` & `det(A)`.
inline bool gauss_jordan_full_pivot(
    const double* a_in,
    const double* b_in,
    std::size_t n,
    double* x_out,
    double* inv_out,
    double& det_out) {
    det_out = 0.0;
    std::size_t nn = 0u;
    if (n == 0u || !a_in || !b_in || !x_out || !inv_out
        || !detail::checked_double_matrix_elems(n, n, nn)) {
        return false;
    }

    std::copy_n(a_in, nn, inv_out);
    std::copy_n(b_in, n, x_out);

    std::vector<std::uint8_t> ipiv(n, 0u);
    std::vector<std::size_t> indxr(n, 0u);
    std::vector<std::size_t> indxc(n, 0u);

    double det = 1.0;

    for (std::size_t i = 0; i < n; ++i) {
        double big = 0.0;
        std::size_t irow = 0;
        std::size_t icol = 0;
        bool found = false;

        for (std::size_t j = 0; j < n; ++j) {
            if (ipiv[j] != 0u) {
                continue;
            }
            for (std::size_t k = 0; k < n; ++k) {
                if (ipiv[k] != 0u) {
                    continue;
                }
                const double val = std::fabs(inv_out[j * n + k]);
                if (!found || val > big) {
                    big = val;
                    irow = j;
                    icol = k;
                    found = true;
                }
            }
        }

        if (!found || big == 0.0 || !std::isfinite(big)) {
            det_out = 0.0;
            return false;
        }

        ipiv[icol] = 1u;
        indxr[i] = irow;
        indxc[i] = icol;

        if (irow != icol) {
            det = -det;
            for (std::size_t l = 0; l < n; ++l) {
                std::swap(inv_out[irow * n + l], inv_out[icol * n + l]);
            }
            std::swap(x_out[irow], x_out[icol]);
        }

        const double piv = inv_out[icol * n + icol];
        if (piv == 0.0 || !std::isfinite(piv)) {
            det_out = 0.0;
            return false;
        }
        det *= piv;
        const double pivinv = 1.0 / piv;
        inv_out[icol * n + icol] = 1.0;
        for (std::size_t l = 0; l < n; ++l) {
            inv_out[icol * n + l] *= pivinv;
        }
        x_out[icol] *= pivinv;

        for (std::size_t ll = 0; ll < n; ++ll) {
            if (ll == icol) {
                continue;
            }
            const double dum = inv_out[ll * n + icol];
            inv_out[ll * n + icol] = 0.0;
            for (std::size_t l = 0; l < n; ++l) {
                inv_out[ll * n + l] -= inv_out[icol * n + l] * dum;
            }
            x_out[ll] -= x_out[icol] * dum;
        }
    }

    for (std::size_t l = n; l > 0u; --l) {
        const std::size_t idx = l - 1u;
        if (indxr[idx] != indxc[idx]) {
            for (std::size_t k = 0; k < n; ++k) {
                std::swap(inv_out[k * n + indxr[idx]], inv_out[k * n + indxc[idx]]);
            }
        }
    }

    det_out = det;
    return true;
}

// Multiple linear regression (`y = b[0] + b[1]*x1 + ... + b[p]*xp`) with full
// residual analysis (`yhat`, `resid = yhat - y`, `SE`, `SB`, `R^2`, `R`, `singular`).
// `b_cap` and `sb_cap` bound writes so hidden `fnMulReg` never overflows when
// called with legacy `X.cols`-sized buffers while supporting full `X.cols + 1`.
inline bool multiple_regression_compute(
    const double* x_mat,
    const double* y_vec,
    std::int32_t n_indep,
    std::int32_t n_obs,
    double* b_out,
    std::int32_t b_cap,
    double* yhat_out,
    double* resid_out,
    double& se_out,
    double* sb_out,
    std::int32_t sb_cap,
    double& r2_out,
    double& r_out,
    std::int32_t& singular_out) {
    se_out = 0.0;
    r2_out = 0.0;
    r_out = 0.0;
    singular_out = 1;

    if (!y_vec || !b_out || !yhat_out || !resid_out || !sb_out
        || n_indep < 0 || n_obs < 1 || b_cap < 1 || sb_cap < 1) {
        return false;
    }
    if (n_indep > 0 && !x_mat) {
        return false;
    }

    const auto rows = static_cast<std::size_t>(n_obs);
    const auto p = static_cast<std::size_t>(n_indep);
    const std::size_t m = p + 1u;

    std::size_t zm_elems = 0u;
    std::size_t mm_elems = 0u;
    if (!detail::checked_double_matrix_elems(rows, m, zm_elems)
        || !detail::checked_double_matrix_elems(m, m, mm_elems)) {
        return false;
    }

    // Build augmented design matrix Z (rows x m): col 0 is 1.0, cols 1..p are X.
    std::vector<double> z(zm_elems, 0.0);
    for (std::size_t i = 0; i < rows; ++i) {
        z[i * m] = 1.0;
        for (std::size_t j = 0; j < p; ++j) {
            z[i * m + 1u + j] = x_mat[i * p + j];
        }
    }

    // Normal equations: XtX = Z^T Z (m x m), XtY = Z^T Y (m).
    std::vector<double> xtx(mm_elems, 0.0);
    std::vector<double> xty(m, 0.0);
    for (std::size_t r = 0; r < m; ++r) {
        for (std::size_t c = 0; c < m; ++c) {
            double acc = 0.0;
            for (std::size_t i = 0; i < rows; ++i) {
                acc += z[i * m + r] * z[i * m + c];
            }
            xtx[r * m + c] = acc;
        }
        double acc_y = 0.0;
        for (std::size_t i = 0; i < rows; ++i) {
            acc_y += y_vec[i] * z[i * m + r];
        }
        xty[r] = acc_y;
    }

    std::vector<double> b_buf(m, 0.0);
    std::vector<double> inv_buf(mm_elems, 0.0);
    double det = 0.0;
    const bool solved = gauss_jordan_full_pivot(
        xtx.data(), xty.data(), m, b_buf.data(), inv_buf.data(), det);

    const bool is_singular = (!solved) || !std::isfinite(det) || (std::fabs(det) < 1.0e-7);
    singular_out = is_singular ? 1 : 0;

    const std::size_t b_copy = std::min(static_cast<std::size_t>(b_cap), m);
    const std::size_t sb_copy = std::min(static_cast<std::size_t>(sb_cap), m);

    if (!solved) {
        std::fill_n(b_out, b_copy, 0.0);
        std::fill_n(yhat_out, rows, 0.0);
        std::fill_n(resid_out, rows, 0.0);
        std::fill_n(sb_out, sb_copy, 0.0);
        return true;
    }

    std::copy_n(b_buf.data(), b_copy, b_out);

    // Residual analysis (matches `eImplement_MulReg.obj::ResAnalysis`):
    // resid[i] = yhat[i] - y[i]
    double sse = 0.0;
    double sum_y = 0.0;
    for (std::size_t i = 0; i < rows; ++i) {
        double yh = 0.0;
        for (std::size_t j = 0; j < m; ++j) {
            yh += z[i * m + j] * b_buf[j];
        }
        const double res = yh - y_vec[i];
        yhat_out[i] = yh;
        resid_out[i] = res;
        sse += res * res;
        sum_y += y_vec[i];
    }

    const std::size_t df = (rows <= m) ? 1u : (rows - m);
    se_out = std::sqrt(sse / static_cast<double>(df));

    for (std::size_t j = 0; j < sb_copy; ++j) {
        sb_out[j] = se_out * std::sqrt(std::fabs(inv_buf[j * m + j]));
    }

    const double mean_y = sum_y / static_cast<double>(rows);
    double sst = 0.0;
    for (std::size_t i = 0; i < rows; ++i) {
        const double dy = y_vec[i] - mean_y;
        sst += dy * dy;
    }

    if (sst > 0.0) {
        r2_out = 1.0 - sse / sst;
        r_out = (r2_out > 0.0) ? std::sqrt(r2_out) : 0.0;
    } else {
        r2_out = (sse <= kZeroEps) ? 1.0 : 0.0;
        r_out = r2_out;
    }

    return true;
}

// Command 36: Generalized least-squares polynomial curve fitting.
// `m_coeffs` = polynomial coefficient count (degree = `m_coeffs - 1`):
//   y = coeff[0] + coeff[1]*x + coeff[2]*x^2 + ... + coeff[m_coeffs - 1]*x^(m_coeffs - 1).
inline bool poly_curve_fit_compute(
    const double* x,
    const double* y,
    std::int32_t n_obs,
    std::int32_t m_coeffs,
    double* coeff_out,
    double* yhat_out,
    double* resid_out,
    double& se_out,
    double* sb_out,
    double& r2_out,
    double& r_out,
    std::int32_t& singular_out) {
    se_out = 0.0;
    r2_out = 0.0;
    r_out = 0.0;
    singular_out = 1;

    if (!x || !y || !coeff_out || !yhat_out || !resid_out || !sb_out
        || n_obs < 1 || m_coeffs < 1) {
        return false;
    }

    // Matches original `PolyCurveFit`: requires `degree + 1 < n_obs` (i.e. `m_coeffs < n_obs`).
    if (m_coeffs >= n_obs) {
        std::fill_n(coeff_out, static_cast<std::size_t>(m_coeffs), 0.0);
        std::fill_n(yhat_out, static_cast<std::size_t>(n_obs), 0.0);
        std::fill_n(resid_out, static_cast<std::size_t>(n_obs), 0.0);
        std::fill_n(sb_out, static_cast<std::size_t>(m_coeffs), 0.0);
        singular_out = 1;
        return true;
    }

    const std::int32_t degree = m_coeffs - 1;
    const auto rows = static_cast<std::size_t>(n_obs);
    const auto deg = static_cast<std::size_t>(degree);

    std::size_t xpow_elems = 0u;
    if (!detail::checked_double_matrix_elems(rows, deg, xpow_elems)) {
        return false;
    }

    std::vector<double> x_pow(xpow_elems, 0.0);
    for (std::size_t i = 0; i < rows; ++i) {
        double p = x[i];
        for (std::size_t j = 0; j < deg; ++j) {
            x_pow[i * deg + j] = p;
            p *= x[i];
        }
    }

    return multiple_regression_compute(
        x_pow.empty() ? nullptr : x_pow.data(),
        y,
        degree,
        n_obs,
        coeff_out,
        m_coeffs,
        yhat_out,
        resid_out,
        se_out,
        sb_out,
        m_coeffs,
        r2_out,
        r_out,
        singular_out);
}

// ============================================================================
// 4. Natural Cubic Splines (Commands 37..38: CubicSplines, CalcSpline)
// ============================================================================

// Command 37: True natural cubic spline on `n` points (`n - 1` intervals),
// storing row-major `n x 4` coefficients `{a_i, b_i, c_i, d_i}` so that on
// `[x[i], x[i+1]]`: `S_i(t) = a_i + b_i*(t - x[i]) + c_i*(t - x[i])^2 + d_i*(t - x[i])^3`
// with natural boundary conditions `S''(x[0]) = S''(x[n-1]) = 0`.
// Row `n - 1` stores `{y[n - 1], 0, 0, 0}` for exact right-endpoint evaluation.
// Fixes original OOB read on `x[n]` / `y[n]`.
inline bool cubic_splines_compute(
    const double* x,
    const double* y,
    std::int32_t n,
    double* coeff_out) {
    if (!x || !y || !coeff_out || n < 2) {
        return false;
    }

    const auto count = static_cast<std::size_t>(n);
    const std::size_t intervals = count - 1u;

    std::vector<double> h(intervals, 0.0);
    for (std::size_t i = 0; i < intervals; ++i) {
        h[i] = x[i + 1u] - x[i];
        if (std::fabs(h[i]) <= kZeroEps || !std::isfinite(h[i])) {
            return false;
        }
    }

    std::vector<double> c(count, 0.0); // c[0] = c[n - 1] = 0 (natural spline)
    if (count >= 3u) {
        const std::size_t m = count - 2u; // interior knots 1 .. n - 2
        std::vector<double> diag(m, 0.0);
        std::vector<double> sup(m, 0.0);
        std::vector<double> sub(m, 0.0);
        std::vector<double> rhs(m, 0.0);

        for (std::size_t k = 0; k < m; ++k) {
            const std::size_t i = k + 1u;
            sub[k]  = h[i - 1u];
            diag[k] = 2.0 * (h[i - 1u] + h[i]);
            sup[k]  = h[i];
            rhs[k]  = 3.0 * ((y[i + 1u] - y[i]) / h[i] - (y[i] - y[i - 1u]) / h[i - 1u]);
        }

        // Thomas tridiagonal elimination
        for (std::size_t k = 1; k < m; ++k) {
            if (std::fabs(diag[k - 1u]) <= kZeroEps) {
                return false;
            }
            const double w = sub[k] / diag[k - 1u];
            if (std::fabs(w) > kZeroEps) {
                diag[k] -= w * sup[k - 1u];
                rhs[k]  -= w * rhs[k - 1u];
            }
        }

        if (std::fabs(diag[m - 1u]) <= kZeroEps) {
            return false;
        }
        c[m] = rhs[m - 1u] / diag[m - 1u];
        for (std::size_t k = m - 1u; k > 0u; --k) {
            const std::size_t idx = k - 1u;
            c[k] = (rhs[idx] - sup[idx] * c[k + 1u]) / diag[idx];
        }
    }

    for (std::size_t i = 0; i < intervals; ++i) {
        const double a_i = y[i];
        const double b_i = (y[i + 1u] - y[i]) / h[i] - h[i] * (2.0 * c[i] + c[i + 1u]) / 3.0;
        const double c_i = c[i];
        const double d_i = (c[i + 1u] - c[i]) / (3.0 * h[i]);
        double* row = coeff_out + i * 4u;
        row[0] = a_i;
        row[1] = b_i;
        row[2] = c_i;
        row[3] = d_i;
    }

    double* last_row = coeff_out + intervals * 4u;
    last_row[0] = y[intervals];
    last_row[1] = 0.0;
    last_row[2] = 0.0;
    last_row[3] = 0.0;

    return true;
}

// Command 38: Evaluate cubic spline at `xq`.
// Matches original interval lookup `[x[i], x[i+1])` + right endpoint `x[n-1]`
// and Horner evaluation, fixing original out-of-range `calloc` leak.
inline bool calc_spline_eval(
    const double* x,
    const double* coeff,
    std::int32_t n,
    double xq,
    double& y_out) noexcept {
    if (!x || !coeff || n < 1 || !std::isfinite(xq)) {
        return false;
    }

    const auto count = static_cast<std::size_t>(n);
    const std::size_t last = count - 1u;

    std::size_t idx = 0u;
    for (; idx < last; ++idx) {
        if (xq >= x[idx] && xq < x[idx + 1u]) {
            break;
        }
    }

    if (idx == last) {
        if (xq < x[0] || xq > x[last]) {
            return false;
        }
    }

    const double dx = xq - x[idx];
    const double* row = coeff + idx * 4u;
    y_out = ((row[3] * dx + row[2]) * dx + row[1]) * dx + row[0];
    return true;
}

// ============================================================================
// 5. Expression Parser & Romberg Numerical Integration (Command 109)
// ============================================================================

namespace detail {

enum class ExprOp : std::uint8_t {
    PushConst,
    PushX,
    Neg,
    Add,
    Sub,
    Mul,
    Div,
    Pow,
    FuncAbs,
    FuncAcos,
    FuncAsin,
    FuncAtan,
    FuncAcot,
    FuncCos,
    FuncCosh,
    FuncCot,
    FuncExp,
    FuncFloor,
    FuncMod,
    FuncLn,
    FuncLog10,
    FuncPow,
    FuncSin,
    FuncSinh,
    FuncSqrt,
    FuncTan,
    FuncTanh,
};

struct ExprInstr {
    ExprOp op = ExprOp::PushConst;
    double imm = 0.0;
};

struct ExprProgram {
    std::vector<ExprInstr> code;

    [[nodiscard]] bool eval(double x, double& out) const noexcept {
        std::array<double, 256> stk{};
        std::size_t sp = 0u;

        auto push = [&](double v) noexcept -> bool {
            if (sp >= stk.size() || !std::isfinite(v)) {
                return false;
            }
            stk[sp++] = v;
            return true;
        };

        for (const auto& ins : code) {
            switch (ins.op) {
            case ExprOp::PushConst:
                if (!push(ins.imm)) return false;
                break;
            case ExprOp::PushX:
                if (!push(x)) return false;
                break;
            case ExprOp::Neg:
                if (sp < 1u) return false;
                stk[sp - 1u] = -stk[sp - 1u];
                break;
            case ExprOp::Add:
                if (sp < 2u) return false;
                stk[sp - 2u] += stk[sp - 1u];
                --sp;
                if (!std::isfinite(stk[sp - 1u])) return false;
                break;
            case ExprOp::Sub:
                if (sp < 2u) return false;
                stk[sp - 2u] -= stk[sp - 1u];
                --sp;
                if (!std::isfinite(stk[sp - 1u])) return false;
                break;
            case ExprOp::Mul:
                if (sp < 2u) return false;
                stk[sp - 2u] *= stk[sp - 1u];
                --sp;
                if (!std::isfinite(stk[sp - 1u])) return false;
                break;
            case ExprOp::Div:
                if (sp < 2u || stk[sp - 1u] == 0.0) return false;
                stk[sp - 2u] /= stk[sp - 1u];
                --sp;
                if (!std::isfinite(stk[sp - 1u])) return false;
                break;
            case ExprOp::Pow:
            case ExprOp::FuncPow: {
                if (sp < 2u) return false;
                const double base = stk[sp - 2u];
                const double expo = stk[sp - 1u];
                const double res = std::pow(base, expo);
                if (!std::isfinite(res)) return false;
                stk[sp - 2u] = res;
                --sp;
                break;
            }
            case ExprOp::FuncAbs:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::fabs(stk[sp - 1u]);
                break;
            case ExprOp::FuncAcos: {
                if (sp < 1u) return false;
                const double v = stk[sp - 1u];
                if (v < -1.0 || v > 1.0) return false;
                stk[sp - 1u] = std::acos(v);
                break;
            }
            case ExprOp::FuncAsin: {
                if (sp < 1u) return false;
                const double v = stk[sp - 1u];
                if (v < -1.0 || v > 1.0) return false;
                stk[sp - 1u] = std::asin(v);
                break;
            }
            case ExprOp::FuncAtan:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::atan(stk[sp - 1u]);
                break;
            case ExprOp::FuncAcot:
                if (sp < 1u) return false;
                stk[sp - 1u] = kHalfPi - std::atan(stk[sp - 1u]);
                break;
            case ExprOp::FuncCos:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::cos(stk[sp - 1u]);
                break;
            case ExprOp::FuncCosh: {
                if (sp < 1u) return false;
                const double r = std::cosh(stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncCot: {
                if (sp < 1u) return false;
                const double t = std::tan(stk[sp - 1u]);
                if (t == 0.0 || !std::isfinite(t)) return false;
                const double r = 1.0 / t;
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncExp: {
                if (sp < 1u) return false;
                const double r = std::exp(stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncFloor:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::floor(stk[sp - 1u]);
                break;
            case ExprOp::FuncMod: {
                if (sp < 2u || stk[sp - 1u] == 0.0) return false;
                const double r = std::fmod(stk[sp - 2u], stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 2u] = r;
                --sp;
                break;
            }
            case ExprOp::FuncLn: {
                if (sp < 1u || !(stk[sp - 1u] > 0.0)) return false;
                stk[sp - 1u] = std::log(stk[sp - 1u]);
                break;
            }
            case ExprOp::FuncLog10: {
                if (sp < 1u || !(stk[sp - 1u] > 0.0)) return false;
                stk[sp - 1u] = std::log10(stk[sp - 1u]);
                break;
            }
            case ExprOp::FuncSin:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::sin(stk[sp - 1u]);
                break;
            case ExprOp::FuncSinh: {
                if (sp < 1u) return false;
                const double r = std::sinh(stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncSqrt: {
                if (sp < 1u || stk[sp - 1u] < 0.0) return false;
                stk[sp - 1u] = std::sqrt(stk[sp - 1u]);
                break;
            }
            case ExprOp::FuncTan: {
                if (sp < 1u) return false;
                const double r = std::tan(stk[sp - 1u]);
                if (!std::isfinite(r)) return false;
                stk[sp - 1u] = r;
                break;
            }
            case ExprOp::FuncTanh:
                if (sp < 1u) return false;
                stk[sp - 1u] = std::tanh(stk[sp - 1u]);
                break;
            }
        }

        if (sp != 1u || !std::isfinite(stk[0])) {
            return false;
        }
        out = stk[0];
        return true;
    }
};

class ExprParser {
public:
    explicit ExprParser(std::string_view src) noexcept : src_(src) {}

    [[nodiscard]] bool parse(ExprProgram& out) {
        out.code.clear();
        prog_ = &out;
        pos_ = 0u;
        depth_ = 0;

        skip_ws();
        if (eof()) {
            return false;
        }
        if (!parse_add_sub()) {
            out.code.clear();
            return false;
        }
        skip_ws();
        if (!eof()) {
            out.code.clear();
            return false;
        }
        return !out.code.empty();
    }

private:
    std::string_view src_;
    std::size_t pos_ = 0u;
    int depth_ = 0;
    ExprProgram* prog_ = nullptr;

    static constexpr int kMaxRecursionDepth = 128;

    [[nodiscard]] bool eof() const noexcept {
        return pos_ >= src_.size();
    }

    [[nodiscard]] char peek(std::size_t offset = 0u) const noexcept {
        return (pos_ + offset < src_.size()) ? src_[pos_ + offset] : '\0';
    }

    void skip_ws() noexcept {
        while (!eof()) {
            const unsigned char c = static_cast<unsigned char>(src_[pos_]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    [[nodiscard]] static bool is_open_bracket(char c) noexcept {
        return c == '(' || c == '[' || c == '{';
    }

    [[nodiscard]] static char matching_close(char open_br) noexcept {
        switch (open_br) {
        case '(': return ')';
        case '[': return ']';
        case '{': return '}';
        default:  return '\0';
        }
    }

    [[nodiscard]] static bool is_digit(char c) noexcept {
        return c >= '0' && c <= '9';
    }

    [[nodiscard]] static bool is_alpha(char c) noexcept {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    void emit(ExprOp op, double imm = 0.0) {
        prog_->code.push_back(ExprInstr{ op, imm });
    }

    // add_sub := mul_div ( ('+' | '-') mul_div )*
    [[nodiscard]] bool parse_add_sub() {
        if (!parse_mul_div(true)) {
            return false;
        }
        while (true) {
            skip_ws();
            const char c = peek();
            if (c != '+' && c != '-') {
                break;
            }
            ++pos_;
            // Match original `checkString`: disallow consecutive binary/unary signs like `x++1`.
            if (!parse_mul_div(false)) {
                return false;
            }
            emit(c == '+' ? ExprOp::Add : ExprOp::Sub);
        }
        return true;
    }

    // mul_div := unary ( ('*' | '/') unary | implicit_mul_factor )*
    [[nodiscard]] bool parse_mul_div(bool allow_unary) {
        if (!parse_unary(allow_unary)) {
            return false;
        }
        while (true) {
            skip_ws();
            const char c = peek();
            if (c == '*' || c == '/') {
                ++pos_;
                if (!parse_unary(false)) {
                    return false;
                }
                emit(c == '*' ? ExprOp::Mul : ExprOp::Div);
            } else if (is_open_bracket(c) || is_alpha(c)) {
                // Implicit multiplication: e.g. `2x`, `2(x+1)`, `10(x+1)`, `2sin(x)`, `(x+1)(x-1)`.
                if (!parse_power()) {
                    return false;
                }
                emit(ExprOp::Mul);
            } else {
                break;
            }
        }
        return true;
    }

    // unary := ('+' | '-') unary | power
    // Standard mathematical precedence: `-x^2` == `-(x^2)`.
    [[nodiscard]] bool parse_unary(bool allow_unary) {
        skip_ws();
        const char c = peek();
        if (c == '+' || c == '-') {
            if (!allow_unary) {
                return false;
            }
            ++pos_;
            if (!parse_unary(false)) {
                return false;
            }
            if (c == '-') {
                emit(ExprOp::Neg);
            }
            return true;
        }
        return parse_power();
    }

    // power := primary ( '^' unary_for_pow )?  (right-associative: `2^3^2 == 2^(3^2)`, `x^-2` valid)
    [[nodiscard]] bool parse_power() {
        if (!parse_primary()) {
            return false;
        }
        skip_ws();
        if (peek() == '^') {
            if (depth_ >= kMaxRecursionDepth) {
                return false;
            }
            ++pos_;
            ++depth_;
            const bool ok = parse_unary(true);
            --depth_;
            if (!ok) {
                return false;
            }
            emit(ExprOp::Pow);
        }
        return true;
    }

    // primary := number | '(' add_sub ')' | 'x' | func '(' args ')'
    [[nodiscard]] bool parse_primary() {
        skip_ws();
        if (eof()) {
            return false;
        }
        if (depth_ >= kMaxRecursionDepth) {
            return false;
        }

        const char c = peek();

        // 1. Bracketed sub-expression: `(...)`, `[...]`, `{...}`
        if (is_open_bracket(c)) {
            const char expected_close = matching_close(c);
            ++pos_;
            ++depth_;
            const bool ok = parse_add_sub();
            --depth_;
            if (!ok) {
                return false;
            }
            skip_ws();
            if (peek() != expected_close) {
                return false;
            }
            ++pos_;
            return true;
        }

        // 2. Numeric literal (`123`, `3.14`, `.5`, `1e-3`, but NOT swallowing `exp` in `2exp(x)`)
        if (is_digit(c) || c == '.') {
            return parse_number();
        }

        // 3. Variable `x` or 19 named functions
        if (is_alpha(c)) {
            return parse_identifier();
        }

        return false;
    }

    [[nodiscard]] bool parse_number() {
        const std::size_t start = pos_;
        bool has_digits = false;
        while (is_digit(peek())) {
            ++pos_;
            has_digits = true;
        }
        if (peek() == '.') {
            ++pos_;
            while (is_digit(peek())) {
                ++pos_;
                has_digits = true;
            }
        }
        if (!has_digits) {
            return false;
        }
        // Reject a second decimal point immediately following (e.g. `1.2.3`).
        if (peek() == '.') {
            return false;
        }

        // Optional scientific exponent ONLY if `e`/`E` is followed by `[+-]?[0-9]`.
        if (peek() == 'e' || peek() == 'E') {
            std::size_t look = 1u;
            if (peek(look) == '+' || peek(look) == '-') {
                ++look;
            }
            if (is_digit(peek(look))) {
                pos_ += look;
                while (is_digit(peek())) {
                    ++pos_;
                }
            }
        }

        const char* first = src_.data() + start;
        const char* last = src_.data() + pos_;
        double val = 0.0;
        if (!parse_decimal(first, last, val)) {
            return false;
        }
        emit(ExprOp::PushConst, val);
        return true;
    }

    struct FuncEntry {
        std::string_view name;
        ExprOp op;
        int arity;
    };

    static constexpr std::array<FuncEntry, 19> kFunctions = {{
        { "abs",   ExprOp::FuncAbs,   1 },
        { "acos",  ExprOp::FuncAcos,  1 },
        { "asin",  ExprOp::FuncAsin,  1 },
        { "atan",  ExprOp::FuncAtan,  1 },
        { "acot",  ExprOp::FuncAcot,  1 },
        { "cos",   ExprOp::FuncCos,   1 },
        { "cosh",  ExprOp::FuncCosh,  1 },
        { "cot",   ExprOp::FuncCot,   1 },
        { "exp",   ExprOp::FuncExp,   1 },
        { "floor", ExprOp::FuncFloor, 1 },
        { "mod",   ExprOp::FuncMod,   2 },
        { "ln",    ExprOp::FuncLn,    1 },
        { "log",   ExprOp::FuncLog10, 1 },
        { "pow",   ExprOp::FuncPow,   2 },
        { "sin",   ExprOp::FuncSin,   1 },
        { "sinh",  ExprOp::FuncSinh,  1 },
        { "sqrt",  ExprOp::FuncSqrt,  1 },
        { "tan",   ExprOp::FuncTan,   1 },
        { "tanh",  ExprOp::FuncTanh,  1 },
    }};

    [[nodiscard]] bool parse_identifier() {
        const std::size_t start = pos_;
        while (is_alpha(peek())) {
            ++pos_;
        }
        const std::string_view ident = src_.substr(start, pos_ - start);

        if (ident == "x") {
            emit(ExprOp::PushX);
            return true;
        }

        const FuncEntry* matched = nullptr;
        for (const auto& fn : kFunctions) {
            if (fn.name == ident) {
                matched = &fn;
                break;
            }
        }
        if (!matched) {
            return false;
        }

        skip_ws();
        const char open_br = peek();
        if (!is_open_bracket(open_br)) {
            return false;
        }
        const char expected_close = matching_close(open_br);
        ++pos_;

        ++depth_;
        bool ok = parse_add_sub();
        if (ok && matched->arity == 2) {
            skip_ws();
            if (peek() != ',') {
                ok = false;
            } else {
                ++pos_;
                ok = parse_add_sub();
            }
        }
        --depth_;

        if (!ok) {
            return false;
        }

        skip_ws();
        if (peek() != expected_close) {
            return false;
        }
        ++pos_;

        emit(matched->op);
        return true;
    }
};

} // namespace detail

// Command 109: Parse & numerically integrate `expr` over `[lower, upper]` with
// error tolerance `eps` using 4-level Romberg extrapolation (matching original
// `CIntegrate::RombergIntgrt` while fixing all 6 parser/Romberg bugs).
inline bool integrate_expression(
    std::string_view expr,
    double upper,
    double lower,
    double eps,
    double& out) {
    out = 0.0;
    if (expr.empty()
        || !std::isfinite(upper) || !std::isfinite(lower) || !std::isfinite(eps)) {
        return false;
    }

    detail::ExprProgram prog;
    detail::ExprParser parser(expr);
    if (!parser.parse(prog)) {
        return false;
    }

    if (upper == lower) {
        double fv = 0.0;
        if (!prog.eval(lower, fv)) {
            return false;
        }
        out = 0.0;
        return true;
    }

    double sign = 1.0;
    double a = lower;
    double b = upper;
    if (b < a) {
        std::swap(a, b);
        sign = -1.0;
    }

    const double tol = (eps > 1.0e-14) ? eps : 1.0e-14;

    double fa = 0.0;
    double fb = 0.0;
    if (!prog.eval(a, fa) || !prog.eval(b, fb)) {
        return false;
    }

    double h = b - a;
    double t1 = 0.5 * h * (fa + fb);
    double s1 = 0.0;
    double c1 = 0.0;
    double r1 = 0.0;
    double r2 = t1;

    constexpr int kMaxLevel = 20; // up to 2^20 sub-intervals (~1M evals)
    std::size_t mid_count = 1u;

    for (int k = 1; k <= kMaxLevel; ++k) {
        double sum = 0.0;
        const double half_h = 0.5 * h;
        for (std::size_t i = 0; i < mid_count; ++i) {
            const double x = a + half_h + static_cast<double>(i) * h;
            double fx = 0.0;
            if (!prog.eval(x, fx)) {
                return false;
            }
            sum += fx;
        }

        const double t2 = 0.5 * (t1 + h * sum);
        const double s2 = t2 + (t2 - t1) * (1.0 / 3.0);

        if (k == 1) {
            t1 = t2;
            s1 = s2;
            h = half_h;
            mid_count <<= 1u;
            continue;
        }

        const double c2 = s2 + (s2 - s1) * (1.0 / 15.0);
        if (k == 2) {
            t1 = t2;
            s1 = s2;
            c1 = c2;
            h = half_h;
            mid_count <<= 1u;
            continue;
        }

        r2 = c2 + (c2 - c1) * (1.0 / 63.0);
        if (k == 3) {
            t1 = t2;
            s1 = s2;
            c1 = c2;
            r1 = r2;
            h = half_h;
            mid_count <<= 1u;
            continue;
        }

        if (!std::isfinite(r2)) {
            return false;
        }

        if (std::fabs(r2 - r1) < tol) {
            out = sign * r2;
            return true;
        }

        t1 = t2;
        s1 = s2;
        c1 = c2;
        r1 = r2;
        h = half_h;
        mid_count <<= 1u;
    }

    if (!std::isfinite(r2)) {
        return false;
    }
    out = sign * r2;
    return true;
}

} // namespace edk_lib::ecalc
