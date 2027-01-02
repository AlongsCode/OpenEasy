#include "sock_core.hpp"

#ifndef _WIN32
#include <cerrno>
#include <unistd.h>
#endif

#include <limits>
#include <span>

namespace edk_lib::sock_lib {

// 命令 0: 网络服务器.启动 (端口) -> 逻辑型
void cmd_start_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 1: 网络服务器.停止 () -> 逻辑型
void cmd_stop_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 2: 网络服务器.监听 (等待时间) -> 整数型 (>0 客户端句柄, 0 超时, -1 失败)
void cmd_accept_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 3: 网络服务器.接收 (客户端句柄, 等待时间, [参考 是否成功]) -> 字节集
void cmd_recv_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 4: 网络服务器.发送 (客户端句柄, 数据, 等待时间) -> 逻辑型
void cmd_send_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 5: 网络服务器.断开连接 (客户端句柄) -> 逻辑型
void cmd_close_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 6: 网络服务器.取客户IP (客户端句柄) -> 文本型
void cmd_get_client_ip(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 7: 网络服务器.取客户端口 (客户端句柄) -> 整数型
void cmd_get_client_port(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 8: 网络客户端.连接 (IP地址, 端口) -> 逻辑型
void cmd_connect_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 9: 网络客户端.断开 () -> 逻辑型
void cmd_client_close(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 10: 网络客户端.接收 (等待时间, [参考 是否成功]) -> 字节集
void cmd_recv_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 11: 网络客户端.发送 (数据, 等待时间) -> 逻辑型
void cmd_send_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 12: 网络数据报.配置 ([端口=0]) -> 逻辑型
void cmd_setup_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 13: 网络数据报.关闭 () -> 逻辑型
void cmd_close_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 14: 网络数据报.接收 (等待时间, 参考 对方信息, [参考 是否成功]) -> 字节集
void cmd_recvfrom_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 15: 网络数据报.发送 (对方信息, 数据, 等待时间) -> 逻辑型
void cmd_sendto_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 16: 取本机名 () -> 文本型
void cmd_get_local_name(abi::mdata_inf* result) noexcept {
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

// 命令 17: 取本机IP () -> 文本型数组
void cmd_get_local_ip(abi::mdata_inf* result) noexcept {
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

// 命令 18: 网络客户端/网络数据报.取本机端口 () -> 整数型
void cmd_get_local_port(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 19: 取本机端口 (已废弃全局命令) -> 整数型 (固定返回 -1)
void cmd_get_local_port_old(abi::mdata_inf* result) noexcept {
    if (result) result->m_int = -1;
}

// 命令 20: 网络服务器.析构函数 () -> 无
void cmd_server_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 21: 网络客户端.析构函数 () -> 无
void cmd_client_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept {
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

// 命令 22: 网络数据报.析构函数 () -> 无
void cmd_udp_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept {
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
