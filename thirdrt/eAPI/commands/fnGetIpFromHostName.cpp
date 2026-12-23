#include "../library.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#elif defined(__linux__)
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

// 命令 47「取IP地址」

namespace {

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

#endif

#if defined(_WIN32) || defined(__linux__)
[[maybe_unused]] bool is_ipv4_loopback(const struct in_addr& addr) noexcept {
    return (ntohl(addr.s_addr) & 0xFF000000u) == 0x7F000000u;
}
#endif

std::string fnGetIpFromHostName(std::optional<std::string_view> 机器名) {
    const bool queryLocal = (!机器名.has_value() || 机器名->empty());

#if defined(_WIN32)
    WsaGuard wsa;
    if (!wsa.ok()) {
        return {};
    }

    std::wstring wideHost;
    if (queryLocal) {
        char localHost[256] = {};
        if (::gethostname(localHost, static_cast<int>(sizeof(localHost))) != 0) {
            return {};
        }
        localHost[sizeof(localHost) - 1] = '\0';
        wideHost = edk::os::to_wide(localHost);
    } else {
        wideHost = edk::os::to_wide(*机器名);
    }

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

    struct in_addr fallbackAddr {};
    bool hasFallback = false;
    struct in_addr chosenAddr {};
    bool hasPreferred = false;

    for (const ADDRINFOW* p = res; p != nullptr; p = p->ai_next) {
        if (p->ai_family != AF_INET || !p->ai_addr) {
            continue;
        }
        const auto& addr = reinterpret_cast<const sockaddr_in*>(p->ai_addr)->sin_addr;
        if (!hasFallback) {
            fallbackAddr = addr;
            hasFallback = true;
        }
        if (!is_ipv4_loopback(addr)) {
            chosenAddr = addr;
            hasPreferred = true;
            break;
        }
    }
    ::FreeAddrInfoW(res);

    if (!hasFallback) {
        return {};
    }

    char ipBuf[INET_ADDRSTRLEN] = {};
    const struct in_addr& target = hasPreferred ? chosenAddr : fallbackAddr;
    if (!::inet_ntop(AF_INET, &target, ipBuf, sizeof(ipBuf))) {
        return {};
    }
    return std::string(ipBuf);

#elif defined(__linux__)
    std::string host;
    if (queryLocal) {
        char localHost[256] = {};
        if (::gethostname(localHost, sizeof(localHost) - 1) == 0) {
            localHost[sizeof(localHost) - 1] = '\0';
            host = localHost;
        }
    } else {
        host = std::string(*机器名);
    }

    struct in_addr fallbackAddr {};
    bool hasFallback = false;
    struct in_addr chosenAddr {};
    bool hasPreferred = false;

    if (!host.empty()) {
        struct addrinfo hints {};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;

        struct addrinfo* res = nullptr;
        if (::getaddrinfo(host.c_str(), nullptr, &hints, &res) == 0 && res) {
            for (const struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
                if (p->ai_family != AF_INET || !p->ai_addr) {
                    continue;
                }
                const auto& addr = reinterpret_cast<const struct sockaddr_in*>(p->ai_addr)->sin_addr;
                if (!hasFallback) {
                    fallbackAddr = addr;
                    hasFallback = true;
                }
                if (!is_ipv4_loopback(addr)) {
                    chosenAddr = addr;
                    hasPreferred = true;
                    break;
                }
            }
            ::freeaddrinfo(res);
        }
    }

    if (queryLocal && !hasPreferred) {
        struct ifaddrs* ifap = nullptr;
        if (::getifaddrs(&ifap) == 0 && ifap) {
            for (const struct ifaddrs* ifa = ifap; ifa != nullptr; ifa = ifa->ifa_next) {
                if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) {
                    continue;
                }
                if ((ifa->ifa_flags & IFF_UP) == 0 || (ifa->ifa_flags & IFF_LOOPBACK) != 0) {
                    continue;
                }
                const auto& addr = reinterpret_cast<const struct sockaddr_in*>(ifa->ifa_addr)->sin_addr;
                if (addr.s_addr != 0 && !is_ipv4_loopback(addr)) {
                    chosenAddr = addr;
                    hasPreferred = true;
                    break;
                }
            }
            ::freeifaddrs(ifap);
        }
    }

    if (!hasPreferred && !hasFallback) {
        return {};
    }

    char ipBuf[INET_ADDRSTRLEN] = {};
    const struct in_addr& target = hasPreferred ? chosenAddr : fallbackAddr;
    if (!::inet_ntop(AF_INET, &target, ipBuf, sizeof(ipBuf))) {
        return {};
    }
    return std::string(ipBuf);

#else
    (void)queryLocal;
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 47, eapi_fnGetIpFromHostName, fnGetIpFromHostName,
    (edk::command_desc{"取IP地址", "GetIpFromHostName",
        "根据指定的机器名取IP地址。失败返回空。", 2,
        edk::cmd_state_os(abi::OsFlag::Windows | abi::OsFlag::Linux | abi::OsFlag::Android)}),
    edk::arg("机器名", "要取得IP地址的机器名。"))
