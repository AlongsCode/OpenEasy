#pragma once

#include "edk/source_debug_values.hpp"

#include <atomic>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace easycore_ide::core::detail {

namespace wire = easyc::source_debug::wire;

struct RemoteStop {
    wire::Stop header{};
    std::vector<wire::Thread> threads;
    std::vector<wire::Frame> frames;
    std::vector<easyc::source_debug::values::Row> variables;
};

// 仅负责一次本地转发连接的传输和帧校验。会话线程独占套接字。
class DebugLink {
public:
    explicit DebugLink(const std::atomic<bool>& stopping);
    ~DebugLink();
    bool prepare(uint16_t& port, std::string& token, bool linux_target);
    bool authenticate(uint32_t& pid);
    bool send(std::span<const wire::Command> commands);
    bool inspect(const easyc::source_debug::values::Request& request);
    enum class Result { Idle, Closed, Malformed, Paused };
    Result receive(RemoteStop& stop);

private:
    bool send_bytes(const void* data, size_t bytes);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace easycore_ide::core::detail
