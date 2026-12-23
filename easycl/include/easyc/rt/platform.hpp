#pragma once

// 运行时平台层（跨平台边界）。
//
// 编译器只把"需要操作系统能力"的保留命令降到这里，由各平台的运行时实现：
//   寻找文件   → FileSystem / FindSession
//   取程序名称 → ExecutablePath
//   结束       → Exit
//
// 目前只有接口与最小桩实现（src/rt/platform_stub.cpp）；真正的运行时实现由
// 后续里程碑补齐（Windows / Linux / macOS 各一份）。

#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include "easyc/diagnostic.hpp"
#include "easyc/types.hpp"

namespace easyc::rt
{

    // 易语言"寻找文件"的属性位（与原版一致）。
    enum class FileAttribute : u32
    {
        None = 0,
        ReadOnly = 1,
        Hidden = 2,
        System = 4,
        Directory = 8,
    };

    [[nodiscard]] constexpr u32 AttributeMask(FileAttribute attribute)
    {
        return static_cast<u32>(attribute);
    }

    [[nodiscard]] constexpr bool HasAttribute(u32 mask, FileAttribute attribute)
    {
        return (mask & AttributeMask(attribute)) != 0;
    }

    struct DirectoryEntry
    {
        std::string name;   // 文件名（UTF-8，不含路径）
        u32 attributes = 0; // FileAttribute 位组合
    };

    // "寻找文件"的会话状态：带参数调用 Begin 开始新枚举，空参数调用 Next 继续。
    // 原版的枚举状态在支持库里；这里放运行时，编译器只负责按调用形态选择 Begin/Next。
    class FindSession
    {
    public:
        FindSession();
        ~FindSession();
        FindSession(const FindSession &) = delete;
        FindSession &operator=(const FindSession &) = delete;

        // pattern 用易语言通配符（* 和 ?），UTF-8；attributes 为 0 表示"任意"。
        std::expected<void, Diagnostic> Begin(std::string_view pattern, u32 attributes);

        // 取下一项；枚举结束返回 nullopt。失败时 error 带诊断。
        std::optional<DirectoryEntry> Next(Diagnostic &error);

        void Reset();

    private:
        struct State;
        State *state_ = nullptr;
    };

    // 每个线程一份"当前寻找会话"（对应原版库内部状态）。
    [[nodiscard]] FindSession &CurrentFindSession();

    // 当前进程可执行文件的完整路径（UTF-8）；取不到时返回空串。
    [[nodiscard]] std::string ExecutablePath();

    // "结束"命令：终止进程。
    [[noreturn]] void Exit(i32 code);

} // namespace easyc::rt
