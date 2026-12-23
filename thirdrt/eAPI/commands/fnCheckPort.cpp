#include "../library.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#elif defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

// 命令 54「端口检测」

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

bool fnCheckPort(std::int32_t 端口, std::optional<std::string_view> IP地址) {
    if (端口 < 1 || 端口 > 65535) {
        return false;
    }

    constexpr auto kTotalTimeout = std::chrono::milliseconds(2000);
    const std::string host = (IP地址.has_value() && !IP地址->empty())
        ? std::string(*IP地址)
        : std::string("127.0.0.1");

#if defined(_WIN32)
    WsaGuard wsa;
    if (!wsa.ok()) {
        return false;
    }

    const std::wstring wideHost = edk::os::to_wide(host);
    const std::wstring widePort = std::to_wstring(端口);
    if (wideHost.empty()) {
        return false;
    }

    ADDRINFOW hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    PADDRINFOW res = nullptr;
    if (::GetAddrInfoW(wideHost.c_str(), widePort.c_str(), &hints, &res) != 0 || !res) {
        return false;
    }

    bool open = false;
    const auto deadline = std::chrono::steady_clock::now() + kTotalTimeout;

    for (const ADDRINFOW* ai = res; ai != nullptr && !open; ai = ai->ai_next) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            break;
        }
        const auto remainingMs = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        if (remainingMs <= 0) {
            break;
        }

        SOCKET sock = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock == INVALID_SOCKET) {
            continue;
        }

        u_long nonBlocking = 1;
        if (::ioctlsocket(sock, FIONBIO, &nonBlocking) != 0) {
            ::closesocket(sock);
            continue;
        }

        const int rc = ::connect(sock, ai->ai_addr, static_cast<int>(ai->ai_addrlen));
        if (rc == 0) {
            open = true;
        } else if (::WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set writeSet;
            fd_set exceptSet;
            FD_ZERO(&writeSet);
            FD_ZERO(&exceptSet);
            FD_SET(sock, &writeSet);
            FD_SET(sock, &exceptSet);

            timeval tv{};
            tv.tv_sec = static_cast<long>(remainingMs / 1000);
            tv.tv_usec = static_cast<long>((remainingMs % 1000) * 1000);

            const int sel = ::select(0, nullptr, &writeSet, &exceptSet, &tv);
            if (sel > 0 && FD_ISSET(sock, &writeSet) && !FD_ISSET(sock, &exceptSet)) {
                int soErr = 0;
                int errLen = static_cast<int>(sizeof(soErr));
                if (::getsockopt(sock, SOL_SOCKET, SO_ERROR,
                        reinterpret_cast<char*>(&soErr), &errLen) == 0 && soErr == 0) {
                    open = true;
                }
            }
        }

        ::closesocket(sock);
    }

    ::FreeAddrInfoW(res);
    return open;

#elif defined(__linux__)
    const std::string portStr = std::to_string(端口);
    struct addrinfo hints {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    struct addrinfo* res = nullptr;
    if (::getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res) {
        return false;
    }

    bool open = false;
    const auto deadline = std::chrono::steady_clock::now() + kTotalTimeout;

    for (const struct addrinfo* ai = res; ai != nullptr && !open; ai = ai->ai_next) {
        if (std::chrono::steady_clock::now() >= deadline) {
            break;
        }

        const int sock = ::socket(ai->ai_family, ai->ai_socktype | SOCK_NONBLOCK, ai->ai_protocol);
        if (sock < 0) {
            continue;
        }

        const int rc = ::connect(sock, ai->ai_addr, ai->ai_addrlen);
        if (rc == 0) {
            open = true;
        } else if (errno == EINPROGRESS) {
            for (;;) {
                const auto now = std::chrono::steady_clock::now();
                if (now >= deadline) {
                    break;
                }
                const auto remainingMs = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
                if (remainingMs <= 0) {
                    break;
                }

                struct pollfd pfd {};
                pfd.fd = sock;
                pfd.events = POLLOUT;

                const int pr = ::poll(&pfd, 1, static_cast<int>(remainingMs));
                if (pr < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    break;
                }
                if (pr > 0 && (pfd.revents & POLLOUT) != 0 && (pfd.revents & POLLERR) == 0) {
                    int soErr = 0;
                    socklen_t errLen = static_cast<socklen_t>(sizeof(soErr));
                    if (::getsockopt(sock, SOL_SOCKET, SO_ERROR, &soErr, &errLen) == 0 && soErr == 0) {
                        open = true;
                    }
                }
                break;
            }
        }

        ::close(sock);
    }

    ::freeaddrinfo(res);
    return open;

#else
    (void)host;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 54, eapi_fnCheckPort, fnCheckPort,
    (edk::command_desc{"端口检测", "CheckPort",
        "检测指定的端口是否开放。开放返回真；否则返回假。", 2,
        edk::cmd_state_os(abi::OsFlag::Windows | abi::OsFlag::Linux | abi::OsFlag::Android)}),
    edk::arg("端口", "检测的端口。"),
    edk::arg("IP地址", "置空则检测本机端口。"))
