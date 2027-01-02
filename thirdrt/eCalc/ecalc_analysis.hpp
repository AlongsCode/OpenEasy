#pragma once

#include "ecalc_core.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace edk_lib::ecalc {

// 必填参数直接读取（兼容未填充 m_dtDataType 但已写入联合体字段的调用方）。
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

// 1. 数值积分与常微分方程求解（命令 29..31）
bool integrate_vector(
    std::span<const double> v,
    double h,
    std::int32_t low,
    std::int32_t high,
    double& out) noexcept;

bool integrate_function(
    std::int32_t n,
    double low,
    double high,
    double& out) noexcept;

bool runge_kutta_solve(
    double x0,
    double y0,
    double xtarget,
    double et,
    double h0,
    double hmin,
    double& yest,
    bool& status) noexcept;

// 2. 描述性统计（命令 32）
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
    double* out_mode);

// 3. 多元线性回归与最小二乘多项式曲线拟合（命令 35..36）
bool gauss_jordan_full_pivot(
    const double* a_in,
    const double* b_in,
    std::size_t n,
    double* x_out,
    double* inv_out,
    double& det_out);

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
    std::int32_t& singular_out);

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
    std::int32_t& singular_out);

// 4. 自然三次样条插值与求值（命令 37..38）
bool cubic_splines_compute(
    const double* x,
    const double* y,
    std::int32_t n,
    double* coeff_out);

bool calc_spline_eval(
    const double* x,
    const double* coeff,
    std::int32_t n,
    double xq,
    double& y_out) noexcept;

// 5. 表达式解析与 Romberg 数值积分（命令 109）
bool integrate_expression(
    std::string_view expr,
    double upper,
    double lower,
    double eps,
    double& out);

} // namespace edk_lib::ecalc
