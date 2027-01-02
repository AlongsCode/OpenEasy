#pragma once

// 宿主运行时桥接层（NRS_MALLOC / NRS_MFREE / NRS_RUNTIME_ERR / JSON 与异步 VTable 封装）。

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

#include "../abi.hpp"

#ifndef EDK_WINAPI
#ifdef _WIN32
#define EDK_WINAPI __stdcall
#else
#define EDK_WINAPI
#endif
#endif

#ifndef EDK_CDECL
#ifdef _WIN32
#define EDK_CDECL __cdecl
#else
#define EDK_CDECL
#endif
#endif

#ifndef EDK_EXPORT
#ifdef _WIN32
#define EDK_EXPORT __declspec(dllexport)
#else
#define EDK_EXPORT __attribute__((visibility("default")))
#endif
#endif

namespace edk {

// ABI 定义已统一由 "edk/abi.hpp" 提供（edk::abi::*）。
using lang = abi::lang;

// The OpenEasy host and its runtime have independent version numbers.
inline constexpr std::int32_t kErtMajorVer = 1;
inline constexpr std::int32_t kErtMinorVer = 0;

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

} // namespace edk
