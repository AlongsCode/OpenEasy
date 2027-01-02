#pragma once

#include "ecalc_core.hpp"

#include <cstdint>

namespace edk_lib::ecalc {

inline constexpr double kQuarterPi      = 0.78539816339744830962;
inline constexpr double kJacobiTol      = 1.0e-8;
inline constexpr std::int32_t kFftMax1D = 8192;

// 必填标量参数直接读取（兼容未填充 m_dtDataType 但已写入联合体字段的调用方）。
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

// 实数矩阵运算（行主序：元素 (r, c) 位于 data[r * cols + c]）。
void mat_mul(
    const double* a, const double* b,
    std::int32_t rows_a, std::int32_t cols_a, std::int32_t cols_b,
    double* out) noexcept;

void mat_add(
    const double* a, const double* b,
    std::int32_t rows, std::int32_t cols,
    double* out) noexcept;

void mat_transpose(
    const double* a, std::int32_t rows, std::int32_t cols,
    double* out) noexcept;

void mat_scalar_mul(
    const double* a, double scalar,
    std::int32_t rows, std::int32_t cols,
    double* out) noexcept;

[[nodiscard]] bool mat_invert_inplace(double* a, std::int32_t n);

void cyclic_jacobi(
    double* a, std::int32_t n,
    double* eigvals, double* eigvecs,
    std::int32_t& iter_count, bool& converged) noexcept;

// 全主元 Gauss-Jordan 线性方程组求解与矩阵求逆。
[[nodiscard]] bool gauss_jordan_real(
    const double* a, const double* y, std::int32_t n,
    double* x_out, double* ainv_out, double& det_out);

// 复数矩阵运算与复数 Gauss-Jordan 求解。
void cmat_mul(
    const Complex* a, const Complex* b,
    std::int32_t rows_a, std::int32_t cols_a, std::int32_t cols_b,
    Complex* out) noexcept;

void cmat_add(
    const Complex* a, const Complex* b,
    std::int32_t rows, std::int32_t cols,
    Complex* out) noexcept;

void cmat_transpose(
    const Complex* a, std::int32_t rows, std::int32_t cols,
    Complex* out) noexcept;

void cmat_scalar_mul(
    const Complex* a, const Complex& scalar,
    std::int32_t rows, std::int32_t cols,
    Complex* out) noexcept;

[[nodiscard]] bool cmat_invert(
    const Complex* a, std::int32_t n,
    double& det_out, Complex* out_inv);

[[nodiscard]] bool gauss_jordan_complex(
    const Complex* a, const Complex* y, std::int32_t n,
    Complex* x_out, Complex* ainv_out, double& det_out);

// 快速傅立叶变换（FFT）、窗函数与功率谱计算。
[[nodiscard]] constexpr bool is_pow2(std::int32_t n) noexcept {
    return n > 0 && (n & (n - 1)) == 0;
}

void fft_1d(double* xr, double* yi, std::int32_t n, bool inverse);

[[nodiscard]] double fft_window_weight(
    std::int32_t n, std::int32_t idx, std::int32_t wtype) noexcept;

void window_fft_data(
    double* xr, double* yi, std::int32_t n, std::int32_t wtype) noexcept;

void fft_2d(
    double* xr, double* yi,
    std::int32_t rows, std::int32_t cols, bool inverse);

void power_spectrum_calc(
    double* xr, double* yi, std::int32_t n, double dt);

} // namespace edk_lib::ecalc
