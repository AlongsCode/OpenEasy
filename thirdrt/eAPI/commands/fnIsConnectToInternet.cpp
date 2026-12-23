#include "../library.hpp"

#if defined(_WIN32)
#include <wininet.h>
#elif defined(__linux__)
#include <arpa/inet.h>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <unordered_set>
#endif

// 命令 52「是否与互联网连接」

namespace {

#if defined(__linux__)

std::unordered_set<std::string> get_ipv4_default_route_ifaces() {
    std::unordered_set<std::string> ifaces;
    std::ifstream ifs("/proc/net/route");
    if (!ifs) {
        return ifaces;
    }
    std::string line;
    std::getline(ifs, line); // header
    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string iface;
        std::string destHex;
        std::string gwHex;
        std::string flagsHex;
        std::string refCnt;
        std::string use;
        std::string metric;
        std::string maskHex;
        if (!(iss >> iface >> destHex >> gwHex >> flagsHex >> refCnt >> use >> metric >> maskHex)) {
            continue;
        }
        const unsigned long dest = std::strtoul(destHex.c_str(), nullptr, 16);
        const unsigned long mask = std::strtoul(maskHex.c_str(), nullptr, 16);
        const unsigned long flags = std::strtoul(flagsHex.c_str(), nullptr, 16);
        // RTF_UP (0x1) and default route (0.0.0.0/0)
        if (dest == 0 && mask == 0 && (flags & 0x1UL) != 0) {
            ifaces.insert(std::move(iface));
        }
    }
    return ifaces;
}

std::unordered_set<std::string> get_ipv6_default_route_ifaces() {
    std::unordered_set<std::string> ifaces;
    std::ifstream ifs("/proc/net/ipv6_route");
    if (!ifs) {
        return ifaces;
    }
    std::string line;
    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string dest;
        std::string destPrefix;
        std::string src;
        std::string srcPrefix;
        std::string nextHop;
        std::string metric;
        std::string refCnt;
        std::string use;
        std::string flagsHex;
        std::string iface;
        if (!(iss >> dest >> destPrefix >> src >> srcPrefix >> nextHop >>
              metric >> refCnt >> use >> flagsHex >> iface)) {
            continue;
        }
        const unsigned long flags = std::strtoul(flagsHex.c_str(), nullptr, 16);
        if (dest == "00000000000000000000000000000000" && destPrefix == "00" &&
            (flags & 0x1UL) != 0) {
            ifaces.insert(std::move(iface));
        }
    }
    return ifaces;
}

bool is_routable_ipv4(const struct in_addr& addr) noexcept {
    const std::uint32_t ip = ntohl(addr.s_addr);
    if (ip == 0u) {
        return false; // 0.0.0.0
    }
    if ((ip & 0xFF000000u) == 0x7F000000u) {
        return false; // 127.0.0.0/8 loopback
    }
    if ((ip & 0xFFFF0000u) == 0xA9FE0000u) {
        return false; // 169.254.0.0/16 link-local
    }
    return true;
}

bool is_global_ipv6(const struct in6_addr& addr) noexcept {
    // Global unicast 2000::/3
    return (addr.s6_addr[0] & 0xE0u) == 0x20u;
}

#endif

bool fnIsConnectToInternet() {
#if defined(_WIN32)
    DWORD flags = 0;
    return ::InternetGetConnectedState(&flags, 0) != FALSE;

#elif defined(__linux__)
    const auto v4DefaultIfaces = get_ipv4_default_route_ifaces();
    const auto v6DefaultIfaces = get_ipv6_default_route_ifaces();
    if (v4DefaultIfaces.empty() && v6DefaultIfaces.empty()) {
        return false;
    }

    struct ifaddrs* ifap = nullptr;
    if (::getifaddrs(&ifap) != 0 || !ifap) {
        return false;
    }

    bool connected = false;
    for (const struct ifaddrs* ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
        if (!ifa->ifa_name || !ifa->ifa_addr) {
            continue;
        }
        if ((ifa->ifa_flags & IFF_LOOPBACK) != 0) {
            continue;
        }
        if ((ifa->ifa_flags & (IFF_UP | IFF_RUNNING)) != (IFF_UP | IFF_RUNNING)) {
            continue;
        }
        const std::string ifName(ifa->ifa_name);
        if (ifa->ifa_addr->sa_family == AF_INET) {
            if (v4DefaultIfaces.contains(ifName)) {
                const auto* sin = reinterpret_cast<const struct sockaddr_in*>(ifa->ifa_addr);
                if (is_routable_ipv4(sin->sin_addr)) {
                    connected = true;
                    break;
                }
            }
        } else if (ifa->ifa_addr->sa_family == AF_INET6) {
            if (v6DefaultIfaces.contains(ifName)) {
                const auto* sin6 = reinterpret_cast<const struct sockaddr_in6*>(ifa->ifa_addr);
                if (is_global_ipv6(sin6->sin6_addr)) {
                    connected = true;
                    break;
                }
            }
        }
    }

    ::freeifaddrs(ifap);
    return connected;

#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 52, eapi_fnIsConnectToInternet, fnIsConnectToInternet,
    (edk::command_desc{"是否与互联网连接", "IsConnectToInternet",
        "检测当前网络状态是否正在与外部互联网连接。成功返回真；失败返回假。如果本命令返回真，当前必然可以访问外部互联网。", 2,
        edk::cmd_state_cross()}))
