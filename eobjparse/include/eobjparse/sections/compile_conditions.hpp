#pragma once

// 段 0x11（条件编译宏段 CompileCondition）：
//   i32 activeIndex + CStringArray 方案标签列表 + CStringArray 宏定义列表。
// 直接在 UTF-8 上执行跨平台条件求值（零 <mbstring.h>、零 Win32 依赖）。
// 已对照原版 e.exe:0x45906C..0x459160（保存）与 e.exe:0x460560（过滤求值）核对。

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

// 由本次构建指定，不能从运行 IDE 的主机推断，也不写入 0x11。
struct MacroTarget {
    bool linuxX64 = false;
    bool windowsX64 = false;
    bool debug = false;
    bool staticLink = false;
    bool androidArm64 = false;
    bool androidArmv7a = false;
    bool androidX64 = false;

    constexpr bool android() const noexcept { return androidArm64 || androidArmv7a || androidX64; }
    constexpr bool windows() const noexcept { return !android() && !linuxX64; }
    constexpr bool x64() const noexcept { return android() ? androidX64 : (linuxX64 || windowsX64); }
    constexpr bool x86() const noexcept { return windows() && !windowsX64; }
    constexpr bool is32Bit() const noexcept { return x86() || androidArmv7a; }
};

struct BuiltinMacro {
    std::string_view name;
    std::string_view description;
    bool (*enabled)(MacroTarget);
};

[[nodiscard]] std::span<const BuiltinMacro> BuiltinCompileMacros() noexcept;
[[nodiscard]] bool IsEnableCondition(std::string_view name) noexcept;

struct LegacyConditionPrefix {
    std::vector<std::string> expressions;
    std::size_t bodyOffset = 0;
};

struct ConditionWarning {
    enum class Kind { UndefinedMacro, Contradiction };
    Kind kind;
    std::size_t expression;  // 同一声明上的条件序号，从 0 开始
    std::size_t byteOffset;  // UTF-8 表达式内偏移
    std::string name;
};

struct CompileConditions {
    bool present = false;
    i32 activeIndex = -1;
    std::vector<std::string> labels;
    std::vector<std::string> macros;
    bytes extraTrailing;
    std::optional<MacroTarget> target;

    // 老工程任一方案已使用的名称继续由方案决定，避免切换方案时意外变成内置宏。
    [[nodiscard]] bool ShadowsBuiltin(const BuiltinMacro& macro) const noexcept;
    [[nodiscard]] bool IsDefined(std::string_view name, bool debugMode = false) const noexcept;
    [[nodiscard]] std::expected<bool, std::string> Evaluate(std::string_view expression) const;
    // 诊断不改变求值结果。只报告在全体目标和方案之外仍成立的问题。
    [[nodiscard]] std::vector<ConditionWarning> Warnings(std::span<const std::string_view> expressions) const;
    // 仅转换能用属性无损表达的完整备注前缀，不依赖当前选中的方案。
    [[nodiscard]] std::optional<LegacyConditionPrefix> ParseLegacyPrefix(std::string_view remark) const;
    // 判断旧备注前缀 `$(...)` 是否引用了已知宏（内置宏或工程方案中声明过的宏）。
    // 用于区分真实的旧条件编译备注与遗留 API 文档注释（如 `$(b)非零表示成功`）。
    [[nodiscard]] bool MentionsKnownLegacyMacro(std::string_view remarkUtf8) const noexcept;

    [[nodiscard]] const std::string* ActiveLabel() const noexcept {
        if (activeIndex < 0 || static_cast<std::size_t>(activeIndex) >= labels.size())
            return nullptr;
        return &labels[static_cast<std::size_t>(activeIndex)];
    }

    [[nodiscard]] const std::string* ActiveMacros() const noexcept {
        if (activeIndex < 0 || static_cast<std::size_t>(activeIndex) >= macros.size())
            return nullptr;
        return &macros[static_cast<std::size_t>(activeIndex)];
    }

    [[nodiscard]] bool HasActive() const noexcept {
        return ActiveMacros() != nullptr;
    }

    // 对易语言条件编译备注前缀（如 "$(_DEBUG)" 或 "$(!PRO,TEST)"）进行求值。
    // 纯跨平台 UTF-8 实现（无 <mbstring.h> 与 Win32 依赖）。
    [[nodiscard]] bool IncludesRemark(std::string_view remarkUtf8,
                                      bool debugMode = false,
                                      std::string* remainder = nullptr) const;
};

[[nodiscard]] bool MacroListContains(std::string_view list, std::string_view name) noexcept;
[[nodiscard]] bool MatchCompileConditionToken(std::string_view activeMacrosUtf8,
                                              std::string_view tokenUtf8,
                                              bool debugMode) noexcept;

[[nodiscard]] std::expected<CompileConditions, Diagnostic> ReadCompileConditions(
    std::span<const u8> data, text::Charset charset);
[[nodiscard]] std::expected<CompileConditions, Diagnostic> ReadCompileConditions(
    const archive::Archive& archive, text::Charset charset);

[[nodiscard]] bytes WriteCompileConditions(const CompileConditions& conditions,
                                           text::Charset charset);

} // namespace eobjparse::sections
