#ifndef EDK_UTILS_HPP
#define EDK_UTILS_HPP
#include <cstdlib>
#include <cstring>
#include <limits>
#include <type_traits>
#include <stdexcept>
#include <new>
#include <cassert>

namespace edk {

namespace safe {
namespace memory {

[[nodiscard]] inline void* edk_malloc(size_t size_bytes) {
    void* ptr = malloc(size_bytes);
    if (!ptr) {
        throw std::bad_alloc();
    }
    return ptr;
}

[[nodiscard]] inline void* edk_realloc(void* ptr, size_t new_size_bytes) {
    void* new_ptr = realloc(ptr, new_size_bytes);
    if (!new_ptr) {
        throw std::bad_alloc();
    }
    return new_ptr;
}

inline void edk_free(void* ptr) noexcept {
    free(ptr);
}

// 空闲空间超过已用空间的 50% 时改用重新分配+拷贝以减少碎片。
[[nodiscard]] inline void* smart_realloc(
    void* ptr,
    size_t used_size,
    size_t current_capacity,
    size_t new_capacity)
{
    if (!ptr || new_capacity < used_size || current_capacity < used_size) {
        return edk_realloc(ptr, new_capacity);
    }
    size_t slack_space = current_capacity - used_size;
    if (slack_space > (used_size >> 1)) {
        void* result = edk_malloc(new_capacity);
        if (used_size > 0) {
            std::memcpy(result, ptr, used_size);
        }
        free(ptr);
        return result;
    }
    return edk_realloc(ptr, new_capacity);
}

} // namespace memory

namespace calculate {

template <typename T, typename = std::enable_if_t<std::is_integral_v<T>>>
[[nodiscard]] bool checked_add(T* result_ptr, T a, T b) {
    if constexpr (std::is_signed_v<T>) {
        if (a >= 0) {
            if ((std::numeric_limits<T>::max)() - a < b) {
                *result_ptr = T{};
                return false;
            }
        } else if (b < (std::numeric_limits<T>::min)() - a) {
            *result_ptr = T{};
            return false;
        }
        *result_ptr = a + b;
        return true;
    } else {
        if (a <= (std::numeric_limits<T>::max)() - b) {
            *result_ptr = a + b;
            return true;
        }
        *result_ptr = T{};
        return false;
    }
}

template <typename T, typename = std::enable_if_t<std::is_unsigned_v<T>>>
[[nodiscard]] bool checked_mul(T* result_ptr, T a, T b) {
    if constexpr (sizeof(T) < sizeof(uint64_t)) {
        const uint64_t result = static_cast<uint64_t>(a) * static_cast<uint64_t>(b);
        if (result > (std::numeric_limits<T>::max)()) {
            *result_ptr = T{};
            return false;
        }
        *result_ptr = static_cast<T>(result);
        return true;
    } else {
        // 64 位乘法拆分高/低 32 位检测溢出
        constexpr uint64_t half_bits = 32;
        constexpr uint64_t half_mask = (1ULL << half_bits) - 1ULL;

        const uint64_t lhs_high = a >> half_bits;
        const uint64_t lhs_low = a & half_mask;
        const uint64_t rhs_high = b >> half_bits;
        const uint64_t rhs_low = b & half_mask;

        if (lhs_high == 0 && rhs_high == 0) {
            *result_ptr = lhs_low * rhs_low;
            return true;
        }
        if (lhs_high != 0 && rhs_high != 0) {
            *result_ptr = T{};
            return false;
        }

        uint64_t mid_bits1 = lhs_low * rhs_high;
        uint64_t mid_bits2 = lhs_high * rhs_low;
        if ((mid_bits1 >> half_bits) != 0 || (mid_bits2 >> half_bits) != 0) {
            *result_ptr = T{};
            return false;
        }
        uint64_t mid_bits = mid_bits1 + mid_bits2;
        if (mid_bits >> half_bits != 0) {
            *result_ptr = T{};
            return false;
        }
        uint64_t low_bits = lhs_low * rhs_low;
        if (!checked_add(result_ptr, low_bits, mid_bits << half_bits)) {
            *result_ptr = T{};
            return false;
        }
        return true;
    }
}

template <typename T, typename = std::enable_if_t<std::is_unsigned_v<T>>>
[[nodiscard]] bool checked_muladd(T* result_ptr, T base, T mul, T add) {
    T temp_result{};
    if (!checked_mul(&temp_result, base, mul)) {
        *result_ptr = T{};
        return false;
    }
    if (!checked_add(&temp_result, temp_result, add)) {
        *result_ptr = T{};
        return false;
    }
    *result_ptr = temp_result;
    return true;
}

} // namespace calculate
} // namespace safe
} // namespace edk

#endif
