#pragma once

// 入口解析：未显式指定 mainMethod 时按源语言默认名（如 _启动子程序 / _启动窗口）与目标类型推断；易模块无入口。

#include <cstdint>
#include <expected>
#include <string>

#include "easyc/diagnostic.hpp"
#include "easyc/program/model.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"

namespace easyc::project {

enum class EntryKind {
    None,       // 易模块等没有入口
    Procedure,  // _启动子程序
    Window,     // 窗体名为 _启动窗口 的窗口
};

struct EntryPoint {
    EntryKind kind = EntryKind::None;
    std::uint32_t id = 0;        // Window：窗体 id；Procedure：子程序 id
    std::uint32_t assembly = 0;  // 窗口/子程序所属程序集 id（能确定时）
    std::string name;            // 显示名：窗体名或子程序名
};

[[nodiscard]] std::string_view EntryKindName(EntryKind kind);

// systemInfo 为空表示没有系统信息段（按窗口工程处理，与原版一致）。
// resource 可为空（模块/控制台工程没有程序资源段）；为空时窗口入口无法解析。
[[nodiscard]] std::expected<EntryPoint, Diagnostic> ResolveEntry(
    const program::ProgramModel& model, const eobjparse::sections::SystemInfo* systemInfo,
    const eobjparse::sections::ProgramResource* resource, u32 entryPreference = 1);

}  // namespace easyc::project
