#pragma once

#include "ecalc_core.hpp"

#include <cstdint>

namespace edk_lib::ecalc {

// 必填标量参数直接读取（兼容未填充 m_dtDataType 但已写入联合体字段的调用方）。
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

inline constexpr double kFpMin        = 1.0e-300;
inline constexpr double kEps          = 1.0e-15;
inline constexpr double kLogScaleStep = 230.25850929940456840; // 100 * ln(10)
inline constexpr double kMaxLogExp    = 709.782712893384;
inline constexpr double kMinLogExp    = -745.0;

[[nodiscard]] double bessel_j_pos(double v, double x) noexcept;

} // namespace special_detail

// 「其他计算」特殊函数与正交多项式（命令 39..61）
// 错误码约定：
//   0 = 无错误
//   1 = 参数必须是不为 0 的数字
//   2 = 参数不能为负数
//   3 = 阶数或多项式序号必须非负
//   4 = 参数必须大于 -1

[[nodiscard]] double calc_tanh(double x) noexcept;
[[nodiscard]] double calc_cosh(double x) noexcept;
[[nodiscard]] double calc_sinh(double x) noexcept;
[[nodiscard]] double calc_sech(double x) noexcept;
[[nodiscard]] double calc_arctanh(double x) noexcept;

[[nodiscard]] double calc_gamma(double x, std::int32_t& err) noexcept;
[[nodiscard]] double calc_log_gamma(double x) noexcept;
[[nodiscard]] double calc_inc_gamma(double a, double x) noexcept;
[[nodiscard]] double calc_inc_gamma_comp(double a, double x) noexcept;
[[nodiscard]] double calc_beta(double x, double y, std::int32_t& err) noexcept;
[[nodiscard]] double calc_inc_beta(double a, double b, double x) noexcept;

[[nodiscard]] double calc_bessel(double v, double x, std::int32_t& err) noexcept;
[[nodiscard]] double calc_mod_bessel(double n, double y, std::int32_t& err) noexcept;
[[nodiscard]] double calc_mod_bessel_k(double n, double y, std::int32_t& err) noexcept;

[[nodiscard]] double calc_err_func(double x, std::int32_t& err) noexcept;
[[nodiscard]] double calc_err_func_comp(double x, std::int32_t& err) noexcept;
[[nodiscard]] double calc_err_func_r(double x, double y, std::int32_t& err) noexcept;
[[nodiscard]] double calc_err_func_i(double x, double y) noexcept;

[[nodiscard]] double calc_hermite(std::int32_t n, double x, std::int32_t& err) noexcept;
[[nodiscard]] double calc_legend(std::int32_t n, double x, std::int32_t& err) noexcept;
[[nodiscard]] double calc_laguerre(std::int32_t n, double a, double x, std::int32_t& err) noexcept;
[[nodiscard]] double calc_jacobi(std::int32_t n, double a, double b, double x, std::int32_t& err) noexcept;
[[nodiscard]] double calc_tcheb(std::int32_t n, double x, std::int32_t& err) noexcept;

} // namespace edk_lib::ecalc
