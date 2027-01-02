#include "module_properties.hpp"
#include "easyc/rt/support_library_host.hpp"
#include "easyc/util/text.hpp"
#include "compile.hpp"
#include "packaging/form_serializer.h"
#include <edk/abi.hpp>
#include <windows.h>
#include <cstdint>
#include <format>
#include <stdexcept>

namespace easyc::codegen {
namespace {
// Win32 SDK CFreqMem (e_sdk/mem.h). The SDK writes into this object through
// its own nonvirtual methods. Storage comes from its page pool or the process
// heap.
struct SdkPagePool {
    int used{};
    u8 flags[96]{};
    u8 pages[96 * 512]{};
};
class SdkResult {
  public:
    explicit SdkResult(SdkPagePool &storage) : pool(&storage) {}
    virtual ~SdkResult() {
        auto address = reinterpret_cast<uintptr_t>(data);
        auto start = reinterpret_cast<uintptr_t>(pool->pages);
        if (!data) return;
        if (address >= start && address - start < sizeof(pool->pages)) {
            pool->flags[(address-start)/512]=0;
            --pool->used;
        } else {
            HeapFree(GetProcessHeap(), 0, data);
        }
    }
    SdkPagePool *pool;
    u8 *data{};
    int capacity{}, size{};
};
static_assert(sizeof(SdkResult) == (sizeof(void *) == 8 ? 32 : 20));
struct Services {
    const Libraries &libraries;
    u32 unsupported{};
};
thread_local Services *active{};
edk::abi::notify_ret_t WINAPI notify(edk::abi::NotifySys message,
                                     edk::abi::notify_param_t a,
                                     edk::abi::notify_param_t b) {
    namespace abi = edk::abi;
    switch (message) {
    case abi::NotifySys::NrsMalloc:
        return abi::NotifyPtr(HeapAlloc(GetProcessHeap(), 0, a));
    case abi::NotifySys::NrsMfree:
        if (a)
            HeapFree(GetProcessHeap(), 0, reinterpret_cast<void *>(a));
        return 0;
    case abi::NotifySys::NrsMrealloc:
        return abi::NotifyPtr(a ? HeapReAlloc(GetProcessHeap(), 0, reinterpret_cast<void *>(a), b)
                                : HeapAlloc(GetProcessHeap(), 0, b));
    case abi::NotifySys::NasGetLangId:
        return static_cast<abi::notify_ret_t>(abi::Raw(abi::ProgramType::EditVer));
    case abi::NotifySys::NasGetVer:
        return 393221;
    case abi::NotifySys::NasGetLibDataTypeInfo: {
        const u32 slot = static_cast<u32>((a >> 16) - 1), index = static_cast<u32>((a & 65535) - 1);
        if (!active || slot >= active->libraries.info.size())
            return 0;
        auto *info = active->libraries.info[slot];
        if (!info || !info->m_pDataType)
            return 0;
        return index < static_cast<u32>(info->m_nDataTypeCount)
                   ? abi::NotifyPtr(info->m_pDataType + index)
                   : 0;
    }
    case abi::NotifySys::NasGetPath: {
        if (!b)
            return 0;
        const char *directories[] = {"samples", "tools", "help", "ecom", "", "setup"};
        if (!active || active->libraries.files.empty()) return 0;
        auto root = rt::InstallRootForLibraries(active->libraries.files.front().parent_path());
        if (a >= 1001 && a <= 1006)
            root /= directories[a - 1001];
        else if (a != 1) {
            *reinterpret_cast<char *>(b) = 0;
            return 0;
        }
        auto path = easyc::text::Utf8ToGbk(easyc::text::WideToUtf8((root / L"").wstring()));
        std::memcpy(reinterpret_cast<void *>(b), path.c_str(), path.size() + 1);
        return 0;
    }
    default:
        if (active)
            active->unsupported = static_cast<u32>(abi::Raw(message));
        return 0;
    }
}
} // namespace

void ModuleProperties::convert(PackageFormBytes &payload, const std::vector<u32> &oldIds,
                               const std::vector<u32> &newIds) {
    const auto type = PackageFormGet(payload, 0);
    const u32 slot = (type >> 16) - 1, index = (type & 65535) - 1;
    if (slot >= libraries_.info.size())
        throw std::runtime_error(std::format("unknown module control library (type=0x{:08X}, slot={})", type, slot));
    const auto *lib = libraries_.info[slot];
    if (!lib || !lib->m_pDataType || index >= static_cast<u32>(lib->m_nDataTypeCount))
        throw std::runtime_error(std::format("unknown module control type (type=0x{:08X}, slot={}, index={}, loaded={})",
                                             type, slot, index, lib != nullptr));
    if (!edk::abi::HasFlag(lib->m_pDataType[index].m_dwState, edk::abi::DataTypeState::HasPropertyConverter))
        return;
    if (!lib->m_pfnNotify)
        throw std::runtime_error("missing module control property converter");
    Services services{libraries_};
    struct Scope {
        Services *previous = active;
        ~Scope() { active = previous; }
    } scope;
    active = &services;
    if (initialized_.insert(slot).second)
        lib->m_pfnNotify(edk::abi::NotifyLib::SysNotifyFunction,
                         reinterpret_cast<edk::abi::notify_param_t>(&notify), 0);
    const auto events = PackageFormEventCountAt(payload);
    const auto count = PackageFormGet(payload, events);
    const u64 start64 = u64(events) + 24 + u64(count) * 8;
    if (start64 > payload.size())
        throw std::runtime_error("invalid module control properties");
    const auto start = static_cast<size_t>(start64);
    SdkPagePool pool;
    SdkResult result(pool);
    std::uintptr_t args[] = {
        static_cast<std::uintptr_t>(index),
        start == payload.size() ? 0u : reinterpret_cast<std::uintptr_t>(payload.data() + start),
        static_cast<std::uintptr_t>(payload.size() - start),
        reinterpret_cast<std::uintptr_t>(oldIds.data()),
        reinterpret_cast<std::uintptr_t>(newIds.data()),
        static_cast<std::uintptr_t>(oldIds.size()),
        reinterpret_cast<std::uintptr_t>(&result),
    };
    if (lib->m_pfnNotify(edk::abi::NotifyLib::ConvertUnitProperty, edk::abi::NotifyPtr(args), 0)) {
        if (result.size < 0 || result.size > result.capacity || (result.size && !result.data))
            throw std::runtime_error("invalid SDK property conversion result");
        payload.resize(start);
        if (result.size)
            payload.insert(payload.end(), result.data, result.data + result.size);
    }
    if (services.unsupported)
        throw std::runtime_error("unsupported module property service " +
                                 std::to_string(services.unsupported));
}
}  // namespace easyc::codegen
