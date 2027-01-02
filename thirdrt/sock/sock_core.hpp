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
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#endif

#include <edk.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace edk_lib::sock_lib {

namespace abi = edk::abi;

// 指针宽度元数据槽：x86 保持 sdt_int 兼容旧版宿主，x64 使用 sdt_ptr。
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

// socket_server / socket_client / socket_udp 共用的隐藏单槽句柄盒。
// 零初始化对象 id == 0，始终按未打开/已关闭处理。
struct HandleBox {
    std::uintptr_t id = 0;
};
static_assert(sizeof(HandleBox) == sizeof(void*), "HandleBox must be pointer-sized");

// 类型 3「对方信息」(halve_info) ABI 内存布局：
//   成员 0: 对方IP   (sdt_text -> char*)
//   成员 1: 对方端口 (sdt_int  -> int32_t)
struct HalveInfo {
    char*        ip   = nullptr;
    std::int32_t port = 0;
};
static_assert(offsetof(HalveInfo, ip) == 0, "HalveInfo::ip must be at offset 0");
static_assert(offsetof(HalveInfo, port) == sizeof(char*), "HalveInfo::port offset mismatch");

// 平台套接字初始化与关闭
bool ensure_winsock_ready() noexcept;
bool shutdown_and_close_socket(native_socket_t fd) noexcept;
void close_socket_quiet(native_socket_t fd) noexcept;

// 线程安全套接字项与注册表
struct SocketEntry {
    std::mutex      mtx;
    native_socket_t fd = kInvalidSocket;

    explicit SocketEntry(native_socket_t s) noexcept;
    ~SocketEntry() noexcept;

    SocketEntry(const SocketEntry&) = delete;
    SocketEntry& operator=(const SocketEntry&) = delete;

    [[nodiscard]] native_socket_t load_fd() noexcept;
    bool close() noexcept;
};

struct ServerState {
    std::mutex                                                     mtx;
    native_socket_t                                                listen_fd = kInvalidSocket;
    std::int32_t                                                   next_client_id = 1;
    std::unordered_map<std::int32_t, std::shared_ptr<SocketEntry>> clients;

    explicit ServerState(native_socket_t s) noexcept;
    ~ServerState() noexcept;

    ServerState(const ServerState&) = delete;
    ServerState& operator=(const ServerState&) = delete;

    [[nodiscard]] native_socket_t load_listen_fd() noexcept;
    [[nodiscard]] std::int32_t add_client(native_socket_t cfd);
    [[nodiscard]] std::shared_ptr<SocketEntry> find_client(std::int32_t cid) noexcept;
    bool close_client(std::int32_t cid) noexcept;
    bool close_all() noexcept;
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
    std::mutex                                             mtx_;
    std::uint32_t                                          next_id_ = 1;
    std::unordered_map<std::uintptr_t, std::shared_ptr<T>> map_;
};

HandleRegistry<ServerState>& server_registry();
HandleRegistry<SocketEntry>& socket_registry();
void cleanup_all() noexcept;

// 对象句柄与参数读写辅助函数
[[nodiscard]] HandleBox* get_handle_box(abi::mdata_inf* args, std::int32_t argc) noexcept;
[[nodiscard]] std::uintptr_t get_handle_id(abi::mdata_inf* args, std::int32_t argc) noexcept;
void set_handle_id(abi::mdata_inf* args, std::int32_t argc, std::uintptr_t id) noexcept;
[[nodiscard]] abi::bool_t* init_optional_ok_param(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t index) noexcept;
void write_halve_info_var(
    abi::mdata_inf* args, std::int32_t argc, std::int32_t index,
    std::string_view ip, std::int32_t port) noexcept;

// 就绪等待、收发与地址解析
enum class WaitResult {
    Ready,
    Timeout,
    Error,
};

struct SendPayload {
    bool                        valid = false;
    std::array<std::uint8_t, 8> inline_buf{};
    const std::uint8_t*         ptr = nullptr;
    std::size_t                 len = 0;
};

[[nodiscard]] WaitResult wait_socket(
    native_socket_t fd, bool want_write, std::int32_t timeout_ms) noexcept;
[[nodiscard]] SendPayload extract_send_payload(const abi::mdata_inf& arg) noexcept;
[[nodiscard]] bool send_tcp_all(
    native_socket_t fd, const std::uint8_t* data, std::size_t len, std::int32_t timeout_ms) noexcept;
[[nodiscard]] std::ptrdiff_t recv_tcp_once(
    native_socket_t fd, std::uint8_t* buf, std::size_t max_len, std::int32_t timeout_ms) noexcept;
[[nodiscard]] std::string format_ipv4(const in_addr& addr);
[[nodiscard]] bool resolve_ipv4_address(
    const char* host, std::int32_t port, int socktype, sockaddr_in& out);
[[nodiscard]] std::int32_t query_local_port(native_socket_t fd) noexcept;
[[nodiscard]] std::string query_local_hostname();
[[nodiscard]] std::vector<std::string> query_local_ipv4_list();

// 导出命令实现 (0..22)
void cmd_start_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_stop_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_accept_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_recv_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_send_server(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_close_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_get_client_ip(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_get_client_port(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_connect_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_client_close(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_recv_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_send_client(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_setup_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_close_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_recvfrom_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_sendto_udp(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_get_local_name(abi::mdata_inf* result) noexcept;
void cmd_get_local_ip(abi::mdata_inf* result) noexcept;
void cmd_get_local_port(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_get_local_port_old(abi::mdata_inf* result) noexcept;
void cmd_server_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_client_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept;
void cmd_udp_obj_free(std::int32_t argc, abi::mdata_inf* args) noexcept;

} // namespace edk_lib::sock_lib
