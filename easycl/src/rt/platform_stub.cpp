// 运行时平台层的最小桩实现。
//
// 这里只保证接口可用、链接通过；真正的实现（Win32 / POSIX / macOS）由运行时
// 里程碑补齐。补齐时保持头文件契约不变：
//   * Begin/Next 的行为与"寻找文件"一致（带参数开始、空参数继续）；
//   * ExecutablePath 返回 UTF-8 绝对路径，取不到返回空；
//   * Exit 终止进程。

#include "easyc/rt/platform.hpp"

#include <cstdlib>

namespace easyc::rt {

    namespace {

        Diagnostic NotImplemented() {
            return MakeError("R0001", "运行时平台层尚未实现（寻找文件/取程序名称需要平台支持）");
        }

    }  // namespace

    struct FindSession::State {
        // TODO(runtime): 存放平台枚举句柄（Win32 HANDLE / POSIX DIR*）或已取回的列表。
        bool active = false;
    };

    FindSession::FindSession() = default;

    FindSession::~FindSession() { Reset(); }

    std::expected<void, Diagnostic> FindSession::Begin(std::string_view pattern, u32 attributes) {
        (void)pattern;
        (void)attributes;
        Reset();
        return std::unexpected(NotImplemented());
    }

    std::optional<DirectoryEntry> FindSession::Next(Diagnostic& error) {
        if (!state_ || !state_->active) {
            error = MakeError("R0002", "寻找文件：没有进行中的枚举");
            return std::nullopt;
        }
        return std::nullopt;
    }

    void FindSession::Reset() {
        delete state_;
        state_ = nullptr;
    }

    FindSession& CurrentFindSession() {
        static thread_local FindSession session;
        return session;
    }

    std::string ExecutablePath() { return {}; }

    void Exit(i32 code) { std::exit(code); }

}  // namespace easyc::rt
