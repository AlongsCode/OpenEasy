#include "library.hpp"
#include "ecalc_analysis.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

// 命令 29：对等距采样点 v[low .. high]（步长 h，0 基下标）采用复合 Simpson 1/3 + 3/8 法求定积分。
bool integrate_vector(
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
        // 奇数个子区间（>= 3）时对末尾 3 个子区间应用 Simpson 3/8 公式。
        const auto h3 = static_cast<std::size_t>(high - 3);
        const auto h2 = static_cast<std::size_t>(high - 2);
        const auto h1 = static_cast<std::size_t>(high - 1);
        const auto h0 = static_cast<std::size_t>(high);
        area += 0.375 * h * (v[h3] + 3.0 * (v[h2] + v[h1]) + v[h0]);
        simpson13_end = high - 3;
    }

    for (std::int32_t i = low; i + 2 <= simpson13_end; i += 2) {
        const auto i0 = static_cast<std::size_t>(i);
        const auto i1 = static_cast<std::size_t>(i + 1);
        const auto i2 = static_cast<std::size_t>(i + 2);
        area += (v[i0] + 4.0 * v[i1] + v[i2]) * h * (1.0 / 3.0);
    }

    out = area;
    return true;
}

// 命令 30：按教材内置被积函数 IFunction(x) = exp(x) 在 [low, high] 上分 n 段做复合 Simpson 积分。
bool integrate_function(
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

// 命令 31：自适应步长 Runge-Kutta-Fehlberg (RKF45) 求解教材微分方程 y' = exp(2*x) + y。
bool runge_kutta_solve(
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

// 命令 32：描述性统计。
// 二维输入数组布局：raw.rows 为变量个数 n_vars，raw.cols 为观测样本数 n_obs，
// 第 obs 个样本的第 var 个变量存放在 raw.data[obs * n_vars + var]，out_mode 输出中位数。
bool summary_stats_compute(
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

namespace {

[[nodiscard]] bool checked_double_matrix_elems(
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

} // namespace

// 全主元 Gauss-Jordan 消元求解正规方程组 A * x = b，同时输出逆矩阵 inv_out 与行列式 det_out。
bool gauss_jordan_full_pivot(
    const double* a_in,
    const double* b_in,
    std::size_t n,
    double* x_out,
    double* inv_out,
    double& det_out) {
    det_out = 0.0;
    std::size_t nn = 0u;
    if (n == 0u || !a_in || !b_in || !x_out || !inv_out
        || !checked_double_matrix_elems(n, n, nn)) {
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

// 命令 35：多元线性回归（y = b[0] + b[1]*x1 + ... + b[p]*xp）与残差分析（resid = yhat - y）。
// 通过 b_cap 和 sb_cap 限制写入上界，兼容传入 X.cols 或 X.cols + 1 长度的输出数组。
bool multiple_regression_compute(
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
    if (!checked_double_matrix_elems(rows, m, zm_elems)
        || !checked_double_matrix_elems(m, m, mm_elems)) {
        return false;
    }

    std::vector<double> z(zm_elems, 0.0);
    for (std::size_t i = 0; i < rows; ++i) {
        z[i * m] = 1.0;
        for (std::size_t j = 0; j < p; ++j) {
            z[i * m + 1u + j] = x_mat[i * p + j];
        }
    }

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

    const std::size_t b_copy = (std::min)(static_cast<std::size_t>(b_cap), m);
    const std::size_t sb_copy = (std::min)(static_cast<std::size_t>(sb_cap), m);

    if (!solved) {
        std::fill_n(b_out, b_copy, 0.0);
        std::fill_n(yhat_out, rows, 0.0);
        std::fill_n(resid_out, rows, 0.0);
        std::fill_n(sb_out, sb_copy, 0.0);
        return true;
    }

    std::copy_n(b_buf.data(), b_copy, b_out);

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

// 命令 36：最小二乘多项式曲线拟合（m_coeffs 为系数个数，多项式阶数为 m_coeffs - 1）。
bool poly_curve_fit_compute(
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
    if (!checked_double_matrix_elems(rows, deg, xpow_elems)) {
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

// 命令 37：自然三次样条系数计算（S''(x[0]) = S''(x[n-1]) = 0），按行主序输出 n x 4 系数表 {a, b, c, d}。
bool cubic_splines_compute(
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

    std::vector<double> c(count, 0.0);
    if (count >= 3u) {
        const std::size_t m = count - 2u;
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

        // 追赶法（Thomas 消元）求解三对角方程组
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

// 命令 38：在给定节点区间 [x[0], x[n-1]] 内对三次样条插值求值。
bool calc_spline_eval(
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

} // namespace edk_lib::ecalc
