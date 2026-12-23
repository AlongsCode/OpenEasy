#pragma once

#include "ecalc_core.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

// ============================================================================
// Linear Algebra & Fourier Transform Engine
// Strictly isolated in `namespace edk_lib::ecalc` with zero mutable globals.
// ============================================================================

inline constexpr double kQuarterPi      = 0.78539816339744830962;
inline constexpr double kJacobiTol      = 1.0e-8;
inline constexpr std::int32_t kFftMax1D = 8192;

// Direct readers for required (non-optional) scalar parameters: tolerate callers
// that leave `m_dtDataType == 0` while populating the union payload (matching
// original `eCalc.fne` direct field access).
[[nodiscard]] inline double read_req_double(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    return (args && idx >= 0 && idx < argc) ? args[idx].m_double : 0.0;
}

[[nodiscard]] inline std::int32_t read_req_int(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    return (args && idx >= 0 && idx < argc) ? args[idx].m_int : 0;
}

[[nodiscard]] inline bool read_req_bool(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    return (args && idx >= 0 && idx < argc) ? (args[idx].m_bool != 0) : false;
}

// ============================================================================
// 1. Real Matrix Operations (MatrixCalc cmds 13, 15, 17, 19, 21, 22)
//    Row-major layout: element (r, c) is at `data[r * cols + c]`.
// ============================================================================

inline void mat_mul(
    const double* a, const double* b,
    std::int32_t rows_a, std::int32_t cols_a, std::int32_t cols_b,
    double* out) noexcept {
    const auto ra = static_cast<std::size_t>(rows_a);
    const auto ca = static_cast<std::size_t>(cols_a);
    const auto cb = static_cast<std::size_t>(cols_b);
    for (std::size_t r = 0; r < ra; ++r) {
        const double* a_row = a + r * ca;
        double* out_row = out + r * cb;
        for (std::size_t c = 0; c < cb; ++c) {
            double sum = 0.0;
            for (std::size_t k = 0; k < ca; ++k) {
                sum += a_row[k] * b[k * cb + c];
            }
            out_row[c] = sum;
        }
    }
}

inline void mat_add(
    const double* a, const double* b,
    std::int32_t rows, std::int32_t cols,
    double* out) noexcept {
    const std::size_t total = static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols);
    for (std::size_t i = 0; i < total; ++i) {
        out[i] = a[i] + b[i];
    }
}

inline void mat_transpose(
    const double* a, std::int32_t rows, std::int32_t cols,
    double* out) noexcept {
    const auto nr = static_cast<std::size_t>(rows);
    const auto nc = static_cast<std::size_t>(cols);
    for (std::size_t r = 0; r < nr; ++r) {
        for (std::size_t c = 0; c < nc; ++c) {
            out[c * nr + r] = a[r * nc + c];
        }
    }
}

inline void mat_scalar_mul(
    const double* a, double scalar,
    std::int32_t rows, std::int32_t cols,
    double* out) noexcept {
    const std::size_t total = static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols);
    for (std::size_t i = 0; i < total; ++i) {
        out[i] = scalar * a[i];
    }
}

// Full-pivoting in-place Gauss-Jordan matrix inversion matching original
// `eImplement_Matrix.obj::MatrixInvert` (`d + 1.0 == 1.0` singularity guard).
[[nodiscard]] inline bool mat_invert_inplace(double* a, std::int32_t n) {
    if (!a || n < 1) {
        return false;
    }
    const auto dim = static_cast<std::size_t>(n);
    if (dim > ((std::numeric_limits<std::size_t>::max)() / sizeof(double)) / dim) {
        return false;
    }
    std::vector<std::size_t> is(dim, 0u);
    std::vector<std::size_t> js(dim, 0u);

    for (std::size_t k = 0; k < dim; ++k) {
        double d = 0.0;
        for (std::size_t i = k; i < dim; ++i) {
            for (std::size_t j = k; j < dim; ++j) {
                const double p = std::fabs(a[i * dim + j]);
                if (p > d) {
                    d = p;
                    is[k] = i;
                    js[k] = j;
                }
            }
        }
        if (d + 1.0 == 1.0) {
            return false;
        }
        if (is[k] != k) {
            const std::size_t r = is[k];
            for (std::size_t j = 0; j < dim; ++j) {
                std::swap(a[k * dim + j], a[r * dim + j]);
            }
        }
        if (js[k] != k) {
            const std::size_t c = js[k];
            for (std::size_t i = 0; i < dim; ++i) {
                std::swap(a[i * dim + k], a[i * dim + c]);
            }
        }

        const std::size_t diag = k * dim + k;
        a[diag] = 1.0 / a[diag];
        const double inv_piv = a[diag];

        for (std::size_t j = 0; j < dim; ++j) {
            if (j != k) {
                a[k * dim + j] *= inv_piv;
            }
        }
        for (std::size_t i = 0; i < dim; ++i) {
            if (i != k) {
                const double aik = a[i * dim + k];
                for (std::size_t j = 0; j < dim; ++j) {
                    if (j != k) {
                        a[i * dim + j] -= aik * a[k * dim + j];
                    }
                }
            }
        }
        for (std::size_t i = 0; i < dim; ++i) {
            if (i != k) {
                a[i * dim + k] = -a[i * dim + k] * inv_piv;
            }
        }
    }

    for (std::size_t k = dim; k-- > 0;) {
        if (js[k] != k) {
            const std::size_t r = js[k];
            for (std::size_t j = 0; j < dim; ++j) {
                std::swap(a[k * dim + j], a[r * dim + j]);
            }
        }
        if (is[k] != k) {
            const std::size_t c = is[k];
            for (std::size_t i = 0; i < dim; ++i) {
                std::swap(a[i * dim + k], a[i * dim + c]);
            }
        }
    }
    return true;
}

namespace detail {

inline void jacobi_rotation(
    double* a, std::size_t p, std::size_t q, double* eigvecs, std::size_t n) noexcept {
    double* row_p = a + p * n;
    double* row_q = a + q * n;

    const double a_pp = row_p[p];
    const double a_pq = row_p[q];
    const double a_qq = row_q[q];
    const double diff = a_pp - a_qq;

    double theta = 0.0;
    if (std::fabs(diff) > kZeroEps) {
        theta = 0.5 * std::atan((2.0 * a_pq) / diff);
        if (theta > kQuarterPi) {
            theta -= kHalfPi;
        }
    } else {
        theta = (a_pq > 0.0) ? kQuarterPi : -kQuarterPi;
    }

    const double c = std::cos(theta);
    const double s = std::sin(theta);
    const double c2 = c * c;
    const double s2 = s * s;
    const double two_sc_apq = 2.0 * s * c * a_pq;

    row_p[p] = c2 * a_pp + s2 * a_qq + two_sc_apq;
    row_q[q] = s2 * a_pp + c2 * a_qq - two_sc_apq;
    row_p[q] = 0.0;
    row_q[p] = 0.0;

    for (std::size_t k = 0; k < n; ++k) {
        if (k == p || k == q) {
            continue;
        }
        const double a_pk = row_p[k];
        const double a_qk = row_q[k];
        const double new_pk = s * a_qk + c * a_pk;
        const double new_qk = c * a_qk - s * a_pk;
        row_p[k] = new_pk;
        a[k * n + p] = new_pk;
        row_q[k] = new_qk;
        a[k * n + q] = new_qk;
    }

    for (std::size_t k = 0; k < n; ++k) {
        const double v_kp = eigvecs[k * n + p];
        const double v_kq = eigvecs[k * n + q];
        eigvecs[k * n + p] = s * v_kq + c * v_kp;
        eigvecs[k * n + q] = c * v_kq - s * v_kp;
    }
}

} // namespace detail

// Exact cyclic Jacobi algorithm matching `eImplement_Matrix.obj::CyclicJacobi`.
// Operates in-place on symmetric matrix `a`, writes orthogonal eigenvectors to
// `eigvecs` (columns = eigenvectors), updates `iter_count` & `converged`, and
// writes eigenvalues to `eigvals` on convergence.
inline void cyclic_jacobi(
    double* a, std::int32_t n,
    double* eigvals, double* eigvecs,
    std::int32_t& iter_count, bool& converged) noexcept {
    if (!a || !eigvals || !eigvecs || n < 1) {
        converged = false;
        return;
    }
    const auto dim = static_cast<std::size_t>(n);
    const std::int64_t max_iter = static_cast<std::int64_t>(iter_count);
    constexpr std::int64_t kMaxIterCap = (std::numeric_limits<std::int32_t>::max)();
    std::int64_t iters = 0;

    for (std::size_t i = 0; i < dim; ++i) {
        for (std::size_t j = 0; j < dim; ++j) {
            eigvecs[i * dim + j] = (i == j) ? 1.0 : 0.0;
        }
    }

    bool done = false;
    do {
        if (iters >= kMaxIterCap) {
            done = false;
            break;
        }
        ++iters;
        double diag_sq_sum = 0.0;
        for (std::size_t i = 0; i < dim; ++i) {
            const double d = a[i * dim + i];
            diag_sq_sum += d * d;
        }
        if (!std::isfinite(diag_sq_sum)) {
            done = false;
            break;
        }

        done = true;
        bool non_finite = false;
        for (std::size_t i = 0; i + 1 < dim; ++i) {
            for (std::size_t j = i + 1; j < dim; ++j) {
                const double off = a[i * dim + j];
                if (!std::isfinite(off)) {
                    done = false;
                    non_finite = true;
                    break;
                }
                if (std::fabs(off / diag_sq_sum) > kJacobiTol) {
                    done = false;
                    detail::jacobi_rotation(a, i, j, eigvecs, dim);
                }
            }
            if (non_finite) {
                break;
            }
        }
        if (non_finite) {
            break;
        }
    } while (!done && iters <= max_iter);

    iter_count = static_cast<std::int32_t>(iters);
    converged = done;
    if (done) {
        for (std::size_t i = 0; i < dim; ++i) {
            eigvals[i] = a[i * dim + i];
        }
    }
}

// ============================================================================
// 2. Full-Pivoting Gauss-Jordan Solver & Inverse (cmds 18, 33, 34)
//    Fixes the 3 OCR `1->l` typos in original `eImplement_GaussJordan.obj`
//    and the `__ftol` pivot truncation bug in `eImplement_Matrix.obj::MatInvert`.
// ============================================================================

// Solves `A * x = y` and simultaneously computes `A^-1` and `det(A)`.
// If `y` and `x_out` are both nullptr, performs pure inversion + determinant.
// Input `a` and `y` are NOT mutated; outputs are written only on success
// (on singular matrix, `det_out` is set to `0.0` and `false` is returned).
[[nodiscard]] inline bool gauss_jordan_real(
    const double* a, const double* y, std::int32_t n,
    double* x_out, double* ainv_out, double& det_out) {
    det_out = 0.0;
    if (!a || !ainv_out || n < 1) {
        return false;
    }
    const auto dim = static_cast<std::size_t>(n);
    if (dim > ((std::numeric_limits<std::size_t>::max)() / sizeof(double)) / dim) {
        return false;
    }
    const std::size_t total = dim * dim;

    std::vector<double> inv(a, a + total);
    double mat_max = 0.0;
    for (std::size_t i = 0; i < total; ++i) {
        if (!std::isfinite(inv[i])) {
            return false;
        }
        const double av = std::fabs(inv[i]);
        if (av > mat_max) {
            mat_max = av;
        }
    }
    if (mat_max == 0.0) {
        return false;
    }
    const double sing_tol = mat_max * 1.0e-14;

    std::vector<double> rhs;
    const bool solve_rhs = (y != nullptr && x_out != nullptr);
    if (solve_rhs) {
        rhs.assign(y, y + dim);
    }

    std::vector<std::uint8_t> used(dim, 0u);
    std::vector<std::size_t> piv_row(dim, 0u);
    std::vector<std::size_t> piv_col(dim, 0u);

    double det = 1.0;

    for (std::size_t step = 0; step < dim; ++step) {
        double max_val = 0.0;
        std::size_t irow = 0;
        std::size_t icol = 0;

        for (std::size_t i = 0; i < dim; ++i) {
            if (used[i]) {
                continue;
            }
            for (std::size_t j = 0; j < dim; ++j) {
                if (used[j]) {
                    continue;
                }
                const double abs_v = std::fabs(inv[i * dim + j]);
                if (abs_v > max_val) {
                    max_val = abs_v;
                    irow = i;
                    icol = j;
                }
            }
        }

        if (!std::isfinite(max_val) || max_val <= sing_tol) {
            det_out = 0.0;
            return false;
        }

        used[icol] = 1u;
        piv_row[step] = irow;
        piv_col[step] = icol;

        if (irow != icol) {
            det = -det;
            for (std::size_t l = 0; l < dim; ++l) {
                std::swap(inv[irow * dim + l], inv[icol * dim + l]);
            }
            if (solve_rhs) {
                std::swap(rhs[irow], rhs[icol]);
            }
        }

        const double pivot = inv[icol * dim + icol];
        det *= pivot;
        inv[icol * dim + icol] = 1.0;

        for (std::size_t l = 0; l < dim; ++l) {
            inv[icol * dim + l] /= pivot;
        }
        if (solve_rhs) {
            rhs[icol] /= pivot;
        }

        for (std::size_t row = 0; row < dim; ++row) {
            if (row == icol) {
                continue;
            }
            const double factor = inv[row * dim + icol];
            inv[row * dim + icol] = 0.0;
            for (std::size_t l = 0; l < dim; ++l) {
                inv[row * dim + l] -= factor * inv[icol * dim + l];
            }
            if (solve_rhs) {
                rhs[row] -= factor * rhs[icol];
            }
        }
    }

    for (std::size_t step = dim; step-- > 0;) {
        const std::size_t r = piv_row[step];
        const std::size_t c = piv_col[step];
        if (r != c) {
            for (std::size_t k = 0; k < dim; ++k) {
                std::swap(inv[k * dim + r], inv[k * dim + c]);
            }
        }
    }

    std::memcpy(ainv_out, inv.data(), total * sizeof(double));
    if (solve_rhs) {
        std::memcpy(x_out, rhs.data(), dim * sizeof(double));
    }
    det_out = det;
    return true;
}

// ============================================================================
// 3. Complex Matrix & Complex Gauss-Jordan Operations (cmds 14,16,18,20,23,34)
// ============================================================================

inline void cmat_mul(
    const Complex* a, const Complex* b,
    std::int32_t rows_a, std::int32_t cols_a, std::int32_t cols_b,
    Complex* out) noexcept {
    const auto ra = static_cast<std::size_t>(rows_a);
    const auto ca = static_cast<std::size_t>(cols_a);
    const auto cb = static_cast<std::size_t>(cols_b);
    for (std::size_t r = 0; r < ra; ++r) {
        for (std::size_t c = 0; c < cb; ++c) {
            Complex sum{};
            for (std::size_t k = 0; k < ca; ++k) {
                sum = sum + (a[r * ca + k] * b[k * cb + c]);
            }
            out[r * cb + c] = sum;
        }
    }
}

inline void cmat_add(
    const Complex* a, const Complex* b,
    std::int32_t rows, std::int32_t cols,
    Complex* out) noexcept {
    const std::size_t total = static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols);
    for (std::size_t i = 0; i < total; ++i) {
        out[i] = a[i] + b[i];
    }
}

inline void cmat_transpose(
    const Complex* a, std::int32_t rows, std::int32_t cols,
    Complex* out) noexcept {
    const auto nr = static_cast<std::size_t>(rows);
    const auto nc = static_cast<std::size_t>(cols);
    for (std::size_t r = 0; r < nr; ++r) {
        for (std::size_t c = 0; c < nc; ++c) {
            out[c * nr + r] = a[r * nc + c];
        }
    }
}

inline void cmat_scalar_mul(
    const Complex* a, const Complex& scalar,
    std::int32_t rows, std::int32_t cols,
    Complex* out) noexcept {
    const std::size_t total = static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols);
    for (std::size_t i = 0; i < total; ++i) {
        out[i] = scalar * a[i];
    }
}

// Converts an N x N complex system into a 2N x 2N real block system:
//   [ Re(A)  -Im(A) ]   (interleaved per 2x2 block at (2r, 2c), matching
//   [ Im(A)   Re(A) ]    original `CMatInvert` / `ComplexGaussJordan` layout)
// Returns the determinant of the 2N x 2N real matrix (`|det_C(A)|^2`).
[[nodiscard]] inline bool cmat_invert(
    const Complex* a, std::int32_t n,
    double& det_out, Complex* out_inv) {
    det_out = 0.0;
    if (!a || !out_inv || n < 1 || n > (std::numeric_limits<std::int32_t>::max)() / 2) {
        return false;
    }
    const auto dim = static_cast<std::size_t>(n);
    const std::size_t rdim = dim * 2u;
    if (rdim > ((std::numeric_limits<std::size_t>::max)() / sizeof(double)) / rdim) {
        return false;
    }
    std::vector<double> m_real(rdim * rdim, 0.0);
    std::vector<double> m_inv(rdim * rdim, 0.0);

    for (std::size_t r = 0; r < dim; ++r) {
        for (std::size_t c = 0; c < dim; ++c) {
            const Complex& z = a[r * dim + c];
            m_real[(2u * r) * rdim + (2u * c)]          = z.real;
            m_real[(2u * r) * rdim + (2u * c + 1u)]     = -z.imag;
            m_real[(2u * r + 1u) * rdim + (2u * c)]     = z.imag;
            m_real[(2u * r + 1u) * rdim + (2u * c + 1u)] = z.real;
        }
    }

    if (!gauss_jordan_real(
            m_real.data(), nullptr, static_cast<std::int32_t>(rdim),
            nullptr, m_inv.data(), det_out)) {
        return false;
    }

    for (std::size_t r = 0; r < dim; ++r) {
        for (std::size_t c = 0; c < dim; ++c) {
            out_inv[r * dim + c] = {
                m_inv[(2u * r) * rdim + (2u * c)],
                m_inv[(2u * r + 1u) * rdim + (2u * c)]
            };
        }
    }
    return true;
}

[[nodiscard]] inline bool gauss_jordan_complex(
    const Complex* a, const Complex* y, std::int32_t n,
    Complex* x_out, Complex* ainv_out, double& det_out) {
    det_out = 0.0;
    if (!a || !y || !x_out || !ainv_out || n < 1 ||
        n > (std::numeric_limits<std::int32_t>::max)() / 2) {
        return false;
    }
    const auto dim = static_cast<std::size_t>(n);
    const std::size_t rdim = dim * 2u;
    if (rdim > ((std::numeric_limits<std::size_t>::max)() / sizeof(double)) / rdim) {
        return false;
    }

    std::vector<double> m_real(rdim * rdim, 0.0);
    std::vector<double> m_inv(rdim * rdim, 0.0);
    std::vector<double> rhs(rdim, 0.0);
    std::vector<double> sol(rdim, 0.0);

    for (std::size_t r = 0; r < dim; ++r) {
        rhs[2u * r]      = y[r].real;
        rhs[2u * r + 1u] = y[r].imag;
        for (std::size_t c = 0; c < dim; ++c) {
            const Complex& z = a[r * dim + c];
            m_real[(2u * r) * rdim + (2u * c)]           = z.real;
            m_real[(2u * r) * rdim + (2u * c + 1u)]      = -z.imag;
            m_real[(2u * r + 1u) * rdim + (2u * c)]      = z.imag;
            m_real[(2u * r + 1u) * rdim + (2u * c + 1u)] = z.real;
        }
    }

    if (!gauss_jordan_real(
            m_real.data(), rhs.data(), static_cast<std::int32_t>(rdim),
            sol.data(), m_inv.data(), det_out)) {
        return false;
    }

    for (std::size_t r = 0; r < dim; ++r) {
        x_out[r] = { sol[2u * r], sol[2u * r + 1u] };
        for (std::size_t c = 0; c < dim; ++c) {
            ainv_out[r * dim + c] = {
                m_inv[(2u * r) * rdim + (2u * c)],
                m_inv[(2u * r + 1u) * rdim + (2u * c)]
            };
        }
    }
    return true;
}

// ============================================================================
// 4. Fourier Transform Engine (FourierTransform cmds 24..28)
//    Forward: X[k] = sum_{m=0}^{N-1} x[m] * exp(-i * 2*pi * k * m / N)
//    Inverse: x[m] = (1/N) * sum_{k=0}^{N-1} X[k] * exp(+i * 2*pi * k * m / N)
//    Uses full IEEE-754 double `kTwoPi` (improving on legacy `6.2831852`).
// ============================================================================

[[nodiscard]] constexpr bool is_pow2(std::int32_t n) noexcept {
    return n > 0 && (n & (n - 1)) == 0;
}

inline void fft_1d(double* xr, double* yi, std::int32_t n, bool inverse) {
    if (!xr || !yi || !is_pow2(n)) {
        return;
    }
    const auto dim = static_cast<std::size_t>(n);

    if (inverse) {
        const double inv_n = 1.0 / static_cast<double>(dim);
        for (std::size_t i = 0; i < dim; ++i) {
            xr[i] *= inv_n;
            yi[i] *= inv_n;
        }
    }

    if (dim <= 1u) {
        return;
    }

    // Bit-reversal permutation
    std::size_t j = 0u;
    const std::size_t half_dim = dim >> 1u;
    for (std::size_t i = 0u; i + 1u < dim; ++i) {
        if (i < j) {
            std::swap(xr[i], xr[j]);
            std::swap(yi[i], yi[j]);
        }
        std::size_t k = half_dim;
        while (k <= j) {
            j -= k;
            k >>= 1u;
        }
        j += k;
    }

    std::size_t stages = 0u;
    for (std::size_t t = dim; t > 1u; t >>= 1u) {
        ++stages;
    }

    // Precompute twiddle factors with full double-precision `kTwoPi`
    std::vector<double> cos_tab(dim);
    std::vector<double> sin_tab(dim);
    const double angle_step = kTwoPi / static_cast<double>(dim);
    const double sign = inverse ? 1.0 : -1.0;
    for (std::size_t k = 0u; k < dim; ++k) {
        const double angle = static_cast<double>(k) * angle_step;
        cos_tab[k] = std::cos(angle);
        sin_tab[k] = std::sin(angle) * sign;
    }

    // Radix-2 Cooley-Tukey butterflies
    std::size_t half_len = 1u;
    std::size_t step = 2u;
    for (std::size_t s = 0u; s < stages; ++s) {
        const std::size_t tw_stride = dim / step;
        for (std::size_t k = 0u; k < half_len; ++k) {
            const std::size_t tw = k * tw_stride;
            const double wr = cos_tab[tw];
            const double wi = sin_tab[tw];
            for (std::size_t i = k; i < dim; i += step) {
                const std::size_t ip = i + half_len;
                double tr = 0.0;
                double ti = 0.0;
                if (k == 0u) {
                    tr = xr[ip];
                    ti = yi[ip];
                } else {
                    tr = wr * xr[ip] - wi * yi[ip];
                    ti = wi * xr[ip] + wr * yi[ip];
                }
                xr[ip] = xr[i] - tr;
                yi[ip] = yi[i] - ti;
                xr[i] += tr;
                yi[i] += ti;
            }
        }
        half_len <<= 1u;
        step <<= 1u;
    }
}

// Exact window formulas from `eImplement_FFT.obj`:
//   0: Rectangular (`1.0`)
//   1: Parzen (`1 - |(i - 0.5*(N-1)) / (0.5*N - 1)|`, guarded for N <= 2)
//   2: Hanning (`0.5 * (1 - cos(2*pi*i / (N-1)))`)
//   3: Welch (`1 - ((i - 0.5*(N-1)) / (0.5*(N+1)))^2`)
//   4: Hamming (`0.54 - 0.46 * cos(2*pi*i / (N-1))`)
//   5: Exact Blackman (`0.42 - 0.5*cos(2*pi*i/(N-1)) + 0.08*cos(4*pi*i/(N-1))`)
[[nodiscard]] inline double fft_window_weight(
    std::int32_t n, std::int32_t idx, std::int32_t wtype) noexcept {
    if (n <= 1 || wtype == 0) {
        return 1.0;
    }
    const double nd = static_cast<double>(n);
    const double i = static_cast<double>(idx);
    const double nm1 = nd - 1.0;

    switch (wtype) {
    case 1: { // Parzen
        if (n <= 2) {
            return 1.0;
        }
        return 1.0 - std::fabs((i - 0.5 * nm1) / (0.5 * nd - 1.0));
    }
    case 2: // Hanning
        return 0.5 * (1.0 - std::cos((kTwoPi * i) / nm1));
    case 3: { // Welch
        const double t = (i - 0.5 * nm1) / (0.5 * (nd + 1.0));
        return 1.0 - t * t;
    }
    case 4: // Hamming
        return 0.54 - 0.46 * std::cos((kTwoPi * i) / nm1);
    case 5: // Exact Blackman
        return 0.42
             - 0.5 * std::cos((kTwoPi * i) / nm1)
             + 0.08 * std::cos((2.0 * kTwoPi * i) / nm1);
    default:
        return 1.0;
    }
}

inline void window_fft_data(
    double* xr, double* yi, std::int32_t n, std::int32_t wtype) noexcept {
    if (!xr || !yi || n < 1 || wtype == 0) {
        return;
    }
    for (std::int32_t i = 0; i < n; ++i) {
        const double w = fft_window_weight(n, i, wtype);
        xr[i] *= w;
        yi[i] *= w;
    }
}

// Separable 2D FFT (rows then columns), safe for arbitrary power-of-2
// rectangular matrices (rows != cols).
inline void fft_2d(
    double* xr, double* yi,
    std::int32_t rows, std::int32_t cols, bool inverse) {
    if (!xr || !yi || !is_pow2(rows) || !is_pow2(cols)) {
        return;
    }
    const auto nr = static_cast<std::size_t>(rows);
    const auto nc = static_cast<std::size_t>(cols);
    const std::size_t buf_len = (std::max)(nr, nc);
    std::vector<double> tmp_r(buf_len);
    std::vector<double> tmp_i(buf_len);

    // 1. Transform each row (length `cols`)
    for (std::size_t r = 0u; r < nr; ++r) {
        const std::size_t row_off = r * nc;
        std::memcpy(tmp_r.data(), xr + row_off, nc * sizeof(double));
        std::memcpy(tmp_i.data(), yi + row_off, nc * sizeof(double));
        fft_1d(tmp_r.data(), tmp_i.data(), cols, inverse);
        std::memcpy(xr + row_off, tmp_r.data(), nc * sizeof(double));
        std::memcpy(yi + row_off, tmp_i.data(), nc * sizeof(double));
    }

    // 2. Transform each column (length `rows`)
    for (std::size_t c = 0u; c < nc; ++c) {
        for (std::size_t r = 0u; r < nr; ++r) {
            tmp_r[r] = xr[r * nc + c];
            tmp_i[r] = yi[r * nc + c];
        }
        fft_1d(tmp_r.data(), tmp_i.data(), rows, inverse);
        for (std::size_t r = 0u; r < nr; ++r) {
            xr[r * nc + c] = tmp_r[r];
            yi[r * nc + c] = tmp_i[r];
        }
    }
}

// Exact periodogram normalization matching `eImplement_FFT.obj::PowerSpectrumCalc`:
//   xr[0]     = |X[0]|^2 / N^2
//   xr[k]     = (|X[k]|^2 + |X[N - k]|^2) / N^2   for 1 <= k < N/2
//   xr[N / 2] = |X[N / 2]|^2 / N^2
//   yi[k]     = k / (N * dt)                       for 0 <= k <= N/2
inline void power_spectrum_calc(
    double* xr, double* yi, std::int32_t n, double dt) {
    if (!xr || !yi || !is_pow2(n)) {
        return;
    }
    const double nd = static_cast<double>(n);
    const double scale = 1.0 / (nd * nd);

    fft_1d(xr, yi, n, false);

    const auto sq_sum = [](double re, double im) noexcept {
        return re * re + im * im;
    };

    const std::int32_t half = n / 2;
    const double p0 = sq_sum(xr[0], yi[0]) * scale;
    xr[0] = p0;

    if (half >= 1) {
        for (std::int32_t k = 1; k < half; ++k) {
            const std::int32_t nk = n - k;
            xr[k] = (sq_sum(xr[k], yi[k]) + sq_sum(xr[nk], yi[nk])) * scale;
        }
        xr[half] = sq_sum(xr[half], yi[half]) * scale;
    }

    const double span_t = nd * dt;
    for (std::int32_t k = 0; k <= half; ++k) {
        yi[k] = static_cast<double>(k) / span_t;
    }
}

} // namespace edk_lib::ecalc
