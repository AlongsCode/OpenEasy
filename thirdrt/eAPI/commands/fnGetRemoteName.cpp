#include "../library.hpp"

#include <string>
#include <string_view>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#elif defined(__linux__)
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#ifndef NI_MAXHOST
#define NI_MAXHOST 1025
#endif
#endif

// 命令 46「取远程机器名」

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

std::string fnGetRemoteName(std::string_view IP地址) {
    if (IP地址.empty()) {
        return {};
    }

#if defined(_WIN32)
    WsaGuard wsa;
    if (!wsa.ok()) {
        return {};
    }

    const std::string ipStr(IP地址);
    wchar_t hostBuf[NI_MAXHOST] = {};

    struct sockaddr_in sa4 {};
    sa4.sin_family = AF_INET;
    if (::inet_pton(AF_INET, ipStr.c_str(), &sa4.sin_addr) == 1) {
        if (::GetNameInfoW(reinterpret_cast<const SOCKADDR*>(&sa4),
                static_cast<socklen_t>(sizeof(sa4)),
                hostBuf, static_cast<DWORD>(NI_MAXHOST),
                nullptr, 0, NI_NAMEREQD) == 0) {
            return edk::os::from_wide(hostBuf);
        }
        return {};
    }

    struct sockaddr_in6 sa6 {};
    sa6.sin6_family = AF_INET6;
    if (::inet_pton(AF_INET6, ipStr.c_str(), &sa6.sin6_addr) == 1) {
        if (::GetNameInfoW(reinterpret_cast<const SOCKADDR*>(&sa6),
                static_cast<socklen_t>(sizeof(sa6)),
                hostBuf, static_cast<DWORD>(NI_MAXHOST),
                nullptr, 0, NI_NAMEREQD) == 0) {
            return edk::os::from_wide(hostBuf);
        }
    }
    return {};

#elif defined(__linux__)
    const std::string ipStr(IP地址);
    char hostBuf[NI_MAXHOST] = {};

    struct sockaddr_in sa4 {};
    sa4.sin_family = AF_INET;
    if (::inet_pton(AF_INET, ipStr.c_str(), &sa4.sin_addr) == 1) {
        if (::getnameinfo(reinterpret_cast<const struct sockaddr*>(&sa4),
                static_cast<socklen_t>(sizeof(sa4)),
                hostBuf, static_cast<socklen_t>(sizeof(hostBuf)),
                nullptr, 0, NI_NAMEREQD) == 0) {
            return std::string(hostBuf);
        }
        return {};
    }

    struct sockaddr_in6 sa6 {};
    sa6.sin6_family = AF_INET6;
    if (::inet_pton(AF_INET6, ipStr.c_str(), &sa6.sin6_addr) == 1) {
        if (::getnameinfo(reinterpret_cast<const struct sockaddr*>(&sa6),
                static_cast<socklen_t>(sizeof(sa6)),
                hostBuf, static_cast<socklen_t>(sizeof(hostBuf)),
                nullptr, 0, NI_NAMEREQD) == 0) {
            return std::string(hostBuf);
        }
    }
    return {};

#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 46, eapi_fnGetRemoteName, fnGetRemoteName,
    (edk::command_desc{"取远程机器名", "GetRemoteName",
        "根据指定的IP地址取远程机器名称。失败返回空。", 2,
        edk::cmd_state_os(abi::OsFlag::Windows | abi::OsFlag::Linux | abi::OsFlag::Android)}),
    edk::arg("IP地址"))
