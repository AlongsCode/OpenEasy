#pragma once

#include <edk.hpp>

#include <charconv>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace edk_lib::ecalc {

namespace abi = edk::abi;

// x86 沿用 sdt_int 兼容旧版 ABI，x64 扩展为 sdt_ptr。
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

inline constexpr double kPi      = 3.14159265358979323846;
inline constexpr double kTwoPi   = 6.28318530717958647692;
inline constexpr double kHalfPi  = 1.57079632679489661923;
inline constexpr double kZeroEps = 1.0e-20;

// Both callers supply an already scanned decimal token, without a terminator.
inline bool parse_decimal(const char* first, const char* last, double& value) noexcept {
#if defined(__ANDROID__)
    // NDK r27 libc++ lacks floating-point from_chars. Bionic uses a decimal dot.
    char local[64];
    const auto length = static_cast<std::size_t>(last - first);
    std::unique_ptr<char[]> buffer;
    if (length >= sizeof(local)) {
        buffer.reset(new (std::nothrow) char[length + 1]);
        if (!buffer) return false;
    }
    char* text = buffer ? buffer.get() : local;
    std::memcpy(text, first, length);
    text[length] = '\0';
    char* end = nullptr;
    const int previous = errno;
    errno = 0;
    value = std::strtod(text, &end);
    const bool underflow = errno == ERANGE && value == 0.0;
    errno = previous;
    return length && end == text + length && !underflow && std::isfinite(value);
#else
    const auto [end, ec] = std::from_chars(first, last, value);
    return ec == std::errc{} && end == last && std::isfinite(value);
#endif
}

// Forward declaration for Type 9 (defined in ecalc_unlnum.hpp).
class UnlNum;

// ============================================================================
// 2. Scalar ABI Parameter & Result Helpers
// ============================================================================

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

// ============================================================================
// 3. Typed Object-Box Helpers (ComplexCalc & UnlNum)
//    Both classes store `edk::object_box<T>` (`T* ptr`) at offset 0.
//    Supports single/double indirection (`dt_is_var`) and tolerates callers
//    that leave `m_dtDataType == 0` while populating `m_pCompoundData`.
// ============================================================================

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

// For compound parameters declared with `ArgState::ReceiveVar` (always passes `void**`).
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

// Allocate a host-owned `edk::object_box<T>` wrapping a newly constructed `T`
// and store it into `result->m_pCompoundData` (the Easy Language compound return ABI).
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

// ============================================================================
// 4. Complex Number Type (Type 0「复数运算」/ `ComplexCalc`)
// ============================================================================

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

    // Exact match to original `ComplexMath('/')`: division by 0+0i yields IEEE NaN/Inf.
    [[nodiscard]] constexpr Complex operator/(const Complex& rhs) const noexcept {
        const double denom = rhs.real * rhs.real + rhs.imag * rhs.imag;
        return {
            (real * rhs.real + imag * rhs.imag) / denom,
            (imag * rhs.real - real * rhs.imag) / denom
        };
    }

    // Exact match to original `CExp`: exp(a + bi) = exp(a) * (cos(b) + i*sin(b)).
    [[nodiscard]] Complex exp() const noexcept {
        const double ex = std::exp(real);
        return { ex * std::cos(imag), ex * std::sin(imag) };
    }

    // Exact match to original `CMag`: sqrt(real^2 + imag^2).
    [[nodiscard]] double magnitude() const noexcept {
        return std::sqrt(real * real + imag * imag);
    }

    // Matches original `CAngle_New`: polar angle in [0, 2*pi) with 1e-20 axis threshold.
    // (Also cleanly resolves the exact `|x| == 1e-20` boundary where original left a local unset.)
    [[nodiscard]] double angle() const noexcept {
        if (std::fabs(real) < kZeroEps) {
            if (std::fabs(imag) < kZeroEps) {
                return 0.0;
            }
            return (imag < 0.0) ? (1.5 * kPi) : kHalfPi;
        }
        if (std::fabs(imag) < kZeroEps) {
            return (real < 0.0) ? kPi : 0.0;
        }
        if (real > 0.0 && imag > 0.0) {
            return std::atan(imag / real);
        }
        if (real < 0.0 && imag > 0.0) {
            return kPi - std::atan(-imag / real);
        }
        if (real < 0.0 && imag < 0.0) {
            return kPi + std::atan(imag / real);
        }
        return kTwoPi - std::atan(-imag / real);
    }
};

[[nodiscard]] inline Complex read_complex_param(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) noexcept {
    const Complex* c = box_get<Complex>(args, argc, idx);
    return c ? *c : Complex{};
}

// ============================================================================
// 5. Easy Language 1D / 2D Array Helpers (double & ComplexCalc arrays)
//    Layout verified against original `eArray.obj` and `eImplement_Matrix.obj`:
//      1D array: [int32 dims=1][int32 count][elements[count]]
//      2D array: [int32 dims=2][int32 rows][int32 cols][elements[rows * cols]]
//                Row-major: element (r, c) is at `data[r * cols + c]`.
//    IMPORTANT: `abi::dt_is_ary` and `abi::dt_is_var` share bit `0x20000000u`!
//      - `ArgState::ReceiveArrayData` ALWAYS passes `m_pAryData` directly (1-level ptr).
//      - `ArgState::ReceiveVarArray` ALWAYS passes `m_ppAryData` (2-level ptr).
// ============================================================================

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
    std::int32_t rows   = 0; // header[1]
    std::int32_t cols   = 0; // header[2]
    void*        header = nullptr;
    double*      data   = nullptr; // row-major: data[r * cols + c]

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

inline bool get_raw_ary_1d(
    const abi::mdata_inf& arg,
    std::int32_t& out_count,
    void*& out_data,
    void** out_header = nullptr,
    std::size_t elem_size = 1) noexcept {
    out_count = 0;
    out_data = nullptr;
    if (out_header) {
        *out_header = nullptr;
    }
    void* raw = arg.m_pAryData;
    if (!raw) {
        return false;
    }
    const auto* hdr = static_cast<const std::int32_t*>(raw);
    if (hdr[0] != 1 || hdr[1] < 1) {
        return false;
    }
    constexpr std::size_t kHdrSize = 2 * sizeof(std::int32_t);
    const std::size_t stride = (elem_size > 0u) ? elem_size : 1u;
    const std::size_t max_elems = ((std::numeric_limits<std::size_t>::max)() - kHdrSize) / stride;
    if (static_cast<std::size_t>(hdr[1]) > max_elems) {
        return false;
    }
    out_count = hdr[1];
    out_data = static_cast<abi::byte_t*>(raw) + kHdrSize;
    if (out_header) {
        *out_header = raw;
    }
    return true;
}

inline bool get_raw_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t& out_count, void*& out_data, void** out_header = nullptr,
    std::size_t elem_size = 1) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        out_count = 0;
        out_data = nullptr;
        if (out_header) *out_header = nullptr;
        return false;
    }
    return get_raw_ary_1d(args[idx], out_count, out_data, out_header, elem_size);
}

inline bool get_raw_ary_2d(
    const abi::mdata_inf& arg,
    std::int32_t& out_rows,
    std::int32_t& out_cols,
    void*& out_data,
    void** out_header = nullptr,
    std::size_t elem_size = 1) noexcept {
    out_rows = 0;
    out_cols = 0;
    out_data = nullptr;
    if (out_header) {
        *out_header = nullptr;
    }
    void* raw = arg.m_pAryData;
    if (!raw) {
        return false;
    }
    const auto* hdr = static_cast<const std::int32_t*>(raw);
    if (hdr[0] != 2 || hdr[1] < 1 || hdr[2] < 1) {
        return false;
    }
    constexpr std::size_t kHdrSize = 3 * sizeof(std::int32_t);
    const std::size_t stride = (elem_size > 0u) ? elem_size : 1u;
    const std::size_t max_elems = ((std::numeric_limits<std::size_t>::max)() - kHdrSize) / stride;
    const auto rows = static_cast<std::size_t>(hdr[1]);
    const auto cols = static_cast<std::size_t>(hdr[2]);
    if (rows > max_elems / cols) {
        return false;
    }
    out_rows = hdr[1];
    out_cols = hdr[2];
    out_data = static_cast<abi::byte_t*>(raw) + kHdrSize;
    if (out_header) {
        *out_header = raw;
    }
    return true;
}

inline bool get_raw_ary_2d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t& out_rows, std::int32_t& out_cols, void*& out_data,
    void** out_header = nullptr,
    std::size_t elem_size = 1) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        out_rows = 0;
        out_cols = 0;
        out_data = nullptr;
        if (out_header) *out_header = nullptr;
        return false;
    }
    return get_raw_ary_2d(args[idx], out_rows, out_cols, out_data, out_header, elem_size);
}

inline bool get_double_ary_1d(const abi::mdata_inf& arg, Array1DView& out) noexcept {
    out = {};
    void* data = nullptr;
    void* hdr = nullptr;
    std::int32_t count = 0;
    if (!get_raw_ary_1d(arg, count, data, &hdr, sizeof(double))) {
        return false;
    }
    out.count = count;
    out.header = hdr;
    out.data = static_cast<double*>(data);
    return true;
}

inline bool get_double_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, Array1DView& out) noexcept {
    out = {};
    if (!args || idx < 0 || idx >= argc) {
        return false;
    }
    return get_double_ary_1d(args[idx], out);
}

inline bool get_double_ary_2d(const abi::mdata_inf& arg, Array2DView& out) noexcept {
    out = {};
    void* data = nullptr;
    void* hdr = nullptr;
    std::int32_t rows = 0;
    std::int32_t cols = 0;
    if (!get_raw_ary_2d(arg, rows, cols, data, &hdr, sizeof(double))) {
        return false;
    }
    out.rows = rows;
    out.cols = cols;
    out.header = hdr;
    out.data = static_cast<double*>(data);
    return true;
}

inline bool get_double_ary_2d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, Array2DView& out) noexcept {
    out = {};
    if (!args || idx < 0 || idx >= argc) {
        return false;
    }
    return get_double_ary_2d(args[idx], out);
}

inline bool get_int_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, IntArray1DView& out) noexcept {
    out = {};
    void* data = nullptr;
    void* hdr = nullptr;
    std::int32_t count = 0;
    if (!get_raw_ary_1d(args, argc, idx, count, data, &hdr, sizeof(std::int32_t))) {
        return false;
    }
    out.count = count;
    out.header = hdr;
    out.data = static_cast<std::int32_t*>(data);
    return true;
}

[[nodiscard]] inline void* alloc_raw_ary_1d(
    std::int32_t count, std::size_t elem_size, void** out_data = nullptr) noexcept {
    if (out_data) {
        *out_data = nullptr;
    }
    if (count < 0 || elem_size == 0) {
        return nullptr;
    }
    constexpr std::size_t kHdrSize = 2 * sizeof(std::int32_t);
    const auto n = static_cast<std::size_t>(count);
    if (n > ((std::numeric_limits<std::size_t>::max)() - kHdrSize) / elem_size) {
        return nullptr;
    }
    const std::size_t bytes = kHdrSize + n * elem_size;
    auto* raw = static_cast<abi::byte_t*>(edk::host::alloc(bytes));
    if (!raw) {
        return nullptr;
    }
    const std::int32_t dims = 1;
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(std::int32_t), &count, sizeof(count));
    if (n > 0) {
        std::memset(raw + kHdrSize, 0, n * elem_size);
    }
    if (out_data) {
        *out_data = raw + kHdrSize;
    }
    return raw;
}

[[nodiscard]] inline void* alloc_raw_ary_2d(
    std::int32_t rows, std::int32_t cols, std::size_t elem_size, void** out_data = nullptr) noexcept {
    if (out_data) {
        *out_data = nullptr;
    }
    if (rows < 1 || cols < 1 || elem_size == 0) {
        return nullptr;
    }
    constexpr std::size_t kHdrSize = 3 * sizeof(std::int32_t);
    const auto r = static_cast<std::size_t>(rows);
    const auto c = static_cast<std::size_t>(cols);
    const std::size_t max_elems = ((std::numeric_limits<std::size_t>::max)() - kHdrSize) / elem_size;
    if (r > max_elems / c) {
        return nullptr;
    }
    const std::size_t total = r * c;
    const std::size_t bytes = kHdrSize + total * elem_size;
    auto* raw = static_cast<abi::byte_t*>(edk::host::alloc(bytes));
    if (!raw) {
        return nullptr;
    }
    const std::int32_t dims = 2;
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(std::int32_t), &rows, sizeof(rows));
    std::memcpy(raw + 2 * sizeof(std::int32_t), &cols, sizeof(cols));
    std::memset(raw + kHdrSize, 0, total * elem_size);
    if (out_data) {
        *out_data = raw + kHdrSize;
    }
    return raw;
}

[[nodiscard]] inline void* alloc_double_ary_1d(
    std::int32_t count, double** out_data = nullptr) noexcept {
    void* data = nullptr;
    void* raw = alloc_raw_ary_1d(count, sizeof(double), &data);
    if (out_data) {
        *out_data = static_cast<double*>(data);
    }
    return raw;
}

[[nodiscard]] inline void* alloc_double_ary_2d(
    std::int32_t rows, std::int32_t cols, double** out_data = nullptr) noexcept {
    void* data = nullptr;
    void* raw = alloc_raw_ary_2d(rows, cols, sizeof(double), &data);
    if (out_data) {
        *out_data = static_cast<double*>(data);
    }
    return raw;
}

// Parity with original `eArray.obj` `Return1DEmptyArray`:
// Matrix commands specify "如果参数错误或者计算失败，本方法将返回一个1维宽度为1的数组",
// returning `{ dims=1, count=1, double(0.0) }`.
inline bool return_empty_1d_double_ary(abi::mdata_inf* result) noexcept {
    if (!result) {
        return false;
    }
    *result = {};
    void* ary = alloc_double_ary_1d(1);
    if (!ary) {
        return false;
    }
    result->m_pAryData = ary;
    return true;
}

inline void free_ary(abi::data_type_t elem_dt, void*& ary_ptr) noexcept {
    if (ary_ptr) {
        edk::host::notify(
            abi::NotifySys::NrsFreeAry,
            static_cast<abi::notify_param_t>(elem_dt),
            reinterpret_cast<abi::notify_param_t>(ary_ptr));
        ary_ptr = nullptr;
    }
}

inline bool replace_ary_var(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    abi::data_type_t elem_dt, void* new_ary) noexcept {
    if (!args || idx < 0 || idx >= argc || !args[idx].m_ppAryData) {
        return false;
    }
    void*& slot = *args[idx].m_ppAryData;
    free_ary(elem_dt, slot);
    slot = new_ary;
    return new_ary != nullptr;
}

// ============================================================================
// 6. Easy Language 1D / 2D ComplexCalc Compound Array Helpers
//    Easy Language stores compound arrays as:
//      1D: [int32 dims=1][int32 count][object_box<Complex>* slots[count]]
//      2D: [int32 dims=2][int32 rows][int32 cols][object_box<Complex>* slots[rows*cols]]
//    Each slot points to a host-allocated `object_box<Complex>` whose `.ptr`
//    owns a `new Complex(...)`.
// ============================================================================

inline bool read_complex_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::vector<Complex>& out) {
    out.clear();
    std::int32_t count = 0;
    void* raw_data = nullptr;
    if (!get_raw_ary_1d(args, argc, idx, count, raw_data, nullptr, sizeof(edk::object_box<Complex>*))) {
        return false;
    }
    const auto n = static_cast<std::size_t>(count);
    if (n > (std::numeric_limits<std::size_t>::max)() / sizeof(Complex)) {
        return false;
    }
    out.resize(n);
    const auto* const* slots = static_cast<const edk::object_box<Complex>* const*>(raw_data);
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = (slots[i] && slots[i]->ptr) ? *slots[i]->ptr : Complex{};
    }
    return true;
}

inline bool read_complex_ary_2d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t& out_rows, std::int32_t& out_cols, std::vector<Complex>& out) {
    out.clear();
    out_rows = 0;
    out_cols = 0;
    void* raw_data = nullptr;
    if (!get_raw_ary_2d(args, argc, idx, out_rows, out_cols, raw_data, nullptr, sizeof(edk::object_box<Complex>*))) {
        return false;
    }
    const std::size_t total = static_cast<std::size_t>(out_rows) * static_cast<std::size_t>(out_cols);
    if (total > (std::numeric_limits<std::size_t>::max)() / sizeof(Complex)) {
        out_rows = 0;
        out_cols = 0;
        return false;
    }
    out.resize(total);
    const auto* const* slots = static_cast<const edk::object_box<Complex>* const*>(raw_data);
    for (std::size_t i = 0; i < total; ++i) {
        out[i] = (slots[i] && slots[i]->ptr) ? *slots[i]->ptr : Complex{};
    }
    return true;
}

inline bool write_complex_ary_1d_inplace(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::span<const Complex> src) noexcept {
    std::int32_t count = 0;
    void* raw_data = nullptr;
    if (!get_raw_ary_1d(args, argc, idx, count, raw_data, nullptr, sizeof(edk::object_box<Complex>*))) {
        return false;
    }
    const auto n = static_cast<std::size_t>(count);
    if (src.size() != n) {
        return false;
    }
    auto** slots = static_cast<edk::object_box<Complex>**>(raw_data);
    try {
        for (std::size_t i = 0; i < n; ++i) {
            if (!slots[i]) {
                auto obj = std::make_unique<Complex>(src[i]);
                auto* box = static_cast<edk::object_box<Complex>*>(
                    edk::host::alloc(sizeof(edk::object_box<Complex>)));
                if (!box) {
                    return false;
                }
                box->ptr = obj.release();
                slots[i] = box;
            } else if (slots[i]->ptr) {
                *slots[i]->ptr = src[i];
            } else {
                slots[i]->ptr = new Complex(src[i]);
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

inline bool write_complex_ary_2d_inplace(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t rows, std::int32_t cols, std::span<const Complex> src) noexcept {
    std::int32_t dst_rows = 0;
    std::int32_t dst_cols = 0;
    void* raw_data = nullptr;
    if (!get_raw_ary_2d(args, argc, idx, dst_rows, dst_cols, raw_data, nullptr, sizeof(edk::object_box<Complex>*))) {
        return false;
    }
    if (dst_rows != rows || dst_cols != cols) {
        return false;
    }
    const std::size_t total = static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols);
    if (src.size() != total) {
        return false;
    }
    auto** slots = static_cast<edk::object_box<Complex>**>(raw_data);
    try {
        for (std::size_t i = 0; i < total; ++i) {
            if (!slots[i]) {
                auto obj = std::make_unique<Complex>(src[i]);
                auto* box = static_cast<edk::object_box<Complex>*>(
                    edk::host::alloc(sizeof(edk::object_box<Complex>)));
                if (!box) {
                    return false;
                }
                box->ptr = obj.release();
                slots[i] = box;
            } else if (slots[i]->ptr) {
                *slots[i]->ptr = src[i];
            } else {
                slots[i]->ptr = new Complex(src[i]);
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

namespace detail {

[[nodiscard]] inline bool populate_complex_slots(
    edk::object_box<Complex>** slots, std::span<const Complex> items) noexcept {
    std::size_t built = 0;
    try {
        for (; built < items.size(); ++built) {
            auto obj = std::make_unique<Complex>(items[built]);
            auto* box = static_cast<edk::object_box<Complex>*>(
                edk::host::alloc(sizeof(edk::object_box<Complex>)));
            if (!box) {
                break;
            }
            box->ptr = obj.release();
            slots[built] = box;
        }
        if (built == items.size()) {
            return true;
        }
    } catch (...) {
    }
    for (std::size_t j = 0; j < built; ++j) {
        delete slots[j]->ptr;
        edk::host::free(slots[j]);
        slots[j] = nullptr;
    }
    return false;
}

} // namespace detail

[[nodiscard]] inline void* alloc_complex_ary_1d(std::span<const Complex> items) noexcept {
    if (items.size() > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)())) {
        return nullptr;
    }
    void* raw_data = nullptr;
    void* raw = alloc_raw_ary_1d(
        static_cast<std::int32_t>(items.size()),
        sizeof(edk::object_box<Complex>*),
        &raw_data);
    if (!raw) {
        return nullptr;
    }
    auto** slots = static_cast<edk::object_box<Complex>**>(raw_data);
    if (!detail::populate_complex_slots(slots, items)) {
        edk::host::free(raw);
        return nullptr;
    }
    return raw;
}

[[nodiscard]] inline void* alloc_complex_ary_2d(
    std::int32_t rows, std::int32_t cols, std::span<const Complex> items) noexcept {
    if (rows < 1 || cols < 1) {
        return nullptr;
    }
    const auto r = static_cast<std::size_t>(rows);
    const auto c = static_cast<std::size_t>(cols);
    if (r > (std::numeric_limits<std::size_t>::max)() / c) {
        return nullptr;
    }
    const std::size_t total = r * c;
    if (items.size() != total) {
        return nullptr;
    }
    void* raw_data = nullptr;
    void* raw = alloc_raw_ary_2d(rows, cols, sizeof(edk::object_box<Complex>*), &raw_data);
    if (!raw) {
        return nullptr;
    }
    auto** slots = static_cast<edk::object_box<Complex>**>(raw_data);
    if (!detail::populate_complex_slots(slots, items)) {
        edk::host::free(raw);
        return nullptr;
    }
    return raw;
}

inline bool return_empty_1d_complex_ary(abi::mdata_inf* result) noexcept {
    if (!result) {
        return false;
    }
    *result = {};
    const Complex zero{};
    void* ary = alloc_complex_ary_1d(std::span<const Complex>(&zero, 1));
    if (!ary) {
        return false;
    }
    result->m_pAryData = ary;
    return true;
}

} // namespace edk_lib::ecalc

namespace ecalc = edk_lib::ecalc;
