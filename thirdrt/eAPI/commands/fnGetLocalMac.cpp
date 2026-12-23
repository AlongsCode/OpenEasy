#include "../library.hpp"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#elif defined(__linux__)
#include <fstream>
#include <ifaddrs.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/socket.h>
#endif

// 命令 44「取本机网卡物理地址」

namespace {

[[maybe_unused]] std::string format_mac_bytes(const std::uint8_t* addr, std::size_t len) {
    if (!addr || len == 0) {
        return "00-00-00-00-00-00";
    }
    if (len >= 6) {
        char buf[24] = {};
        std::snprintf(buf, sizeof(buf), "%02X-%02X-%02X-%02X-%02X-%02X",
            static_cast<unsigned>(addr[0]), static_cast<unsigned>(addr[1]),
            static_cast<unsigned>(addr[2]), static_cast<unsigned>(addr[3]),
            static_cast<unsigned>(addr[4]), static_cast<unsigned>(addr[5]));
        return buf;
    }
    std::string out;
    out.reserve(len * 3);
    for (std::size_t i = 0; i < len; ++i) {
        char byteBuf[4] = {};
        std::snprintf(byteBuf, sizeof(byteBuf), "%02X", static_cast<unsigned>(addr[i]));
        if (i > 0) {
            out.push_back('-');
        }
        out.append(byteBuf);
    }
    return out;
}

#if defined(__linux__)

std::string normalize_linux_mac(std::string_view raw) {
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front()))) {
        raw.remove_prefix(1);
    }
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) {
        raw.remove_suffix(1);
    }
    if (raw.empty()) {
        return {};
    }
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        if (ch == ':') {
            out.push_back('-');
        } else {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
        }
    }
    return out;
}

std::string read_sysfs_mac(std::string_view ifName) {
    std::string path = "/sys/class/net/";
    path.append(ifName);
    path.append("/address");
    std::ifstream ifs(path);
    if (!ifs) {
        return {};
    }
    std::string line;
    if (!std::getline(ifs, line)) {
        return {};
    }
    return normalize_linux_mac(line);
}

#endif

std::string fnGetLocalMac(std::optional<std::int32_t> 网卡序号) {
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
            return format_mac_bytes(cur->Address, cur->AddressLength);
        }
        ++curIndex;
    }
    return {};

#elif defined(__linux__)
    struct ifaddrs* ifap = nullptr;
    if (::getifaddrs(&ifap) != 0 || !ifap) {
        return {};
    }

    struct IfMac {
        std::string name;
        std::string mac;
    };

    auto collect = [&](bool includeLoopback) {
        std::vector<IfMac> out;
        auto find_or_add = [&](std::string_view name) -> IfMac& {
            for (auto& existing : out) {
                if (existing.name == name) {
                    return existing;
                }
            }
            out.push_back(IfMac{ std::string(name), read_sysfs_mac(name) });
            return out.back();
        };

        for (const struct ifaddrs* ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
            if (!ifa->ifa_name || ifa->ifa_name[0] == '\0') {
                continue;
            }
            const bool isLoopback = (ifa->ifa_flags & IFF_LOOPBACK) != 0;
            if (!includeLoopback && isLoopback) {
                continue;
            }
            IfMac& entry = find_or_add(ifa->ifa_name);
            if (entry.mac.empty() && ifa->ifa_addr && ifa->ifa_addr->sa_family == AF_PACKET) {
                const auto* sll = reinterpret_cast<const struct sockaddr_ll*>(ifa->ifa_addr);
                if (sll->sll_halen > 0) {
                    entry.mac = format_mac_bytes(sll->sll_addr, sll->sll_halen);
                }
            }
        }
        return out;
    };

    std::vector<IfMac> entries = collect(false);
    if (entries.empty()) {
        entries = collect(true);
    }
    ::freeifaddrs(ifap);

    const auto idx = static_cast<std::size_t>(targetIndex - 1);
    if (idx < entries.size()) {
        return entries[idx].mac.empty() ? std::string("00-00-00-00-00-00") : entries[idx].mac;
    }
    return {};

#else
    (void)targetIndex;
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 44, eapi_fnGetLocalMac, fnGetLocalMac,
    (edk::command_desc{"取本机网卡物理地址", "GetLocalMac",
        "取得本地计算机指定序号的网卡物理地址。失败返回空。", 2,
        edk::cmd_state_cross()}),
    edk::arg("网卡序号", "当本机有多块网卡时，指定要对其操作的网卡序号（从1开始）。"))
