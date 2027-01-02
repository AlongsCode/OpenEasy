#include "sock_core.hpp"

#ifndef _WIN32
#include <cerrno>
#include <ifaddrs.h>
#include <netdb.h>
#include <poll.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstring>
#include <limits>
#include <span>

namespace edk_lib::sock_lib {

bool ensure_winsock_ready() noexcept {
#ifdef _WIN32
    static std::once_flag once;
    static bool initialized = false;
    std::call_once(once, []() noexcept {
        WSADATA wsa{};
        initialized = (::WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    });
    return initialized;
#else
    return true;
#endif
}

bool shutdown_and_close_socket(native_socket_t fd) noexcept {
    if (fd == kInvalidSocket) {
        return false;
    }
#ifdef _WIN32
    ::shutdown(fd, SD_BOTH);
    return ::closesocket(fd) == 0;
#else
    ::shutdown(fd, SHUT_RDWR);
    return ::close(fd) == 0;
#endif
}

void close_socket_quiet(native_socket_t fd) noexcept {
    if (fd == kInvalidSocket) {
        return;
    }
#ifdef _WIN32
    ::closesocket(fd);
#else
    ::close(fd);
#endif
}

SocketEntry::SocketEntry(native_socket_t s) noexcept : fd(s) {}

SocketEntry::~SocketEntry() noexcept {
    close();
}

native_socket_t SocketEntry::load_fd() noexcept {
    std::lock_guard<std::mutex> lock(mtx);
    return fd;
}

bool SocketEntry::close() noexcept {
    native_socket_t s = kInvalidSocket;
    {
        std::lock_guard<std::mutex> lock(mtx);
        s = fd;
        fd = kInvalidSocket;
    }
    if (s == kInvalidSocket) {
        return false;
    }
    return shutdown_and_close_socket(s);
}

ServerState::ServerState(native_socket_t s) noexcept : listen_fd(s) {}

ServerState::~ServerState() noexcept {
    close_all();
}

native_socket_t ServerState::load_listen_fd() noexcept {
    std::lock_guard<std::mutex> lock(mtx);
    return listen_fd;
}

std::int32_t ServerState::add_client(native_socket_t cfd) {
    if (cfd == kInvalidSocket) {
        return -1;
    }
    auto entry = std::make_shared<SocketEntry>(cfd);
    std::lock_guard<std::mutex> lock(mtx);
    if (listen_fd == kInvalidSocket) {
        // 服务器已并发停止，由 entry 析构时自动关闭 cfd。
        return -1;
    }
    for (int tries = 0; tries < 65536; ++tries) {
        const std::int32_t id = next_client_id;
        next_client_id = (next_client_id == (std::numeric_limits<std::int32_t>::max)())
            ? 1
            : (next_client_id + 1);
        if (clients.find(id) == clients.end()) {
            clients.emplace(id, std::move(entry));
            return id;
        }
    }
    return -1;
}

std::shared_ptr<SocketEntry> ServerState::find_client(std::int32_t cid) noexcept {
    if (cid <= 0) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(mtx);
    const auto it = clients.find(cid);
    return (it != clients.end()) ? it->second : nullptr;
}

bool ServerState::close_client(std::int32_t cid) noexcept {
    if (cid <= 0) {
        return false;
    }
    std::shared_ptr<SocketEntry> entry;
    {
        std::lock_guard<std::mutex> lock(mtx);
        const auto it = clients.find(cid);
        if (it == clients.end()) {
            return false;
        }
        entry = std::move(it->second);
        clients.erase(it);
    }
    return entry ? entry->close() : false;
}

bool ServerState::close_all() noexcept {
    native_socket_t s = kInvalidSocket;
    std::unordered_map<std::int32_t, std::shared_ptr<SocketEntry>> to_close;
    {
        std::lock_guard<std::mutex> lock(mtx);
        s = listen_fd;
        listen_fd = kInvalidSocket;
        to_close.swap(clients);
    }
    for (auto& kv : to_close) {
        if (kv.second) {
            kv.second->close();
        }
    }
    if (s == kInvalidSocket) {
        return false;
    }
    return shutdown_and_close_socket(s);
}

HandleRegistry<ServerState>& server_registry() {
    static HandleRegistry<ServerState> reg;
    return reg;
}

HandleRegistry<SocketEntry>& socket_registry() {
    static HandleRegistry<SocketEntry> reg;
    return reg;
}

void cleanup_all() noexcept {
    try {
        server_registry().clear_all();
        socket_registry().clear_all();
    } catch (...) {
    }
}

HandleBox* get_handle_box(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 1) {
        return nullptr;
    }
    return edk::get_compound_param<HandleBox>(args[0]);
}

std::uintptr_t get_handle_id(abi::mdata_inf* args, std::int32_t argc) noexcept {
    auto* box = get_handle_box(args, argc);
    return box ? box->id : 0u;
}

void set_handle_id(abi::mdata_inf* args, std::int32_t argc, std::uintptr_t id) noexcept {
    if (auto* box = get_handle_box(args, argc)) {
        box->id = id;
    }
}

// 传统宿主在传递 AS_RECEIVE_VAR 布尔参考参数时通过 m_pBool 传入指针，可能不置位 dt_is_var。
abi::bool_t* init_optional_ok_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t index) noexcept {
    if (!args || argc <= index) {
        return nullptr;
    }
    if (args[index].m_dtDataType == abi::sdt_null) {
        return nullptr;
    }
    abi::bool_t* p_ok = args[index].m_pBool;
    if (p_ok) {
        *p_ok = 1;
    }
    return p_ok;
}

void write_halve_info_var(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t index,
    std::string_view ip, std::int32_t port) noexcept {
    if (!args || argc <= index || args[index].m_dtDataType == abi::sdt_null) {
        return;
    }
    void** pp = args[index].m_ppCompoundData;
    if (!pp) {
        return;
    }
    auto* info = static_cast<HalveInfo*>(*pp);
    if (!info) {
        info = static_cast<HalveInfo*>(edk::host::alloc(sizeof(HalveInfo)));
        if (!info) {
            return;
        }
        info->ip = nullptr;
        info->port = 0;
        *pp = info;
    }
    edk::set_text_field(info->ip, ip);
    info->port = port;
}

// timeout_ms 语义（与原版 sock 保持一致）：
//   0  -> 无限等待
//  -1  -> 非阻塞轮询 (0ms)
//  >0  -> 最多等待 timeout_ms 毫秒
//  <-1 -> 非法超时（返回错误）
WaitResult wait_socket(
    native_socket_t fd, bool want_write, std::int32_t timeout_ms) noexcept {
    if (fd == kInvalidSocket || timeout_ms < -1) {
        return WaitResult::Error;
    }
#ifdef _WIN32
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(fd, &fds);

    timeval tv{};
    timeval* ptv = nullptr;
    if (timeout_ms == -1) {
        tv.tv_sec = 0;
        tv.tv_usec = 0;
        ptv = &tv;
    } else if (timeout_ms > 0) {
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        ptv = &tv;
    }

    const int rc = ::select(
        0,
        want_write ? nullptr : &fds,
        want_write ? &fds : nullptr,
        nullptr,
        ptv);
    if (rc < 0) {
        return WaitResult::Error;
    }
    if (rc == 0) {
        return WaitResult::Timeout;
    }
    return FD_ISSET(fd, &fds) ? WaitResult::Ready : WaitResult::Timeout;
#else
    using clock = std::chrono::steady_clock;
    const bool infinite = (timeout_ms == 0);
    const auto deadline = (timeout_ms > 0)
        ? (clock::now() + std::chrono::milliseconds(timeout_ms))
        : clock::time_point{};

    for (;;) {
        int poll_ms = 0;
        if (infinite) {
            poll_ms = -1;
        } else if (timeout_ms == -1) {
            poll_ms = 0;
        } else {
            const auto now = clock::now();
            if (now >= deadline) {
                return WaitResult::Timeout;
            }
            const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
            if (rem <= 0) {
                poll_ms = 1;
            } else if (rem > static_cast<long long>((std::numeric_limits<int>::max)())) {
                poll_ms = (std::numeric_limits<int>::max)();
            } else {
                poll_ms = static_cast<int>(rem);
            }
        }

        pollfd pfd{};
        pfd.fd = fd;
        pfd.events = static_cast<short>(want_write ? POLLOUT : POLLIN);
        pfd.revents = 0;

        const int rc = ::poll(&pfd, 1, poll_ms);
        if (rc < 0) {
            if (errno == EINTR) {
                if (timeout_ms == -1) {
                    return WaitResult::Timeout;
                }
                continue;
            }
            return WaitResult::Error;
        }
        if (rc == 0) {
            return WaitResult::Timeout;
        }
        if ((pfd.revents & POLLNVAL) != 0) {
            return WaitResult::Error;
        }
        const short ready_mask = static_cast<short>((want_write ? POLLOUT : POLLIN) | POLLERR | POLLHUP);
        if ((pfd.revents & ready_mask) != 0) {
            return WaitResult::Ready;
        }
        return WaitResult::Timeout;
    }
#endif
}

SendPayload extract_send_payload(const abi::mdata_inf& arg) noexcept {
    SendPayload out{};
    const abi::data_type_t dt = arg.m_dtDataType;
    switch (dt) {
    case abi::sdt_byte:
        out.inline_buf[0] = arg.m_byte;
        out.ptr = out.inline_buf.data();
        out.len = 1;
        out.valid = true;
        return out;
    case abi::sdt_short:
        std::memcpy(out.inline_buf.data(), &arg.m_short, sizeof(arg.m_short));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_short);
        out.valid = true;
        return out;
    case abi::sdt_uint16:
        std::memcpy(out.inline_buf.data(), &arg.m_uint16, sizeof(arg.m_uint16));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_uint16);
        out.valid = true;
        return out;
    case abi::sdt_int:
        std::memcpy(out.inline_buf.data(), &arg.m_int, sizeof(arg.m_int));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_int);
        out.valid = true;
        return out;
    case abi::sdt_uint32:
        std::memcpy(out.inline_buf.data(), &arg.m_uint, sizeof(arg.m_uint));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_uint);
        out.valid = true;
        return out;
    case abi::sdt_int64:
        std::memcpy(out.inline_buf.data(), &arg.m_int64, sizeof(arg.m_int64));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_int64);
        out.valid = true;
        return out;
    case abi::sdt_uint64:
        std::memcpy(out.inline_buf.data(), &arg.m_uint64, sizeof(arg.m_uint64));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_uint64);
        out.valid = true;
        return out;
    case abi::sdt_float:
        std::memcpy(out.inline_buf.data(), &arg.m_float, sizeof(arg.m_float));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_float);
        out.valid = true;
        return out;
    case abi::sdt_double:
        std::memcpy(out.inline_buf.data(), &arg.m_double, sizeof(arg.m_double));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_double);
        out.valid = true;
        return out;
    case abi::sdt_bool:
        std::memcpy(out.inline_buf.data(), &arg.m_bool, sizeof(arg.m_bool));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_bool);
        out.valid = true;
        return out;
    case abi::sdt_date_time:
        std::memcpy(out.inline_buf.data(), &arg.m_date, sizeof(arg.m_date));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_date);
        out.valid = true;
        return out;
    case abi::sdt_int_ptr:
        std::memcpy(out.inline_buf.data(), &arg.m_intptr, sizeof(arg.m_intptr));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_intptr);
        out.valid = true;
        return out;
    case abi::sdt_ptr:
        std::memcpy(out.inline_buf.data(), &arg.m_uintptr, sizeof(arg.m_uintptr));
        out.ptr = out.inline_buf.data();
        out.len = sizeof(arg.m_uintptr);
        out.valid = true;
        return out;
    case abi::sdt_text:
        if (arg.m_pText) {
            out.ptr = reinterpret_cast<const std::uint8_t*>(arg.m_pText);
            out.len = std::strlen(arg.m_pText);
        } else {
            out.ptr = nullptr;
            out.len = 0;
        }
        out.valid = true;
        return out;
    case abi::sdt_bin: {
        const auto sp = edk::bin_to_span(arg.m_pBin);
        out.ptr = sp.data();
        out.len = sp.size();
        out.valid = true;
        return out;
    }
    default:
        return out;
    }
}

bool send_tcp_all(
    native_socket_t fd, const std::uint8_t* data, std::size_t len, std::int32_t timeout_ms) noexcept {
    if (fd == kInvalidSocket || timeout_ms < -1) {
        return false;
    }
    if (len == 0) {
        if (wait_socket(fd, true, timeout_ms) != WaitResult::Ready) {
            return false;
        }
        const char empty = 0;
#ifdef _WIN32
        return ::send(fd, &empty, 0, kSendFlags) >= 0;
#else
        for (;;) {
            const ssize_t rc = ::send(fd, &empty, 0, kSendFlags);
            if (rc < 0 && errno == EINTR) {
                continue;
            }
            return rc >= 0;
        }
#endif
    }
    if (!data) {
        return false;
    }

    using clock = std::chrono::steady_clock;
    const auto deadline = (timeout_ms > 0)
        ? (clock::now() + std::chrono::milliseconds(timeout_ms))
        : clock::time_point{};

    std::size_t sent = 0;
    while (sent < len) {
        std::int32_t wait_ms = timeout_ms;
        if (timeout_ms > 0 && sent > 0) {
            const auto now = clock::now();
            if (now >= deadline) {
                return false;
            }
            const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
            wait_ms = (rem <= 0)
                ? 1
                : static_cast<std::int32_t>((std::min)(rem, static_cast<std::chrono::milliseconds::rep>((std::numeric_limits<std::int32_t>::max)())));
        }

        if (wait_socket(fd, true, wait_ms) != WaitResult::Ready) {
            return false;
        }

        const std::size_t remain = len - sent;
#ifdef _WIN32
        const int chunk = static_cast<int>((std::min)(remain, static_cast<std::size_t>((std::numeric_limits<int>::max)())));
        const int n = ::send(fd, reinterpret_cast<const char*>(data + sent), chunk, kSendFlags);
        if (n <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(n);
#else
        const ssize_t n = ::send(fd, reinterpret_cast<const char*>(data + sent), remain, kSendFlags);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        sent += static_cast<std::size_t>(n);
#endif
    }
    return true;
}

std::ptrdiff_t recv_tcp_once(
    native_socket_t fd, std::uint8_t* buf, std::size_t max_len, std::int32_t timeout_ms) noexcept {
    if (fd == kInvalidSocket || !buf || max_len == 0 || timeout_ms < -1) {
        return -1;
    }
    const WaitResult wr = wait_socket(fd, false, timeout_ms);
    if (wr == WaitResult::Error) {
        return -1;
    }
    if (wr == WaitResult::Timeout) {
        return -3;
    }
#ifdef _WIN32
    const int n = ::recv(fd, reinterpret_cast<char*>(buf), static_cast<int>(max_len), 0);
    return (n > 0) ? static_cast<std::ptrdiff_t>(n) : -4;
#else
    for (;;) {
        const ssize_t n = ::recv(fd, reinterpret_cast<char*>(buf), max_len, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return (n > 0) ? static_cast<std::ptrdiff_t>(n) : -4;
    }
#endif
}

std::string format_ipv4(const in_addr& addr) {
    char buf[INET_ADDRSTRLEN]{};
    const char* p = ::inet_ntop(AF_INET, &addr, buf, sizeof(buf));
    return p ? std::string(p) : std::string{};
}

bool resolve_ipv4_address(
    const char* host, std::int32_t port, int socktype, sockaddr_in& out) {
    if (!host || host[0] == '\0' || port < 0 || port > 65535) {
        return false;
    }
    out = {};
    out.sin_family = AF_INET;
    out.sin_port = htons(static_cast<std::uint16_t>(port));

    if (::inet_pton(AF_INET, host, &out.sin_addr) == 1) {
        return true;
    }

#ifdef _WIN32
    const std::wstring whost = edk::os::u8_to_os_string(host);
    if (whost.empty()) {
        return false;
    }
    ADDRINFOW hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = socktype;
    ADDRINFOW* res = nullptr;
    if (::GetAddrInfoW(whost.c_str(), nullptr, &hints, &res) != 0 || !res) {
        return false;
    }
    bool found = false;
    for (ADDRINFOW* p = res; p != nullptr; p = p->ai_next) {
        if (p->ai_family == AF_INET && p->ai_addr && p->ai_addrlen >= sizeof(sockaddr_in)) {
            const auto* sin = reinterpret_cast<const sockaddr_in*>(p->ai_addr);
            out.sin_addr = sin->sin_addr;
            found = true;
            break;
        }
    }
    ::FreeAddrInfoW(res);
    return found;
#else
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = socktype;
    addrinfo* res = nullptr;
    if (::getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) {
        return false;
    }
    bool found = false;
    for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
        if (p->ai_family == AF_INET && p->ai_addr && p->ai_addrlen >= sizeof(sockaddr_in)) {
            const auto* sin = reinterpret_cast<const sockaddr_in*>(p->ai_addr);
            out.sin_addr = sin->sin_addr;
            found = true;
            break;
        }
    }
    ::freeaddrinfo(res);
    return found;
#endif
}

std::int32_t query_local_port(native_socket_t fd) noexcept {
    if (fd == kInvalidSocket) {
        return -1;
    }
    sockaddr_in addr{};
    socklen_t len = static_cast<socklen_t>(sizeof(addr));
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        return -1;
    }
    return static_cast<std::int32_t>(ntohs(addr.sin_port));
}

std::string query_local_hostname() {
    if (!ensure_winsock_ready()) {
        return {};
    }
#ifdef _WIN32
    wchar_t wbuf[256]{};
    if (::GetHostNameW(wbuf, static_cast<int>(std::size(wbuf))) != 0) {
        return {};
    }
    wbuf[std::size(wbuf) - 1] = L'\0';
    return edk::os::from_wide(wbuf);
#else
    char buf[256]{};
    if (::gethostname(buf, sizeof(buf) - 1) != 0) {
        return {};
    }
    buf[sizeof(buf) - 1] = '\0';
    return std::string(buf);
#endif
}

std::vector<std::string> query_local_ipv4_list() {
    std::vector<std::string> ips;
    if (!ensure_winsock_ready()) {
        return ips;
    }

    auto append_unique = [&ips](std::string ip) {
        if (!ip.empty() && std::find(ips.begin(), ips.end(), ip) == ips.end()) {
            ips.push_back(std::move(ip));
        }
    };

#ifdef _WIN32
    wchar_t wname[256]{};
    if (::GetHostNameW(wname, static_cast<int>(std::size(wname))) == 0) {
        wname[std::size(wname) - 1] = L'\0';
        ADDRINFOW hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        ADDRINFOW* res = nullptr;
        if (::GetAddrInfoW(wname, nullptr, &hints, &res) == 0 && res) {
            for (ADDRINFOW* p = res; p != nullptr; p = p->ai_next) {
                if (p->ai_family == AF_INET && p->ai_addr && p->ai_addrlen >= sizeof(sockaddr_in)) {
                    const auto* sin = reinterpret_cast<const sockaddr_in*>(p->ai_addr);
                    append_unique(format_ipv4(sin->sin_addr));
                }
            }
            ::FreeAddrInfoW(res);
        }
    }
#else
    char name[256]{};
    if (::gethostname(name, sizeof(name) - 1) == 0) {
        name[sizeof(name) - 1] = '\0';
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* res = nullptr;
        if (::getaddrinfo(name, nullptr, &hints, &res) == 0 && res) {
            for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
                if (p->ai_family == AF_INET && p->ai_addr && p->ai_addrlen >= sizeof(sockaddr_in)) {
                    const auto* sin = reinterpret_cast<const sockaddr_in*>(p->ai_addr);
                    append_unique(format_ipv4(sin->sin_addr));
                }
            }
            ::freeaddrinfo(res);
        }
    }
    if (ips.empty()) {
        ifaddrs* ifap = nullptr;
        if (::getifaddrs(&ifap) == 0 && ifap) {
            for (ifaddrs* p = ifap; p != nullptr; p = p->ifa_next) {
                if (p->ifa_addr && p->ifa_addr->sa_family == AF_INET) {
                    const auto* sin = reinterpret_cast<const sockaddr_in*>(p->ifa_addr);
                    append_unique(format_ipv4(sin->sin_addr));
                }
            }
            ::freeifaddrs(ifap);
        }
    }
#endif
    return ips;
}

} // namespace edk_lib::sock_lib
