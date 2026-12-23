#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <ifaddrs.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <edk.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace edk_lib::sock_lib {

namespace abi = edk::abi;

// Pointer-sized slot metadata: x86 keeps sdt_int for legacy e.exe compatibility; x64 uses sdt_ptr.
inline constexpr abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? abi::sdt_ptr : abi::sdt_int;

inline constexpr std::size_t kMaxRecvBytes = 20480u;

#ifdef _WIN32
using native_socket_t = SOCKET;
inline constexpr native_socket_t kInvalidSocket = INVALID_SOCKET;
inline constexpr int kSendFlags = 0;
#else
using native_socket_t = int;
inline constexpr native_socket_t kInvalidSocket = -1;
#ifdef MSG_NOSIGNAL
inline constexpr int kSendFlags = MSG_NOSIGNAL;
#else
inline constexpr int kSendFlags = 0;
#endif
#endif

// Hidden single-slot object representation shared by socket_server / socket_client / socket_udp.
// Zero-initialized objects hold id == 0, which is always safely treated as closed/uninitialized.
struct HandleBox {
    std::uintptr_t id = 0;
};
static_assert(sizeof(HandleBox) == sizeof(void*), "HandleBox must be pointer-sized");

// Type 3 「对方信息」 (halve_info) ABI layout:
//   member 0: 对方IP   (sdt_text -> char*)
//   member 1: 对方端口 (sdt_int  -> int32_t)
struct HalveInfo {
    char*        ip   = nullptr;
    std::int32_t port = 0;
};
static_assert(offsetof(HalveInfo, ip) == 0, "HalveInfo::ip must be at offset 0");
static_assert(offsetof(HalveInfo, port) == sizeof(char*), "HalveInfo::port offset mismatch");

// ============================================================================
// 1. Platform Socket Initialization & Lifecycle Helpers
// ============================================================================

inline bool ensure_winsock_ready() noexcept {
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

inline bool shutdown_and_close_socket(native_socket_t fd) noexcept {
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

inline void close_socket_quiet(native_socket_t fd) noexcept {
    if (fd == kInvalidSocket) {
        return;
    }
#ifdef _WIN32
    ::closesocket(fd);
#else
    ::close(fd);
#endif
}

// ============================================================================
// 2. Thread-Safe Socket Entries & Registries
// ============================================================================

struct SocketEntry {
    std::mutex      mtx;
    native_socket_t fd = kInvalidSocket;

    explicit SocketEntry(native_socket_t s) noexcept : fd(s) {}
    ~SocketEntry() noexcept { close(); }

    SocketEntry(const SocketEntry&) = delete;
    SocketEntry& operator=(const SocketEntry&) = delete;

    [[nodiscard]] native_socket_t load_fd() noexcept {
        std::lock_guard<std::mutex> lock(mtx);
        return fd;
    }

    bool close() noexcept {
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
};

struct ServerState {
    std::mutex                                                      mtx;
    native_socket_t                                                 listen_fd = kInvalidSocket;
    std::int32_t                                                    next_client_id = 1;
    std::unordered_map<std::int32_t, std::shared_ptr<SocketEntry>>  clients;

    explicit ServerState(native_socket_t s) noexcept : listen_fd(s) {}
    ~ServerState() noexcept { close_all(); }

    ServerState(const ServerState&) = delete;
    ServerState& operator=(const ServerState&) = delete;

    [[nodiscard]] native_socket_t load_listen_fd() noexcept {
        std::lock_guard<std::mutex> lock(mtx);
        return listen_fd;
    }

    [[nodiscard]] std::int32_t add_client(native_socket_t cfd) {
        if (cfd == kInvalidSocket) {
            return -1;
        }
        auto entry = std::make_shared<SocketEntry>(cfd);
        std::lock_guard<std::mutex> lock(mtx);
        if (listen_fd == kInvalidSocket) {
            // Server stopped concurrently; entry destructor closes cfd.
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

    [[nodiscard]] std::shared_ptr<SocketEntry> find_client(std::int32_t cid) noexcept {
        if (cid <= 0) {
            return nullptr;
        }
        std::lock_guard<std::mutex> lock(mtx);
        const auto it = clients.find(cid);
        return (it != clients.end()) ? it->second : nullptr;
    }

    bool close_client(std::int32_t cid) noexcept {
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

    bool close_all() noexcept {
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
};

template <typename T>
class HandleRegistry {
public:
    [[nodiscard]] std::uintptr_t insert(std::shared_ptr<T> item) {
        std::lock_guard<std::mutex> lock(mtx_);
        for (int tries = 0; tries < 65536; ++tries) {
            const std::uint32_t id = next_id_;
            next_id_ = (next_id_ >= 0x7FFFFFFFu) ? 1u : (next_id_ + 1u);
            const auto key = static_cast<std::uintptr_t>(id);
            if (map_.find(key) == map_.end()) {
                map_.emplace(key, std::move(item));
                return key;
            }
        }
        return 0;
    }

    [[nodiscard]] std::shared_ptr<T> find(std::uintptr_t id) noexcept {
        if (id == 0) {
            return nullptr;
        }
        std::lock_guard<std::mutex> lock(mtx_);
        const auto it = map_.find(id);
        return (it != map_.end()) ? it->second : nullptr;
    }

    [[nodiscard]] std::shared_ptr<T> remove(std::uintptr_t id) noexcept {
        if (id == 0) {
            return nullptr;
        }
        std::lock_guard<std::mutex> lock(mtx_);
        const auto it = map_.find(id);
        if (it == map_.end()) {
            return nullptr;
        }
        auto item = std::move(it->second);
        map_.erase(it);
        return item;
    }

    void clear_all() noexcept {
        std::unordered_map<std::uintptr_t, std::shared_ptr<T>> snapshot;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            snapshot.swap(map_);
        }
        for (auto& kv : snapshot) {
            if (kv.second) {
                if constexpr (std::is_same_v<T, ServerState>) {
                    kv.second->close_all();
                } else {
                    kv.second->close();
                }
            }
        }
    }

private:
    std::mutex                                          mtx_;
    std::uint32_t                                       next_id_ = 1;
    std::unordered_map<std::uintptr_t, std::shared_ptr<T>> map_;
};

inline HandleRegistry<ServerState>& server_registry() {
    static HandleRegistry<ServerState> reg;
    return reg;
}

inline HandleRegistry<SocketEntry>& socket_registry() {
    static HandleRegistry<SocketEntry> reg;
    return reg;
}

inline void cleanup_all() noexcept {
    try {
        server_registry().clear_all();
        socket_registry().clear_all();
    } catch (...) {
    }
}

// ============================================================================
// 3. Receiver Handle & Parameter Helpers
// ============================================================================

[[nodiscard]] inline HandleBox* get_handle_box(abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 1) {
        return nullptr;
    }
    return edk::get_compound_param<HandleBox>(args[0]);
}

[[nodiscard]] inline std::uintptr_t get_handle_id(abi::mdata_inf* args, std::int32_t argc) noexcept {
    auto* box = get_handle_box(args, argc);
    return box ? box->id : 0u;
}

inline void set_handle_id(abi::mdata_inf* args, std::int32_t argc, std::uintptr_t id) noexcept {
    if (auto* box = get_handle_box(args, argc)) {
        box->id = id;
    }
}

// Note: real e.exe / krnln.fnr passes AS_RECEIVE_VAR pointers in m_pBool without setting dt_is_var.
[[nodiscard]] inline abi::bool_t* init_optional_ok_param(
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

inline void write_halve_info_var(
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

// ============================================================================
// 4. Readiness Wait, Send/Recv, and Address Resolution
// ============================================================================

enum class WaitResult {
    Ready,
    Timeout,
    Error,
};

// timeout_ms semantics (matching sock.obj & sock.so):
//   0  -> wait infinitely
//  -1  -> non-blocking poll (0ms)
//  >0  -> wait up to timeout_ms milliseconds
//  <-1 -> invalid timeout (error)
[[nodiscard]] inline WaitResult wait_socket(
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

struct SendPayload {
    bool                        valid = false;
    std::array<std::uint8_t, 8> inline_buf{};
    const std::uint8_t*         ptr = nullptr;
    std::size_t                 len = 0;
};

[[nodiscard]] inline SendPayload extract_send_payload(const abi::mdata_inf& arg) noexcept {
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

[[nodiscard]] inline bool send_tcp_all(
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

[[nodiscard]] inline std::ptrdiff_t recv_tcp_once(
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

[[nodiscard]] inline std::string format_ipv4(const in_addr& addr) {
    char buf[INET_ADDRSTRLEN]{};
    const char* p = ::inet_ntop(AF_INET, &addr, buf, sizeof(buf));
    return p ? std::string(p) : std::string{};
}

[[nodiscard]] inline bool resolve_ipv4_address(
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

[[nodiscard]] inline std::int32_t query_local_port(native_socket_t fd) noexcept {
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

[[nodiscard]] inline std::string query_local_hostname() {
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

[[nodiscard]] inline std::vector<std::string> query_local_ipv4_list() {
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

// ============================================================================
// 5. Command Implementations (0..22)
// ============================================================================

// Cmd 0: 网络服务器.启动 (端口) -> 逻辑型
inline void cmd_start_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        if (!args || argc < 2 || !get_handle_box(args, argc) || !ensure_winsock_ready()) {
            return;
        }
        const std::int32_t port = args[1].m_int;
        if (port < 0 || port > 65535) {
            return;
        }

        const native_socket_t fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fd == kInvalidSocket) {
            return;
        }

#ifndef _WIN32
        const int reuse = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, static_cast<socklen_t>(sizeof(reuse)));
#endif

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(static_cast<std::uint16_t>(port));

        if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), static_cast<socklen_t>(sizeof(addr))) != 0) {
            close_socket_quiet(fd);
            return;
        }
        if (::listen(fd, SOMAXCONN) != 0) {
            close_socket_quiet(fd);
            return;
        }

        auto state = std::make_shared<ServerState>(fd);
        const std::uintptr_t new_id = server_registry().insert(std::move(state));
        if (new_id == 0) {
            return;
        }

        const std::uintptr_t old_id = get_handle_id(args, argc);
        set_handle_id(args, argc, new_id);
        if (old_id != 0) {
            if (auto old_srv = server_registry().remove(old_id)) {
                old_srv->close_all();
            }
        }
        if (result) result->m_bool = 1;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 1: 网络服务器.停止 () -> 逻辑型
inline void cmd_stop_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        const std::uintptr_t id = get_handle_id(args, argc);
        if (id == 0) {
            return;
        }
        auto srv = server_registry().remove(id);
        set_handle_id(args, argc, 0);
        if (!srv) {
            return;
        }
        const bool ok = srv->close_all();
        if (result) result->m_bool = ok ? 1 : 0;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 2: 网络服务器.监听 (等待时间) -> 整数型 (>0 client handle, 0 timeout, -1 error)
inline void cmd_accept_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_int = -1;
    try {
        if (!args || argc < 2) {
            return;
        }
        auto srv = server_registry().find(get_handle_id(args, argc));
        if (!srv) {
            return;
        }
        const native_socket_t lfd = srv->load_listen_fd();
        if (lfd == kInvalidSocket) {
            return;
        }
        const std::int32_t timeout_ms = args[1].m_int;
        const WaitResult wr = wait_socket(lfd, false, timeout_ms);
        if (wr == WaitResult::Error) {
            return;
        }
        if (wr == WaitResult::Timeout) {
            if (result) result->m_int = 0;
            return;
        }

        sockaddr_in peer{};
        socklen_t peer_len = static_cast<socklen_t>(sizeof(peer));
        native_socket_t cfd = kInvalidSocket;
#ifdef _WIN32
        cfd = ::accept(lfd, reinterpret_cast<sockaddr*>(&peer), &peer_len);
#else
        for (;;) {
            cfd = ::accept(lfd, reinterpret_cast<sockaddr*>(&peer), &peer_len);
            if (cfd < 0 && errno == EINTR) {
                continue;
            }
            break;
        }
#endif
        if (cfd == kInvalidSocket) {
            return;
        }

        const std::int32_t cid = srv->add_client(cfd);
        if (result) result->m_int = cid;
    } catch (...) {
        if (result) result->m_int = -1;
    }
}

// Cmd 3: 网络服务器.接收 (客户端句柄, 等待时间, [参考 是否成功]) -> 字节集
inline void cmd_recv_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_pBin = nullptr;
    abi::bool_t* p_ok = nullptr;
    try {
        p_ok = init_optional_ok_param(args, argc, 3);
        if (!args || argc < 3) {
            if (p_ok) *p_ok = 0;
            return;
        }
        auto srv = server_registry().find(get_handle_id(args, argc));
        if (!srv) {
            if (p_ok) *p_ok = 0;
            return;
        }
        auto client = srv->find_client(args[1].m_int);
        if (!client) {
            if (p_ok) *p_ok = 0;
            return;
        }
        const native_socket_t cfd = client->load_fd();
        if (cfd == kInvalidSocket) {
            if (p_ok) *p_ok = 0;
            return;
        }

        std::uint8_t buf[kMaxRecvBytes];
        const std::ptrdiff_t n = recv_tcp_once(cfd, buf, kMaxRecvBytes, args[2].m_int);
        if (n <= 0) {
            if (p_ok) *p_ok = 0;
            return;
        }
        if (result) {
            result->m_pBin = edk::host::clone_bin(
                std::span<const std::uint8_t>(buf, static_cast<std::size_t>(n)));
            if (!result->m_pBin && p_ok) {
                *p_ok = 0;
            }
        }
    } catch (...) {
        if (result) result->m_pBin = nullptr;
        if (p_ok) *p_ok = 0;
    }
}

// Cmd 4: 网络服务器.发送 (客户端句柄, 数据, 等待时间) -> 逻辑型
inline void cmd_send_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        if (!args || argc < 4) {
            return;
        }
        auto srv = server_registry().find(get_handle_id(args, argc));
        if (!srv) {
            return;
        }
        auto client = srv->find_client(args[1].m_int);
        if (!client) {
            return;
        }
        const SendPayload payload = extract_send_payload(args[2]);
        if (!payload.valid) {
            return;
        }
        const native_socket_t cfd = client->load_fd();
        if (cfd == kInvalidSocket) {
            return;
        }
        const bool ok = send_tcp_all(cfd, payload.ptr, payload.len, args[3].m_int);
        if (result) result->m_bool = ok ? 1 : 0;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 5: 网络服务器.断开连接 (客户端句柄) -> 逻辑型
inline void cmd_close_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        if (!args || argc < 2) {
            return;
        }
        auto srv = server_registry().find(get_handle_id(args, argc));
        if (!srv) {
            return;
        }
        const bool ok = srv->close_client(args[1].m_int);
        if (result) result->m_bool = ok ? 1 : 0;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 6: 网络服务器.取客户IP (客户端句柄) -> 文本型
inline void cmd_get_client_ip(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_pText = nullptr;
    try {
        if (!args || argc < 2) {
            return;
        }
        auto srv = server_registry().find(get_handle_id(args, argc));
        if (!srv) {
            return;
        }
        auto client = srv->find_client(args[1].m_int);
        if (!client) {
            return;
        }
        const native_socket_t cfd = client->load_fd();
        if (cfd == kInvalidSocket) {
            return;
        }
        sockaddr_in peer{};
        socklen_t len = static_cast<socklen_t>(sizeof(peer));
        if (::getpeername(cfd, reinterpret_cast<sockaddr*>(&peer), &len) != 0) {
            return;
        }
        const std::string ip = format_ipv4(peer.sin_addr);
        if (result && !ip.empty()) {
            result->m_pText = edk::host::clone_text(ip);
        }
    } catch (...) {
        if (result) result->m_pText = nullptr;
    }
}

// Cmd 7: 网络服务器.取客户端口 (客户端句柄) -> 整数型
inline void cmd_get_client_port(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_int = -1;
    try {
        if (!args || argc < 2) {
            return;
        }
        auto srv = server_registry().find(get_handle_id(args, argc));
        if (!srv) {
            return;
        }
        auto client = srv->find_client(args[1].m_int);
        if (!client) {
            return;
        }
        const native_socket_t cfd = client->load_fd();
        if (cfd == kInvalidSocket) {
            return;
        }
        sockaddr_in peer{};
        socklen_t len = static_cast<socklen_t>(sizeof(peer));
        if (::getpeername(cfd, reinterpret_cast<sockaddr*>(&peer), &len) != 0) {
            return;
        }
        if (result) result->m_int = static_cast<std::int32_t>(ntohs(peer.sin_port));
    } catch (...) {
        if (result) result->m_int = -1;
    }
}

// Cmd 8: 网络客户端.连接 (IP地址, 端口) -> 逻辑型
inline void cmd_connect_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        if (!args || argc < 3 || !get_handle_box(args, argc) || !ensure_winsock_ready()) {
            return;
        }
        const char* host_cstr = args[1].m_pText;
        if (!host_cstr || host_cstr[0] == '\0') {
            return;
        }
        sockaddr_in addr{};
        if (!resolve_ipv4_address(host_cstr, args[2].m_int, SOCK_STREAM, addr)) {
            return;
        }

        const native_socket_t fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fd == kInvalidSocket) {
            return;
        }

        int rc = -1;
#ifdef _WIN32
        rc = ::connect(fd, reinterpret_cast<const sockaddr*>(&addr), static_cast<socklen_t>(sizeof(addr)));
#else
        for (;;) {
            rc = ::connect(fd, reinterpret_cast<const sockaddr*>(&addr), static_cast<socklen_t>(sizeof(addr)));
            if (rc < 0 && errno == EINTR) {
                continue;
            }
            break;
        }
#endif
        if (rc != 0) {
            close_socket_quiet(fd);
            return;
        }

        auto entry = std::make_shared<SocketEntry>(fd);
        const std::uintptr_t new_id = socket_registry().insert(std::move(entry));
        if (new_id == 0) {
            return;
        }

        const std::uintptr_t old_id = get_handle_id(args, argc);
        set_handle_id(args, argc, new_id);
        if (old_id != 0) {
            if (auto old_sock = socket_registry().remove(old_id)) {
                old_sock->close();
            }
        }
        if (result) result->m_bool = 1;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 9: 网络客户端.断开 () -> 逻辑型
inline void cmd_client_close(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        const std::uintptr_t id = get_handle_id(args, argc);
        if (id == 0) {
            return;
        }
        auto entry = socket_registry().remove(id);
        set_handle_id(args, argc, 0);
        if (!entry) {
            return;
        }
        const bool ok = entry->close();
        if (result) result->m_bool = ok ? 1 : 0;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 10: 网络客户端.接收 (等待时间, [参考 是否成功]) -> 字节集
inline void cmd_recv_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_pBin = nullptr;
    abi::bool_t* p_ok = nullptr;
    try {
        p_ok = init_optional_ok_param(args, argc, 2);
        if (!args || argc < 2) {
            if (p_ok) *p_ok = 0;
            return;
        }
        auto entry = socket_registry().find(get_handle_id(args, argc));
        if (!entry) {
            if (p_ok) *p_ok = 0;
            return;
        }
        const native_socket_t fd = entry->load_fd();
        if (fd == kInvalidSocket) {
            if (p_ok) *p_ok = 0;
            return;
        }

        std::uint8_t buf[kMaxRecvBytes];
        const std::ptrdiff_t n = recv_tcp_once(fd, buf, kMaxRecvBytes, args[1].m_int);
        if (n <= 0) {
            if (p_ok) *p_ok = 0;
            return;
        }
        if (result) {
            result->m_pBin = edk::host::clone_bin(
                std::span<const std::uint8_t>(buf, static_cast<std::size_t>(n)));
            if (!result->m_pBin && p_ok) {
                *p_ok = 0;
            }
        }
    } catch (...) {
        if (result) result->m_pBin = nullptr;
        if (p_ok) *p_ok = 0;
    }
}

// Cmd 11: 网络客户端.发送 (数据, 等待时间) -> 逻辑型
inline void cmd_send_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        if (!args || argc < 3) {
            return;
        }
        auto entry = socket_registry().find(get_handle_id(args, argc));
        if (!entry) {
            return;
        }
        const SendPayload payload = extract_send_payload(args[1]);
        if (!payload.valid) {
            return;
        }
        const native_socket_t fd = entry->load_fd();
        if (fd == kInvalidSocket) {
            return;
        }
        const bool ok = send_tcp_all(fd, payload.ptr, payload.len, args[2].m_int);
        if (result) result->m_bool = ok ? 1 : 0;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 12: 网络数据报.配置 ([端口=0]) -> 逻辑型
inline void cmd_setup_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        if (!args || argc < 1 || !get_handle_box(args, argc) || !ensure_winsock_ready()) {
            return;
        }
        std::int32_t port = 0;
        if (argc >= 2 && args[1].m_dtDataType != abi::sdt_null) {
            port = args[1].m_int;
        }
        if (port < 0 || port > 65535) {
            return;
        }

        const native_socket_t fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (fd == kInvalidSocket) {
            return;
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(static_cast<std::uint16_t>(port));

        if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), static_cast<socklen_t>(sizeof(addr))) != 0) {
            close_socket_quiet(fd);
            return;
        }

        auto entry = std::make_shared<SocketEntry>(fd);
        const std::uintptr_t new_id = socket_registry().insert(std::move(entry));
        if (new_id == 0) {
            return;
        }

        const std::uintptr_t old_id = get_handle_id(args, argc);
        set_handle_id(args, argc, new_id);
        if (old_id != 0) {
            if (auto old_sock = socket_registry().remove(old_id)) {
                old_sock->close();
            }
        }
        if (result) result->m_bool = 1;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 13: 网络数据报.关闭 () -> 逻辑型
inline void cmd_close_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        const std::uintptr_t id = get_handle_id(args, argc);
        if (id == 0) {
            return;
        }
        auto entry = socket_registry().remove(id);
        set_handle_id(args, argc, 0);
        if (!entry) {
            return;
        }
        const bool ok = entry->close();
        if (result) result->m_bool = ok ? 1 : 0;
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 14: 网络数据报.接收 (等待时间, 参考 对方信息, [参考 是否成功]) -> 字节集
inline void cmd_recvfrom_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_pBin = nullptr;
    abi::bool_t* p_ok = nullptr;
    try {
        p_ok = init_optional_ok_param(args, argc, 3);
        if (!args || argc < 3) {
            if (p_ok) *p_ok = 0;
            return;
        }
        auto entry = socket_registry().find(get_handle_id(args, argc));
        if (!entry) {
            if (p_ok) *p_ok = 0;
            return;
        }
        const native_socket_t fd = entry->load_fd();
        if (fd == kInvalidSocket) {
            if (p_ok) *p_ok = 0;
            return;
        }

        const WaitResult wr = wait_socket(fd, false, args[1].m_int);
        if (wr != WaitResult::Ready) {
            if (p_ok) *p_ok = 0;
            return;
        }

        std::uint8_t buf[kMaxRecvBytes];
        sockaddr_in from{};
        socklen_t from_len = static_cast<socklen_t>(sizeof(from));
        std::ptrdiff_t n = -1;
#ifdef _WIN32
        n = static_cast<std::ptrdiff_t>(::recvfrom(
            fd, reinterpret_cast<char*>(buf), static_cast<int>(kMaxRecvBytes), 0,
            reinterpret_cast<sockaddr*>(&from), &from_len));
#else
        for (;;) {
            const ssize_t rc = ::recvfrom(
                fd, reinterpret_cast<char*>(buf), kMaxRecvBytes, 0,
                reinterpret_cast<sockaddr*>(&from), &from_len);
            if (rc < 0 && errno == EINTR) {
                continue;
            }
            n = static_cast<std::ptrdiff_t>(rc);
            break;
        }
#endif
        if (n <= 0) {
            if (p_ok) *p_ok = 0;
            return;
        }

        if (result) {
            result->m_pBin = edk::host::clone_bin(
                std::span<const std::uint8_t>(buf, static_cast<std::size_t>(n)));
            if (!result->m_pBin && p_ok) {
                *p_ok = 0;
            }
        }

        const std::string peer_ip = format_ipv4(from.sin_addr);
        const std::int32_t peer_port = static_cast<std::int32_t>(ntohs(from.sin_port));
        write_halve_info_var(args, argc, 2, peer_ip, peer_port);
    } catch (...) {
        if (result) result->m_pBin = nullptr;
        if (p_ok) *p_ok = 0;
    }
}

// Cmd 15: 网络数据报.发送 (对方信息, 数据, 等待时间) -> 逻辑型
inline void cmd_sendto_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_bool = 0;
    try {
        if (!args || argc < 4) {
            return;
        }
        auto entry = socket_registry().find(get_handle_id(args, argc));
        if (!entry) {
            return;
        }
        const auto* info = edk::get_compound_param<HalveInfo>(args, argc, 1);
        if (!info || !info->ip || info->ip[0] == '\0') {
            return;
        }
        sockaddr_in dest{};
        if (!resolve_ipv4_address(info->ip, info->port, SOCK_DGRAM, dest)) {
            return;
        }

        const SendPayload payload = extract_send_payload(args[2]);
        if (!payload.valid) {
            return;
        }

        const native_socket_t fd = entry->load_fd();
        if (fd == kInvalidSocket) {
            return;
        }
        if (wait_socket(fd, true, args[3].m_int) != WaitResult::Ready) {
            return;
        }

        const char empty = 0;
        const char* send_ptr = (payload.len > 0 && payload.ptr)
            ? reinterpret_cast<const char*>(payload.ptr)
            : &empty;

#ifdef _WIN32
        if (payload.len > static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
            return;
        }
        const int rc = ::sendto(
            fd, send_ptr, static_cast<int>(payload.len), kSendFlags,
            reinterpret_cast<const sockaddr*>(&dest), static_cast<socklen_t>(sizeof(dest)));
        if (result) result->m_bool = (rc >= 0) ? 1 : 0;
#else
        for (;;) {
            const ssize_t rc = ::sendto(
                fd, send_ptr, payload.len, kSendFlags,
                reinterpret_cast<const sockaddr*>(&dest), static_cast<socklen_t>(sizeof(dest)));
            if (rc < 0 && errno == EINTR) {
                continue;
            }
            if (result) result->m_bool = (rc >= 0) ? 1 : 0;
            break;
        }
#endif
    } catch (...) {
        if (result) result->m_bool = 0;
    }
}

// Cmd 16: 取本机名 () -> 文本型
inline void cmd_get_local_name(abi::mdata_inf* result) noexcept {
    if (result) result->m_pText = nullptr;
    try {
        const std::string name = query_local_hostname();
        if (result && !name.empty()) {
            result->m_pText = edk::host::clone_text(name);
        }
    } catch (...) {
        if (result) result->m_pText = nullptr;
    }
}

// Cmd 17: 取本机IP () -> 文本型数组
inline void cmd_get_local_ip(abi::mdata_inf* result) noexcept {
    if (result) result->m_pAryData = nullptr;
    try {
        const std::vector<std::string> ips = query_local_ipv4_list();
        if (result) {
            result->m_pAryData = edk::make_text_ary(ips);
        }
    } catch (...) {
        if (result) result->m_pAryData = nullptr;
    }
}

// Cmd 18: 网络客户端/网络数据报.取本机端口 () -> 整数型
inline void cmd_get_local_port(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result) result->m_int = -1;
    try {
        auto entry = socket_registry().find(get_handle_id(args, argc));
        if (!entry) {
            return;
        }
        const std::int32_t port = query_local_port(entry->load_fd());
        if (result) result->m_int = port;
    } catch (...) {
        if (result) result->m_int = -1;
    }
}

// Cmd 19: 取本机端口 (已废弃全局命令) -> 整数型 (始终返回 -1)
inline void cmd_get_local_port_old(abi::mdata_inf* result) noexcept {
    if (result) result->m_int = -1;
}

// Cmd 20: 网络服务器.析构函数 () -> 无
inline void cmd_server_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const std::uintptr_t id = get_handle_id(args, argc);
        if (id == 0) {
            return;
        }
        set_handle_id(args, argc, 0);
        if (auto srv = server_registry().remove(id)) {
            srv->close_all();
        }
    } catch (...) {
    }
}

// Cmd 21: 网络客户端.析构函数 () -> 无
inline void cmd_client_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const std::uintptr_t id = get_handle_id(args, argc);
        if (id == 0) {
            return;
        }
        set_handle_id(args, argc, 0);
        if (auto entry = socket_registry().remove(id)) {
            entry->close();
        }
    } catch (...) {
    }
}

// Cmd 22: 网络数据报.析构函数 () -> 无
inline void cmd_udp_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const std::uintptr_t id = get_handle_id(args, argc);
        if (id == 0) {
            return;
        }
        set_handle_id(args, argc, 0);
        if (auto entry = socket_registry().remove(id)) {
            entry->close();
        }
    } catch (...) {
    }
}

} // namespace edk_lib::sock_lib
