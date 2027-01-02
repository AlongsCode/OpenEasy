#include "checker_internal.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

#include "easyc/program/source_map.hpp"
#include "easyc/project/events.hpp"
#include "easyc/project/reachability.hpp"

namespace easyc::semantics {

using namespace detail;

CheckResult CheckProgram(const ProgramModel& model, text::Charset charset,
                         const CheckContext& context) {
    const auto* resource = context.resource;
    const auto* savedNames = context.savedNames;
    const auto* modules = context.modules;
    const auto* packages = context.packages;
    const auto* loadedModules = context.loadedModules;
    const auto& findLibraryCommand = context.findLibraryCommand;
    const auto& findLibraryTypeState = context.findLibraryTypeState;
    const auto* systemInfo = context.systemInfo;
    const auto& findLibraryName = context.findLibraryName;
    const auto* compileInput = context.compileInput;
    const bool isEPackage = context.isEPackage;
    const bool targetPointer64 = context.targetPointer64;
    const auto* sourceIndex = context.sourceIndex;
    const bool checkDeadLoop = context.checkDeadLoop;
    projection::Input defaults;
    defaults.program = &model;
    defaults.resource = resource;
    defaults.systemInfo = systemInfo;
    if (!compileInput) compileInput = &defaults;
    CheckResult result;
    result.targetPointer64 = targetPointer64;
    const eobjparse::sections::CompileConditions noConditions;
    result.diagnostics = DeclarationWarnings(model, charset,
        compileInput->compileConditions ? *compileInput->compileConditions : noConditions);
    const bool isWindowsTarget = !compileInput->compileConditions ||
        !compileInput->compileConditions->target ||
        compileInput->compileConditions->target->windows();
    for (auto& d : CheckExtendedAttributes(model, compileInput->extendedAttributes, charset,
                                           compileInput->libraryAttrSchemas, isWindowsTarget, nullptr,
                                           resource, findLibraryCommand, findLibraryTypeState))
        result.diagnostics.push_back(std::move(d));
    auto argumentInput = *compileInput;
    argumentInput.program = &model;
    argumentInput.resource = resource;
    argumentInput.systemInfo = systemInfo;
    if (findLibraryCommand) argumentInput.findLibraryCommand = findLibraryCommand;
    project::Reachability reach;
    for (auto& error : CollectRequiredCallArguments(argumentInput, charset, modules, packages, reach)) {
        const auto* handler = model.FindHandler(error.handlerId);
        const auto* loc = program::ResolveStatementLocation(
            error.handlerId, error.statementOffset, sourceIndex, compileInput->sourceMap);
        const std::string where = loc
            ? ("子程序 " + Quote(handler->name) + " " + loc->format())
            : ("子程序 " + Quote(handler->name) + " 语句 " + HexId(error.statementOffset));
        auto diag = Error(std::to_string(error.code), where, std::move(error.message));
        diag.targetKind = DiagnosticTargetKind::Statement;
        diag.handlerId = error.handlerId;
        diag.statementOffset = error.statementOffset;
        result.diagnostics.push_back(std::move(diag));
    }
    const auto dllRecords = CheckDllDeclarations(model, findLibraryTypeState, result);
    result.assemblies = model.assemblies.size();
    CheckRecordDeclarations(model, charset, modules, result);
    CheckClassSignatures(model, modules, result);

    Scope global;
    for (const auto& dataType : model.dataTypes)
        AddGlobal(global, {dataType.id, SymbolKind::Type, dataType.name, 0}, result.diagnostics,
                  "全局");
    for (const auto& assembly : model.assemblies) {
        AddGlobal(global, {assembly.id, SymbolKind::Assembly, assembly.name, 0},
                  result.diagnostics, "全局");
        for (const auto& variable : assembly.variableList)
            CheckArrayDeclaration(variable.arrayBounds, false,
                "程序集 " + Quote(assembly.name) + " › 变量 " + VariableLabel(variable), result);
    }
    for (const auto& variable : model.globals) {
        AddGlobal(global, {variable.id, SymbolKind::Global, variable.name, variable.type, variable.dimensions != 0, 0, false, variable.dimensions},
                  result.diagnostics, "全局变量");
        CheckArrayDeclaration(variable.arrayBounds, false, "全局变量 " + VariableLabel(variable), result);
    }
    // 名字表：声明在模块/其它工程，id 已知、类型未知。
    if (savedNames)
        for (const auto& entry : savedNames->savedNames)
            global.Add({entry.id, SymbolKind::External, entry.name, 0},
                       /*allowDuplicateName=*/true);

    std::unordered_set<u32> eventHandlers;
    if (resource) {
        const auto events = project::ResolveEventHandlers(model, *resource);
        for (const auto& binding : events.bindings)
            eventHandlers.insert(binding.handlerId);
        eventHandlers.insert(events.unresolved.begin(), events.unresolved.end());
    }
    std::vector<PendingCallbackDiagnostic> callbackDiagnostics;
    std::unordered_set<u32> invalidHandlers;
    for (const auto& handler : model.handlers) {
        const auto before = result.diagnostics.size();
        ++result.handlers;
        const auto* assembly = model.FindAssembly(handler.assembly);
        const std::string assemblyName = assembly ? assembly->name : "(未归属程序集)";
        const std::string handlerWhere =
            "程序集 " + Quote(assemblyName) + " › 子程序 " + Quote(handler.name);
        const bool externalPackage = packages && result.handlers - 1 < packages->packageNames.size() &&
            !packages->packageNames[result.handlers - 1].empty();
        if (externalPackage && (handler.flags & 8) &&
            (!systemInfo || (systemInfo->target != eobjparse::sections::CompileTarget::WindowsModule &&
                             systemInfo->target != eobjparse::sections::CompileTarget::LinuxModule)))
            result.diagnostics.push_back(Error("10149", handlerWhere,
                "除非在编译易模块时，被公开子程序不能位于其它易包中"));

        Scope assemblyScope(&global);
        if (assembly)
            for (const auto& variable : assembly->variableList)
                assemblyScope.Add({variable.id, SymbolKind::AssemblyVariable, variable.name,
                                   variable.type, variable.dimensions != 0, 0, false, variable.dimensions});

        const bool emitsCode = !externalPackage &&
            (!systemInfo || !std::ranges::contains(reach.unreachable, handler.id));
        Scope handlerScope(&assemblyScope, assembly && assembly->IsClass(),
                           systemInfo && emitsCode);
        u32 parameterIndex = 0;
        const auto addLocal = [&](const program::Variable& variable, SymbolKind kind) {
            const char* group = kind == SymbolKind::Parameter ? "参数 " : "局部变量 ";
            CheckArrayDeclaration(variable.arrayBounds, false,
                handlerWhere + " › " + group + VariableLabel(variable), result);
            const bool array = variable.dimensions != 0 ||
                (kind == SymbolKind::Parameter && (variable.flags & 8) != 0);
            if (handlerScope.HasProjectContext() && (variable.type & 0xf0000000u) == 0x40000000u &&
                !IsKnownType(model, modules, loadedModules, variable.type))
                result.diagnostics.push_back(Error("10001", handlerWhere, "指定数据类型名称未找到。"));
            const auto index = kind == SymbolKind::Parameter ? ++parameterIndex : 0;
            if (handlerScope.Add({variable.id, kind, variable.name, variable.type, array,
                                  index, (variable.flags & 4) != 0, variable.dimensions}))
                return;
            const auto* named = variable.name.empty() ? nullptr : handlerScope.FindByName(variable.name);
            if (named && named->kind != kind &&
                handlerScope.Add({variable.id, kind, variable.name, variable.type, array,
                                  index, (variable.flags & 4) != 0, variable.dimensions}, true))
                return;
            if (named && named->kind == kind) {
                const bool parameter = named->kind == SymbolKind::Parameter;
                result.diagnostics.push_back(Error(parameter ? "10137" : "10138", handlerWhere,
                    "发现子程序参数或局部变量名称“" + std::string(variable.name.c_str()) +
                    (parameter ? "”与子程序另一参数重名。" : "”与子程序另一局部变量重名。")));
                return;
            }
            result.diagnostics.push_back(Error("D1002", handlerWhere, "重复定义：" + VariableLabel(variable)));
        };
        for (const auto& variable : handler.argumentVariables)
            addLocal(variable, SymbolKind::Parameter);
        for (const auto& variable : handler.localVariables)
            addLocal(variable, SymbolKind::Local);

        CheckStatements(model, handler, handlerScope, resource, modules, loadedModules,
                        assemblyName, charset, result, findLibraryCommand, dllRecords,
                        emitsCode,
                        (handler.flags & 4u) || eventHandlers.contains(handler.id), systemInfo != nullptr,
                        callbackDiagnostics, findLibraryName, {&handler, assembly, compileInput, handlerWhere},
                        sourceIndex, checkDeadLoop);

        // 未使用的声明不参与代码生成：类型未定义时只给警告。
        const auto warnUnused = [&](const char* kind, const program::Variable& variable) {
            if (handlerScope.HasProjectContext() && (variable.type & 0xf0000000u) == 0x40000000u)
                return;
            if (variable.type == 0 || IsKnownType(model, modules, loadedModules, variable.type) ||
                result.usedIds.count(variable.id) != 0 ||
                !result.warnedUnusedIds.insert(variable.id).second)
                return;
            result.diagnostics.push_back(Warning(
                "D1003", handlerWhere,
                std::string(kind) + " " + VariableLabel(variable) + " 的类型未定义 " +
                    HexId(variable.type) + "（未使用，仅警告）"));
        };
        for (const auto& variable : handler.argumentVariables)
            warnUnused("参数", variable);
        for (const auto& variable : handler.localVariables)
            warnUnused("局部变量", variable);

        // 结构可疑的记录：原版 IDE 对这类数据可能直接崩溃（实测 环形进度条_EXUI.e）。
        const auto warnSuspicious = [&](const char* kind, const program::Variable& variable) {
            if (!variable.suspiciousRecord ||
                !result.reportedSuspiciousIds.insert(variable.id).second)
                return;
            result.diagnostics.push_back(Error(
                "D1020", handlerWhere,
                std::string(kind) + " " + VariableLabel(variable) + " 的记录结构损坏（类型 " +
                    HexId(variable.type) + "，维数 " + std::to_string(variable.dimensions) +
                    "，记录 " + std::to_string(variable.recordBytes) +
                    " 字节）；原版 IDE 打开此工程会崩溃，无法编译"));
        };
        for (const auto& variable : handler.argumentVariables)
            warnSuspicious("参数", variable);
        for (const auto& variable : handler.localVariables)
            warnSuspicious("局部变量", variable);
        if (std::ranges::any_of(std::span(result.diagnostics).subspan(before), [](const auto& diagnostic) {
                return diagnostic.severity == Severity::Error;
            }))
            invalidHandlers.insert(handler.id);
    }
    // 生成回调包装前，原版先编译目标过程。过程本身的错误优先。
    for (auto& pending : callbackDiagnostics)
        if (!invalidHandlers.contains(pending.target))
            result.diagnostics.push_back(std::move(pending.diagnostic));

    const auto* conditions = compileInput->compileConditions;
    const auto abi = isEPackage ? ExportAbi::EasyPackage :
        (conditions && conditions->target && conditions->target->android()) ? ExportAbi::AndroidLibrary : ExportAbi::WindowsDll;
    for (auto& diagnostic : CheckDllExportSignatures(
             model, systemInfo, compileInput ? compileInput->userInfo : nullptr, packages, abi))
        result.diagnostics.push_back(std::move(diagnostic));

    // 全局变量同理：整个工程都没读过，就只警告。
    for (const auto& variable : model.globals)
        if (variable.type != 0 && !IsKnownType(model, modules, loadedModules, variable.type) &&
            result.usedIds.count(variable.id) == 0 &&
            result.warnedUnusedIds.insert(variable.id).second)
            result.diagnostics.push_back(Warning(
                "D1003", "全局变量 " + VariableLabel(variable),
                "类型未定义 " + HexId(variable.type) + "（未使用，仅警告）"));
    return result;
}

}  // namespace easyc::semantics
