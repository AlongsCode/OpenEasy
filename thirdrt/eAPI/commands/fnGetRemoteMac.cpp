#include "../library.hpp"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#elif defined(__linux__)
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <fstream>
#include <ifaddrs.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sstream>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#endif

// 命令 45「取远程网卡物理地址」

namespace {

[[maybe_unused]] std::string format_mac6(const std::uint8_t* addr) {
    char buf[24] = {};
    std::snprintf(buf, sizeof(buf), "%02X-%02X-%02X-%02X-%02X-%02X",
        static_cast<unsigned>(addr[0]), static_cast<unsigned>(addr[1]),
        static_cast<unsigned>(addr[2]), static_cast<unsigned>(addr[3]),
        static_cast<unsigned>(addr[4]), static_cast<unsigned>(addr[5]));
    return buf;
}

#if defined(_WIN32)

class WsaGuard {
public:
    WsaGuard() noexcept {
        WSADATA wsaData{};
        ok_ = (::WSAStartup(MAKEWORD(2, 2), &wsaData) == 0);
    }
    ~WsaGuard() noexcept {
        if (ok_) {
            ::WSACleanup();
        }
    }
    WsaGuard(const WsaGuard&) = delete;
    WsaGuard& operator=(const WsaGuard&) = delete;
    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    bool ok_ = false;
};

#elif defined(__linux__)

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

std::string lookup_local_if_mac(const struct in_addr& targetAddr) {
    struct ifaddrs* ifap = nullptr;
    if (::getifaddrs(&ifap) != 0 || !ifap) {
        return {};
    }
    std::string matchedIf;
    for (const struct ifaddrs* ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
        if (!ifa->ifa_name || !ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if ((ifa->ifa_flags & IFF_LOOPBACK) != 0) {
            continue;
        }
        const auto* sin = reinterpret_cast<const struct sockaddr_in*>(ifa->ifa_addr);
        if (sin->sin_addr.s_addr == targetAddr.s_addr) {
            matchedIf = ifa->ifa_name;
            break;
        }
    }
    std::string mac;
    if (!matchedIf.empty()) {
        mac = read_sysfs_mac(matchedIf);
        if (mac.empty()) {
            for (const struct ifaddrs* ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
                if (!ifa->ifa_name || matchedIf != ifa->ifa_name || !ifa->ifa_addr ||
                    ifa->ifa_addr->sa_family != AF_PACKET) {
                    continue;
                }
                const auto* sll = reinterpret_cast<const struct sockaddr_ll*>(ifa->ifa_addr);
                if (sll->sll_halen >= 6) {
                    mac = format_mac6(sll->sll_addr);
                    break;
                }
            }
        }
    }
    ::freeifaddrs(ifap);
    return mac;
}

std::string lookup_proc_net_arp(std::string_view canonicalIp) {
    std::ifstream ifs("/proc/net/arp");
    if (!ifs) {
        return {};
    }
    std::string line;
    std::getline(ifs, line); // header
    while (std::getline(ifs, line)) {
        std::istringstream iss(line);
        std::string ip;
        std::string hwType;
        std::string flagsHex;
        std::string hwAddr;
        if (!(iss >> ip >> hwType >> flagsHex >> hwAddr)) {
            continue;
        }
        if (ip != canonicalIp) {
            continue;
        }
        const unsigned long flags = std::strtoul(flagsHex.c_str(), nullptr, 16);
        if (flags == 0 || hwAddr == "00:00:00:00:00:00") {
            continue;
        }
        return normalize_linux_mac(hwAddr);
    }
    return {};
}

#endif

std::string fnGetRemoteMac(std::string_view IP地址) {
    if (IP地址.empty()) {
        return {};
    }

#if defined(_WIN32)
    WsaGuard wsa;
    if (!wsa.ok()) {
        return {};
    }

    const std::string ipStr(IP地址);
    struct in_addr inAddr {};
    if (::inet_pton(AF_INET, ipStr.c_str(), &inAddr) != 1) {
        const std::wstring wideHost = edk::os::to_wide(IP地址);
        if (wideHost.empty()) {
            return {};
        }
        ADDRINFOW hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        PADDRINFOW res = nullptr;
        if (::GetAddrInfoW(wideHost.c_str(), nullptr, &hints, &res) != 0 || !res) {
            return {};
        }
        bool resolved = false;
        for (const ADDRINFOW* p = res; p != nullptr; p = p->ai_next) {
            if (p->ai_family == AF_INET && p->ai_addr) {
                inAddr = reinterpret_cast<const sockaddr_in*>(p->ai_addr)->sin_addr;
                resolved = true;
                break;
            }
        }
        ::FreeAddrInfoW(res);
        if (!resolved) {
            return {};
        }
    }

    IPAddr destIp = 0;
    std::memcpy(&destIp, &inAddr.s_addr, sizeof(destIp));

    ULONG macAddr[2] = { 0, 0 };
    ULONG phyAddrLen = 6;
    if (::SendARP(destIp, 0, macAddr, &phyAddrLen) != NO_ERROR || phyAddrLen < 6) {
        return {};
    }
    return format_mac6(reinterpret_cast<const std::uint8_t*>(macAddr));

#elif defined(__linux__)
    const std::string ipStr(IP地址);
    struct in_addr inAddr {};
    if (::inet_pton(AF_INET, ipStr.c_str(), &inAddr) != 1) {
        struct addrinfo hints {};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo* res = nullptr;
        if (::getaddrinfo(ipStr.c_str(), nullptr, &hints, &res) != 0 || !res) {
            return {};
        }
        bool resolved = false;
        for (const struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
            if (p->ai_family == AF_INET && p->ai_addr) {
                inAddr = reinterpret_cast<const struct sockaddr_in*>(p->ai_addr)->sin_addr;
                resolved = true;
                break;
            }
        }
        ::freeaddrinfo(res);
        if (!resolved) {
            return {};
        }
    }

    char canonIp[INET_ADDRSTRLEN] = {};
    if (!::inet_ntop(AF_INET, &inAddr, canonIp, sizeof(canonIp))) {
        return {};
    }

    if (std::string localMac = lookup_local_if_mac(inAddr); !localMac.empty()) {
        return localMac;
    }

    if (std::string cached = lookup_proc_net_arp(canonIp); !cached.empty()) {
        return cached;
    }

    // Send a 1-byte UDP probe to trigger kernel ARP resolution on the local LAN.
    const int sock = ::socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    if (sock >= 0) {
        struct sockaddr_in dst {};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(9);
        dst.sin_addr = inAddr;
        const char probe = 0;
        (void)::sendto(sock, &probe, sizeof(probe), 0,
            reinterpret_cast<const struct sockaddr*>(&dst), sizeof(dst));
        ::close(sock);

        struct timespec ts {};
        ts.tv_sec = 0;
        ts.tv_nsec = 30 * 1000 * 1000; // 30 ms
        for (int attempt = 0; attempt < 5; ++attempt) {
            (void)::nanosleep(&ts, nullptr);
            if (std::string resolvedMac = lookup_proc_net_arp(canonIp); !resolvedMac.empty()) {
                return resolvedMac;
            }
        }
    }
    return {};

#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 45, eapi_fnGetRemoteMac, fnGetRemoteMac,
    (edk::command_desc{"取远程网卡物理地址", "GetRemoteMac",
        "根据指定的IP地址取远程机器网卡的物理地址。失败返回空。", 2,
        edk::cmd_state_cross()}),
    edk::arg("IP地址"))
