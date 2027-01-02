#include "library.hpp"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>

namespace edk_lib::ecalc {

bool parse_decimal(const char* first, const char* last, double& value) noexcept {
#if defined(__ANDROID__)
    // NDK libc++ 缺少浮点 std::from_chars，拷贝至以 '\0' 结尾的临时缓冲区后用 strtod 解析。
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

// 复数成员运算
Complex Complex::exp() const noexcept {
    const double ex = std::exp(real);
    return { ex * std::cos(imag), ex * std::sin(imag) };
}

double Complex::magnitude() const noexcept {
    return std::sqrt(real * real + imag * imag);
}

// 返回 [0, 2*pi) 区间内的辐角，实部或虚部绝对值小于 1e-20 时按坐标轴方向取值。
double Complex::angle() const noexcept {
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

// 一维/二维数组读取与分配实现
bool get_raw_ary_1d(
    const abi::mdata_inf& arg,
    std::int32_t& out_count,
    void*& out_data,
    void** out_header,
    std::size_t elem_size) noexcept {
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

bool get_raw_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t& out_count, void*& out_data, void** out_header,
    std::size_t elem_size) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        out_count = 0;
        out_data = nullptr;
        if (out_header) *out_header = nullptr;
        return false;
    }
    return get_raw_ary_1d(args[idx], out_count, out_data, out_header, elem_size);
}

bool get_raw_ary_2d(
    const abi::mdata_inf& arg,
    std::int32_t& out_rows,
    std::int32_t& out_cols,
    void*& out_data,
    void** out_header,
    std::size_t elem_size) noexcept {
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

bool get_raw_ary_2d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx,
    std::int32_t& out_rows, std::int32_t& out_cols, void*& out_data,
    void** out_header,
    std::size_t elem_size) noexcept {
    if (!args || idx < 0 || idx >= argc) {
        out_rows = 0;
        out_cols = 0;
        out_data = nullptr;
        if (out_header) *out_header = nullptr;
        return false;
    }
    return get_raw_ary_2d(args[idx], out_rows, out_cols, out_data, out_header, elem_size);
}

bool get_double_ary_1d(const abi::mdata_inf& arg, Array1DView& out) noexcept {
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

bool get_double_ary_1d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, Array1DView& out) noexcept {
    out = {};
    if (!args || idx < 0 || idx >= argc) {
        return false;
    }
    return get_double_ary_1d(args[idx], out);
}

bool get_double_ary_2d(const abi::mdata_inf& arg, Array2DView& out) noexcept {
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

bool get_double_ary_2d(
    const abi::mdata_inf* args, std::int32_t argc, std::int32_t idx, Array2DView& out) noexcept {
    out = {};
    if (!args || idx < 0 || idx >= argc) {
        return false;
    }
    return get_double_ary_2d(args[idx], out);
}

bool get_int_ary_1d(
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

void* alloc_raw_ary_1d(
    std::int32_t count, std::size_t elem_size, void** out_data) noexcept {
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

void* alloc_raw_ary_2d(
    std::int32_t rows, std::int32_t cols, std::size_t elem_size, void** out_data) noexcept {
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

void* alloc_double_ary_1d(std::int32_t count, double** out_data) noexcept {
    void* data = nullptr;
    void* raw = alloc_raw_ary_1d(count, sizeof(double), &data);
    if (out_data) {
        *out_data = static_cast<double*>(data);
    }
    return raw;
}

void* alloc_double_ary_2d(std::int32_t rows, std::int32_t cols, double** out_data) noexcept {
    void* data = nullptr;
    void* raw = alloc_raw_ary_2d(rows, cols, sizeof(double), &data);
    if (out_data) {
        *out_data = static_cast<double*>(data);
    }
    return raw;
}

// 矩阵类命令在参数错误或计算失败时统一返回长度为 1、值为 0.0 的一维数组。
bool return_empty_1d_double_ary(abi::mdata_inf* result) noexcept {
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

void free_ary(abi::data_type_t elem_dt, void*& ary_ptr) noexcept {
    if (ary_ptr) {
        edk::host::notify(
            abi::NotifySys::NrsFreeAry,
            static_cast<abi::notify_param_t>(elem_dt),
            reinterpret_cast<abi::notify_param_t>(ary_ptr));
        ary_ptr = nullptr;
    }
}

bool replace_ary_var(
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

namespace {

[[nodiscard]] bool populate_complex_slots(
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

} // namespace

bool read_complex_ary_1d(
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

bool read_complex_ary_2d(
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

bool write_complex_ary_1d_inplace(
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

bool write_complex_ary_2d_inplace(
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

void* alloc_complex_ary_1d(std::span<const Complex> items) noexcept {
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
    if (!populate_complex_slots(slots, items)) {
        edk::host::free(raw);
        return nullptr;
    }
    return raw;
}

void* alloc_complex_ary_2d(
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
    if (!populate_complex_slots(slots, items)) {
        edk::host::free(raw);
        return nullptr;
    }
    return raw;
}

bool return_empty_1d_complex_ary(abi::mdata_inf* result) noexcept {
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
