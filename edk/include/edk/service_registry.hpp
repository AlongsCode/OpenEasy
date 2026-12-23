#pragma once

// ERT 命名服务注册表 C-ABI（NotifyLib 1056 / NotifySys 1056–1058 及直接导出函数）。
// 结构体布局与 edk/rust/crates/edk-abi/src/lib.rs 一致，尺寸偏移校验在 test_edk_abi_layout.cpp。

#include <edk.hpp>

#include <cstddef>
#include <cstdint>

#if defined(_WIN32)
#define EDK_SERVICE_CALL __cdecl
#else
#define EDK_SERVICE_CALL
#endif

namespace edk::services {

inline constexpr std::uint32_t kServiceAbiVersion = 1u;

inline constexpr std::uint32_t kServiceFlagNone           = 0u;
inline constexpr std::uint32_t kServiceFlagThreadConfined = 1u << 0;

// 内置约定服务名（UTF-8）
inline constexpr char kServiceJson[]        = "ert.json";
inline constexpr char kServiceAsync[]       = "ert.async";
inline constexpr char kServiceWindow[]      = "ert.window";
inline constexpr char kServicePrinter[]     = "ert.printer";
inline constexpr char kServiceGui[]         = "ert.gui";
inline constexpr char kServiceUiTimerHost[] = "ert.ui_timer_host";

using pfn_service_shutdown_t = void (EDK_SERVICE_CALL*)(void* vtable, void* user_data);

// 注册描述符（NotifySys::NasRegisterService = 1056）
struct ServiceDesc {
    std::uint32_t          struct_size = static_cast<std::uint32_t>(sizeof(ServiceDesc));
    std::uint32_t          version     = 1u;
    std::uint32_t          flags       = kServiceFlagNone;
    std::uint32_t          reserved    = 0u;
    const char*            name        = nullptr;
    const void*            vtable      = nullptr;
    pfn_service_shutdown_t shutdown    = nullptr;
    void*                  user_data   = nullptr;
};

// 查询描述符（NotifySys::NasQueryService = 1058）
struct ServiceQuery {
    std::uint32_t struct_size = static_cast<std::uint32_t>(sizeof(ServiceQuery));
    std::uint32_t min_version = 1u;
    const char*   name        = nullptr;
    std::uint32_t out_version = 0u;
    std::uint32_t out_flags   = 0u;
    const void*   out_vtable  = nullptr;
};

[[nodiscard]] inline bool register_service(
    abi::pfn_notify_sys_t notify_sys,
    const ServiceDesc& desc) noexcept
{
    if (!notify_sys || !desc.name || !desc.name[0] || !desc.vtable || desc.version == 0u) {
        return false;
    }
    return notify_sys(
        abi::NotifySys::NasRegisterService,
        reinterpret_cast<abi::notify_param_t>(&desc),
        0) != 0u;
}

[[nodiscard]] inline bool register_service(const ServiceDesc& desc) noexcept {
    return register_service(edk::host::notify_fn(), desc);
}

[[nodiscard]] inline bool unregister_service(
    abi::pfn_notify_sys_t notify_sys,
    const char* name) noexcept
{
    if (!notify_sys || !name || !name[0]) {
        return false;
    }
    return notify_sys(
        abi::NotifySys::NasUnregisterService,
        reinterpret_cast<abi::notify_param_t>(name),
        0) != 0u;
}

[[nodiscard]] inline bool unregister_service(const char* name) noexcept {
    return unregister_service(edk::host::notify_fn(), name);
}

template <typename T>
[[nodiscard]] inline const T* query(
    abi::pfn_notify_sys_t notify_sys,
    const char* name,
    std::uint32_t min_ver = 1u,
    std::uint32_t* out_version = nullptr,
    std::uint32_t* out_flags = nullptr) noexcept
{
    if (out_version) *out_version = 0u;
    if (out_flags) *out_flags = 0u;
    if (!notify_sys || !name || !name[0]) {
        return nullptr;
    }
    ServiceQuery q{};
    q.struct_size = static_cast<std::uint32_t>(sizeof(ServiceQuery));
    q.min_version = min_ver;
    q.name        = name;
    const auto raw = notify_sys(
        abi::NotifySys::NasQueryService,
        reinterpret_cast<abi::notify_param_t>(&q),
        0);
    // 低于 0x10000 的返回值当错误码，防止把 nr_err/整数当指针解引用
    if (raw < 0x10000u || raw == abi::nr_err) {
        return nullptr;
    }
    if (q.out_vtable && reinterpret_cast<abi::notify_ret_t>(q.out_vtable) != raw) {
        return nullptr;
    }
    if ((raw % alignof(T)) != 0u) {
        return nullptr;
    }
    if (q.out_version != 0u && q.out_version < min_ver) {
        return nullptr;
    }
    if (out_version) *out_version = q.out_version;
    if (out_flags) *out_flags = q.out_flags;
    return reinterpret_cast<const T*>(raw);
}

template <typename T>
[[nodiscard]] inline const T* query(
    const char* name,
    std::uint32_t min_ver = 1u,
    std::uint32_t* out_version = nullptr,
    std::uint32_t* out_flags = nullptr) noexcept
{
    return query<T>(edk::host::notify_fn(), name, min_ver, out_version, out_flags);
}

} // namespace edk::services

extern "C" {
std::int32_t EDK_SERVICE_CALL ert_register_service(const edk::services::ServiceDesc* desc);
std::int32_t EDK_SERVICE_CALL ert_unregister_service(const char* name_utf8);
const void*  EDK_SERVICE_CALL ert_query_service(edk::services::ServiceQuery* query);
}

#undef EDK_SERVICE_CALL
