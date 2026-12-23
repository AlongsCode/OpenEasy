// C++20 易语言支持库 SDK 入口，聚合 edk/{utils,abi,ids,form_layout,text,archive}.hpp。
// 支持集中式 consteval 命令表（edk::cmd_table）与分文件链接段收集（EDK_AUTO_LIBRARY），
// 同源构建动态 .fne 与静态 _static.lib / lib*_static.a。
#pragma once

#if !defined(__cplusplus) || (__cplusplus < 202002L && (!defined(_MSVC_LANG) || _MSVC_LANG < 202002L))
#error "edk.hpp requires C++20 (/std:c++20 or -std=c++20)."
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#define EDK_WINAPI __stdcall
#define EDK_CDECL  __cdecl
#define EDK_EXPORT __declspec(dllexport)
#else
#define EDK_WINAPI
#define EDK_CDECL
#define EDK_EXPORT __attribute__((visibility("default")))
#endif

#include "edk/utils.hpp"
#include "edk/abi.hpp"
#include "edk/ids.hpp"
#include "edk/form_layout.hpp"
#include "edk/text.hpp"
#include "edk/archive.hpp"

namespace edk {

// ABI 定义已统一由 "edk/abi.hpp" 提供（edk::abi::*）。
using lang = abi::lang;

// The OpenEasy host and its runtime have independent version numbers.
inline constexpr std::int32_t kErtMajorVer = 1;
inline constexpr std::int32_t kErtMinorVer = 0;

// ============================================================================
// 2. Runtime Host Bridge (NRS_MALLOC / NRS_MFREE / NRS_RUNTIME_ERR)
// ============================================================================
class runtime_error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

namespace host {

inline abi::pfn_notify_sys_t& notify_fn() noexcept {
    static abi::pfn_notify_sys_t fn = nullptr;
    return fn;
}

namespace detail {
inline void EDK_CDECL json_string_sink(const char* data, std::size_t size, void* ctx) {
    if (ctx && data && size) {
        static_cast<std::string*>(ctx)->append(data, size);
    }
}
inline const abi::json_vtable*& cached_json_vtable() noexcept {
    static const abi::json_vtable* vt = nullptr;
    return vt;
}
inline const abi::async_vtable*& cached_async_vtable() noexcept {
    static const abi::async_vtable* vt = nullptr;
    return vt;
}
} // namespace detail

inline void set_notify_sys(abi::pfn_notify_sys_t fn) noexcept {
    notify_fn() = fn;
    detail::cached_json_vtable() = nullptr;
    detail::cached_async_vtable() = nullptr;
}

inline abi::notify_ret_t notify(abi::NotifySys msg, abi::notify_param_t p1 = 0, abi::notify_param_t p2 = 0) noexcept {
    if (auto fn = notify_fn())
        return fn(msg, p1, p2);
    return 0;
}

inline void* alloc(std::size_t bytes) noexcept {
    return reinterpret_cast<void*>(notify(abi::NotifySys::NrsMalloc, static_cast<abi::notify_param_t>(bytes), 0));
}

inline void free(void* ptr) noexcept {
    if (ptr)
        notify(abi::NotifySys::NrsMfree, reinterpret_cast<abi::notify_param_t>(ptr), 0);
}

inline void report_error(const char* msg) noexcept {
    notify(abi::NotifySys::NrsRuntimeErr, reinterpret_cast<abi::notify_param_t>(msg ? msg : "runtime error"), 0);
}

inline char* clone_text(std::string_view sv) noexcept {
    char* p = static_cast<char*>(alloc(sv.size() + 1));
    if (!p) return nullptr;
    if (!sv.empty())
        std::memcpy(p, sv.data(), sv.size());
    p[sv.size()] = '\0';
    return p;
}

inline abi::byte_t* clone_bin(std::span<const std::uint8_t> data) noexcept {
    if (data.size() > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)())) {
        report_error("binary data exceeds the ABI length limit");
        return nullptr;
    }
    auto* p = static_cast<abi::byte_t*>(alloc(8 + data.size()));
    if (!p) return nullptr;
    const std::int32_t dim = 1;
    const std::int32_t len = static_cast<std::int32_t>(data.size());
    std::memcpy(p, &dim, 4);
    std::memcpy(p + 4, &len, 4);
    if (!data.empty())
        std::memcpy(p + 8, data.data(), data.size());
    return p;
}

inline void set_json_vtable(const abi::json_vtable* vt) noexcept {
    detail::cached_json_vtable() = vt;
}

inline const abi::json_vtable* json_vtable() noexcept {
    if (auto* cached = detail::cached_json_vtable()) {
        return cached;
    }
    const auto raw = notify(abi::NotifySys::NasGetJsonVTable, 0, 0);
    if (raw != 0 && raw != abi::nr_err) {
        const auto* vt = reinterpret_cast<const abi::json_vtable*>(raw);
        if (vt && vt->abi_version >= abi::kJsonAbiVersion && vt->struct_size >= sizeof(abi::json_vtable)) {
            detail::cached_json_vtable() = vt;
            return vt;
        }
    }
    return nullptr;
}

inline const abi::async_vtable* async_vtable() noexcept {
    if (auto* cached = detail::cached_async_vtable()) {
        return cached;
    }
    const auto raw = notify(abi::NotifySys::NasGetAsyncVTable, 0, 0);
    if (raw != 0 && raw != abi::nr_err) {
        const auto* vt = reinterpret_cast<const abi::async_vtable*>(raw);
        if (vt && vt->abi_version >= abi::kAsyncAbiVersion && vt->struct_size >= sizeof(abi::async_vtable)) {
            detail::cached_async_vtable() = vt;
            return vt;
        }
    }
    return nullptr;
}

// Extract hjson_t from an mdata_inf slot (supports both by-value and DT_IS_VAR reference).
inline abi::hjson_t json_from_arg(const abi::mdata_inf& arg) noexcept {
    const abi::data_type_t base = arg.m_dtDataType & ~abi::dt_is_var;
    if (base != abi::kJsonDataType) {
        return nullptr;
    }
    if ((arg.m_dtDataType & abi::dt_is_var) != 0) {
        return arg.m_ppJson ? *arg.m_ppJson : nullptr;
    }
    return arg.m_pJson;
}

// Python-style loads: construct & parse UTF-8 JSON text into a core JSON object (`hjson_t`).
// Ownership can be directly transferred to `pRetData->m_pJson`.
inline abi::hjson_t json_loads(std::string_view utf8,
                               std::string* err_out = nullptr,
                               bool* ok_out = nullptr) noexcept {
    if (err_out) err_out->clear();
    if (ok_out) *ok_out = false;
    auto* box = static_cast<abi::json_box*>(alloc(sizeof(abi::json_box)));
    if (!box) return nullptr;
    box->handle = nullptr;
    const auto* vt = json_vtable();
    if (!vt) {
        if (err_out) *err_out = "core JSON service unavailable";
        return box;
    }
    const bool ok = vt->parse(&box->handle, utf8.data(), utf8.size(),
                              err_out ? &detail::json_string_sink : nullptr, err_out) != 0;
    if (ok_out) *ok_out = ok;
    return box;
}

// Python-style dumps: serialize a core JSON object (`hjson_t`) to UTF-8 JSON text.
inline std::string json_dumps(const abi::json_box* h, std::int32_t indent = 0) {
    if (!h || !h->handle) return "null";
    const auto* vt = h->handle->vtable ? h->handle->vtable : json_vtable();
    if (!vt) return "null";
    std::string out;
    vt->stringify(h->handle, indent, &detail::json_string_sink, &out);
    return out;
}

inline std::string json_dumps(const abi::mdata_inf& arg, std::int32_t indent = 0) {
    return json_dumps(json_from_arg(arg), indent);
}

// Parse UTF-8 JSON text directly into an existing/by-ref JSON parameter slot.
inline bool json_loads_into(abi::mdata_inf& var_arg,
                            std::string_view utf8,
                            std::string* err_out = nullptr) noexcept {
    if (err_out) err_out->clear();
    abi::hjson_t box = json_from_arg(var_arg);
    if (!box) {
        if (err_out) *err_out = "invalid JSON variable slot";
        return false;
    }
    const auto* vt = (box->handle && box->handle->vtable) ? box->handle->vtable : json_vtable();
    if (!vt) {
        if (err_out) *err_out = "core JSON service unavailable";
        return false;
    }
    return vt->parse(&box->handle, utf8.data(), utf8.size(),
                     err_out ? &detail::json_string_sink : nullptr, err_out) != 0;
}

// Free a temporary `hjson_t` created by `json_loads()` that was NOT transferred to `pRetData->m_pJson`.
inline void json_free(abi::hjson_t h) noexcept {
    if (!h) return;
    if (h->handle && h->handle->vtable) {
        h->handle->vtable->release(h->handle);
    }
    h->handle = nullptr;
    free(h);
}

} // namespace host

// ============================================================================
// 3. Cross-Platform Unicode & OS-String Helpers -> provided by "edk/text.hpp"
//    (edk::text::u8_to_u16, u16_to_u8, edk::os::u8_to_os_string, u16_to_os_string,
//     os_string_to_u8, os_string_to_u16)
// ============================================================================

// ============================================================================
// 4. High-Level Ergonomic Types for Support Library Functions
// ============================================================================

struct date_time {
    double value = 0.0; // OLE DATE
};

// Platform pointer-sized integer argument (SDT_INT on x86, SDT_INT64 on x64; reads m_uintptr)
struct ptr_arg {
    std::uintptr_t value = 0;
    template<typename T> const T* as() const noexcept { return reinterpret_cast<const T*>(value); }
};

// Explicit platform integer / raw pointer types (SDT_INT_PTR = 0x80000a01, SDT_PTR = 0x80000b01)
struct int_ptr_val { std::intptr_t  value = 0; };
struct ptr_val     { std::uintptr_t value = 0; };

// Easy Language binary payload helper
inline bytes_view bin_to_span(const abi::byte_t* raw) noexcept {
    if (!raw) return {};
    std::int32_t len = 0;
    std::memcpy(&len, raw + 4, 4);
    if (len <= 0) return {};
    return { raw + 8, static_cast<std::size_t>(len) };
}

// Reference parameter wrapper (maps to AS_RECEIVE_VAR automatically)
template<typename T>
class byref {
public:
    explicit byref(abi::mdata_inf* slot) noexcept : slot_(slot) {}

    T get() const {
        if constexpr (std::is_same_v<T, std::int32_t>)       return (slot_ && slot_->m_pInt) ? *slot_->m_pInt : 0;
        else if constexpr (std::is_same_v<T, std::uint32_t>) return (slot_ && slot_->m_pUInt) ? *slot_->m_pUInt : 0u;
        else if constexpr (std::is_same_v<T, std::int64_t>)  return (slot_ && slot_->m_pInt64) ? *slot_->m_pInt64 : 0;
        else if constexpr (std::is_same_v<T, std::uint64_t>) return (slot_ && slot_->m_pUInt64) ? *slot_->m_pUInt64 : 0u;
        else if constexpr (std::is_same_v<T, std::int16_t>)  return (slot_ && slot_->m_pShort) ? *slot_->m_pShort : 0;
        else if constexpr (std::is_same_v<T, std::uint16_t>) return (slot_ && slot_->m_pUInt16) ? *slot_->m_pUInt16 : 0;
        else if constexpr (std::is_same_v<T, std::uint8_t>)  return (slot_ && slot_->m_pByte) ? *slot_->m_pByte : 0;
        else if constexpr (std::is_same_v<T, float>)         return (slot_ && slot_->m_pFloat) ? *slot_->m_pFloat : 0.0f;
        else if constexpr (std::is_same_v<T, double>)        return (slot_ && slot_->m_pDouble) ? *slot_->m_pDouble : 0.0;
        else if constexpr (std::is_same_v<T, bool>)          return (slot_ && slot_->m_pBool) ? (*slot_->m_pBool != 0) : false;
        else if constexpr (std::is_same_v<T, date_time>)     return date_time{ (slot_ && slot_->m_pDate) ? *slot_->m_pDate : 0.0 };
        else if constexpr (std::is_same_v<T, int_ptr_val>)   return int_ptr_val{ (slot_ && slot_->m_pIntptr) ? *slot_->m_pIntptr : 0 };
        else if constexpr (std::is_same_v<T, ptr_val>)       return ptr_val{ (slot_ && slot_->m_pUintptr) ? *slot_->m_pUintptr : 0 };
        else if constexpr (std::is_same_v<T, std::string>)   return (slot_ && slot_->m_ppText && *slot_->m_ppText) ? std::string(*slot_->m_ppText) : std::string{};
        else if constexpr (std::is_same_v<T, bytes>) {
            auto sp = (slot_ && slot_->m_ppBin) ? bin_to_span(*slot_->m_ppBin) : bytes_view{};
#if EDK_HAS_RICH_BYTES
            return bytes(sp.data(), sp.size());
#else
            return bytes(sp.begin(), sp.end());
#endif
        }
        else if constexpr (std::is_same_v<T, abi::hjson_t>) {
            return (slot_ && slot_->m_ppJson) ? *slot_->m_ppJson : nullptr;
        }
    }

    void set(const T& val) const noexcept {
        if (!slot_) return;
        if constexpr (std::is_same_v<T, std::int32_t>)       { if (slot_->m_pInt) *slot_->m_pInt = val; }
        else if constexpr (std::is_same_v<T, std::uint32_t>) { if (slot_->m_pUInt) *slot_->m_pUInt = val; }
        else if constexpr (std::is_same_v<T, std::int64_t>)  { if (slot_->m_pInt64) *slot_->m_pInt64 = val; }
        else if constexpr (std::is_same_v<T, std::uint64_t>) { if (slot_->m_pUInt64) *slot_->m_pUInt64 = val; }
        else if constexpr (std::is_same_v<T, std::int16_t>)  { if (slot_->m_pShort) *slot_->m_pShort = val; }
        else if constexpr (std::is_same_v<T, std::uint16_t>) { if (slot_->m_pUInt16) *slot_->m_pUInt16 = val; }
        else if constexpr (std::is_same_v<T, std::uint8_t>)  { if (slot_->m_pByte) *slot_->m_pByte = val; }
        else if constexpr (std::is_same_v<T, float>)         { if (slot_->m_pFloat) *slot_->m_pFloat = val; }
        else if constexpr (std::is_same_v<T, double>)        { if (slot_->m_pDouble) *slot_->m_pDouble = val; }
        else if constexpr (std::is_same_v<T, bool>)          { if (slot_->m_pBool) *slot_->m_pBool = val ? 1 : 0; }
        else if constexpr (std::is_same_v<T, date_time>)     { if (slot_->m_pDate) *slot_->m_pDate = val.value; }
        else if constexpr (std::is_same_v<T, int_ptr_val>)   { if (slot_->m_pIntptr) *slot_->m_pIntptr = val.value; }
        else if constexpr (std::is_same_v<T, ptr_val>)       { if (slot_->m_pUintptr) *slot_->m_pUintptr = val.value; }
        else if constexpr (std::is_same_v<T, std::string>) {
            if (slot_->m_ppText) {
                host::free(*slot_->m_ppText);
                *slot_->m_ppText = host::clone_text(val);
            }
        }
        else if constexpr (std::is_same_v<T, bytes>) {
            if (slot_->m_ppBin) {
                host::free(*slot_->m_ppBin);
                *slot_->m_ppBin = host::clone_bin(val);
            }
        }
        else if constexpr (std::is_same_v<T, abi::hjson_t>) {
            if (slot_->m_ppJson && *slot_->m_ppJson && val != *slot_->m_ppJson) {
                abi::json_box* dst = *slot_->m_ppJson;
                abi::json_handle* new_handle = val ? val->handle : nullptr;
                if (val) {
                    val->handle = nullptr;
                    host::free(val);
                }
                if (dst->handle && dst->handle->vtable) {
                    dst->handle->vtable->release(dst->handle);
                }
                dst->handle = new_handle;
            }
        }
    }

    byref& operator=(const T& val) noexcept { set(val); return *this; }
    operator T() const { return get(); }

private:
    abi::mdata_inf* slot_;
};

// Read-only view over an Easy Language array argument (maps to AS_RECEIVE_ARRAY_DATA)
template<typename T>
class array_view {
public:
    explicit array_view(void* raw) noexcept {
        if (!raw) return;
        const auto* hdr = static_cast<const std::int32_t*>(raw);
        const std::int32_t dims = hdr[0];
        if (dims <= 0 || dims > 16) return;
        std::size_t total = 1;
        for (std::int32_t d = 0; d < dims; ++d) {
            if (hdr[1 + d] <= 0) { total = 0; break; }
            total *= static_cast<std::size_t>(hdr[1 + d]);
        }
        count_ = total;
        data_  = reinterpret_cast<const std::uint8_t*>(hdr + 1 + dims);
    }

    std::size_t size() const noexcept { return count_; }
    bool empty() const noexcept { return count_ == 0; }

    auto operator[](std::size_t i) const noexcept {
        if constexpr (std::is_same_v<T, std::string_view> || std::is_same_v<T, std::string>) {
            const auto* ptrs = reinterpret_cast<const char* const*>(data_);
            return std::string_view(ptrs[i] ? ptrs[i] : "");
        } else if constexpr (std::is_same_v<T, bytes_view> || std::is_same_v<T, bytes>) {
            const auto* ptrs = reinterpret_cast<const abi::byte_t* const*>(data_);
            return bin_to_span(ptrs[i]);
        } else if constexpr (std::is_same_v<T, bool>) {
            const auto* vals = reinterpret_cast<const abi::bool_t*>(data_);
            return vals[i] != 0;
        } else {
            const auto* vals = reinterpret_cast<const T*>(data_);
            return vals[i];
        }
    }

private:
    const std::uint8_t* data_  = nullptr;
    std::size_t         count_ = 0;
};

// Mutable binary span wrapper (for commands like 置字节集内整数 that mutate SDT_BIN in place)
struct mutable_bytes_view {
    std::uint8_t* data_ = nullptr;
    std::size_t   size_ = 0;
    std::uint8_t* data() const noexcept { return data_; }
    std::size_t   size() const noexcept { return size_; }
    bool          empty() const noexcept { return size_ == 0; }
};

// Dynamic _SDT_ALL argument wrapper
class any_arg {
public:
    explicit any_arg(const abi::mdata_inf* slot) noexcept : slot_(slot) {}
    abi::data_type_t type() const noexcept { return slot_ ? slot_->m_dtDataType : abi::sdt_null; }
    bool is_null() const noexcept { return type() == abi::sdt_null; }
    std::int32_t as_int() const noexcept { return slot_ ? slot_->m_int : 0; }
    std::int64_t as_int64() const noexcept { return slot_ ? slot_->m_int64 : 0; }
    std::intptr_t as_intptr() const noexcept { return slot_ ? slot_->m_intptr : 0; }
    std::uintptr_t as_uintptr() const noexcept { return slot_ ? slot_->m_uintptr : 0; }
    std::uintptr_t as_sub_ptr() const noexcept { return slot_ ? slot_->m_dwSubCodeAdr : 0; }
    double as_double() const noexcept { return slot_ ? slot_->m_double : 0.0; }
    bool as_bool() const noexcept { return slot_ ? (slot_->m_bool != 0) : false; }
    std::string_view as_text() const noexcept { return (slot_ && slot_->m_pText) ? std::string_view(slot_->m_pText) : std::string_view{}; }
    bytes_view as_bytes() const noexcept { return slot_ ? bin_to_span(slot_->m_pBin) : bytes_view{}; }
    bool is_json() const noexcept { return (type() & ~abi::dt_is_var) == abi::kJsonDataType; }
    abi::hjson_t as_json() const noexcept { return slot_ ? host::json_from_arg(*slot_) : nullptr; }
    std::string dumps_json(std::int32_t indent = 0) const { return host::json_dumps(as_json(), indent); }
    const abi::mdata_inf* raw() const noexcept { return slot_; }
private:
    const abi::mdata_inf* slot_;
};

// Trailing variadic parameter wrapper (automatically sets CT_ALLOW_APPEND_NEW_ARG).
template<typename T>
class variadic {
public:
    variadic(abi::mdata_inf* begin, std::size_t count) noexcept : begin_(begin), count_(count) {}
    std::size_t size() const noexcept { return count_; }
    bool empty() const noexcept { return count_ == 0; }
    T operator[](std::size_t i) const;
private:
    abi::mdata_inf* begin_;
    std::size_t     count_;
};

// Object pointer wrapper for custom C++ class types bound to Easy Language
// Easy Language stores a single pointer-sized handle (void*) as the object's compound data.
template<typename T>
struct object_box {
    T* ptr = nullptr;
};

template<typename T>
class self {
public:
    explicit self(abi::mdata_inf* slot) noexcept : raw_slot_(slot) {}

    object_box<T>* box() const noexcept {
        return raw_slot_ ? static_cast<object_box<T>*>(raw_slot_->m_pCompoundData) : nullptr;
    }

    T& ensure() const {
        auto* b = box();
        if (!b) throw runtime_error("null object instance");
        if (!b->ptr) b->ptr = new T();
        return *b->ptr;
    }

    T* get() const noexcept {
        auto* b = box();
        return b ? b->ptr : nullptr;
    }

    T* operator->() const { return &ensure(); }
    T& operator*() const  { return ensure(); }

private:
    abi::mdata_inf* raw_slot_;
};

// ============================================================================
// 4b. OS Platform & Conditional-Hide State Helpers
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
// 4c. Compound Parameter, Return Value & Raw Array ABI Helpers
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

// ============================================================================
// 5. Compile-Time Type Traits & Automatic MDATA_INF Marshaller
// ============================================================================
namespace detail {

template<typename T> struct is_optional : std::false_type {};
template<typename T> struct is_optional<std::optional<T>> : std::true_type { using inner = T; };

template<typename T> struct is_byref : std::false_type {};
template<typename T> struct is_byref<byref<T>> : std::true_type { using inner = T; };

template<typename T> struct is_array_view : std::false_type {};
template<typename T> struct is_array_view<array_view<T>> : std::true_type { using inner = T; };

template<typename T> struct is_variadic : std::false_type {};
template<typename T> struct is_variadic<variadic<T>> : std::true_type { using inner = T; };

template<typename T> struct is_vector : std::false_type {};
template<typename T> struct is_vector<std::vector<T>> : std::true_type { using inner = T; };

template<typename T> struct is_self : std::false_type {};
template<typename T> struct is_self<self<T>> : std::true_type { using inner = T; };

template<typename T>
struct scalar_traits {
    static_assert(!std::is_same_v<T, T>, "Unsupported C++ type in edk command signature");
};

template<> struct scalar_traits<void> {
    static constexpr abi::data_type_t sdt = abi::sdt_null;
};
template<> struct scalar_traits<std::uint8_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_byte;
    static std::uint8_t read(const abi::mdata_inf& m) noexcept { return m.m_byte; }
    static void write(abi::mdata_inf& m, std::uint8_t v) noexcept { m.m_byte = v; }
};
template<> struct scalar_traits<std::int16_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_short;
    static std::int16_t read(const abi::mdata_inf& m) noexcept { return m.m_short; }
    static void write(abi::mdata_inf& m, std::int16_t v) noexcept { m.m_short = v; }
};
template<> struct scalar_traits<std::uint16_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_uint16;
    static std::uint16_t read(const abi::mdata_inf& m) noexcept { return m.m_uint16; }
    static void write(abi::mdata_inf& m, std::uint16_t v) noexcept { m.m_uint16 = v; }
};
template<> struct scalar_traits<std::int32_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_int;
    static std::int32_t read(const abi::mdata_inf& m) noexcept { return m.m_int; }
    static void write(abi::mdata_inf& m, std::int32_t v) noexcept { m.m_int = v; }
};
template<> struct scalar_traits<std::uint32_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_uint32;
    static std::uint32_t read(const abi::mdata_inf& m) noexcept { return m.m_uint; }
    static void write(abi::mdata_inf& m, std::uint32_t v) noexcept { m.m_uint = v; }
};
template<> struct scalar_traits<std::int64_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_int64;
    static std::int64_t read(const abi::mdata_inf& m) noexcept { return m.m_int64; }
    static void write(abi::mdata_inf& m, std::int64_t v) noexcept { m.m_int64 = v; }
};
template<> struct scalar_traits<std::uint64_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_uint64;
    static std::uint64_t read(const abi::mdata_inf& m) noexcept { return m.m_uint64; }
    static void write(abi::mdata_inf& m, std::uint64_t v) noexcept { m.m_uint64 = v; }
};
template<> struct scalar_traits<float> {
    static constexpr abi::data_type_t sdt = abi::sdt_float;
    static float read(const abi::mdata_inf& m) noexcept { return m.m_float; }
    static void write(abi::mdata_inf& m, float v) noexcept { m.m_float = v; }
};
template<> struct scalar_traits<double> {
    static constexpr abi::data_type_t sdt = abi::sdt_double;
    static double read(const abi::mdata_inf& m) noexcept { return m.m_double; }
    static void write(abi::mdata_inf& m, double v) noexcept { m.m_double = v; }
};
template<> struct scalar_traits<bool> {
    static constexpr abi::data_type_t sdt = abi::sdt_bool;
    static bool read(const abi::mdata_inf& m) noexcept { return m.m_bool != 0; }
    static void write(abi::mdata_inf& m, bool v) noexcept { m.m_bool = v ? 1 : 0; }
};
template<> struct scalar_traits<date_time> {
    static constexpr abi::data_type_t sdt = abi::sdt_date_time;
    static date_time read(const abi::mdata_inf& m) noexcept { return date_time{ m.m_date }; }
    static void write(abi::mdata_inf& m, date_time v) noexcept { m.m_date = v.value; }
};
template<> struct scalar_traits<const char*> {
    static constexpr abi::data_type_t sdt = abi::sdt_text;
    static const char* read(const abi::mdata_inf& m) noexcept { return m.m_pText ? m.m_pText : ""; }
    static void write(abi::mdata_inf& m, const char* v) noexcept { m.m_pText = host::clone_text(v ? v : ""); }
};
template<> struct scalar_traits<std::string_view> {
    static constexpr abi::data_type_t sdt = abi::sdt_text;
    static std::string_view read(const abi::mdata_inf& m) noexcept { return m.m_pText ? std::string_view(m.m_pText) : std::string_view{}; }
    static void write(abi::mdata_inf& m, std::string_view v) noexcept { m.m_pText = host::clone_text(v); }
};
template<> struct scalar_traits<std::string> {
    static constexpr abi::data_type_t sdt = abi::sdt_text;
    static std::string read(const abi::mdata_inf& m) { return m.m_pText ? std::string(m.m_pText) : std::string{}; }
    static void write(abi::mdata_inf& m, const std::string& v) noexcept { m.m_pText = host::clone_text(v); }
};
template<> struct scalar_traits<bytes_view> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static bytes_view read(const abi::mdata_inf& m) noexcept { return bin_to_span(m.m_pBin); }
    static void write(abi::mdata_inf& m, bytes_view v) noexcept { m.m_pBin = host::clone_bin(v); }
};
template<> struct scalar_traits<bytes> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static bytes read(const abi::mdata_inf& m) {
        auto s = bin_to_span(m.m_pBin);
#if EDK_HAS_RICH_BYTES
        return bytes(s.data(), s.size());
#else
        return bytes(s.begin(), s.end());
#endif
    }
    static void write(abi::mdata_inf& m, const bytes& v) noexcept { m.m_pBin = host::clone_bin(v); }
};
#if EDK_HAS_RICH_BYTES
template<> struct scalar_traits<bytes::view> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static bytes::view read(const abi::mdata_inf& m) noexcept { return bytes::view(bin_to_span(m.m_pBin)); }
    static void write(abi::mdata_inf& m, bytes::view v) noexcept { m.m_pBin = host::clone_bin(std::span<const std::uint8_t>(v)); }
};
#endif
template<> struct scalar_traits<ptr_arg> {
    static constexpr abi::data_type_t sdt = (sizeof(void*) == 8) ? abi::sdt_int64 : abi::sdt_int;
    static ptr_arg read(const abi::mdata_inf& m) noexcept { return ptr_arg{ m.m_uintptr }; }
};
template<> struct scalar_traits<int_ptr_val> {
    static constexpr abi::data_type_t sdt = abi::sdt_int_ptr;
    static int_ptr_val read(const abi::mdata_inf& m) noexcept { return int_ptr_val{ m.m_intptr }; }
    static void write(abi::mdata_inf& m, int_ptr_val v) noexcept { m.m_intptr = v.value; }
};
template<> struct scalar_traits<ptr_val> {
    static constexpr abi::data_type_t sdt = abi::sdt_ptr;
    static ptr_val read(const abi::mdata_inf& m) noexcept { return ptr_val{ m.m_uintptr }; }
    static void write(abi::mdata_inf& m, ptr_val v) noexcept { m.m_uintptr = v.value; }
};
template<> struct scalar_traits<mutable_bytes_view> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static mutable_bytes_view read(const abi::mdata_inf& m) noexcept {
        if (!m.m_pBin) return {};
        std::int32_t len = 0;
        std::memcpy(&len, m.m_pBin + 4, 4);
        if (len <= 0) return {};
        return { m.m_pBin + 8, static_cast<std::size_t>(len) };
    }
    static void write(abi::mdata_inf& m, mutable_bytes_view v) noexcept {
        m.m_pBin = host::clone_bin(bytes_view(v.data(), v.size()));
    }
};
template<> struct scalar_traits<abi::hjson_t> {
    static constexpr abi::data_type_t sdt = abi::kJsonDataType;
    static abi::hjson_t read(const abi::mdata_inf& m) noexcept {
        return ((m.m_dtDataType & abi::dt_is_var) != 0 && m.m_ppJson) ? *m.m_ppJson : m.m_pJson;
    }
    static void write(abi::mdata_inf& m, abi::hjson_t v) noexcept {
        m.m_pJson = v;
        m.m_dtDataType = abi::kJsonDataType;
    }
};
template<> struct scalar_traits<any_arg> {
    static constexpr abi::data_type_t sdt = abi::sdt_all;
    static any_arg read(const abi::mdata_inf& m) noexcept { return any_arg(&m); }
};

// Argument metadata inference
template<typename Param>
struct param_traits {
    using decayed = std::decay_t<Param>;

    static consteval abi::data_type_t sdt() {
        if constexpr (is_optional<decayed>::value)        return param_traits<typename is_optional<decayed>::inner>::sdt();
        else if constexpr (is_byref<decayed>::value)      return scalar_traits<typename is_byref<decayed>::inner>::sdt;
        else if constexpr (is_array_view<decayed>::value) return scalar_traits<typename is_array_view<decayed>::inner>::sdt;
        else if constexpr (is_variadic<decayed>::value)   return param_traits<typename is_variadic<decayed>::inner>::sdt();
        else                                              return scalar_traits<decayed>::sdt;
    }

    static consteval abi::dword_t state_flags() {
        if constexpr (is_optional<decayed>::value)        return abi::as_default_value_is_empty | param_traits<typename is_optional<decayed>::inner>::state_flags();
        else if constexpr (is_byref<decayed>::value)      return abi::as_receive_var;
        else if constexpr (is_array_view<decayed>::value) return abi::as_receive_array_data;
        else if constexpr (is_variadic<decayed>::value)   return param_traits<typename is_variadic<decayed>::inner>::state_flags();
        else                                              return abi::as_none;
    }

    static decayed unpack(abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) {
        if constexpr (is_variadic<decayed>::value) {
            const std::size_t rem = (idx < argc) ? static_cast<std::size_t>(argc - idx) : 0;
            return decayed(rem ? (args + idx) : nullptr, rem);
        } else if constexpr (is_optional<decayed>::value) {
            if (idx >= argc || !args || args[idx].m_dtDataType == abi::sdt_null)
                return std::nullopt;
            return param_traits<typename is_optional<decayed>::inner>::unpack(args, argc, idx);
        } else if constexpr (is_byref<decayed>::value) {
            return decayed((idx < argc && args) ? (args + idx) : nullptr);
        } else if constexpr (is_array_view<decayed>::value) {
            return decayed((idx < argc && args) ? args[idx].m_pAryData : nullptr);
        } else if constexpr (std::is_same_v<decayed, any_arg>) {
            return any_arg((idx < argc && args) ? &args[idx] : nullptr);
        } else {
            if (idx >= argc || !args) {
                abi::mdata_inf zero{};
                return scalar_traits<decayed>::read(zero);
            }
            return scalar_traits<decayed>::read(args[idx]);
        }
    }
};

// Return type metadata inference & writer
template<typename Ret>
struct return_traits;

template<>
struct return_traits<void> {
    static constexpr bool returns_array = false;
    static consteval abi::data_type_t sdt() { return abi::sdt_null; }
    static consteval abi::word_t cmd_flags() { return abi::ct_none; }
};

template<typename Ret>
struct return_traits {
    using decayed = std::decay_t<Ret>;
    static constexpr bool returns_array = is_vector<decayed>::value && !std::is_same_v<decayed, bytes>;

    static consteval abi::data_type_t sdt() {
        if constexpr (returns_array) return scalar_traits<typename is_vector<decayed>::inner>::sdt;
        else                         return scalar_traits<decayed>::sdt;
    }

    static consteval abi::word_t cmd_flags() {
        return returns_array ? abi::ct_return_ary : abi::ct_none;
    }

    static void write(abi::mdata_inf& out, const decayed& val) noexcept {
        if constexpr (!returns_array) {
            scalar_traits<decayed>::write(out, val);
        } else {
            using elem = typename is_vector<decayed>::inner;
            constexpr auto element_type = scalar_traits<elem>::sdt;
            static_assert(element_type != abi::sdt_all, "Easy Language return arrays need a fixed element type");
            constexpr bool pointer_items = element_type == abi::sdt_text || element_type == abi::sdt_bin;
            using item_pointer = std::conditional_t<element_type == abi::sdt_text, char*, abi::byte_t*>;
            const std::size_t elem_size = []() constexpr -> std::size_t {
                if constexpr (pointer_items) return sizeof(item_pointer);
                else if constexpr (element_type == abi::sdt_bool) return sizeof(abi::bool_t);
                else return sizeof(elem);
            }();
            constexpr std::size_t header_size = 2 * sizeof(std::int32_t);
            const std::size_t count = val.size();
            out.m_pAryData = nullptr;
            if (count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
                count > ((std::numeric_limits<std::size_t>::max)() - header_size) / elem_size) {
                host::report_error("array result exceeds the ABI size limit");
                return;
            }
            auto* raw = static_cast<abi::byte_t*>(host::alloc(header_size + count * elem_size));
            if (!raw) return;
            const std::int32_t dims = 1;
            const auto length = static_cast<std::int32_t>(count);
            std::memcpy(raw, &dims, sizeof(dims));
            std::memcpy(raw + sizeof(dims), &length, sizeof(length));
            auto* items = raw + header_size;
            if constexpr (pointer_items) {
                auto* dst = reinterpret_cast<item_pointer*>(items);
                for (std::size_t i = 0; i < count; ++i) {
                    abi::mdata_inf item{};
                    scalar_traits<elem>::write(item, val[i]);
                    if constexpr (element_type == abi::sdt_text) dst[i] = item.m_pText;
                    else dst[i] = item.m_pBin;
                    if (!dst[i]) {
                        for (std::size_t j = 0; j < i; ++j) host::free(dst[j]);
                        host::free(raw);
                        return;
                    }
                }
            } else if constexpr (element_type == abi::sdt_bool) {
                auto* dst = reinterpret_cast<abi::bool_t*>(items);
                for (std::size_t i = 0; i < count; ++i) dst[i] = val[i] ? 1 : 0;
            } else if (count > 0) {
                std::memcpy(items, val.data(), count * elem_size);
            }
            out.m_pAryData = raw;
        }
    }
};

// Function signature decomposition
template<typename... Args> struct first_arg_is_self : std::false_type {};
template<typename First, typename... Rest>
struct first_arg_is_self<First, Rest...> : is_self<std::decay_t<First>> {};

template<typename... Args> struct last_arg_is_variadic : std::false_type {};
template<typename Last>
struct last_arg_is_variadic<Last> : is_variadic<std::decay_t<Last>> {};
template<typename First, typename Second, typename... Rest>
struct last_arg_is_variadic<First, Second, Rest...> : last_arg_is_variadic<Second, Rest...> {};

template<typename Fn> struct fn_traits;

template<typename R, typename... Args>
struct fn_traits<R(*)(Args...)> {
    using ret_t   = R;
    using args_t  = std::tuple<Args...>;
    static constexpr std::size_t raw_arity = sizeof...(Args);

    static constexpr bool is_method = first_arg_is_self<Args...>::value;

    // Visible Easy Language argument count (excludes implicit `self<T>` receiver)
    static constexpr std::size_t visible_arity = is_method ? (raw_arity - 1) : raw_arity;

    static constexpr bool has_variadic = last_arg_is_variadic<Args...>::value;

    static consteval abi::data_type_t ret_sdt()   { return return_traits<R>::sdt(); }
    static consteval abi::word_t      cmd_flags() {
        return static_cast<abi::word_t>(return_traits<R>::cmd_flags() | (has_variadic ? abi::ct_allow_append_arg : abi::ct_none));
    }

    template<std::size_t VisIdx>
    static consteval abi::data_type_t visible_arg_sdt() {
        using P = std::tuple_element_t<VisIdx + (is_method ? 1 : 0), args_t>;
        return param_traits<P>::sdt();
    }

    template<std::size_t VisIdx>
    static consteval abi::dword_t visible_arg_flags() {
        using P = std::tuple_element_t<VisIdx + (is_method ? 1 : 0), args_t>;
        return param_traits<P>::state_flags();
    }
};

template<auto Fn>
void invoke_thunk(abi::mdata_inf* pRetData, std::int32_t nArgCount, abi::mdata_inf* pArgInf) noexcept {
    using traits = fn_traits<decltype(+Fn)>;
    try {
        auto call_impl = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            auto unpack_one = [&]<std::size_t I>() {
                using P = std::decay_t<std::tuple_element_t<I, typename traits::args_t>>;
                if constexpr (I == 0 && traits::is_method) {
                    return P(pArgInf); // arg[0] is the object compound data
                } else {
                    return param_traits<P>::unpack(pArgInf, nArgCount, static_cast<std::int32_t>(I));
                }
            };
            if constexpr (std::is_void_v<typename traits::ret_t>) {
                Fn(unpack_one.template operator()<Is>()...);
            } else {
                auto result = Fn(unpack_one.template operator()<Is>()...);
                if (pRetData)
                    return_traits<typename traits::ret_t>::write(*pRetData, result);
            }
        };
        call_impl(std::make_index_sequence<traits::raw_arity>{});
    } catch (const std::exception& e) {
        host::report_error(e.what());
    } catch (...) {
        host::report_error("unhandled C++ exception in support library command");
    }
}

// Built-in object lifecycle thunks (construct / copy / free) for custom C++ classes
template<typename T>
void obj_construct_thunk(abi::mdata_inf*, std::int32_t nArgCount, abi::mdata_inf* pArgInf) noexcept {
    if (nArgCount >= 1 && pArgInf && pArgInf[0].m_pCompoundData) {
        auto* box = static_cast<object_box<T>*>(pArgInf[0].m_pCompoundData);
        box->ptr = nullptr;
        try {
            box->ptr = new T();
        } catch (const std::exception& e) {
            host::report_error(e.what());
        } catch (...) {
            host::report_error("unhandled C++ exception in object constructor");
        }
    }
}

template<typename T>
void obj_copy_thunk(abi::mdata_inf*, std::int32_t nArgCount, abi::mdata_inf* pArgInf) noexcept {
    if (nArgCount >= 2 && pArgInf && pArgInf[0].m_pCompoundData) {
        auto* dst = static_cast<object_box<T>*>(pArgInf[0].m_pCompoundData);
        const auto* src = static_cast<const object_box<T>*>(pArgInf[1].m_pCompoundData);
        // Easy Language CT_IS_OBJ_COPY_CMD ABI guarantees dst is uninitialized (already freed);
        // initialize dst->ptr = nullptr first so a throwing copy leaves dst safely destructible.
        dst->ptr = nullptr;
        try {
            if (src && src->ptr)
                dst->ptr = new T(*src->ptr);
            else
                dst->ptr = new T();
        } catch (const std::exception& e) {
            host::report_error(e.what());
        } catch (...) {
            host::report_error("unhandled C++ exception in object copy constructor");
        }
    }
}

template<typename T>
void obj_free_thunk(abi::mdata_inf*, std::int32_t nArgCount, abi::mdata_inf* pArgInf) noexcept {
    if (nArgCount >= 1 && pArgInf && pArgInf[0].m_pCompoundData) {
        auto* box = static_cast<object_box<T>*>(pArgInf[0].m_pCompoundData);
        delete box->ptr;
        box->ptr = nullptr;
    }
}

template<typename Hook>
inline abi::notify_ret_t dispatch_user_notify(Hook&& hook, abi::NotifyLib msg, abi::notify_param_t p1, abi::notify_param_t p2) {
    if constexpr (!std::is_same_v<std::decay_t<Hook>, std::nullptr_t>) {
        return hook(msg, p1, p2);
    } else {
        return abi::nr_ok;
    }
}

} // namespace detail

template<typename T>
T variadic<T>::operator[](std::size_t i) const {
    return detail::param_traits<T>::unpack(begin_, static_cast<std::int32_t>(count_), static_cast<std::int32_t>(i));
}

// ============================================================================
// 6. Compile-Time Declarative Builders
// ============================================================================

struct arg_desc {
    const char*   name        = "";
    const char*   explain     = "";
    abi::dword_t  extra_flags = 0u;
    std::intptr_t def_val     = 0;
    bool          has_default = false;
};

inline constexpr arg_desc arg(const char* name, const char* explain = "", abi::dword_t extra_flags = 0u) noexcept {
    return arg_desc{ name, explain, extra_flags, 0, false };
}

inline constexpr arg_desc arg(const char* name, const char* explain, abi::dword_t extra_flags, std::intptr_t def_val) noexcept {
    return arg_desc{ name, explain, extra_flags, def_val, true };
}

inline constexpr arg_desc arg(const char* name, const char* explain, abi::ArgState extra_flags) noexcept {
    return arg_desc{ name, explain, abi::Raw(extra_flags), 0, false };
}

inline constexpr arg_desc arg(const char* name, const char* explain, abi::ArgState extra_flags, std::intptr_t def_val) noexcept {
    return arg_desc{ name, explain, abi::Raw(extra_flags), def_val, true };
}

template<typename... Ts>
consteval std::array<arg_desc, sizeof...(Ts)> make_arg_desc_array(Ts... xs) noexcept {
    return { xs... };
}

template<auto Fn, std::size_t N>
consteval std::array<abi::arg_info, (N > 0 ? N : 1)> make_arg_infos(const std::array<arg_desc, N>& descs) {
    using traits = detail::fn_traits<decltype(+Fn)>;
    static_assert(N == traits::visible_arity,
        "EDK_CMD argument descriptor count does NOT match C++ function parameter count!");
    std::array<abi::arg_info, (N > 0 ? N : 1)> out{};
    if constexpr (N > 0) {
        [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            (([&]() {
                const abi::dword_t base_flags = traits::template visible_arg_flags<Is>() | descs[Is].extra_flags;
                const abi::dword_t final_flags = descs[Is].has_default
                    ? ((base_flags & ~abi::as_default_value_is_empty) | abi::as_has_default_value)
                    : base_flags;
                out[Is] = abi::arg_info{
                    descs[Is].name,
                    descs[Is].explain,
                    0,
                    0,
                    traits::template visible_arg_sdt<Is>(),
                    descs[Is].def_val,
                    static_cast<abi::ArgState>(final_flags)
                };
            }()), ...);
        }(std::make_index_sequence<N>{});
    }
    return out;
}

template<auto Fn>
consteval abi::cmd_info make_cmd_info(
    const char* name,
    const char* eg_name,
    const char* explain,
    std::int16_t category,
    const abi::arg_info* args_ptr,
    std::int32_t arg_count,
    abi::word_t extra_flags = 0u,
    abi::level lvl = abi::level::simple,
    abi::dword_t os = abi::os_win)
{
    using traits = detail::fn_traits<decltype(+Fn)>;
    return abi::cmd_info{
        name,
        eg_name,
        explain,
        category,
        static_cast<abi::CommandState>(abi::cmd_os(os) | traits::cmd_flags() | extra_flags),
        traits::ret_sdt(),
        0,
        lvl,
        0,
        0,
        arg_count,
        arg_count > 0 ? args_ptr : nullptr
    };
}

// Typed imports keep their original display names, state bits and level.
struct command_desc {
    const char* name;
    const char* english_name;
    const char* explain;
    std::int16_t category;
    abi::CommandState state = abi::CommandState::None;
    abi::level level = abi::level::simple;
};

template<auto Fn>
consteval abi::cmd_info make_cmd_info(const command_desc& desc, const abi::arg_info* args_ptr) {
    using traits = detail::fn_traits<decltype(+Fn)>;
    auto info = make_cmd_info<Fn>(desc.name, desc.english_name, desc.explain, desc.category,
        args_ptr, static_cast<std::int32_t>(traits::visible_arity), 0u, desc.level, 0u);
    info.m_wState = desc.state;
    return info;
}

// Constant builders
inline constexpr abi::lib_const_info const_num(const char* name, const char* eg_name, double value, const char* explain = "") noexcept {
    return abi::lib_const_info{ name, eg_name, explain, 1, abi::ConstType::Num, nullptr, value };
}
inline constexpr abi::lib_const_info const_bool(const char* name, const char* eg_name, bool value, const char* explain = "") noexcept {
    return abi::lib_const_info{ name, eg_name, explain, 1, abi::ConstType::Bool, nullptr, value ? 1.0 : 0.0 };
}
inline constexpr abi::lib_const_info const_text(const char* name, const char* eg_name, const char* value, const char* explain = "") noexcept {
    return abi::lib_const_info{ name, eg_name, explain, 1, abi::ConstType::Text, value, 0.0 };
}

// Enum member builder
inline constexpr abi::lib_data_type_element enum_item(const char* name, const char* eg_name, std::int32_t value, const char* explain = "") noexcept {
    return abi::lib_data_type_element{ abi::sdt_int, nullptr, name, eg_name, explain, abi::ElementState::HasDefaultValue, value };
}

// Single pointer-sized hidden handle member for C++ class data types
inline constexpr abi::lib_data_type_element object_handle_element = {
    sizeof(void*) == 8 ? abi::sdt_int64 : abi::sdt_int,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    abi::ElementState::None,
    0
};

// Compile-time category table builder:
// Automatically prefixes each category with "0000" (bitmap index) and ends with "\0\0".
template<std::size_t BufSize>
struct category_table {
    std::int32_t           count = 0;
    std::array<char, BufSize> szz{};
    constexpr const char* data() const noexcept { return szz.data(); }
};

template<std::size_t... Ns>
consteval auto categories(const char (&... names)[Ns]) {
    // Each entry: 4 chars ("0000") + (N - 1) name chars + 1 NUL; plus 1 final NUL.
    constexpr std::size_t total = ((4 + (Ns - 1) + 1) + ... + 1);
    category_table<total> out{};
    out.count = static_cast<std::int32_t>(sizeof...(Ns));
    std::size_t pos = 0;
    auto append_one = [&]<std::size_t N>(const char (&s)[N]) {
        out.szz[pos++] = '0';
        out.szz[pos++] = '0';
        out.szz[pos++] = '0';
        out.szz[pos++] = '0';
        for (std::size_t i = 0; i < N - 1; ++i)
            out.szz[pos++] = s[i];
        out.szz[pos++] = '\0';
    };
    (append_one(names), ...);
    out.szz[pos++] = '\0';
    return out;
}

// Single command slot (info + function pointer + static-link symbol name)
struct cmd_slot {
    abi::cmd_info          info;
    abi::pfn_execute_cmd_t func;
    const char*            symbol;
};

namespace detail {
consteval bool cstr_eq(const char* a, const char* b) noexcept {
    if (!a || !b) return a == b;
    while (*a && *b) {
        if (*a != *b) return false;
        ++a; ++b;
    }
    return *a == *b;
}
} // namespace detail

template<std::size_t N>
struct cmd_table_t {
    std::array<abi::cmd_info, N>          infos;
    std::array<abi::pfn_execute_cmd_t, N> funcs;
    std::array<const char*, N>            syms;
    static constexpr std::int32_t         count = static_cast<std::int32_t>(N);

    consteval std::int32_t index_of(const char* sym) const {
        for (std::size_t i = 0; i < N; ++i) {
            if (detail::cstr_eq(syms[i], sym))
                return static_cast<std::int32_t>(i);
        }
        // Triggers a compile-time error in consteval context if symbol not found!
        throw "edk::cmd_table_t::index_of: command symbol not found in table";
    }

    template<typename... Syms>
    consteval std::array<std::int32_t, sizeof...(Syms)> indices_of(Syms... names) const {
        return { index_of(names)... };
    }
};

template<typename... Slots>
consteval auto cmd_table(Slots... slots) {
    constexpr std::size_t N = sizeof...(Slots);
    cmd_table_t<N> table{
        { slots.info... },
        { slots.func... },
        { slots.symbol... }
    };
    // Compile-time duplicate symbol guard!
    for (std::size_t i = 0; i < N; ++i) {
        for (std::size_t j = i + 1; j < N; ++j) {
            if (detail::cstr_eq(table.syms[i], table.syms[j]))
                throw "edk::cmd_table: duplicate command symbol detected!";
        }
    }
    return table;
}

// Helper: build an enum data type descriptor
template<std::size_t N>
consteval abi::lib_data_type_info enum_type(
    const char* name,
    const char* eg_name,
    const char* explain,
    const std::array<abi::lib_data_type_element, N>& items,
    abi::dword_t os = abi::os_win) noexcept
{
    return abi::lib_data_type_info{
        name, eg_name, explain,
        0, nullptr,
        static_cast<abi::DataTypeState>(abi::dt_os(os)) | abi::DataTypeState::Enum,
        0, 0, nullptr, 0, nullptr, nullptr,
        static_cast<std::int32_t>(N), items.data()
    };
}

// Helper: build a C++ class data type descriptor (with single handle element + member method indices)
template<std::size_t N>
consteval abi::lib_data_type_info class_type(
    const char* name,
    const char* eg_name,
    const char* explain,
    const std::array<std::int32_t, N>& method_indices,
    abi::dword_t os = abi::os_win) noexcept
{
    return abi::lib_data_type_info{
        name, eg_name, explain,
        static_cast<std::int32_t>(N), N ? method_indices.data() : nullptr,
        static_cast<abi::DataTypeState>(abi::dt_os(os)),
        0, 0, nullptr, 0, nullptr, nullptr,
        1, &object_handle_element
    };
}

namespace detail {

constexpr abi::cmd_info class_lifecycle_info(const char* name, const char* symbol,
                                            abi::CommandState state,
                                            const abi::arg_info* copy_arg) noexcept {
    return {name, symbol, "", -1,
            abi::cmd_os(abi::OsFlag::Windows) | abi::CommandState::Hidden | state,
            abi::sdt_null, 0, abi::level::simple, 0, 0, copy_arg ? 1 : 0, copy_arg};
}

} // namespace detail

// Library configuration descriptor
struct library_meta {
    const char*  name          = "";
    const char*  guid          = "";
    const char*  explain       = "";
    lang         language      = lang::utf8;
    std::int32_t major_ver     = 1;
    std::int32_t minor_ver     = 0;
    std::int32_t build_num     = 1;
    abi::dword_t os            = abi::os_win;
    abi::dword_t flags         = abi::lbs_none;
    const char*  author        = "";
    const char*  email         = "";
    const char*  homepage      = "";
    const char*  other         = "";
    const char*  depend_libs   = nullptr; // double-NUL terminated for static link
};

} // namespace edk

// ============================================================================
// 7. Declarative Registration Macros (Dynamic .fne & Static _static.lib)
// ============================================================================
#define EDK_PP_CAT_I(a, b) a##b
#define EDK_PP_CAT(a, b)   EDK_PP_CAT_I(a, b)
#define EDK_PP_STR_I(x)    #x
#define EDK_PP_STR(x)      EDK_PP_STR_I(x)

#define EDK_DETAIL_CMD_ENTRY(C_SYMBOL, ...)                                                           \
    extern "C" void EDK_CDECL C_SYMBOL(                                                               \
        ::edk::abi::mdata_inf* pRetData, std::int32_t nArgCount, ::edk::abi::mdata_inf* pArgInf) {      \
        (__VA_ARGS__)(pRetData, nArgCount, pArgInf);                                                   \
    }

// Declare one exported C command thunk + compile-time slot with explicit OS mask.
#define EDK_CMD_OS(LIB_STEM, OS_MASK, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, ...)                          \
    EDK_DETAIL_CMD_ENTRY(EDK_PP_CAT(LIB_STEM, _##CPP_FN), ::edk::detail::invoke_thunk<&CPP_FN>)         \
    namespace edk_cmd_meta_##LIB_STEM {                                                                 \
        inline constexpr auto EDK_PP_CAT(descs_, CPP_FN) =                                              \
            ::edk::make_arg_desc_array(__VA_ARGS__);                                                    \
        inline constexpr auto EDK_PP_CAT(args_, CPP_FN) =                                               \
            ::edk::make_arg_infos<&CPP_FN>(EDK_PP_CAT(descs_, CPP_FN));                                 \
        inline constexpr ::edk::cmd_slot EDK_PP_CAT(slot_, CPP_FN) = {                                  \
            ::edk::make_cmd_info<&CPP_FN>(                                                              \
                CN_NAME,                                                                                \
                EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##CPP_FN)),                                            \
                EXPLAIN,                                                                                \
                static_cast<std::int16_t>(CATEGORY),                                                    \
                EDK_PP_CAT(args_, CPP_FN).data(),                                                       \
                static_cast<std::int32_t>(                                                              \
                    ::edk::detail::fn_traits<decltype(&CPP_FN)>::visible_arity),                        \
                ::edk::abi::ct_none,                                                                    \
                ::edk::abi::level::simple,                                                              \
                (OS_MASK)),                                                                             \
            &EDK_PP_CAT(LIB_STEM, _##CPP_FN),                                                           \
            EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##CPP_FN))                                                 \
        };                                                                                              \
    }

// Declare one exported C command thunk + compile-time slot (default OS_WIN).
#define EDK_CMD(LIB_STEM, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, ...)                                      \
    EDK_CMD_OS(LIB_STEM, ::edk::abi::os_win, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, __VA_ARGS__)

// Declare an object member method (category automatically -1).
#define EDK_METHOD(LIB_STEM, CPP_FN, CN_NAME, EXPLAIN, ...)                                             \
    EDK_CMD(LIB_STEM, CPP_FN, CN_NAME, EXPLAIN, -1, __VA_ARGS__)

// Declare a hidden tombstone command slot to retire an obsolete command without shifting later indices.
#define EDK_TOMBSTONE(LIB_STEM, TAG)                                                                    \
    extern "C" void EDK_CDECL EDK_PP_CAT(LIB_STEM, _##TAG)(                                             \
        ::edk::abi::mdata_inf*, std::int32_t, ::edk::abi::mdata_inf*) {}                                \
    namespace edk_cmd_meta_##LIB_STEM {                                                                 \
        inline constexpr ::edk::cmd_slot EDK_PP_CAT(slot_, TAG) = {                                     \
            { "_retired_" #TAG, EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##TAG)), "", 1,                        \
              static_cast<::edk::abi::CommandState>(::edk::abi::cmd_os(::edk::abi::os_win)) |           \
                  ::edk::abi::CommandState::Hidden | ::edk::abi::CommandState::Error,                   \
              ::edk::abi::sdt_null, 0, ::edk::abi::level::simple, 0, 0, 0, nullptr },                   \
            &EDK_PP_CAT(LIB_STEM, _##TAG),                                                              \
            EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##TAG))                                                    \
        };                                                                                              \
    }

// Build one lifecycle thunk and its command slot for both registration styles.
#define EDK_DETAIL_CLASS_LIFECYCLE_SLOT(LIB_STEM, ID, CPP_CLASS, THUNK, NAME, STATE, COPY_ARG)          \
    EDK_DETAIL_CMD_ENTRY(EDK_PP_CAT(LIB_STEM, _##ID), ::edk::detail::THUNK<CPP_CLASS>)                   \
    namespace edk_cmd_meta_##LIB_STEM {                                                                \
        inline constexpr ::edk::cmd_slot EDK_PP_CAT(slot_, ID) = {                                      \
            ::edk::detail::class_lifecycle_info(NAME, EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##ID)),          \
                ::edk::abi::CommandState::STATE, COPY_ARG),                                            \
            &EDK_PP_CAT(LIB_STEM, _##ID), EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##ID))                       \
        };                                                                                            \
    }

#define EDK_DETAIL_CLASS_CTOR(LIB_STEM, TYPE_TAG, CPP_CLASS)                                           \
    EDK_DETAIL_CLASS_LIFECYCLE_SLOT(LIB_STEM, TYPE_TAG##_ctor, CPP_CLASS, obj_construct_thunk,           \
        "构造", ObjectConstruct, nullptr)

#define EDK_DETAIL_CLASS_COPY(LIB_STEM, TYPE_TAG, CPP_CLASS, LOCAL_TYPE_INDEX)                          \
    namespace edk_cmd_meta_##LIB_STEM {                                                                \
        inline constexpr ::edk::abi::arg_info EDK_PP_CAT(copy_arg_, TYPE_TAG)[1] = {{                   \
            "源对象", "被复制的源对象", 0, 0, ::edk::abi::local_type(LOCAL_TYPE_INDEX),                 \
            0, ::edk::abi::ArgState::None                                                             \
        }};                                                                                           \
    }                                                                                                 \
    EDK_DETAIL_CLASS_LIFECYCLE_SLOT(LIB_STEM, TYPE_TAG##_copy, CPP_CLASS, obj_copy_thunk,                \
        "复制", ObjectCopy, EDK_PP_CAT(copy_arg_, TYPE_TAG))

#define EDK_DETAIL_CLASS_DTOR(LIB_STEM, TYPE_TAG, CPP_CLASS)                                           \
    EDK_DETAIL_CLASS_LIFECYCLE_SLOT(LIB_STEM, TYPE_TAG##_dtor, CPP_CLASS, obj_free_thunk,                 \
        "析构", ObjectFree, nullptr)

// Declare all lifecycle commands for an explicit command table.
#define EDK_CLASS_LIFECYCLE(LIB_STEM, TYPE_TAG, CPP_CLASS, LOCAL_TYPE_INDEX)                            \
    EDK_DETAIL_CLASS_CTOR(LIB_STEM, TYPE_TAG, CPP_CLASS)                                                \
    EDK_DETAIL_CLASS_COPY(LIB_STEM, TYPE_TAG, CPP_CLASS, LOCAL_TYPE_INDEX)                              \
    EDK_DETAIL_CLASS_DTOR(LIB_STEM, TYPE_TAG, CPP_CLASS)

// Reference helpers for building `edk::cmd_table(...)` and `kCmds.indices_of(...)`
#define EDK_SLOT(LIB_STEM, ID)        ::edk_cmd_meta_##LIB_STEM::EDK_PP_CAT(slot_, ID)
#define EDK_CLASS_SLOTS(LIB_STEM, T)  EDK_SLOT(LIB_STEM, T##_ctor), EDK_SLOT(LIB_STEM, T##_copy), EDK_SLOT(LIB_STEM, T##_dtor)
#define EDK_SYM(LIB_STEM, ID)         EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##ID))

// Export the library (defines GetNewInf, ProcessNotifyLib, and static-link tables).
#define EDK_EXPORT_LIBRARY(LIB_STEM, META, CATS, CMD_TABLE, TYPES_ARR, CONSTS_ARR, USER_NOTIFY_HOOK)    \
    extern "C" ::edk::abi::notify_ret_t EDK_WINAPI EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)(             \
        ::edk::abi::NotifyLib nMsg, ::edk::abi::notify_param_t dwParam1, ::edk::abi::notify_param_t dwParam2) { \
        switch (nMsg) {                                                                                 \
        case ::edk::abi::NotifyLib::SysNotifyFunction:                                                  \
            ::edk::host::set_notify_sys(reinterpret_cast<::edk::abi::pfn_notify_sys_t>(dwParam1));      \
            return ::edk::abi::nr_ok;                                                                   \
        case ::edk::abi::NotifyLib::GetCmdFuncNames:                                                    \
            return reinterpret_cast<::edk::abi::notify_ret_t>((CMD_TABLE).syms.data());                 \
        case ::edk::abi::NotifyLib::GetNotifyLibFuncName:                                               \
            return reinterpret_cast<::edk::abi::notify_ret_t>(                                          \
                EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)));                                   \
        case ::edk::abi::NotifyLib::GetDependentLibs:                                                   \
            return reinterpret_cast<::edk::abi::notify_ret_t>((META).depend_libs);                      \
        default:                                                                                        \
            return ::edk::detail::dispatch_user_notify((USER_NOTIFY_HOOK), nMsg, dwParam1, dwParam2);   \
        }                                                                                               \
    }                                                                                                   \
    static ::edk::abi::lib_info EDK_PP_CAT(g_lib_info_, LIB_STEM) = {                                   \
        ::edk::abi::lib_format_ver,                                                                     \
        (META).guid,                                                                                    \
        (META).major_ver,                                                                               \
        (META).minor_ver,                                                                               \
        (META).build_num,                                                                               \
        3, 6, 3, 6,                                                                                     \
        (META).name,                                                                                    \
        (META).language,                                                                                \
        (META).explain,                                                                                 \
        static_cast<::edk::abi::LibState>(::edk::abi::lib_os((META).os) | (META).flags),                \
        (META).author, "", "", "", "", (META).email, (META).homepage, (META).other,                     \
        static_cast<std::int32_t>((TYPES_ARR).size()),                                                  \
        (TYPES_ARR).empty() ? nullptr : (TYPES_ARR).data(),                                             \
        (CATS).count,                                                                                   \
        (CATS).data(),                                                                                  \
        (CMD_TABLE).count,                                                                              \
        (CMD_TABLE).infos.data(),                                                                       \
        (CMD_TABLE).funcs.data(),                                                                       \
        nullptr, nullptr,                                                                               \
        &EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib),                                                       \
        nullptr, nullptr,                                                                               \
        static_cast<std::int32_t>((CONSTS_ARR).size()),                                                 \
        (CONSTS_ARR).empty() ? nullptr : (CONSTS_ARR).data(),                                           \
        nullptr                                                                                         \
    };                                                                                                  \
    EDK_DEFINE_GETNEWINF_IMPL(LIB_STEM)

#ifdef __E_STATIC_LIB
#define EDK_DEFINE_GETNEWINF_IMPL(LIB_STEM)
#elif defined(_MSC_VER) && !defined(_WIN64)
#define EDK_DEFINE_GETNEWINF_IMPL(LIB_STEM)                                                             \
    __pragma(comment(linker, "/EXPORT:GetNewInf=_GetNewInf@0"))                                         \
    extern "C" ::edk::abi::lib_info* EDK_WINAPI GetNewInf() {                                           \
        return &EDK_PP_CAT(g_lib_info_, LIB_STEM);                                                      \
    }
#else
#define EDK_DEFINE_GETNEWINF_IMPL(LIB_STEM)                                                             \
    extern "C" EDK_EXPORT ::edk::abi::lib_info* EDK_WINAPI GetNewInf() {                                \
        return &EDK_PP_CAT(g_lib_info_, LIB_STEM);                                                      \
    }
#endif


// 分文件链接段自动收集：每个命令/类型/常量用固定 0-based 槽位号，在首次 GetNewInf() 时惰性组装。
// 重复槽位在链接期报错（LNK2005），删除文件后的空槽填充隐藏占位项；静态构建省略元数据段以支持按文件裁剪。

#if defined(_MSC_VER)
#pragma section(".edkc$a", read)
#pragma section(".edkc$m", read)
#pragma section(".edkc$z", read)
#pragma section(".edkt$a", read)
#pragma section(".edkt$m", read)
#pragma section(".edkt$z", read)
#pragma section(".edkk$a", read)
#pragma section(".edkk$m", read)
#pragma section(".edkk$z", read)
#define EDK_SEC_CMD_BEGIN __declspec(allocate(".edkc$a"))
#define EDK_SEC_CMD_ITEM  __declspec(allocate(".edkc$m"))
#define EDK_SEC_CMD_END   __declspec(allocate(".edkc$z"))
#define EDK_SEC_TYP_BEGIN __declspec(allocate(".edkt$a"))
#define EDK_SEC_TYP_ITEM  __declspec(allocate(".edkt$m"))
#define EDK_SEC_TYP_END   __declspec(allocate(".edkt$z"))
#define EDK_SEC_CST_BEGIN __declspec(allocate(".edkk$a"))
#define EDK_SEC_CST_ITEM  __declspec(allocate(".edkk$m"))
#define EDK_SEC_CST_END   __declspec(allocate(".edkk$z"))
#if !defined(_WIN64)
#define EDK_KEEP_C_SYM(SYM) __pragma(comment(linker, "/INCLUDE:_" EDK_PP_STR(SYM)))
#else
#define EDK_KEEP_C_SYM(SYM) __pragma(comment(linker, "/INCLUDE:" EDK_PP_STR(SYM)))
#endif
#elif defined(__ELF__)
// ELF sorts writable relocations separately from read-only markers. Use one
// pointer section per record kind and let the linker supply its actual bounds.
#define EDK_ELF_SLOTS(NAME) __attribute__((section(NAME), used, aligned(sizeof(void*))))
#define EDK_SEC_CMD_ITEM EDK_ELF_SLOTS("edkc")
#define EDK_SEC_TYP_ITEM EDK_ELF_SLOTS("edkt")
#define EDK_SEC_CST_ITEM EDK_ELF_SLOTS("edkk")
#define EDK_KEEP_C_SYM(SYM)
#else
#define EDK_SEC_CMD_BEGIN __attribute__((section(".edkc.a"), used))
#define EDK_SEC_CMD_ITEM  __attribute__((section(".edkc.m"), used))
#define EDK_SEC_CMD_END   __attribute__((section(".edkc.z"), used))
#define EDK_SEC_TYP_BEGIN __attribute__((section(".edkt.a"), used))
#define EDK_SEC_TYP_ITEM  __attribute__((section(".edkt.m"), used))
#define EDK_SEC_TYP_END   __attribute__((section(".edkt.z"), used))
#define EDK_SEC_CST_BEGIN __attribute__((section(".edkk.a"), used))
#define EDK_SEC_CST_ITEM  __attribute__((section(".edkk.m"), used))
#define EDK_SEC_CST_END   __attribute__((section(".edkk.z"), used))
#define EDK_KEEP_C_SYM(SYM)
#endif

namespace edk::modular {

struct cmd_record {
    std::int32_t slot_id;
    std::int32_t owner_type_id; // -1 for global commands; >=0 for object methods
    cmd_slot     slot;
};

struct type_record {
    std::int32_t            type_id;
    abi::lib_data_type_info info;
};

struct const_record {
    std::int32_t        const_id;
    abi::lib_const_info info;
};

inline void EDK_CDECL tombstone_noop(abi::mdata_inf*, std::int32_t, abi::mdata_inf*) noexcept {}

inline constexpr abi::lib_info make_library_info(const library_meta& meta, std::int32_t cat_count,
                                                const char* cat_szz, abi::pfn_notify_lib_t notify_fn) noexcept {
    return {
        .m_dwLibFormatVer = abi::lib_format_ver,
        .m_szGuid = meta.guid,
        .m_nMajorVersion = meta.major_ver,
        .m_nMinorVersion = meta.minor_ver,
        .m_nBuildNumber = meta.build_num,
        .m_nRqSysMajorVer = abi::kOpenEasySystemMajorVer,
        .m_nRqSysMinorVer = abi::kOpenEasySystemMinorVer,
        .m_nRqSysKrnlLibMajorVer = kErtMajorVer,
        .m_nRqSysKrnlLibMinorVer = kErtMinorVer,
        .m_szName = meta.name,
        .m_nLanguage = meta.language,
        .m_szExplain = meta.explain,
        .m_dwState = static_cast<abi::LibState>(abi::lib_os(meta.os) | meta.flags),
        .m_szAuthor = meta.author,
        .m_szZipCode = "",
        .m_szAddress = "",
        .m_szPhoto = "",
        .m_szFax = "",
        .m_szEmail = meta.email,
        .m_szHomePage = meta.homepage,
        .m_szOther = meta.other,
        .m_nCategoryCount = cat_count,
        .m_szzCategory = cat_szz,
        .m_pfnNotify = notify_fn,
    };
}

struct assembled_library {
    std::vector<abi::cmd_info>           cmd_infos;
    std::vector<abi::pfn_execute_cmd_t>  cmd_funcs;
    std::vector<const char*>             cmd_syms;
    std::vector<abi::lib_data_type_info> types;
    std::vector<std::vector<std::int32_t>> type_method_indices;
    std::vector<abi::lib_const_info>     consts;
    abi::lib_info                        lib_info{};
    bool                                 initialized = false;

    // Optional registration argument for a library whose shared desktop API also
    // runs on another target. Only extend the collected, writable descriptors.
    // Single-OS entries, tombstones and component properties/events stay explicit.
    void extend_common_targets(abi::OsFlag target = {}) {
        const auto extra = abi::Raw(target) & abi::os_all;
        if (!extra) return;
        constexpr auto common = abi::os_win | abi::os_linux;
        lib_info.m_dwState = static_cast<abi::LibState>(abi::Raw(lib_info.m_dwState) | extra);
        for (auto& cmd : cmd_infos) {
            const auto flags = abi::Raw(cmd.m_wState);
            if ((flags & abi::cmd_os(common)) == abi::cmd_os(common))
                cmd.m_wState = static_cast<abi::CommandState>(flags | abi::cmd_os(extra));
        }
        for (auto& type : types) {
            const auto flags = abi::Raw(type.m_dwState);
            if ((flags & (common | abi::ldt_win_unit)) == common)
                type.m_dwState = static_cast<abi::DataTypeState>(flags | abi::dt_os(extra));
        }
    }

    void assemble(
        const library_meta& meta,
        std::int32_t cat_count,
        const char* cat_szz,
        abi::pfn_notify_lib_t notify_fn,
        const cmd_record* const* cmd_begin, const cmd_record* const* cmd_end,
        const type_record* const* typ_begin, const type_record* const* typ_end,
        const const_record* const* cst_begin, const const_record* const* cst_end)
    {
        assemble(make_library_info(meta, cat_count, cat_szz, notify_fn),
                 cmd_begin, cmd_end, typ_begin, typ_end, cst_begin, cst_end);
    }

    void assemble(
        const abi::lib_info& base,
        const cmd_record* const* cmd_begin, const cmd_record* const* cmd_end,
        const type_record* const* typ_begin, const type_record* const* typ_end,
        const const_record* const* cst_begin, const const_record* const* cst_end)
    {
        if (initialized) return;

        const auto os = abi::Raw(base.m_dwState) & abi::os_all;
        auto scan_section = [](const void* begin_sentinel, const void* end_sentinel, auto&& visitor) {
            // COFF starts with a null marker. ELF starts with the first slot.
            auto cur = reinterpret_cast<std::uintptr_t>(begin_sentinel);
            const auto stop = reinterpret_cast<std::uintptr_t>(end_sentinel);
            for (; cur + sizeof(void*) <= stop; cur += sizeof(void*)) {
                const void* ptr = nullptr;
                std::memcpy(&ptr, reinterpret_cast<const void*>(cur), sizeof(void*));
                if (ptr) visitor(ptr);
            }
        };

        // 1. Collect commands into permanent dense slot table (gaps -> hidden tombstones)
        std::int32_t max_cmd_id = (std::max)(0, base.m_nCmdCount) - 1;
        scan_section(cmd_begin, cmd_end, [&](const void* p) {
            const auto* rec = static_cast<const cmd_record*>(p);
            if (rec->slot_id > max_cmd_id) max_cmd_id = rec->slot_id;
        });
        const std::size_t cmd_n = (max_cmd_id >= 0) ? static_cast<std::size_t>(max_cmd_id + 1) : 0u;
        const abi::cmd_info tomb_info{
            "_retired", "_edk_tombstone", "", 1,
            static_cast<abi::CommandState>(abi::cmd_os(os)) | abi::CommandState::Hidden | abi::CommandState::Error,
            abi::sdt_null, 0, abi::level::simple, 0, 0, 0, nullptr
        };
        cmd_infos.assign(cmd_n, tomb_info);
        cmd_funcs.assign(cmd_n, &tombstone_noop);
        cmd_syms.assign(cmd_n, "_edk_tombstone");

        std::int32_t max_type_id = (std::max)(0, base.m_nDataTypeCount) - 1;
        scan_section(typ_begin, typ_end, [&](const void* p) {
            const auto* rec = static_cast<const type_record*>(p);
            if (rec->type_id > max_type_id) max_type_id = rec->type_id;
        });
        scan_section(cmd_begin, cmd_end, [&](const void* p) {
            const auto& rec = *static_cast<const cmd_record*>(p);
            if (rec.slot_id >= 0) {
                const auto idx = static_cast<std::size_t>(rec.slot_id);
                cmd_infos[idx] = rec.slot.info;
                cmd_funcs[idx] = rec.slot.func;
                cmd_syms[idx]  = rec.slot.symbol;
            }
            if (rec.owner_type_id > max_type_id)
                max_type_id = rec.owner_type_id;
        });

        // 2. Collect data types & auto-attach all member methods sorted by slot_id
        const std::size_t typ_n = (max_type_id >= 0) ? static_cast<std::size_t>(max_type_id + 1) : 0u;
        const abi::lib_data_type_info tomb_type{
            "_retired_type", "_retired_type", "", 0, nullptr,
            static_cast<abi::DataTypeState>(abi::dt_os(os)) | abi::DataTypeState::Hidden | abi::DataTypeState::Error,
            0, 0, nullptr, 0, nullptr, nullptr, 0, nullptr
        };
        types.assign(typ_n, tomb_type);
        type_method_indices.assign(typ_n, {});
        scan_section(typ_begin, typ_end, [&](const void* p) {
            const auto* rec = static_cast<const type_record*>(p);
            if (rec->type_id >= 0)
                types[static_cast<std::size_t>(rec->type_id)] = rec->info;
        });
        scan_section(cmd_begin, cmd_end, [&](const void* p) {
            const auto* rec = static_cast<const cmd_record*>(p);
            if (rec->owner_type_id >= 0 && rec->slot_id >= 0)
                type_method_indices[static_cast<std::size_t>(rec->owner_type_id)].push_back(rec->slot_id);
        });
        for (std::size_t ti = 0; ti < typ_n; ++ti) {
            auto& methods = type_method_indices[ti];
            if (methods.empty()) continue;
            std::sort(methods.begin(), methods.end());

            auto& type = types[ti];
            if (type.m_nCmdCount > 0 && type.m_pnCmdsIndex) {
                const auto original = std::span(type.m_pnCmdsIndex, static_cast<std::size_t>(type.m_nCmdCount));
                std::erase_if(methods, [&](std::int32_t id) {
                    return std::find(original.begin(), original.end(), id) != original.end();
                });
                methods.insert(methods.begin(), original.begin(), original.end());
            }
            type.m_nCmdCount = static_cast<std::int32_t>(methods.size());
            type.m_pnCmdsIndex = methods.data();
        }

        // 3. Collect constants into dense slot table
        std::int32_t max_cst_id = (std::max)(0, base.m_nLibConstCount) - 1;
        scan_section(cst_begin, cst_end, [&](const void* p) {
            const auto* rec = static_cast<const const_record*>(p);
            if (rec->const_id > max_cst_id) max_cst_id = rec->const_id;
        });
        const std::size_t cst_n = (max_cst_id >= 0) ? static_cast<std::size_t>(max_cst_id + 1) : 0u;
        const abi::lib_const_info tomb_const{ "", "", "", 1, abi::ConstType::Null, nullptr, 0.0 };
        consts.assign(cst_n, tomb_const);
        scan_section(cst_begin, cst_end, [&](const void* p) {
            const auto* rec = static_cast<const const_record*>(p);
            if (rec->const_id >= 0)
                consts[static_cast<std::size_t>(rec->const_id)] = rec->info;
        });

        // 4. Populate LIB_INFO
        lib_info = base;
        lib_info.m_nDataTypeCount = static_cast<std::int32_t>(types.size());
        lib_info.m_pDataType = types.empty() ? nullptr : types.data();
        lib_info.m_nCmdCount = static_cast<std::int32_t>(cmd_infos.size());
        lib_info.m_pBeginCmdInfo = cmd_infos.empty() ? nullptr : cmd_infos.data();
        lib_info.m_pCmdsFunc = cmd_funcs.empty() ? nullptr : cmd_funcs.data();
        lib_info.m_nLibConstCount = static_cast<std::int32_t>(consts.size());
        lib_info.m_pLibConst = consts.empty() ? nullptr : consts.data();
        initialized = true;
    }
};

} // namespace edk::modular

// ---- Internal registration helpers (omitted in __E_STATIC_LIB builds) ----
#ifdef __E_STATIC_LIB
#define EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, OWNER_TYPE_ID, SLOT_EXPR)
#define EDK_REG_TYPE_RECORD(LIB_STEM, TYPE_ID, INFO_EXPR)
#define EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, INFO_EXPR)
#else
#define EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, OWNER_TYPE_ID, SLOT_EXPR)                                 \
    static_assert((SLOT_ID) >= 0, "EDK command slot ID must be >= 0");                                  \
    static constexpr ::edk::modular::cmd_record EDK_PP_CAT(edk_crec_##LIB_STEM##_, SLOT_ID) = {         \
        static_cast<std::int32_t>(SLOT_ID), static_cast<std::int32_t>(OWNER_TYPE_ID), (SLOT_EXPR)       \
    };                                                                                                  \
    extern "C" EDK_SEC_CMD_ITEM const ::edk::modular::cmd_record* const                                 \
        EDK_PP_CAT(edk_cslot_##LIB_STEM##_, SLOT_ID) = &EDK_PP_CAT(edk_crec_##LIB_STEM##_, SLOT_ID);    \
    EDK_KEEP_C_SYM(EDK_PP_CAT(edk_cslot_##LIB_STEM##_, SLOT_ID))

#define EDK_REG_TYPE_RECORD(LIB_STEM, TYPE_ID, INFO_EXPR)                                               \
    static_assert((TYPE_ID) >= 0, "EDK type ID must be >= 0");                                          \
    static const ::edk::modular::type_record EDK_PP_CAT(edk_trec_##LIB_STEM##_, TYPE_ID) = {             \
        static_cast<std::int32_t>(TYPE_ID), (INFO_EXPR)                                                 \
    };                                                                                                  \
    extern "C" EDK_SEC_TYP_ITEM const ::edk::modular::type_record* const                                \
        EDK_PP_CAT(edk_tslot_##LIB_STEM##_, TYPE_ID) = &EDK_PP_CAT(edk_trec_##LIB_STEM##_, TYPE_ID);    \
    EDK_KEEP_C_SYM(EDK_PP_CAT(edk_tslot_##LIB_STEM##_, TYPE_ID))

#define EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, INFO_EXPR)                                             \
    static_assert((CONST_ID) >= 0, "EDK const ID must be >= 0");                                        \
    static constexpr ::edk::modular::const_record EDK_PP_CAT(edk_krec_##LIB_STEM##_, CONST_ID) = {      \
        static_cast<std::int32_t>(CONST_ID), (INFO_EXPR)                                                \
    };                                                                                                  \
    extern "C" EDK_SEC_CST_ITEM const ::edk::modular::const_record* const                               \
        EDK_PP_CAT(edk_kslot_##LIB_STEM##_, CONST_ID) = &EDK_PP_CAT(edk_krec_##LIB_STEM##_, CONST_ID);  \
    EDK_KEEP_C_SYM(EDK_PP_CAT(edk_kslot_##LIB_STEM##_, CONST_ID))
#endif

// ---- Public Per-File Registration Macros ----

#ifdef __E_STATIC_LIB
#define EDK_DETAIL_NAMED_CMD_METADATA(LIB_STEM, SLOT_ID, C_SYMBOL, CPP_FN, COMMAND_DESC, ...)
#else
#define EDK_DETAIL_NAMED_CMD_METADATA(LIB_STEM, SLOT_ID, C_SYMBOL, CPP_FN, COMMAND_DESC, ...)            \
    namespace {                                                                                       \
        constexpr auto EDK_PP_CAT(edk_named_args_, C_SYMBOL) =                                         \
            ::edk::make_arg_infos<&CPP_FN>(::edk::make_arg_desc_array(__VA_ARGS__));                    \
    }                                                                                                 \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, -1, (::edk::cmd_slot{                                         \
        ::edk::make_cmd_info<&CPP_FN>((COMMAND_DESC), EDK_PP_CAT(edk_named_args_, C_SYMBOL).data()),     \
        &::C_SYMBOL, EDK_PP_STR(C_SYMBOL)                                                              \
    }))
#endif

// Register a typed command under the original C linkage name.
#define EDK_DEFINE_NAMED_CMD(LIB_STEM, SLOT_ID, C_SYMBOL, CPP_FN, COMMAND_DESC, ...)                     \
    EDK_DETAIL_CMD_ENTRY(C_SYMBOL, ::edk::detail::invoke_thunk<&CPP_FN>)                                \
    EDK_DETAIL_NAMED_CMD_METADATA(LIB_STEM, SLOT_ID, C_SYMBOL, CPP_FN, COMMAND_DESC, __VA_ARGS__)

// Register an existing ABI layout and forward through its original C linkage name.
#define EDK_DEFINE_NAMED_RAW_CMD(LIB_STEM, SLOT_ID, C_SYMBOL, ABI_FN, INFO_EXPR)                         \
    EDK_DETAIL_CMD_ENTRY(C_SYMBOL, ABI_FN)                                                             \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, -1, (::edk::cmd_slot{(INFO_EXPR), &::C_SYMBOL,                 \
                                                              EDK_PP_STR(C_SYMBOL)}))

// Define & auto-register a global command with explicit OS mask at permanent index SLOT_ID.
#define EDK_DEFINE_CMD_OS(LIB_STEM, SLOT_ID, OS_MASK, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, ...)          \
    EDK_CMD_OS(LIB_STEM, OS_MASK, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, __VA_ARGS__)                      \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, -1, EDK_SLOT(LIB_STEM, CPP_FN))

// Define & auto-register a raw MDATA_INF command (for polymorphic SDT_ALL returns / mutable array vars).
#define EDK_DEFINE_RAW_CMD_OS(LIB_STEM, SLOT_ID, OS_MASK, FN_NAME, CN_NAME, EXPLAIN, CATEGORY,          \
                              EXTRA_FLAGS, RET_TYPE, ARGS_ARR)                                          \
    extern "C" void EDK_CDECL EDK_PP_CAT(LIB_STEM, _##FN_NAME)(                                         \
        ::edk::abi::mdata_inf* pRetData, std::int32_t nArgCount, ::edk::abi::mdata_inf* pArgInf);       \
    namespace edk_cmd_meta_##LIB_STEM {                                                                 \
        inline constexpr ::edk::cmd_slot EDK_PP_CAT(slot_, FN_NAME) = {                                 \
            ::edk::abi::cmd_info{                                                                       \
                CN_NAME,                                                                                \
                EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##FN_NAME)),                                           \
                EXPLAIN,                                                                                \
                static_cast<std::int16_t>(CATEGORY),                                                    \
                static_cast<::edk::abi::CommandState>(::edk::abi::cmd_os(OS_MASK) | (EXTRA_FLAGS)),     \
                (RET_TYPE),                                                                             \
                0,                                                                                      \
                ::edk::abi::level::simple,                                                              \
                0, 0,                                                                                   \
                static_cast<std::int32_t>((ARGS_ARR).size()),                                           \
                (ARGS_ARR).empty() ? nullptr : (ARGS_ARR).data()                                        \
            },                                                                                          \
            &EDK_PP_CAT(LIB_STEM, _##FN_NAME),                                                          \
            EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##FN_NAME))                                                \
        };                                                                                              \
    }                                                                                                   \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, -1, EDK_SLOT(LIB_STEM, FN_NAME))

// Define & auto-register a global command at permanent index SLOT_ID.
#define EDK_DEFINE_CMD(LIB_STEM, SLOT_ID, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, ...)                      \
    EDK_DEFINE_CMD_OS(LIB_STEM, SLOT_ID, ::edk::abi::os_win, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, __VA_ARGS__)

// Define and register a member method at fixed index SLOT_ID, attached to OWNER_TYPE_ID.
#define EDK_DEFINE_METHOD(LIB_STEM, SLOT_ID, OWNER_TYPE_ID, CPP_FN, CN_NAME, EXPLAIN, ...)              \
    EDK_METHOD(LIB_STEM, CPP_FN, CN_NAME, EXPLAIN, __VA_ARGS__)                                         \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, OWNER_TYPE_ID, EDK_SLOT(LIB_STEM, CPP_FN))

// Register one lifecycle command at its permanent slot, including when split across files.
#define EDK_DEFINE_CLASS_CTOR(LIB_STEM, SLOT_ID, TYPE_ID, TAG, CPP_CLASS)                               \
    EDK_DETAIL_CLASS_CTOR(LIB_STEM, TAG, CPP_CLASS)                                                     \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, TYPE_ID, EDK_SLOT(LIB_STEM, TAG##_ctor))

#define EDK_DEFINE_CLASS_COPY(LIB_STEM, SLOT_ID, TYPE_ID, TAG, CPP_CLASS)                               \
    EDK_DETAIL_CLASS_COPY(LIB_STEM, TAG, CPP_CLASS, TYPE_ID)                                            \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, TYPE_ID, EDK_SLOT(LIB_STEM, TAG##_copy))

#define EDK_DEFINE_CLASS_DTOR(LIB_STEM, SLOT_ID, TYPE_ID, TAG, CPP_CLASS)                               \
    EDK_DETAIL_CLASS_DTOR(LIB_STEM, TAG, CPP_CLASS)                                                     \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, TYPE_ID, EDK_SLOT(LIB_STEM, TAG##_dtor))

// Register a class descriptor with its existing method order, independently of its commands.
#define EDK_DEFINE_CLASS_TYPE(LIB_STEM, TYPE_ID, CN_NAME, EG_NAME, EXPLAIN, ...)                        \
    EDK_REG_TYPE_RECORD(LIB_STEM, TYPE_ID,                                                              \
        ::edk::class_type(CN_NAME, EG_NAME, EXPLAIN, __VA_ARGS__))

// Define & auto-register a C++ class data type and all its lifecycle commands in one file.
#define EDK_DEFINE_CLASS(LIB_STEM, TYPE_ID, CTOR_ID, COPY_ID, DTOR_ID, TAG, CPP_CLASS, CN_NAME, EXPLAIN) \
    EDK_DEFINE_CLASS_CTOR(LIB_STEM, CTOR_ID, TYPE_ID, TAG, CPP_CLASS)                                    \
    EDK_DEFINE_CLASS_COPY(LIB_STEM, COPY_ID, TYPE_ID, TAG, CPP_CLASS)                                    \
    EDK_DEFINE_CLASS_DTOR(LIB_STEM, DTOR_ID, TYPE_ID, TAG, CPP_CLASS)                                    \
    EDK_DEFINE_CLASS_TYPE(LIB_STEM, TYPE_ID, CN_NAME, #CPP_CLASS, EXPLAIN, (std::array<std::int32_t, 0>{}))

// Define & auto-register an enum data type at permanent TYPE_ID.
#define EDK_DEFINE_ENUM(LIB_STEM, TYPE_ID, CN_NAME, EG_NAME, EXPLAIN, ...)                              \
    EDK_REG_TYPE_RECORD(LIB_STEM, TYPE_ID,                                                              \
        ::edk::enum_type(CN_NAME, EG_NAME, EXPLAIN, __VA_ARGS__))

// Define & auto-register library constants at permanent CONST_ID.
#define EDK_DEFINE_CONST_NUM(LIB_STEM, CONST_ID, CN_NAME, EG_NAME, VAL, EXPLAIN)                        \
    EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, ::edk::const_num(CN_NAME, EG_NAME, VAL, EXPLAIN))
#define EDK_DEFINE_CONST_BOOL(LIB_STEM, CONST_ID, CN_NAME, EG_NAME, VAL, EXPLAIN)                       \
    EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, ::edk::const_bool(CN_NAME, EG_NAME, VAL, EXPLAIN))
#define EDK_DEFINE_CONST_TEXT(LIB_STEM, CONST_ID, CN_NAME, EG_NAME, VAL, EXPLAIN)                       \
    EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, ::edk::const_text(CN_NAME, EG_NAME, VAL, EXPLAIN))

// Publish an ABI library header with command, type and constant tables collected from all translation units.
#ifdef __E_STATIC_LIB
#define EDK_DEFINE_SCANNED_GETNEWINF(LIB_STEM, BASE_INFO, ...)

#define EDK_AUTO_LIBRARY(LIB_STEM, META, CATS, USER_NOTIFY_HOOK)                                        \
    extern "C" ::edk::abi::notify_ret_t EDK_WINAPI EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)(             \
        ::edk::abi::NotifyLib nMsg, ::edk::abi::notify_param_t dwParam1, ::edk::abi::notify_param_t dwParam2) { \
        switch (nMsg) {                                                                                 \
        case ::edk::abi::NotifyLib::SysNotifyFunction:                                                  \
            ::edk::host::set_notify_sys(reinterpret_cast<::edk::abi::pfn_notify_sys_t>(dwParam1));      \
            return ::edk::abi::nr_ok;                                                                   \
        default:                                                                                        \
            return ::edk::detail::dispatch_user_notify((USER_NOTIFY_HOOK), nMsg, dwParam1, dwParam2);   \
        }                                                                                               \
    }
#else
#if defined(__ELF__)
// Keep a null slot for empty collections. Hidden bounds stay local to each DSO.
#define EDK_ELF_TABLE(SECTION, KIND, ATTR)                                                             \
    extern "C" {                                                                                       \
        extern const ::edk::modular::KIND* const __start_##SECTION[] __attribute__((visibility("hidden")));\
        extern const ::edk::modular::KIND* const __stop_##SECTION[] __attribute__((visibility("hidden")));\
    }                                                                                                  \
    ATTR static const ::edk::modular::KIND* const empty_##SECTION = nullptr;
#define EDK_SCANNED_TABLES                                                                             \
    EDK_ELF_TABLE(edkc, cmd_record, EDK_SEC_CMD_ITEM)                                                  \
    EDK_ELF_TABLE(edkt, type_record, EDK_SEC_TYP_ITEM)                                                 \
    EDK_ELF_TABLE(edkk, const_record, EDK_SEC_CST_ITEM)
#define EDK_SCANNED_RANGES __start_edkc, __stop_edkc, __start_edkt, __stop_edkt, __start_edkk, __stop_edkk
#else
#define EDK_SCANNED_TABLES \
        inline constexpr ::edk::modular::cmd_record   s_cmd_sentinel{ -1, -1, {} };                     \
        inline constexpr ::edk::modular::type_record  s_typ_sentinel{ -1, {} };                         \
        inline constexpr ::edk::modular::const_record s_cst_sentinel{ -1, {} };                         \
        EDK_SEC_CMD_BEGIN static const ::edk::modular::cmd_record*   const g_cmd_begin = nullptr;       \
        EDK_SEC_CMD_END   static const ::edk::modular::cmd_record*   const g_cmd_end   = &s_cmd_sentinel; \
        EDK_SEC_TYP_BEGIN static const ::edk::modular::type_record*  const g_typ_begin = nullptr;       \
        EDK_SEC_TYP_END   static const ::edk::modular::type_record*  const g_typ_end   = &s_typ_sentinel; \
        EDK_SEC_CST_BEGIN static const ::edk::modular::const_record* const g_cst_begin = nullptr;       \
        EDK_SEC_CST_END   static const ::edk::modular::const_record* const g_cst_end   = &s_cst_sentinel;
#define EDK_SCANNED_RANGES &g_cmd_begin, &g_cmd_end, &g_typ_begin, &g_typ_end, &g_cst_begin, &g_cst_end
#endif

#define EDK_DEFINE_SCANNED_GETNEWINF(LIB_STEM, BASE_INFO, ...)                                          \
    namespace edk_auto_##LIB_STEM {                                                                     \
        EDK_SCANNED_TABLES                                                                             \
        static ::edk::modular::assembled_library& ensure_ready() {                                      \
            static auto state = [] {                                                                   \
                ::edk::modular::assembled_library collected;                                           \
                collected.assemble((BASE_INFO), EDK_SCANNED_RANGES);                                  \
                collected.extend_common_targets(__VA_ARGS__);                                         \
                return collected;                                                                      \
            }();                                                                                       \
            return state;                                                                              \
        }                                                                                               \
    }                                                                                                   \
    EDK_DEFINE_AUTO_GETNEWINF_IMPL(LIB_STEM)

#define EDK_AUTO_LIBRARY(LIB_STEM, META, CATS, USER_NOTIFY_HOOK)                                        \
    extern "C" ::edk::abi::notify_ret_t EDK_WINAPI EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)(             \
        ::edk::abi::NotifyLib, ::edk::abi::notify_param_t, ::edk::abi::notify_param_t);                  \
    EDK_DEFINE_SCANNED_GETNEWINF(LIB_STEM, (::edk::modular::make_library_info(                           \
        (META), (CATS).count, (CATS).data(), &EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib))))                \
    extern "C" ::edk::abi::notify_ret_t EDK_WINAPI EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)(             \
        ::edk::abi::NotifyLib nMsg, ::edk::abi::notify_param_t dwParam1, ::edk::abi::notify_param_t dwParam2) { \
        switch (nMsg) {                                                                                 \
        case ::edk::abi::NotifyLib::SysNotifyFunction:                                                  \
            ::edk::host::set_notify_sys(reinterpret_cast<::edk::abi::pfn_notify_sys_t>(dwParam1));      \
            return ::edk::abi::nr_ok;                                                                   \
        case ::edk::abi::NotifyLib::GetCmdFuncNames:                                                    \
            return reinterpret_cast<::edk::abi::notify_ret_t>(                                          \
                edk_auto_##LIB_STEM::ensure_ready().cmd_syms.data());                                   \
        case ::edk::abi::NotifyLib::GetNotifyLibFuncName:                                               \
            return reinterpret_cast<::edk::abi::notify_ret_t>(                                          \
                EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)));                                   \
        case ::edk::abi::NotifyLib::GetDependentLibs:                                                   \
            return reinterpret_cast<::edk::abi::notify_ret_t>((META).depend_libs);                      \
        default:                                                                                        \
            return ::edk::detail::dispatch_user_notify((USER_NOTIFY_HOOK), nMsg, dwParam1, dwParam2);   \
        }                                                                                               \
    }

#if defined(_MSC_VER) && !defined(_WIN64)
#define EDK_DEFINE_AUTO_GETNEWINF_IMPL(LIB_STEM)                                                        \
    __pragma(comment(linker, "/EXPORT:GetNewInf=_GetNewInf@0"))                                         \
    extern "C" ::edk::abi::lib_info* EDK_WINAPI GetNewInf() {                                           \
        return &edk_auto_##LIB_STEM::ensure_ready().lib_info;                                           \
    }
#else
#define EDK_DEFINE_AUTO_GETNEWINF_IMPL(LIB_STEM)                                                        \
    extern "C" EDK_EXPORT ::edk::abi::lib_info* EDK_WINAPI GetNewInf() {                                \
        return &edk_auto_##LIB_STEM::ensure_ready().lib_info;                                           \
    }
#endif
#endif
