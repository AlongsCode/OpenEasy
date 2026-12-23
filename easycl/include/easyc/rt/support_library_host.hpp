#pragma once

// 在独立进程中读取 x86 FNE 元数据，避免将支持库加载进 IDE 进程。
// 具体的工具链目录规则由 config::ResolveSupportLibraryDir 统一处理。

#include <optional>
#include <filesystem>
#include <string>

#include <edk/platform.hpp>
#include "easyc/project/support_library.hpp"

namespace easyc::rt {

// 返回含 ert.fne 的目录，未找到时为空。source 可接收目录来源供诊断使用。
[[nodiscard]] std::string FindSupportLibraryDirectory(std::string* source = nullptr);
#if defined(_WIN32)
// Toolchain root above libs/ (or legacy lib/win32), shared by native/static and epackage lookup.
[[nodiscard]] std::filesystem::path InstallRootForLibraries(const std::filesystem::path& libDirectory);
#endif


// 是否具备 .fne 加载通道（32 位助手存在）。
[[nodiscard]] bool SupportLibraryProbeAvailable();

// 加载一个 .fne 并返回 LIB_INFO 子集；失败返回 nullopt 并用 error 说明。
[[nodiscard]] std::optional<project::InstalledLibraryInfo> ProbeSupportLibrary(
    const std::string& path, std::string& error);

struct SupportLibraryNames {
    std::vector<std::string> commands;
    std::vector<std::string> constants;
};
[[nodiscard]] std::optional<SupportLibraryNames> ProbeSupportLibraryNames(
    const std::string& path, std::string_view expectedGuid, std::string& error);

// 通过同一个助手读取单条 CMD_INFO，校验文件与绑定库的 GUID。
[[nodiscard]] std::optional<project::LibraryCommandInfo> ProbeSupportCommand(
    const std::string& path, std::string_view expectedGuid, u32 command, std::string& error);

[[nodiscard]] std::optional<u32> ProbeLibraryTypeState(
    const std::string& path, std::string_view expectedGuid, u16 type, std::string& error,
    std::string* typeName = nullptr);

[[nodiscard]] std::optional<i32> ProbeEnumElement(
    const std::string& path, std::string_view expectedGuid, u16 type, u32 ordinal, std::string& error);
[[nodiscard]] std::optional<project::LibraryConstantValue> ProbeLibraryConstant(
    const std::string& path, std::string_view expectedGuid, u16 ordinal, std::string& error);
[[nodiscard]] std::optional<double> ProbeNumericConstant(
    const std::string& path, std::string_view expectedGuid, u16 ordinal, std::string& error);
[[nodiscard]] std::optional<std::vector<project::LibraryUnitEvent>> ProbeUnitEvents(
    const std::string& path, std::string_view expectedGuid, u16 type, std::string& error);
[[nodiscard]] std::optional<project::LibraryUnitProperty> ProbeUnitProperty(
    const std::string& path, std::string_view expectedGuid, u16 type, u32 property, std::string& error);
[[nodiscard]] std::optional<project::LibraryObjectLayout> ProbeObjectLayout(
    const std::string& path, std::string_view expectedGuid, u16 type, std::string& error);
[[nodiscard]] std::optional<std::vector<project::LibraryAttrSchema>> ProbeLibraryAttrSchemas(
    const std::string& path, std::string_view expectedGuid, std::string& error);
// 查询支持库通过 NotifyLib::NasGetPlatformTable (1055) 声明的扩展平台表。
// 返回 std::nullopt 且 error 为空表示该库未实现扩展平台表；error 非空表示探测失败。
[[nodiscard]] std::optional<edk::platform::TableSnapshot> ProbeLibraryPlatformTable(
    const std::string& path, std::string_view expectedGuid, std::string& error);

}  // namespace easyc::rt
