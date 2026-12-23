#pragma once

// 窗体/组件事件绑定（对应 e.exe 4E6670/4E4A20）：按 `_组件名_事件名` 重新匹配处理子程序。
// 窗口 12 个鼠标/键盘/焦点内置事件（索引 -1..-12，e.exe VA 0x66BB98）由编译器内置表提供。

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "easyc/program/model.hpp"
#include "eobjparse/sections/resource.hpp"
#include "easyc/project/support_library.hpp"
#include "easyc/types.hpp"

namespace easyc::project {

void RestoreSourceEventNames(eobjparse::sections::Program& model, const eobjparse::sections::ProgramResource& resource,
                             edk::bytes::view records, const UnitEventLookup& lookup,
                             const std::function<std::optional<u32>(u16, u16)>& typeState);

// 事件挂在谁身上。
enum class EventOwner {
    Form,   // 窗口自己的事件（`__启动窗口_创建完毕`）
    Unit,   // 组件事件（`_按钮1_被单击`）
    Menu,   // 菜单事件（`_文本长度菜单_被选择`）
};

// 一条事件绑定：窗口程序集里的 handlerId 处理 formId/unitId 的 eventName 事件。
struct EventBinding {
    u32 handlerId = 0;
    u32 assemblyId = 0;
    u32 formId = 0;
    u32 unitId = 0;
    EventOwner owner = EventOwner::Unit;
    std::string unitName;   // 窗口自身的事件时等于窗口名
    std::string eventName;  // 处理子程序名最后一个 '_' 之后的部分
    // 命中内置窗口事件表的下标（-1..-12）；0 = 不是内置窗口事件（可能是支持库 SDK 事件）。
    i32 builtinEventIndex = 0;
};

// 内置窗口事件的参数（原版静态表的参数项：名字 + 类型 + SDK 参数标志）。
struct BuiltinEventArgument {
    std::string_view name;  // UTF-8
    u32 type = 0;           // 易语言类型 id（program::TypeId(program::BuiltinType::…)
    u16 flags = 0;          // SDK ARG 标志位（EAS_IS_BOOL_ARG=1、EAS_BY_REF=2）；内置事件均 0
    bool array = false;
};

// 内置窗口事件表项：来自原版 e.exe 静态表（索引 -1..-12）。
struct BuiltinWindowEvent {
    i32 index = 0;          // 写进窗体记录 8 字节事件表的下标（负数）
    std::string_view name;  // UTF-8 事件名
    u32 resultType = 0;     // 易语言类型 id；0 = 无返回值
    std::span<const BuiltinEventArgument> parameters;
};

// 12 项内置窗口事件（顺序/索引与原版一致，见 docs/format-e.md「事件绑定」）。
[[nodiscard]] std::span<const BuiltinWindowEvent> BuiltinWindowEvents();

// 按事件名查内置窗口事件；不是内置事件返回 nullptr。
[[nodiscard]] const BuiltinWindowEvent* FindBuiltinWindowEvent(std::string_view name);

struct EventHandlers {
    std::vector<EventBinding> bindings;
    // 名字像 `_组件名_事件名`，但组件/窗口/菜单名都对不上（改名过的反编译工程、
    // 或绑定信息只留在编译器写的事件表里）。可达性分析要保守地把它们也当成入口。
    std::vector<u32> unresolved;
};

// 名字拆分：`_组件名_事件名`；不符合约定（不是 '_' 开头、没有第二个 '_'、事件名为空）返回 nullopt。
[[nodiscard]] std::optional<std::pair<std::string, std::string>> SplitEventHandlerName(
    std::string_view name);

// 解析整个工程的的事件绑定。没有窗体（控制台/模块）时返回空。
[[nodiscard]] EventHandlers ResolveEventHandlers(const program::ProgramModel& model,
                                                 const eobjparse::sections::ProgramResource& resource);
[[nodiscard]] EventHandlers ResolveEventHandlers(const program::ProgramModel& model,
                                                 const eobjparse::sections::ProgramResource& resource,
                                                 const UnitEventLookup& lookup);

// 事件挂载对象的中文名（显示用）：窗口 / 组件 / 菜单。
[[nodiscard]] std::string_view EventOwnerName(EventOwner owner);

}  // namespace easyc::project
