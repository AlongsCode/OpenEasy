#pragma once

// 平台状态位辅助与复合结构/数组 C ABI 构造工具。

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "../abi.hpp"
#include "host_bridge.hpp"

namespace edk {

// ============================================================================
// OS Platform & Conditional-Hide State Helpers
// ============================================================================

[[nodiscard]] constexpr abi::OsFlag host_os_flag() noexcept {
#if defined(_WIN32)
    return abi::OsFlag::Windows;
#elif defined(__linux__)
    return abi::OsFlag::Linux;
#elif defined(__unix__)
    return abi::OsFlag::Unix;
#else
    return abi::OsFlag::None;
#endif
}

[[nodiscard]] constexpr abi::CommandState cmd_state_os(
    abi::OsFlag supported,
    abi::CommandState extra = abi::CommandState::None) noexcept {
    abi::CommandState state = abi::cmd_os(supported) | extra;
    if ((supported & host_os_flag()) == abi::OsFlag::None) {
        state = state | abi::CommandState::Hidden;
    }
    return state;
}

[[nodiscard]] constexpr abi::CommandState cmd_state_cross(
    abi::CommandState extra = abi::CommandState::None) noexcept {
    return cmd_state_os(abi::OsFlag::Windows | abi::OsFlag::Linux, extra);
}

[[nodiscard]] constexpr abi::CommandState cmd_state_win_only(
    abi::CommandState extra = abi::CommandState::None) noexcept {
    return cmd_state_os(abi::OsFlag::Windows, extra);
}

[[nodiscard]] constexpr abi::CommandState cmd_state_linux_only(
    abi::CommandState extra = abi::CommandState::None) noexcept {
    return cmd_state_os(abi::OsFlag::Linux, extra);
}

[[nodiscard]] constexpr abi::CommandState cmd_state_always_hidden(
    abi::CommandState extra = abi::CommandState::None,
    abi::OsFlag supported = abi::OsFlag::Windows) noexcept {
    return abi::cmd_os(supported) | abi::CommandState::Hidden | extra;
}

[[nodiscard]] constexpr abi::DataTypeState dt_state_os(
    abi::OsFlag supported,
    abi::DataTypeState extra = abi::DataTypeState::None) noexcept {
    abi::DataTypeState state = static_cast<abi::DataTypeState>(abi::dt_os(abi::Raw(supported))) | extra;
    if ((supported & host_os_flag()) == abi::OsFlag::None) {
        state = state | abi::DataTypeState::Hidden;
    }
    return state;
}

[[nodiscard]] constexpr abi::DataTypeState dt_state_cross(
    abi::DataTypeState extra = abi::DataTypeState::None) noexcept {
    return dt_state_os(abi::OsFlag::Windows | abi::OsFlag::Linux, extra);
}

[[nodiscard]] constexpr abi::DataTypeState dt_state_win_only(
    abi::DataTypeState extra = abi::DataTypeState::None) noexcept {
    return dt_state_os(abi::OsFlag::Windows, extra);
}

[[nodiscard]] constexpr abi::DataTypeState dt_state_linux_only(
    abi::DataTypeState extra = abi::DataTypeState::None) noexcept {
    return dt_state_os(abi::OsFlag::Linux, extra);
}

// ============================================================================
// Compound Parameter, Return Value & Raw Array ABI Helpers
// ============================================================================

template <typename T>
[[nodiscard]] inline T* get_compound_param(abi::mdata_inf& arg) noexcept {
    if (arg.m_dtDataType == abi::sdt_null) {
        return nullptr;
    }
    if ((arg.m_dtDataType & abi::dt_is_var) != 0u) {
        if (!arg.m_ppCompoundData || !*arg.m_ppCompoundData) {
            return nullptr;
        }
        return static_cast<T*>(*arg.m_ppCompoundData);
    }
    return static_cast<T*>(arg.m_pCompoundData);
}

template <typename T>
[[nodiscard]] inline const T* get_compound_param(const abi::mdata_inf& arg) noexcept {
    if (arg.m_dtDataType == abi::sdt_null) {
        return nullptr;
    }
    if ((arg.m_dtDataType & abi::dt_is_var) != 0u) {
        if (!arg.m_ppCompoundData || !*arg.m_ppCompoundData) {
            return nullptr;
        }
        return static_cast<const T*>(*arg.m_ppCompoundData);
    }
    return static_cast<const T*>(arg.m_pCompoundData);
}

template <typename T>
[[nodiscard]] inline T* get_compound_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t index) noexcept {
    if (!args || index < 0 || index >= argc) {
        return nullptr;
    }
    return get_compound_param<T>(args[index]);
}

inline void set_text_field(char*& field, std::string_view text) noexcept {
    if (field) {
        host::free(field);
        field = nullptr;
    }
    field = host::clone_text(text);
}

inline void free_text_field(char*& field) noexcept {
    if (field) {
        host::free(field);
        field = nullptr;
    }
}

template <typename T>
inline bool set_compound_result(abi::mdata_inf* result, const T& val) noexcept {
    static_assert(std::is_trivially_copyable_v<T>, "Compound ABI struct must be trivially copyable");
    if (!result) {
        return false;
    }
    auto* elem = static_cast<T*>(host::alloc(sizeof(T)));
    if (!elem) {
        result->m_pCompoundData = nullptr;
        return false;
    }
    std::memcpy(elem, &val, sizeof(T));
    result->m_pCompoundData = elem;
    return true;
}

// Easy Language stores 1D compound arrays as: [int32 dims=1][int32 count][T* ptrs[count]],
// where each element T is independently allocated via edk::host::alloc(sizeof(T)).
// Note: char* text fields inside items must already be allocated via edk::host::clone_text;
// ownership transfers to the returned array on success.
template <typename T>
[[nodiscard]] inline void* make_compound_ary(std::span<const T> items) noexcept {
    static_assert(std::is_trivially_copyable_v<T>, "Compound ABI struct must be trivially copyable");
    constexpr std::size_t header_size = 2 * sizeof(std::int32_t);
    const std::size_t count = items.size();
    if (count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
        count > ((std::numeric_limits<std::size_t>::max)() - header_size) / sizeof(T*)) {
        host::report_error("compound array result exceeds ABI size limit");
        return nullptr;
    }
    auto* raw = static_cast<abi::byte_t*>(host::alloc(header_size + count * sizeof(T*)));
    if (!raw) {
        return nullptr;
    }
    const std::int32_t dims = 1;
    const auto len = static_cast<std::int32_t>(count);
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(dims), &len, sizeof(len));

    auto** slots = reinterpret_cast<T**>(raw + header_size);
    for (std::size_t i = 0; i < count; ++i) {
        auto* elem = static_cast<T*>(host::alloc(sizeof(T)));
        if (!elem) {
            for (std::size_t j = 0; j < i; ++j) {
                host::free(slots[j]);
            }
            host::free(raw);
            return nullptr;
        }
        std::memcpy(elem, &items[i], sizeof(T));
        slots[i] = elem;
    }
    return raw;
}

template <typename T>
[[nodiscard]] inline void* make_compound_ary(const std::vector<T>& items) noexcept {
    return make_compound_ary<T>(std::span<const T>(items.data(), items.size()));
}

template <typename T>
inline bool set_compound_ary_result(abi::mdata_inf* result, std::span<const T> items) noexcept {
    if (!result) {
        return false;
    }
    result->m_pAryData = make_compound_ary<T>(items);
    return result->m_pAryData != nullptr;
}

template <typename T>
inline bool set_compound_ary_result(abi::mdata_inf* result, const std::vector<T>& items) noexcept {
    return set_compound_ary_result<T>(result, std::span<const T>(items.data(), items.size()));
}

[[nodiscard]] inline void* make_empty_ary() noexcept {
    auto* raw = static_cast<abi::byte_t*>(host::alloc(2 * sizeof(std::int32_t)));
    if (!raw) {
        return nullptr;
    }
    const std::int32_t dims = 1;
    const std::int32_t count = 0;
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(dims), &count, sizeof(count));
    return raw;
}

[[nodiscard]] inline void* make_text_ary(const std::vector<std::string>& items) noexcept {
    constexpr std::size_t header_size = 2 * sizeof(std::int32_t);
    const std::size_t count = items.size();
    if (count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
        count > ((std::numeric_limits<std::size_t>::max)() - header_size) / sizeof(char*)) {
        host::report_error("text array result exceeds ABI size limit");
        return nullptr;
    }
    auto* raw = static_cast<abi::byte_t*>(host::alloc(header_size + count * sizeof(char*)));
    if (!raw) {
        return nullptr;
    }
    const std::int32_t dims = 1;
    const auto len = static_cast<std::int32_t>(count);
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(dims), &len, sizeof(len));

    auto** slots = reinterpret_cast<char**>(raw + header_size);
    for (std::size_t i = 0; i < count; ++i) {
        slots[i] = host::clone_text(items[i]);
        if (!slots[i]) {
            for (std::size_t j = 0; j < i; ++j) {
                host::free(slots[j]);
            }
            host::free(raw);
            return nullptr;
        }
    }
    return raw;
}

[[nodiscard]] inline void* make_int_ary(std::span<const std::int32_t> items) noexcept {
    constexpr std::size_t header_size = 2 * sizeof(std::int32_t);
    const std::size_t count = items.size();
    if (count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
        count > ((std::numeric_limits<std::size_t>::max)() - header_size) / sizeof(std::int32_t)) {
        host::report_error("int array result exceeds ABI size limit");
        return nullptr;
    }
    auto* raw = static_cast<abi::byte_t*>(host::alloc(header_size + count * sizeof(std::int32_t)));
    if (!raw) {
        return nullptr;
    }
    const std::int32_t dims = 1;
    const auto len = static_cast<std::int32_t>(count);
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(dims), &len, sizeof(len));
    if (count > 0) {
        std::memcpy(raw + header_size, items.data(), count * sizeof(std::int32_t));
    }
    return raw;
}

[[nodiscard]] inline void* make_int_ary(const std::vector<std::int32_t>& items) noexcept {
    return make_int_ary(std::span<const std::int32_t>(items.data(), items.size()));
}

} // namespace edk
