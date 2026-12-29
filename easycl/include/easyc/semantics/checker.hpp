#pragma once

// 语义检查（M3 第一步）：名字解析、声明检查、语句级类型检查。
//
// 不生成任何代码；只回答"这个工程能不能通过语义关"。
// 诊断带溯源：程序集 › 子程序 › 第几条语句。

#include <cstddef>
#include <ranges>
#include <functional>
#include <optional>
#include <set>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/source_map.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/project/module_loader.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/lost_program.hpp"
#include "easyc/project/package_functions.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"
#include "eobjparse/sections/user_info.hpp"
#include <edk/platform.hpp>
#include "easyc/project/support_library.hpp"
#include "easyc/types.hpp"
#include "easyc/util/text.hpp"

namespace easyc::projection { struct Input; }

namespace easyc::semantics {

using LibraryTypeStateLookup = std::function<std::optional<u32>(u16, u16)>;
using LibraryCommandId = std::pair<u16, u32>;
using LibraryNameLookup = std::function<std::optional<bool>(
    std::string_view, bool constant, std::optional<LibraryCommandId>* command)>;

using LibraryCommandLookup =
    std::function<std::optional<project::LibraryCommandInfo>(u16 library, u32 command)>;

struct CheckResult {
    std::vector<Diagnostic> diagnostics;
    std::size_t assemblies = 0;
    std::size_t handlers = 0;
    std::size_t statements = 0;
    std::size_t unresolvedReferences = 0;
    std::set<u32> reportedTypes;  // 已报过的类型 id（按使用点去重）
    std::set<u32> usedIds;        // 被读过的变量 id（未使用的声明只给警告）
    std::set<u32> warnedUnusedIds;  // 已警告过的未使用变量 id
    std::set<u32> reportedSuspiciousIds;  // 已报过的损坏记录 id
    bool targetPointer64 = false;          // 当前检查目标的指针宽度

    [[nodiscard]] auto OfSeverity(Severity severity) const {
        return diagnostics | std::views::filter([severity](const Diagnostic& diagnostic) {
            return diagnostic.severity == severity;
        });
    }
    [[nodiscard]] bool ok() const { return OfSeverity(Severity::Error).empty(); }
};

struct CallArgumentDiagnostic {
    u32 handlerId;
    u32 statementOffset;
    u32 code;
    std::string message;
};

[[nodiscard]] std::vector<CallArgumentDiagnostic> CheckRequiredCallArguments(
    const projection::Input& input, text::Charset charset,
    const eobjparse::sections::ModuleRecords* modules = nullptr,
    const eobjparse::sections::PackageInfo* packages = nullptr,
    bool includeCallbacks = false);

struct LibraryMetadataSummary {
    std::string name;
    u32 state = 0;
    std::optional<edk::platform::TableSnapshot> platformTable;
};

struct LibraryTypeMetadataSummary {
    std::string name;
    u32 state = 0;
};

using LibraryMetadataLookup =
    std::function<std::optional<LibraryMetadataSummary>(u16 library)>;
using LibraryTypeMetadataLookup =
    std::function<std::optional<LibraryTypeMetadataSummary>(u16 library, u16 ordinal)>;

struct PlatformDiagnostic {
    u32 handlerId = 0;
    u32 statementOffset = 0;
    bool hasStatementOffset = false;
    Diagnostic diagnostic;
};

// 校验目标操作系统（支持 64 位 ExtOs：Windows / Linux / Android / HarmonyOS / iOS / macOS 等）
// 的支持库、命令与数据类型可用性；结合旧 4 位 OsFlag 与 NotifyLib::NasGetPlatformTable (1055)。
[[nodiscard]] std::vector<PlatformDiagnostic> CheckTargetPlatformSupport(
    const projection::Input& input,
    text::Charset charset,
    edk::platform::ExtOs targetOs,
    const LibraryMetadataLookup& findLibraryInfo,
    const LibraryTypeMetadataLookup& findLibraryTypeInfo,
    const eobjparse::sections::ModuleRecords* modules = nullptr,
    const eobjparse::sections::PackageInfo* packages = nullptr);

// 兼容旧 32 位 OsFlag 入口（直接映射到 ExtOs）。
[[nodiscard]] std::vector<PlatformDiagnostic> CheckTargetPlatformSupport(
    const projection::Input& input,
    text::Charset charset,
    edk::abi::OsFlag targetOs,
    const LibraryMetadataLookup& findLibraryInfo,
    const LibraryTypeMetadataLookup& findLibraryTypeInfo,
    const eobjparse::sections::ModuleRecords* modules = nullptr,
    const eobjparse::sections::PackageInfo* packages = nullptr);

// 输出边界决定可表示的签名。易包沿用易语言内部 ABI。
enum class ExportAbi { WindowsDll, EasyPackage, AndroidLibrary, StaticLibrary };
[[nodiscard]] std::vector<Diagnostic> CheckDllExportSignatures(
    const program::ProgramModel& model,
    const eobjparse::sections::SystemInfo* systemInfo,
    const eobjparse::sections::UserInfo* userInfo = nullptr,
    const eobjparse::sections::PackageInfo* packages = nullptr,
    ExportAbi abi = ExportAbi::WindowsDll);

// 在静态局部搬移和声明归一化前收集，以保留原始名称、作用域和省略类型的信息。
inline constexpr char kDefaultIntegerWarning[] = "D1007";
inline constexpr char kShadowedVariableWarning[] = "D1008";
inline constexpr char kImplicitWindowMemberWarning[] = "D1011";
inline constexpr char kExtendedAttrWarning[] = "W10240";

// 基于 EDK 内置 Schema 与支持库 NasGetAttrSchema(1040) 统一校验 0x12 扩展属性：
// 校验目标类型（TargetMask）、值类型/范围/枚举（ValueKind/Positive）、必填、非重复性、
// @定时执行 签名（10230..10234）与 @边界编码 限制（非 Windows 10244 及纯置入代码叶子子程序门禁 10245..10249），
// 并对未知属性给出警告。
[[nodiscard]] std::vector<Diagnostic> CheckExtendedAttributes(
    const program::ProgramModel& model,
    const eobjparse::sections::ExtendedAttributes* attributes,
    text::Charset charset,
    const std::vector<project::LibraryAttrSchema>& librarySchemas = {},
    bool isWindowsTarget = true,
    std::vector<u32>* outAutoTimerRoots = nullptr,
    const eobjparse::sections::ProgramResource* resource = nullptr,
    const LibraryCommandLookup& findLibraryCommand = {},
    const LibraryTypeStateLookup& findLibraryTypeState = {});
[[nodiscard]] std::vector<Diagnostic> DefaultIntegerWarnings(const program::ProgramModel& model,
                                                             text::Charset charset);
[[nodiscard]] std::vector<Diagnostic> DeclarationWarnings(const program::ProgramModel& model,
                                                          text::Charset charset,
                                                          const eobjparse::sections::CompileConditions& conditions);
using program::FormatDiagnosticLocation;
using program::FormatStatementLocation;

[[nodiscard]] std::string DeclarationWarningText(const Diagnostic& warning);
[[nodiscard]] std::string FormatDiagnosticLocationTag(
    const Diagnostic& diagnostic,
    const program::SourceIndex* sourceIndex = nullptr,
    const program::SourceMap* sourceMap = nullptr);

// resource 可为空；给了就能把"组件属性引用"当作已知引用，不报未定义。
// savedNames 可为空；给了就能把"声明在模块里、只有名字"的引用当成已知。
[[nodiscard]] CheckResult CheckProgram(const program::ProgramModel& model,
                                       text::Charset charset,
                                       const eobjparse::sections::ProgramResource* resource = nullptr,
                                       const eobjparse::sections::LostProgram* savedNames = nullptr,
                                       const eobjparse::sections::ModuleRecords* modules = nullptr,
                                       const eobjparse::sections::PackageInfo* packages = nullptr,
                                       const project::ModuleLoadResult* loadedModules = nullptr,
                                       const LibraryCommandLookup& findLibraryCommand = {},
                                       const LibraryTypeStateLookup& findLibraryTypeState = {},
                                       const eobjparse::sections::SystemInfo* systemInfo = nullptr,
                                       const LibraryNameLookup& findLibraryName = {},
                                       const projection::Input* compileInput = nullptr,
                                       bool isEPackage = false,
                                       bool targetPointer64 = false,
                                       const program::SourceIndex* sourceIndex = nullptr,
                                       bool checkDeadLoop = true);

}  // namespace easyc::semantics
