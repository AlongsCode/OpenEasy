#pragma once

// 语义检查内部共享状态与跨编译单元声明。
// 仅限 easycl/src/semantics/checker*.cpp 包含，不对外暴露。

#include <cstdio>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "easyc/command/builtin.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/reachability.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/semantics/preprocess.hpp"
#include "easyc/semantics/symbols.hpp"
#include "eobjparse/sections/program.hpp"

namespace easyc::semantics::detail {

using easyc::program::Argument;
using easyc::program::Handler;
using easyc::program::ProgramModel;
using easyc::program::Statement;
using eobjparse::program::Token;

inline constexpr u32 kBoolType = easyc::program::TypeId(easyc::program::BuiltinType::Bool);
inline constexpr u32 kAllType = easyc::program::TypeId(easyc::program::BuiltinType::All);

inline Diagnostic At(std::string code, std::string where, std::string message, Severity severity) {
    return {severity, std::move(code), std::move(where) + "：" + std::move(message)};
}

inline Diagnostic Error(std::string code, std::string where, std::string message) {
    return At(std::move(code), std::move(where), std::move(message), Severity::Error);
}

inline Diagnostic Warning(std::string code, std::string where, std::string message) {
    return At(std::move(code), std::move(where), std::move(message), Severity::Warning);
}

inline std::string Quote(const std::string& text) { return "\"" + text + "\""; }

inline std::string HexId(u32 value) {
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%08X", value);
    return buffer;
}

// 匿名声明用 id 代替空名字。
template <typename Named>
inline std::string VariableLabel(const Named& item) {
    return item.name.empty() ? HexId(item.id) : Quote(item.name);
}

inline Diagnostic StatementWarning(std::string code, const std::string& where, std::string message,
                                   u32 handlerId, u32 statementOffset) {
    Diagnostic warning = Warning(std::move(code), where, std::move(message));
    warning.targetKind = DiagnosticTargetKind::Statement;
    warning.handlerId = handlerId;
    warning.statementOffset = statementOffset;
    return warning;
}

// 库命令返回的库内类型序号补上 1 基库槽位。
inline u32 QualifiedLibraryType(u32 type, u16 library, u32 systemMask = 0xC0000000u) {
    if (type && !(type & systemMask) && (type >> 16) == 0)
        type |= (static_cast<u32>(library) + 1u) << 16;
    return type;
}

// 750 `_JSON对象` / 751 `_JSON数组` 字面量的值只能是基础类型或 JSON。
// 语义检查（按作用域查变量）和必填参数收集（按全局变量索引）共用。
struct JsonValueType {
    u32 type = 0;
    bool array = false;
    bool windowUnit = false;
};
using JsonVariableLookup = std::function<std::optional<std::pair<u32, bool>>(u32 id)>;

using DllRecordParameters = std::unordered_map<u32, std::vector<u32>>;

struct ImplicitWindowContext {
    u32 windowType = 0;
    u32 formId = 0;
    u32 rootUnitId = 0;
    std::string formName;

    // 窗口类型是库类型时返回 {1 基库槽位, 库内序号}，否则 {0, 0}。
    [[nodiscard]] std::pair<u32, u16> LibraryOwner() const {
        const u32 library = (windowType & ~0x20000000u) >> 16;
        const auto owner = static_cast<u16>(windowType);
        if ((windowType & 0xC0000000u) != 0u || !library || !owner)
            return {0, 0};
        return {library, owner};
    }
    [[nodiscard]] std::string DisplayName() const { return formName.empty() ? "当前窗口" : formName; }
};

// 数值可在同一常数集中提升宽度，其他字面量必须属于同一类型。
enum class LiteralFamily { Unknown, Numeric, Logical, Text, Date };

enum class ExportSignatureKind {
    Callback,
    DllExport,
    AndroidLibrary,
};

struct PendingCallbackDiagnostic {
    u32 target;
    Diagnostic diagnostic;
};

struct IntegerTypeInfo {
    unsigned bits = 0;
    bool isUnsigned = false;
};

// ---- checker_decls.cpp ----
bool IsKnownType(const ProgramModel& model, const eobjparse::sections::ModuleRecords* modules,
                 const project::ModuleLoadResult* loaded, u32 type);
void AddGlobal(Scope& global, Symbol symbol, std::vector<Diagnostic>& diagnostics,
               const std::string& where);
bool IsExportableBasicType(u32 type, bool allowBin);
DllRecordParameters CheckDllDeclarations(const ProgramModel& model,
                                         const LibraryTypeStateLookup& findLibraryTypeState,
                                         CheckResult& result);
std::vector<Diagnostic> CollectExportSignatureDiagnostics(const ProgramModel& model,
                                                          const program::Handler& handler,
                                                          ExportSignatureKind kind,
                                                          const std::string& where);
std::vector<Diagnostic> CheckCallbackSignature(const ProgramModel& model, u32 id,
                                               const std::string& where);
void CheckArrayDeclaration(std::span<const u32> bounds, bool recordMember,
                           const std::string& where, CheckResult& result,
                           DiagnosticTargetKind targetKind = DiagnosticTargetKind::None,
                           u32 ownerId = 0, u32 itemId = 0, i32 itemIndex = -1);
void CheckRecordDeclarations(const ProgramModel& model, eobjparse::text::Charset charset,
                             const eobjparse::sections::ModuleRecords* modules,
                             CheckResult& result);
void CheckClassSignatures(const ProgramModel& model, const eobjparse::sections::ModuleRecords* modules,
                          CheckResult& result);

// ---- checker_expr.cpp ----
u32 LiteralType(const Argument& argument);
u32 TypeOf(const Argument& argument, const Scope& scope, const ProgramModel& model);
bool IsResourceReference(const eobjparse::sections::ProgramResource& resource, u32 reference);
JsonValueType ResolveJsonValueType(const Argument& a, const ProgramModel& model,
                                   const JsonVariableLookup& findVariable,
                                   const LibraryCommandLookup& findLibraryCommand);
void CheckJsonLiteral(u32 command, std::span<const Argument> args, const ProgramModel& model,
                      const JsonVariableLookup& findVariable, const LibraryCommandLookup& findLibraryCommand,
                      const std::function<void(u32 code, std::string message)>& report);
bool IsAssignmentNumber(u32 type);
u32 AssignmentNumberType(double value);
std::optional<Diagnostic> CheckScalarConversion(u32 source, u32 destination, const std::string& where);
IntegerTypeInfo IntegerTypeOf(u32 type, bool pointer64);
void CheckIntegerLiteralOverflow(const Argument& argument, u32 destination, const std::string& where,
                                 CheckResult& result, u32 handlerId, u32 statementOffset);
LiteralFamily ArrayElementFamily(const Argument& argument);
std::optional<Diagnostic> CheckComparison(command::ReservedCode code, std::span<const Argument> args,
                                          const Scope& scope, const ProgramModel& model, const std::string& where);
void CheckImplicitWindowProperty(const Argument& argument, const ImplicitWindowContext& implicitWindow,
                                 const projection::Input* compileInput, const std::string& where,
                                 CheckResult& result, u32 handlerId, u32 statementOffset);
void CheckDirectAssignment(const Argument& left, const Argument& right, const Scope& scope,
                           const ProgramModel& model, const std::string& where,
                           CheckResult& result, u32 handlerId = 0, u32 statementOffset = 0);
void CheckArgument(const Argument& argument, const Scope& scope,
                   const eobjparse::sections::ProgramResource* resource, const ProgramModel& model,
                   const eobjparse::sections::ModuleRecords* modules,
                   const project::ModuleLoadResult* loadedModules, const std::string& where,
                   bool read, CheckResult& result, const LibraryCommandLookup& findLibraryCommand,
                   const ImplicitWindowContext& implicitWindow, const projection::Input* compileInput,
                   const DllRecordParameters& dllRecords,
                   std::vector<PendingCallbackDiagnostic>* callbackDiagnostics, bool checkValues,
                   bool jsonIndexContext = false, u32 handlerId = 0, u32 statementOffset = 0);
void CheckArguments(const std::vector<Argument>& arguments, const Scope& scope,
                    const eobjparse::sections::ProgramResource* resource, const ProgramModel& model,
                    const eobjparse::sections::ModuleRecords* modules,
                    const project::ModuleLoadResult* loadedModules, const std::string& where,
                    CheckResult& result, const LibraryCommandLookup& findLibraryCommand,
                    const ImplicitWindowContext& implicitWindow, const projection::Input* compileInput,
                    std::size_t readFrom, const DllRecordParameters& dllRecords,
                    std::vector<PendingCallbackDiagnostic>* callbackDiagnostics, bool checkValues,
                    u32 handlerId = 0, u32 statementOffset = 0);

// ---- checker_calls.cpp ----
bool IsMemberEventBinding(const LibraryCommandLookup& lookup, u16 library, u32 command,
                          std::span<const Argument> args);
u32 ProcedureScalarType(const Argument* argument, const Scope& scope, const ProgramModel& model,
                        const LibraryCommandLookup& findLibraryCommand);
std::optional<Diagnostic> CheckProcedureScalar(const Argument* argument, u32 destination,
                                               const Scope& scope, const ProgramModel& model,
                                               const std::string& where,
                                               const LibraryCommandLookup& findLibraryCommand);
const program::Handler* OrdinaryProcedure(const ProgramModel& model, u32 id);
std::optional<Diagnostic> CheckProcedureArguments(const ProgramModel& model, u32 id,
                                                  std::span<const Argument> arguments,
                                                  const Scope& scope, const std::string& where,
                                                  const LibraryCommandLookup& findLibraryCommand,
                                                  CheckResult& result, u32 handlerId = 0,
                                                  u32 statementOffset = 0);
void CheckCallOperands(const ProgramModel& model, u16 library, u32 id, std::optional<u16> sdkReserved,
                       std::span<const Argument> args,
                       const std::string& where, CheckResult& result,
                       const LibraryCommandLookup& findLibraryCommand, const Scope& scope,
                       const Argument* receiver, const ImplicitWindowContext& implicitWindow,
                       const DllRecordParameters& dllRecords,
                       const eobjparse::sections::ModuleRecords* modules,
                       u32 handlerId = 0, u32 statementOffset = 0);
std::vector<CallArgumentDiagnostic> CollectRequiredCallArguments(
    const projection::Input& input, text::Charset charset,
    const eobjparse::sections::ModuleRecords* modules,
    const eobjparse::sections::PackageInfo* packages, project::Reachability& reach,
    bool includeCallbacks = false);

// ---- checker_stmts.cpp ----
void CheckStatements(const ProgramModel& model, const Handler& handler, const Scope& scope,
                     const eobjparse::sections::ProgramResource* resource,
                     const eobjparse::sections::ModuleRecords* modules,
                     const project::ModuleLoadResult* loadedModules,
                     const std::string& assemblyName, text::Charset charset,
                     CheckResult& result, const LibraryCommandLookup& findLibraryCommand,
                     const DllRecordParameters& dllRecords, bool emitsCode, bool eventHandler, bool checkReturns,
                     std::vector<PendingCallbackDiagnostic>& callbackDiagnostics,
                     const LibraryNameLookup& findLibraryName, const CompileEvalContext& foldContext,
                     const program::SourceIndex* sourceIndex = nullptr,
                     bool checkDeadLoop = true);

}  // namespace easyc::semantics::detail
