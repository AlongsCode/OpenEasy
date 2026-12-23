#include "../library.hpp"

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#elif defined(__linux__)
#include <algorithm>
#include <ifaddrs.h>
#include <net/if.h>
#endif

// 命令 43「取本机网卡名」

namespace {

[[maybe_unused]] std::string_view cstr_bounded(const char* s, std::size_t maxLen) noexcept {
    if (!s) {
        return {};
    }
    const auto* end = static_cast<const char*>(std::memchr(s, '\0', maxLen));
    return std::string_view(s, end ? static_cast<std::size_t>(end - s) : maxLen);
}

std::string fnGetLocalAdapterName(std::optional<std::int32_t> 网卡序号) {
    const std::int32_t targetIndex = (网卡序号.has_value() && *网卡序号 > 1) ? *网卡序号 : 1;

#if defined(_WIN32)
    ULONG bufSize = 0;
    ULONG status = ::GetAdaptersInfo(nullptr, &bufSize);
    std::vector<std::uint8_t> buffer;
    for (int attempt = 0; attempt < 3 && status == ERROR_BUFFER_OVERFLOW && bufSize > 0; ++attempt) {
        buffer.resize(bufSize);
        auto* info = reinterpret_cast<IP_ADAPTER_INFO*>(buffer.data());
        status = ::GetAdaptersInfo(info, &bufSize);
    }
    if (status != ERROR_SUCCESS || buffer.empty()) {
        return {};
    }

    std::int32_t curIndex = 1;
    for (auto* cur = reinterpret_cast<const IP_ADAPTER_INFO*>(buffer.data()); cur != nullptr; cur = cur->Next) {
        if (curIndex == targetIndex) {
            const std::string_view desc = cstr_bounded(cur->Description, sizeof(cur->Description));
            const std::string_view rawName = cstr_bounded(cur->AdapterName, sizeof(cur->AdapterName));
            return std::string(!desc.empty() ? desc : rawName);
        }
        ++curIndex;
    }
    return {};

#elif defined(__linux__)
    struct ifaddrs* ifap = nullptr;
    if (::getifaddrs(&ifap) != 0 || !ifap) {
        return {};
    }

    auto collect_names = [&](bool includeLoopback) {
        std::vector<std::string> names;
        for (const struct ifaddrs* ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_name || ifa->ifa_name[0] == '\0') {
                continue;
            }
            const bool isLoopback = (ifa->ifa_flags & IFF_LOOPBACK) != 0;
            if (!includeLoopback && isLoopback) {
                continue;
            }
            std::string_view name(ifa->ifa_name);
            if (std::find(names.begin(), names.end(), name) == names.end()) {
                names.emplace_back(name);
            }
        }
        return names;
    };

    std::vector<std::string> names = collect_names(false);
    if (names.empty()) {
        names = collect_names(true);
    }
    ::freeifaddrs(ifap);

    const auto idx = static_cast<std::size_t>(targetIndex - 1);
    if (idx < names.size()) {
        return names[idx];
    }
    return {};

#else
    (void)targetIndex;
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 43, eapi_fnGetLocalAdapterName, fnGetLocalAdapterName,
    (edk::command_desc{"取本机网卡名", "GetLocalAdapterName",
        "取得本地计算机指定序号的网卡名称。失败返回空。", 2,
        edk::cmd_state_cross()}),
    edk::arg("网卡序号", "当本机有多块网卡时，指定要对其操作的网卡序号（从1开始）。"))
