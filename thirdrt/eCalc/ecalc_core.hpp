#pragma once

#include <edk.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

namespace abi = edk::abi;

// x86 沿用 sdt_int 兼容 32 位 ABI，x64 扩展为 sdt_ptr。
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

inline constexpr double kPi      = 3.14159265358979323846;
inline constexpr double kTwoPi   = 6.28318530717958647692;
inline constexpr double kHalfPi  = 1.57079632679489661923;
inline constexpr double kZeroEps = 1.0e-20;

// 解析已预扫描的无终止符十进制数字片段。
bool parse_decimal(const char* first, const char* last, double& value) noexcept;

// 类型 9「大数」前置声明（完整定义见 ecalc_unlnum.hpp）。
class UnlNum;

// 标量参数读取与返回值写入辅助函数。
inline void set_bool_result(abi::mdata_inf* result, bool value) noexcept {
    if (result) {
        *result = {};
        result->m_bool = value ? 1 : 0;
    }
}

inline void set_int_result(abi::mdata_inf* result, std::int32_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int = value;
    }
}

inline void set_int64_result(abi::mdata_inf* result, std::int64_t value) noexcept {
    if (result) {
        *result = {};
        result->m_int64 = value;
    }
}

inline void set_double_result(abi::mdata_inf* result, double value) noexcept {
    if (result) {
        *result = {};
        result->m_double = value;
    }
}

inline void set_text_result(abi::mdata_inf* result, std::string_view sv) noexcept {
    if (result) {
        *result = {};
        result->m_pText = edk::host::clone_text(sv);
    }
}

[[nodiscard]] inline double get_double_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, double default_val = 0.0) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_double;
}

[[nodiscard]] inline std::int32_t get_int_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t default_val = 0) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_int;
}

[[nodiscard]] inline bool get_bool_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool default_val = false) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return default_val;
    }
    return args[idx].m_bool != 0;
}

[[nodiscard]] inline std::string_view get_text_arg(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null || !args[idx].m_pText) {
        return {};
    }
    return std::string_view(args[idx].m_pText);
}

[[nodiscard]] inline std::optional<std::int32_t> get_opt_int(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return std::nullopt;
    }
    return args[idx].m_int;
}

[[nodiscard]] inline std::optional<bool> get_opt_bool(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc || args[idx].m_dtDataType == abi::sdt_null) {
        return std::nullopt;
    }
    return args[idx].m_bool != 0;
}

inline bool write_out_int(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, std::int32_t value) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_pInt) {
        return false;
    }
    *args[idx].m_pInt = value;
    return true;
}

inline bool write_out_double(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, double value) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_pDouble) {
        return false;
    }
    *args[idx].m_pDouble = value;
    return true;
}

inline bool write_out_bool(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, bool value) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_pBool) {
        return false;
    }
    *args[idx].m_pBool = value ? 1 : 0;
    return true;
}

// 复合对象句柄槽位模板（ComplexCalc 与 UnlNum 均在偏移 0 存放 edk::object_box<T>）。
// 同时处理传值与传址（dt_is_var），并兼容未填充 m_dtDataType 但已设置 m_pCompoundData 的调用方。
namespace detail {

template <typename T>
[[nodiscard]] inline edk::object_box<T>* get_compound_box(abi::mdata_inf& arg) noexcept {
    if ((arg.m_dtDataType & abi::dt_is_var) != 0u) {
        return (arg.m_ppCompoundData && *arg.m_ppCompoundData)
            ? static_cast<edk::object_box<T>*>(*arg.m_ppCompoundData)
            : nullptr;
    }
    return static_cast<edk::object_box<T>*>(arg.m_pCompoundData);
}

template <typename T>
[[nodiscard]] inline const edk::object_box<T>* get_compound_box(const abi::mdata_inf& arg) noexcept {
    if ((arg.m_dtDataType & abi::dt_is_var) != 0u) {
        return (arg.m_ppCompoundData && *arg.m_ppCompoundData)
            ? static_cast<const edk::object_box<T>*>(*arg.m_ppCompoundData)
            : nullptr;
    }
    return static_cast<const edk::object_box<T>*>(arg.m_pCompoundData);
}

} // namespace detail

template <typename T>
[[nodiscard]] inline T* self_get(edk::self<T> s) noexcept {
    return s.get();
}

template <typename T>
[[nodiscard]] inline T* self_ensure(edk::self<T> s) {
    auto* box = s.box();
    if (!box) {
        return nullptr;
    }
    if (!box->ptr) {
        box->ptr = new T();
    }
    return box->ptr;
}

template <typename T>
inline void box_construct(abi::mdata_inf& self_arg) noexcept {
    auto* box = detail::get_compound_box<T>(self_arg);
    if (!box) {
        return;
    }
    box->ptr = nullptr;
    try {
        box->ptr = new T();
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in eCalc constructor");
    }
}

template <typename T>
inline void box_construct(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args && argc >= 1) {
        box_construct<T>(args[0]);
    }
}

template <typename T>
inline void box_destroy(abi::mdata_inf& self_arg) noexcept {
    auto* box = detail::get_compound_box<T>(self_arg);
    if (!box) {
        return;
    }
    delete box->ptr;
    box->ptr = nullptr;
}

template <typename T>
inline void box_destroy(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args && argc >= 1) {
        box_destroy<T>(args[0]);
    }
}

template <typename T>
inline void box_copy(abi::mdata_inf& dst_arg, const abi::mdata_inf& src_arg) noexcept {
    auto* dst = detail::get_compound_box<T>(dst_arg);
    if (!dst) {
        return;
    }
    const auto* src = detail::get_compound_box<T>(src_arg);
    if (dst == src) {
        return;
    }
    dst->ptr = nullptr;
    try {
        dst->ptr = (src && src->ptr) ? new T(*src->ptr) : new T();
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in eCalc copy constructor");
    }
}

template <typename T>
inline void box_copy(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args && argc >= 2) {
        box_copy<T>(args[0], args[1]);
    }
}

template <typename T>
[[nodiscard]] inline edk::object_box<T>* box_ptr(abi::mdata_inf& arg) noexcept {
    return detail::get_compound_box<T>(arg);
}

template <typename T>
[[nodiscard]] inline const edk::object_box<T>* box_ptr(const abi::mdata_inf& arg) noexcept {
    return detail::get_compound_box<T>(arg);
}

template <typename T>
[[nodiscard]] inline edk::object_box<T>* box_ptr(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    return detail::get_compound_box<T>(args[idx]);
}

template <typename T>
[[nodiscard]] inline const edk::object_box<T>* box_ptr(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    return detail::get_compound_box<T>(args[idx]);
}

template <typename T>
[[nodiscard]] inline edk::object_box<T>* box_out_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    if (!args[idx].m_ppCompoundData || !*args[idx].m_ppCompoundData) {
        return nullptr;
    }
    return static_cast<edk::object_box<T>*>(*args[idx].m_ppCompoundData);
}

template <typename T>
[[nodiscard]] inline T* box_get(const abi::mdata_inf& arg) noexcept {
    const auto* box = detail::get_compound_box<T>(arg);
    return box ? box->ptr : nullptr;
}

template <typename T>
[[nodiscard]] inline T* box_get(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    return box_get<T>(args[idx]);
}

template <typename T>
[[nodiscard]] inline T* box_ensure(abi::mdata_inf& arg) {
    auto* box = detail::get_compound_box<T>(arg);
    if (!box) {
        return nullptr;
    }
    if (!box->ptr) {
        box->ptr = new T();
    }
    return box->ptr;
}

template <typename T>
[[nodiscard]] inline T* box_ensure(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx = 0) {
    if (!args || idx < 0 || idx >= argc) {
        return nullptr;
    }
    return box_ensure<T>(args[idx]);
}

template <typename T, typename... Args>
inline bool return_boxed_object(abi::mdata_inf* result, Args&&... ctor_args) noexcept {
    if (!result) {
        return false;
    }
    *result = {};
    try {
        auto obj = std::make_unique<T>(std::forward<Args>(ctor_args)...);
        auto* box = static_cast<edk::object_box<T>*>(
            edk::host::alloc(sizeof(edk::object_box<T>)));
        if (!box) {
            return false;
        }
        box->ptr = obj.release();
        result->m_pCompoundData = box;
        return true;
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        return false;
    } catch (...) {
        edk::host::report_error("unhandled C++ exception allocating compound return value");
        return false;
    }
}

// 类型 0「复数运算」（ComplexCalc）
struct Complex {
    double real = 0.0;
    double imag = 0.0;

    [[nodiscard]] constexpr Complex operator+(const Complex& rhs) const noexcept {
        return { real + rhs.real, imag + rhs.imag };
    }

    [[nodiscard]] constexpr Complex operator-(const Complex& rhs) const noexcept {
        return { real - rhs.real, imag - rhs.imag };
    }

    [[nodiscard]] constexpr Complex operator*(const Complex& rhs) const noexcept {
        return {
            real * rhs.real - imag * rhs.imag,
            real * rhs.imag + imag * rhs.real
        };
    }

    [[nodiscard]] constexpr Complex operator/(const Complex& rhs) const noexcept {
        const double denom = rhs.real * rhs.real + rhs.imag * rhs.imag;
        return {
            (real * rhs.real + imag * rhs.imag) / denom,
            (imag * rhs.real - real * rhs.imag) / denom
        };
    }

    [[nodiscard]] Complex exp() const noexcept;
    [[nodiscard]] double magnitude() const noexcept;
    [[nodiscard]] double angle() const noexcept;
};

[[nodiscard]] inline Complex read_complex_param(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    const Complex* c = box_get<Complex>(args, argc, idx);
    return c ? *c : Complex{};
}

// 一维/二维数组内存视图与布局操作接口：
//   1D: [int32 dims=1][int32 count][elements[count]]
//   2D: [int32 dims=2][int32 rows][int32 cols][elements[rows * cols]]（行主序）
// 注意：ReceiveArrayData 传入一级指针 m_pAryData，ReceiveVarArray 传入二级指针 m_ppAryData。
struct Array1DView {
    std::int32_t count  = 0;
    void*        header = nullptr;
    double*      data   = nullptr;

    [[nodiscard]] bool valid() const noexcept {
        return count > 0 && data != nullptr;
    }

    [[nodiscard]] std::span<double> span() const noexcept {
        return valid() ? std::span<double>(data, static_cast<std::size_t>(count)) : std::span<double>{};
    }
};

struct Array2DView {
    std::int32_t rows   = 0;
    std::int32_t cols   = 0;
    void*        header = nullptr;
    double*      data   = nullptr;

    [[nodiscard]] bool valid() const noexcept {
        return rows > 0 && cols > 0 && data != nullptr;
    }

    [[nodiscard]] std::size_t total() const noexcept {
        return valid() ? static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols) : 0u;
    }

    [[nodiscard]] double& at(std::int32_t r, std::int32_t c) const noexcept {
        return data[static_cast<std::size_t>(r) * static_cast<std::size_t>(cols) + static_cast<std::size_t>(c)];
    }

    [[nodiscard]] std::span<double> span() const noexcept {
        return valid() ? std::span<double>(data, total()) : std::span<double>{};
    }
};

struct IntArray1DView {
    std::int32_t  count  = 0;
    void*         header = nullptr;
    std::int32_t* data   = nullptr;

    [[nodiscard]] bool valid() const noexcept {
        return count > 0 && data != nullptr;
    }

    [[nodiscard]] std::span<std::int32_t> span() const noexcept {
        return valid() ? std::span<std::int32_t>(data, static_cast<std::size_t>(count)) : std::span<std::int32_t>{};
    }
};

bool get_raw_ary_1d(
    const abi::mdata_inf& arg,
    std::int32_t& out_count,
    void*& out_data,
    void** out_header = nullptr,
    std::size_t elem_size = 1) noexcept;

bool get_raw_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t& out_count, void*& out_data, void** out_header = nullptr,
    std::size_t elem_size = 1) noexcept;

bool get_raw_ary_2d(
    const abi::mdata_inf& arg,
    std::int32_t& out_rows,
    std::int32_t& out_cols,
    void*& out_data,
    void** out_header = nullptr,
    std::size_t elem_size = 1) noexcept;

bool get_raw_ary_2d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t& out_rows, std::int32_t& out_cols, void*& out_data,
    void** out_header = nullptr,
    std::size_t elem_size = 1) noexcept;

bool get_double_ary_1d(const abi::mdata_inf& arg, Array1DView& out) noexcept;

bool get_double_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, Array1DView& out) noexcept;

bool get_double_ary_2d(const abi::mdata_inf& arg, Array2DView& out) noexcept;

bool get_double_ary_2d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, Array2DView& out) noexcept;

bool get_int_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, IntArray1DView& out) noexcept;

[[nodiscard]] void* alloc_raw_ary_1d(
    std::int32_t count, std::size_t elem_size, void** out_data = nullptr) noexcept;

[[nodiscard]] void* alloc_raw_ary_2d(
    std::int32_t rows, std::int32_t cols, std::size_t elem_size, void** out_data = nullptr) noexcept;

[[nodiscard]] void* alloc_double_ary_1d(
    std::int32_t count, double** out_data = nullptr) noexcept;

[[nodiscard]] void* alloc_double_ary_2d(
    std::int32_t rows, std::int32_t cols, double** out_data = nullptr) noexcept;

bool return_empty_1d_double_ary(abi::mdata_inf* result) noexcept;

void free_ary(abi::data_type_t elem_dt, void*& ary_ptr) noexcept;

bool replace_ary_var(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    abi::data_type_t elem_dt, void* new_ary) noexcept;

// 复数复合对象数组读写与分配接口（每个元素槽位存放 edk::object_box<Complex>*）。
bool read_complex_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::vector<Complex>& out);

bool read_complex_ary_2d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t& out_rows, std::int32_t& out_cols, std::vector<Complex>& out);

bool write_complex_ary_1d_inplace(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::span<const Complex> src) noexcept;

bool write_complex_ary_2d_inplace(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t rows, std::int32_t cols, std::span<const Complex> src) noexcept;

[[nodiscard]] void* alloc_complex_ary_1d(std::span<const Complex> items) noexcept;

[[nodiscard]] void* alloc_complex_ary_2d(
    std::int32_t rows, std::int32_t cols, std::span<const Complex> items) noexcept;

bool return_empty_1d_complex_ary(abi::mdata_inf* result) noexcept;

} // namespace edk_lib::ecalc

namespace ecalc = edk_lib::ecalc;
