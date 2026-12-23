// Linked by EasyCL only for cooperative source debugging on Linux and Android.
#include "source_debug_values.hpp"

#include <sys/socket.h>
#include <sys/syscall.h>
#ifdef __ANDROID__
#include <android/log.h>
#include <sys/un.h>
#else
#include <cstdio>
#include <cstdlib>
#include <netinet/in.h>
#include <poll.h>
#endif
#include <unistd.h>
#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <vector>

using easyc::source_debug::wire::DebugField;
extern "C" {
extern const DebugField easy_debug_fields[];
extern const uint32_t easy_debug_field_count;
void* krnl_MMallocNoCheck(uint32_t);
void krnl_MFree(void*);
}

namespace {
using namespace easyc::source_debug::wire;
namespace values = easyc::source_debug::values;
using values::Slot;

#ifndef __ANDROID__
[[noreturn]] void debug_error(const char* message) {
    std::fprintf(stderr, "OpenEasy source debugger: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// WSL forwards a guest loopback listener to the Windows IDE. Authenticate the
// incoming peer before returning Hello or exposing any application state.
int accept_ide(const char* token, const char* port) {
    if (!token || std::strlen(token) != sizeof(Hello::token) ||
        std::strspn(token, "0123456789abcdef") != sizeof(Hello::token) ||
        !port || !*port || std::strlen(port) > 5 || port[std::strspn(port, "0123456789")])
        debug_error("invalid OE_DEBUG_TOKEN or OE_DEBUG_PORT");
    const int number = std::atoi(port);
    if (number < 1 || number > 65535) debug_error("invalid OE_DEBUG_PORT");
    const int server = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(static_cast<uint16_t>(number));
    if (server < 0 || bind(server, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) || listen(server, 4))
        debug_error("cannot listen on the requested loopback port");

    using Clock = std::chrono::steady_clock;
    auto readable = [](int socket_fd, Clock::time_point until) {
        pollfd item{socket_fd, POLLIN, 0};
        for (;;) {
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
            if (ms <= 0) return false;
            const int result = poll(&item, 1, static_cast<int>(ms));
            if (result < 0 && errno == EINTR) continue;
            return result > 0 && (item.revents & POLLIN);
        }
    };
    const auto deadline = Clock::now() + std::chrono::seconds(10);
    while (readable(server, deadline)) {
        const int client = accept4(server, nullptr, nullptr, SOCK_CLOEXEC);
        if (client < 0) continue;
        char ticket[sizeof(Hello::token)];
        size_t used = 0;
        const auto until = std::min(deadline, Clock::now() + std::chrono::seconds(1));
        while (used < sizeof(ticket) && readable(client, until)) {
            const auto got = recv(client, ticket + used, sizeof(ticket) - used, MSG_DONTWAIT);
            if (got < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            if (got <= 0) break;
            used += static_cast<size_t>(got);
        }
        if (used == sizeof(ticket) && !std::memcmp(ticket, token, sizeof(ticket))) {
            close(server);
            return client;
        }
        close(client);
    }
    debug_error("IDE did not authenticate within 10 seconds");
}
#endif

// A suspended caller can have loaded a text pointer earlier in the same
// expression. Retire that value only once its owner reaches a new statement
// or leaves. Slots without a provable local owner wait for a quiet root.
struct FreeText {
    void operator()(void* text) const { krnl_MFree(text); }
};
using Retired = std::vector<std::unique_ptr<void, FreeText>>;
constexpr size_t MaxRetired = 128;
thread_local size_t localRetired = 0;
struct Activation {
    Frame location;
    std::vector<Slot> slots;
    Retired retired;

    void collect() {
        localRetired -= retired.size();
        retired.clear();
    }
};
using Stack = std::vector<Activation>;
thread_local Stack stack;
// gettid() in glibc requires 2.30. Keep the Linux 2.28 baseline.
thread_local const uint32_t tid = static_cast<uint32_t>(syscall(SYS_gettid));

struct LocalMemory {
    static constexpr size_t pointer_width = sizeof(void*);
    Retired& shared;
    const size_t& roots;
    std::unordered_set<uint64_t> edited;

    Retired& owner(uint64_t address) {
        // Synchronous text arguments can point to an outer local's actual slot.
        for (auto& frame : stack)
            for (const auto& slot : frame.slots)
                if (slot.address == address && slot.group == 2 && (slot.flags & (Text | Array)) == Text)
                    return frame.retired;
        return shared;
    }

    bool read(uint64_t address, void* data, size_t size) const {
        if (!address) return false;
        std::memcpy(data, reinterpret_cast<const void*>(address), size);
        return true;
    }
    bool write(uint64_t address, const void* data, size_t size) const {
        std::memcpy(reinterpret_cast<void*>(address), data, size);
        return true;
    }
    bool read_text(uint64_t address, std::string& text, size_t limit, bool& truncated) const {
        auto* data = reinterpret_cast<const char*>(address);
        size_t n = strnlen(data, limit);
        truncated = n == limit && data[n];
        if (truncated) while (n && (data[n] & 0xc0) == 0x80) --n;
        text.assign(data, n);
        return true;
    }
    bool replace_text(uint64_t address, const std::string& text) {
        void* old = nullptr;
        if (!read(address, &old, sizeof(old))) return false;
        // Another running expression might observe an intermediate shared
        // value. Recycle same-pause replacements only with one active root.
        Retired* keep = old && (roots > 1 || !edited.count(address)) ? &owner(address) : nullptr;
        if (keep && (keep == &shared ? shared.size() : localRetired) >= MaxRetired) return false;
        auto* copy = krnl_MMallocNoCheck(static_cast<uint32_t>(text.size() + 1));
        if (!copy) return false;
        std::memcpy(copy, text.c_str(), text.size() + 1);
        write(address, &copy, sizeof(copy));
        edited.insert(address);
        if (keep) {
            keep->emplace_back(old);
            if (keep != &shared) ++localRetired;
        } else if (old) {
            krnl_MFree(old);
        }
        return true;
    }
};

template<typename T>
void append(std::vector<char>& bytes, const T& value) {
    const auto* p = reinterpret_cast<const char*>(&value);
    bytes.insert(bytes.end(), p, p + sizeof(value));
}

uint64_t key(uint32_t handler, uint32_t offset) {
    return (static_cast<uint64_t>(handler) << 32) | offset;
}

class Session {
    int fd = -1;
    pthread_t reader{};
    bool started = false;
    std::mutex mutex;
    std::condition_variable ready, resume;
    std::unordered_set<uint64_t> breaks;
    bool waiting = true;
    bool stopped = false;
    size_t roots = 0, parked = 0;
    // Publish a stack only while its owner is waiting on resume. Running
    // threads can freely grow their TLS vectors without taking this mutex.
    std::map<uint32_t, const Stack*> threads;
    Retired shared;
    values::Tree variables;
    values::Request pending;
    uint32_t step = Resume;
    size_t depth = 0;
    uint32_t owner = 0;
    // When no points or steps are armed, the hot path needs only an atomic load.
    std::atomic<bool> armed{false};

    bool send_all(const void* p, size_t size) {
        auto* data = static_cast<const char*>(p);
        while (size) {
            const auto n = send(fd, data, size, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            data += n;
            size -= n;
        }
        return true;
    }

    void disconnect_locked() {
#ifndef __ANDROID__
        // A Linux F5 launch belongs to the IDE, unlike a deployed Android APK.
        if (active) debug_error("IDE connection closed");
#endif
        active = false;
        armed = false;
        waiting = false;
        shutdown(fd, SHUT_RDWR);
        ready.notify_all();
    }

    bool receive(void* dest, size_t count) {
        auto* p = static_cast<char*>(dest);
        while (count) {
            const auto n = recv(fd, p, count, 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            count -= n;
            p += n;
        }
        return true;
    }

    void read_commands() {
        Command cmd{};
        for (;;) {
            bool valid = receive(&cmd, sizeof(cmd));
            values::Request edit{cmd.op, cmd.handler, {}};
            if (valid && cmd.op == Assign) {
                valid = cmd.offset <= MaxText;
                if (valid) {
                    edit.bytes.resize(cmd.offset);
                    valid = receive(edit.bytes.data(), edit.bytes.size());
                }
            }
            std::unique_lock lock(mutex);
            if (!valid) { disconnect_locked(); return; }
            if (!active) return;
            if (cmd.op == Bind) {
                breaks.insert(key(cmd.handler, cmd.offset));
            } else if (cmd.op == Unbind) {
                breaks.erase(key(cmd.handler, cmd.offset));
            } else if (cmd.op >= Expand && cmd.op <= SelectThread && stopped && waiting) {
                // The breakpoint owner serves all requests while its peers wait.
                if ((cmd.op == SelectFrame || cmd.op == SelectThread) && cmd.offset) edit.node = UINT32_MAX;
                pending = std::move(edit);
                ready.notify_all();
                ready.wait(lock, [&] { return !pending.op || !active; });
            } else if (cmd.op <= Out && waiting) {
                step = cmd.op;
                if (step == Out && depth) --depth;
                waiting = false;
                ready.notify_all();
#ifndef __ANDROID__
            } else if (cmd.op == Detach) {
                std::_Exit(EXIT_SUCCESS);
#endif
            } else {
                disconnect_locked();
                return;
            }
            armed = stopped || step != Resume || !breaks.empty();
        }
    }

    bool attach() {
#ifdef __ANDROID__
#define OE_STRING_1(x) #x
#define OE_STRING(x) OE_STRING_1(x)
        constexpr char token[] = OE_STRING(OE_DEBUG_TOKEN);
        static_assert(sizeof(token) == sizeof(Hello::token) + 1);
        // adb reverse publishes this local socket only during this debug launch.
        // The APK needs no Internet permission and exposes no listening port.
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        constexpr char prefix[] = "oe_dbg_";
        std::memcpy(addr.sun_path + 1, prefix, sizeof(prefix) - 1);
        std::memcpy(addr.sun_path + sizeof(prefix), token, 16);
        fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0 || connect(fd, reinterpret_cast<sockaddr*>(&addr),
                              offsetof(sockaddr_un, sun_path) + sizeof(prefix) + 16) != 0) return false;
        // Only the device's ADB daemon may request a session.
        ucred peer{};
        socklen_t length = sizeof(peer);
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &length) ||
            (peer.uid != 0 && peer.uid != 2000)) return false;
#else
        const auto* token = std::getenv("OE_DEBUG_TOKEN");
        fd = accept_ide(token, std::getenv("OE_DEBUG_PORT"));
#endif
        const timeval timeout{5, 0};
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
        Hello hello{Magic, static_cast<uint32_t>(getpid()), {}};
        std::memcpy(hello.token, token, sizeof(hello.token));
        return send_all(&hello, sizeof(hello));
    }

public:
    std::atomic<bool> active{false};

    Session() {
#ifndef __ANDROID__
        if (!std::getenv("OE_DEBUG_TOKEN") && !std::getenv("OE_DEBUG_PORT")) return;
#endif
        if (!attach()) {
#ifdef __ANDROID__
            __android_log_write(ANDROID_LOG_WARN, "OpenEasy", "Source debugger unavailable, continuing unpaused");
            if (fd >= 0) close(fd);
            fd = -1;
            return;
#else
            debug_error("failed to send Hello to the IDE");
#endif
        }
        std::unique_lock lock(mutex);
        variables.layout(easy_debug_fields, easy_debug_field_count);
        owner = tid;
        active = true;
        started = pthread_create(&reader, nullptr, [](void* p) -> void* {
            static_cast<Session*>(p)->read_commands();
            return nullptr;
        }, this) == 0;
        if (!started || !ready.wait_for(lock, std::chrono::seconds(5), [&] { return !waiting; }))
            disconnect_locked();
    }

    ~Session() {
        if (fd < 0) return;
        {
            std::unique_lock lock(mutex);
            active = false;
            disconnect_locked();
            // Another thread may be finishing the process while a stop is
            // open. Drain only debugger waiters before destroying their CVs.
            ready.wait(lock, [&] { return !stopped && !parked; });
        }
        if (started) pthread_join(reader, nullptr);
        close(fd);
    }

    void enter(uint32_t handler) {
        // Keep nested enter/leave pairs balanced when Android detaches with
        // live callers. New root calls then bypass registration entirely.
        if (stack.empty()) {
            if (!active) return;
            std::lock_guard lock(mutex);
            if (!active) return;
            ++roots;
            if (threads.size() < MaxThreads) threads.emplace(tid, nullptr);
        }
        stack.push_back({{handler, UINT32_MAX}, {}, {}});
    }

    void leave() {
        if (stack.empty()) return;
        stack.back().collect();
        stack.pop_back();
        if (!armed && !stack.empty()) return;
        std::lock_guard lock(mutex);
        if (stack.empty()) {
            threads.erase(tid);
            if (!--roots) shared.clear();
            if (stopped) ready.notify_all();
        }
        // A return can be followed by a sibling call in the very same statement.
        // Only stop in the original frame or a surviving ancestor, not a new
        // invocation which happens to occupy the same stack depth.
        if ((step == Over || step == Out) && owner == tid) {
            depth = std::min(depth, stack.size());
            if (!depth) {
                step = Resume;
                armed = !breaks.empty();
            }
        }
    }

private:
    static uint32_t frame_count(const Stack& frames) {
        return static_cast<uint32_t>(std::min<size_t>(frames.size(), MaxFrames));
    }

    std::vector<Thread> snapshot_threads() const {
        std::vector<Thread> list;
        auto add = [&](uint32_t id, const Stack* frames) {
            if (!frames) {
                list.push_back({id, 0, UINT32_MAX, 0});
                return;
            }
            const auto& top = frames->back().location;
            list.push_back({id, top.handler, top.offset, frame_count(*frames)});
        };
        add(owner, &stack);
        for (const auto& [id, frames] : threads)
            if (id != owner && list.size() < MaxThreads) add(id, frames);
        return list;
    }

    void inspect(std::unique_lock<std::mutex>& lock, uint32_t reason) {
        // The roster is immutable for this stop. A late arrival stays parked
        // until resume but is not exposed through a previously unavailable row.
        const auto list = snapshot_threads();
        auto selected_tid = owner;
        const Stack* selected_stack = &stack;
        uint32_t selected_frame = 0;
        const auto frame = [&](size_t index) -> const Activation& {
            return (*selected_stack)[selected_stack->size() - 1 - index];
        };
        LocalMemory memory{shared, roots, {}};
        variables.capture(memory, frame(0).slots);
        while (waiting) {
            const auto frames = frame_count(*selected_stack);
            std::vector<char> packet;
            append(packet, Stop{reason, frames, static_cast<uint32_t>(variables.rows.size()),
                                static_cast<uint32_t>(list.size()), owner, selected_tid});
            for (const auto& info : list) append(packet, info);
            for (uint32_t i = 0; i < frames; ++i) append(packet, frame(i).location);
            for (const auto& row : variables.rows) {
                auto value = row.value;
                if (selected_tid != owner) value.flags |= ReadOnly;
                append(packet, value);
                packet.insert(packet.end(), row.text.begin(), row.text.end());
            }
            if (!send_all(packet.data(), packet.size())) disconnect_locked();
            ready.wait(lock, [&] { return !waiting || pending.op; });
            if (!waiting) break;
            reason = Rejected;
            if (pending.op == SelectThread) {
                const auto found = std::find_if(list.begin(), list.end(), [&](const Thread& t) {
                    return t.tid == pending.node && t.frames;
                });
                if (found != list.end()) {
                    selected_tid = found->tid;
                    selected_stack = selected_tid == owner ? &stack : threads.at(selected_tid);
                    selected_frame = 0;
                    variables.capture(memory, frame(0).slots);
                    reason = Refresh;
                }
            } else if (pending.op == SelectFrame) {
                if (pending.node < frames) {
                    selected_frame = pending.node;
                    variables.capture(memory, frame(selected_frame).slots);
                    reason = Refresh;
                }
            } else if ((pending.op != Assign || selected_tid == owner) &&
                       variables.apply(memory, frame(selected_frame).slots, pending)) {
                reason = Refresh;
            }
            pending = {};
            ready.notify_all();
        }
        variables.release();
    }

public:
    void point(uint32_t offset) {
        if (stack.empty()) return;
        auto& top = stack.back();
        if (!top.retired.empty()) top.collect();
        top.location.offset = offset;
        if (!armed) return;
        std::unique_lock lock(mutex);
        if (stopped) {
            auto it = threads.find(tid);
            if (it != threads.end()) it->second = &stack;
            ++parked;
            ready.notify_all();
            resume.wait(lock, [&] { return !stopped; });
            --parked;
            if (it != threads.end()) it->second = nullptr;
            if (!active) ready.notify_all();
            // This same statement may also carry a user breakpoint.
        }
        if (!active) return;
        if (stack.size() == 1 && roots == 1) shared.clear();
        const bool stepping = step != Resume && owner == tid && (step == Into || stack.size() <= depth);
        if (!stepping && !breaks.count(key(top.location.handler, offset))) return;
        owner = tid;
        depth = stack.size();
        waiting = stopped = true;
        // Threads blocked in foreign calls may never hit a statement. Never
        // touch their TLS and never delay the first Stop beyond this grace period.
        if (parked + 1 < roots)
            ready.wait_for(lock, std::chrono::milliseconds(40), [&] { return !waiting || parked + 1 == roots; });
        if (waiting) inspect(lock, stepping ? Step : Breakpoint);
        stopped = false;
        armed = active && (step != Resume || !breaks.empty());
        resume.notify_all();
        if (!active) ready.notify_all();
    }
};

Session& session() {
    static Session instance;
    return instance;
}
} // namespace

extern "C" void easy_debug_enter(uint32_t handler) {
    session().enter(handler);
}

extern "C" void easy_debug_var(const void* slot, uint32_t id, uint32_t type,
                              uint32_t group, uint32_t width, uint32_t flags) {
    if (!stack.empty() && stack.back().slots.size() < MaxVariables)
        stack.back().slots.push_back({reinterpret_cast<uint64_t>(slot), id, type, group, width, flags});
}

extern "C" void easy_debug_point(uint32_t offset) {
    session().point(offset);
}

extern "C" void easy_debug_leave() {
    session().leave();
}
