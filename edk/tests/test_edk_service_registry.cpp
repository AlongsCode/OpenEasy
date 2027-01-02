#include <edk/service_registry.hpp>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>

namespace abi = edk::abi;
namespace svc = edk::services;

namespace {

struct FakeVTable {
    std::uint32_t magic;
    std::uint32_t version;
    int (*add)(int, int);
};

int fake_add(int a, int b) { return a + b; }

svc::ServiceDesc g_registered{};
bool g_has_registered = false;
int g_shutdown_calls = 0;

void EDK_CDECL mock_shutdown(void*, void*) { ++g_shutdown_calls; }

abi::notify_ret_t EDK_WINAPI mock_notify_sys(
    abi::NotifySys msg, abi::notify_param_t p1, abi::notify_param_t)
{
    switch (msg) {
        case abi::NotifySys::NasRegisterService: {
            const auto* d = reinterpret_cast<const svc::ServiceDesc*>(p1);
            if (!d || d->struct_size < sizeof(svc::ServiceDesc) || d->version == 0u ||
                d->reserved != 0u || !d->name || !d->vtable || g_has_registered) {
                return 0;
            }
            g_registered = *d;
            g_has_registered = true;
            return 1;
        }
        case abi::NotifySys::NasUnregisterService: {
            const char* name = reinterpret_cast<const char*>(p1);
            if (!g_has_registered || !name || std::strcmp(name, g_registered.name) != 0) return 0;
            g_has_registered = false;
            if (g_registered.shutdown) {
                g_registered.shutdown(const_cast<void*>(g_registered.vtable), g_registered.user_data);
            }
            return 1;
        }
        case abi::NotifySys::NasQueryService: {
            auto* q = reinterpret_cast<svc::ServiceQuery*>(p1);
            if (!q || q->struct_size < sizeof(svc::ServiceQuery) || !q->name ||
                !g_has_registered || std::strcmp(q->name, g_registered.name) != 0 ||
                g_registered.version < q->min_version) {
                return 0;
            }
            q->out_version = g_registered.version;
            q->out_flags = g_registered.flags;
            q->out_vtable = g_registered.vtable;
            return reinterpret_cast<abi::notify_ret_t>(g_registered.vtable);
        }
        default:
            return 0;
    }
}

abi::notify_ret_t EDK_WINAPI bad_alignment_notify_sys(
    abi::NotifySys msg, abi::notify_param_t p1, abi::notify_param_t)
{
    if (msg == abi::NotifySys::NasQueryService && p1) {
        alignas(16) static unsigned char buf[32]{};
        auto* q = reinterpret_cast<svc::ServiceQuery*>(p1);
        q->out_version = 1;
        q->out_vtable = buf + 1; // 故意不对齐
        return reinterpret_cast<abi::notify_ret_t>(q->out_vtable);
    }
    return 0;
}

} // namespace

int main() {
    // 未安装宿主回调时返回空/失败
    edk::host::set_notify_sys(nullptr);
    assert(svc::query<FakeVTable>(svc::kServiceJson, 1u) == nullptr);
    assert(!svc::unregister_service(svc::kServiceJson));

    // 注册、按最低版本查询、注销回调
    edk::host::set_notify_sys(&mock_notify_sys);
    FakeVTable vt{0x53564331u, 2u, &fake_add};
    svc::ServiceDesc desc{};
    desc.name = "demo.math";
    desc.version = 2u;
    desc.flags = svc::kServiceFlagThreadConfined;
    desc.vtable = &vt;
    desc.shutdown = &mock_shutdown;

    assert(svc::register_service(desc));
    assert(!svc::register_service(desc));

    std::uint32_t out_ver = 0, out_flags = 0;
    const auto* got = svc::query<FakeVTable>("demo.math", 1u, &out_ver, &out_flags);
    assert(got == &vt && out_ver == 2u && out_flags == svc::kServiceFlagThreadConfined);
    assert(got->add(19, 23) == 42);
    assert(svc::query<FakeVTable>("demo.math", 3u) == nullptr);

    assert(svc::unregister_service("demo.math") && g_shutdown_calls == 1);
    assert(svc::query<FakeVTable>("demo.math", 1u) == nullptr);

    // 宿主返回未对齐指针时，强类型 query<T> 必须拒绝
    assert(svc::query<FakeVTable>(&bad_alignment_notify_sys, "broken.align", 1u) == nullptr);

    // C ABI 导出函数签名校验
    using RegFn = std::int32_t (EDK_CDECL*)(const svc::ServiceDesc*);
    using UnregFn = std::int32_t (EDK_CDECL*)(const char*);
    using QueryFn = const void* (EDK_CDECL*)(svc::ServiceQuery*);
    static_assert(std::is_same_v<decltype(&ert_register_service), RegFn>);
    static_assert(std::is_same_v<decltype(&ert_unregister_service), UnregFn>);
    static_assert(std::is_same_v<decltype(&ert_query_service), QueryFn>);

    edk::host::set_notify_sys(nullptr);
    std::puts("[test_edk_service_registry] PASS");
    return 0;
}
