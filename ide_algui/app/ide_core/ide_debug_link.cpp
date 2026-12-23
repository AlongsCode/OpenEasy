#include "ide_debug_link.hpp"

#include <chrono>
#include <cstring>
#include <random>
#include <thread>
#include <unordered_set>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace easycore_ide::core::detail {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket invalid = INVALID_SOCKET;
void close_socket(Socket s) { if (s != invalid) ::closesocket(s); }
bool nonblocking(Socket s) {
    u_long enabled = 1;
    return ::ioctlsocket(s, FIONBIO, &enabled) == 0;
}
int wait_io(Socket s, bool writing, int ms) {
    WSAPOLLFD p{s, static_cast<short>(writing ? POLLWRNORM : POLLRDNORM), 0};
    return ::WSAPoll(&p, 1, ms);
}
constexpr int send_flags = 0;
#else
using Socket = int;
constexpr Socket invalid = -1;
void close_socket(Socket s) { if (s != invalid) ::close(s); }
bool nonblocking(Socket s) {
    return ::fcntl(s, F_SETFL, O_NONBLOCK) == 0 && ::fcntl(s, F_SETFD, FD_CLOEXEC) == 0;
}
int wait_io(Socket s, bool writing, int ms) {
    pollfd p{s, static_cast<short>(writing ? POLLOUT : POLLIN), 0};
    return ::poll(&p, 1, ms);
}
constexpr int send_flags = MSG_NOSIGNAL;
#endif
} // namespace

struct DebugLink::Impl {
    const std::atomic<bool>& stopping;
    Socket listener = invalid, peer = invalid;
    std::string token;
    uint16_t target_port = 0;
#ifdef _WIN32
    bool initialized = false;
#endif

    explicit Impl(const std::atomic<bool>& stop) : stopping(stop) {}

    ~Impl() {
        if (stopping && target_port && peer != invalid) {
            const wire::Command quit{wire::Detach, 0, 0};
            ::send(peer, reinterpret_cast<const char*>(&quit), sizeof(quit), send_flags);
        }
        close_socket(peer);
        close_socket(listener);
#ifdef _WIN32
        if (initialized) ::WSACleanup();
#endif
    }

    // 限制整帧的时间，避免片段不断到达导致接收超时被反复重置。
    bool read(void* data, size_t bytes, Clock::time_point deadline) const {
        auto* dst = static_cast<char*>(data);
        while (bytes) {
            if (stopping || Clock::now() >= deadline) return false;
            const int ready = wait_io(peer, false, 40);
            if (ready < 0) return false;
            if (!ready) continue;
            const auto got = ::recv(peer, dst, static_cast<int>(bytes), 0);
            if (got <= 0) return false;
            bytes -= static_cast<size_t>(got);
            dst += got;
        }
        return true;
    }
};

DebugLink::DebugLink(const std::atomic<bool>& stop) : impl_(std::make_unique<Impl>(stop)) {}
DebugLink::~DebugLink() = default;

bool DebugLink::prepare(uint16_t& port, std::string& token, bool linux_target) {
    auto& link = *impl_;
#ifdef _WIN32
    WSADATA data{};
    if (::WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
    link.initialized = true;
    int size = sizeof(sockaddr_in);
#else
    socklen_t size = sizeof(sockaddr_in);
#endif
    auto& s = link.listener;
    s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == invalid || !nonblocking(s)) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        (!linux_target && ::listen(s, 4) != 0) || ::getsockname(s, reinterpret_cast<sockaddr*>(&addr), &size) != 0)
        return false;
    std::random_device random;
    std::uniform_int_distribution<int> nibble(0, 15);
    link.token.resize(sizeof(wire::Hello::token));
    for (char& c : link.token) c = "0123456789abcdef"[nibble(random)];
    token = link.token;
    port = ntohs(addr.sin_port);
    if (linux_target) {
        // WSL2 的 localhost 转发方向是 Windows 主动连接 Linux。
        link.target_port = port;
        close_socket(std::exchange(s, invalid));
    }
    return true;
}

bool DebugLink::authenticate(uint32_t& pid) {
    auto& link = *impl_;
    const auto deadline = Clock::now() + 15s;
    while (!link.stopping) {
        if (link.target_port) {
            if (Clock::now() >= deadline) return false;
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = htons(link.target_port);
            link.peer = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (link.peer == invalid || !nonblocking(link.peer)) return false;
            const auto result = ::connect(link.peer, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
            if ((result && wait_io(link.peer, true, 250) <= 0) ||
                !send_bytes(link.token.data(), link.token.size())) {
                close_socket(std::exchange(link.peer, invalid));
                std::this_thread::sleep_for(50ms);
                continue;
            }
        } else {
            const int ready = wait_io(link.listener, false, 40);
            if (ready < 0) return false;
            if (!ready) continue;
            link.peer = ::accept(link.listener, nullptr, nullptr);
            if (link.peer == invalid) continue;
            if (!nonblocking(link.peer)) return false;
        }
        wire::Hello hello{};
        if (link.read(&hello, sizeof(hello), Clock::now() + 1s) &&
            hello.magic == wire::Magic && hello.pid != 0 &&
            !std::memcmp(hello.token, link.token.data(), sizeof(hello.token))) {
            close_socket(std::exchange(link.listener, invalid));
            pid = hello.pid;
            return true;
        }
        close_socket(std::exchange(link.peer, invalid));
    }
    return false;
}

bool DebugLink::send(std::span<const wire::Command> commands) {
    return send_bytes(commands.data(), commands.size_bytes());
}

bool DebugLink::inspect(const easyc::source_debug::values::Request& request) {
    const wire::Command cmd{request.op, request.node, static_cast<uint32_t>(request.bytes.size())};
    return send_bytes(&cmd, sizeof(cmd)) && send_bytes(request.bytes.data(), request.bytes.size());
}

bool DebugLink::send_bytes(const void* data, size_t bytes) {
    const auto& link = *impl_;
    const auto deadline = Clock::now() + 2s;
    auto* src = static_cast<const char*>(data);
    while (bytes) {
        if (link.stopping || Clock::now() >= deadline) return false;
        const int ready = wait_io(link.peer, true, 40);
        if (ready < 0) return false;
        if (!ready) continue;
        const auto sent = ::send(link.peer, src, static_cast<int>(bytes), send_flags);
        if (sent <= 0) return false;
        src += sent;
        bytes -= static_cast<size_t>(sent);
    }
    return true;
}

DebugLink::Result DebugLink::receive(RemoteStop& stop) {
    const auto& link = *impl_;
    const int ready = wait_io(link.peer, false, 20);
    if (ready == 0) return Result::Idle;
    const auto deadline = Clock::now() + 4s;
    auto& hdr = stop.header;
    if (ready < 0 || !link.read(&hdr, sizeof(hdr), deadline)) return Result::Closed;
    if ((hdr.reason < wire::Breakpoint || hdr.reason > wire::Rejected) ||
        !hdr.threads || hdr.threads > wire::MaxThreads ||
        !hdr.frames || hdr.frames > wire::MaxFrames || hdr.variables > wire::MaxVariables)
        return Result::Malformed;
    const size_t threads_size = hdr.threads * sizeof(wire::Thread);
    stop.threads.resize(hdr.threads);
    if (!link.read(stop.threads.data(), threads_size, deadline)) return Result::Malformed;
    std::unordered_set<uint32_t> tids;
    const wire::Thread* selected = nullptr;
    bool stopped = false;
    for (const auto& t : stop.threads) {
        if (!t.tid || !tids.insert(t.tid).second || t.frames > wire::MaxFrames) return Result::Malformed;
        if (t.tid == hdr.stopped_tid && t.frames) stopped = true;
        if (t.tid == hdr.selected_tid) selected = &t;
    }
    if (!stopped || !selected || selected->frames != hdr.frames ||
        ((hdr.reason == wire::Breakpoint || hdr.reason == wire::Step) && hdr.stopped_tid != hdr.selected_tid))
        return Result::Malformed;
    const size_t frames_size = hdr.frames * sizeof(wire::Frame);
    stop.frames.resize(hdr.frames);
    if (!link.read(stop.frames.data(), frames_size, deadline)) return Result::Malformed;
    if (selected->handler != stop.frames.front().handler || selected->offset != stop.frames.front().offset)
        return Result::Malformed;
    size_t budget = wire::MaxSnapshot - sizeof(hdr) - threads_size - frames_size - hdr.variables * sizeof(wire::Variable);
    stop.variables.resize(hdr.variables);
    uint32_t seen = 0;
    for (auto& [var, text] : stop.variables) {
        if (!link.read(&var, sizeof(var), deadline) || var.parent > seen || var.size > budget)
            return Result::Malformed;
        const auto limit = (var.flags & wire::Text) ? wire::MaxText : (var.flags & wire::Binary) ? 12u : 0u;
        if (var.size > limit) return Result::Malformed;
        ++seen;
        budget -= var.size;
        text.resize(var.size);
        if (!link.read(text.data(), var.size, deadline)) return Result::Malformed;
    }
    return Result::Paused;
}
} // namespace easycore_ide::core::detail
