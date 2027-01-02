#include "llvm/android_exports.hpp"
#include "llvm/auto_attr_hooks.hpp"
#include "llvm/auto_routes.hpp"
#include "llvm/auto_rpc.hpp"
#include "llvm/auto_timers.hpp"
#include "llvm/event_adapter.hpp"
#include "llvm/ir_emitter.hpp"
#include "llvm/module_internal.hpp"
#include "llvm/records.hpp"
#include "llvm/saved_references.hpp"
#include "llvm/scalar_method.hpp"
#include "dll_export.hpp"
#include "driver/compile.hpp"
#include "edk/dynamic_runtime_abi.h"
#include "easyc/semantics/macro_plugin.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/project/core_identity.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <ranges>
#include <stdexcept>

namespace easyc::codegen {

void EmitLlvmProgram(const program::ProgramModel &model, const projection::Input &input,
                     const std::vector<const edk::abi::lib_info *> &libs, bool checkBounds, EncodedProgram &p,
                     const config::TargetSpec &target, bool checkX64,
                     const std::map<u32, std::string> *epkHandlerPackages) {
    struct MacroPluginGuard {
        ~MacroPluginGuard() { semantics::UnloadMacroPlugins(); }
    } macroPluginGuard;
    namespace abi = edk::abi;
    using namespace llvm_ir::detail;
    using llvm_ir::SavedReferences;
    const auto &system = *input.systemInfo;
    p.kind = system.target;
    p.target = target;
    p.epackage = target.isEpk();
    const bool dll = target.isDllLike();
    const bool staticLib = target.isStaticLib();
    const bool exportsPublic = dll || staticLib;
    const bool dynamicLink = target.isDynamic();
    const bool emitDebug = target.debug == SourceDebug::CodeView && dynamicLink &&
                           target.isWindows();
    const auto main = model.mainMethod;
    const auto *startup = model.FindHandler(main);
    if (!staticLib && !p.windowEntry && (!dll || main) &&
        (!startup || startup->argumentCount || (startup->resultType && startup->resultType != abi::sdt_int)))
        throw std::runtime_error("LLVM: unsupported startup procedure signature");
    if (model.libraries.empty() || !project::IsCoreDescriptor(model.libraries.front()) ||
        libs.empty() || !libs[0] || !libs[0]->m_szGuid || !libs[0]->m_pBeginCmdInfo)
        throw std::runtime_error("LLVM: missing core command descriptors");
    const auto &lib = *libs[0];
    const auto &core = model.libraries.front();
    if (auto error = project::CheckCoreIdentity(core, lib.m_szGuid, lib.m_nMajorVersion, lib.m_nMinorVersion);
        !error.empty())
        throw std::runtime_error(error);
    std::vector<const char *const *> symbols;
    if (!dynamicLink) {
        for (const auto *sdk : libs) {
            auto names = sdk && sdk->m_pfnNotify
                ? sdk->m_pfnNotify(abi::NotifyLib::GetCmdFuncNames, 0, 0) : 0;
            symbols.push_back(names != abi::nr_err && names >= 0x10000u
                ? reinterpret_cast<const char *const *>(names) : nullptr);
        }
    }
    std::set<u32> eventMethods, trackedEventReturns;
    for (const auto &[site, id] : p.formHandlers) eventMethods.insert(id);
    std::vector<std::pair<u32, string>> literals;
    std::vector<string> addressConstants;
    std::set<string> commands;
    std::vector<string> statementBodies;
    std::map<string, string> externalDeclarations;
    std::ostringstream out;
    const auto name = scalarName(main);
    out << "; easycl semantic LLVM IR\n"
        << "%easy_any = type { i32, i32, i32 }\n"
        << "%MDATA_INF = type <{ [2 x ptr], i32 }>\n"
        << "%EasyAttrKv = type { ptr, ptr }\n"
        << "%EasyStructArg = type { ptr, ptr, i32, i32, i32, i32 }\n"
        << "define " << (staticLib ? "internal " : "") << "void @easy_code_base() { ret void }\n";
    if (emitDebug) {
        static_assert(EASY_DEBUG_TEXT_CAPACITY == source_debug::wire::MaxText + 1);
        out << "%EasyDebugTextPool = type { i32, i32, [" << (sizeof(EasyDebugTextPool) - 8) << " x i8] }\n"
               "@easy_dbg_text = internal global %EasyDebugTextPool zeroinitializer, align 8\n"
               "@easy_dbg_threads = internal global [" << (sizeof(EasyDebugThread) * EASY_DEBUG_THREAD_SLOTS) << " x i8] zeroinitializer, align 8\n"
               "declare void @easy_dyn_debug_ready(ptr, ptr, ptr)\n"
               "declare void @easy_dyn_debug_enter(ptr, ptr)\n"
               "declare void @easy_dyn_debug_leave(ptr)\n"
               "declare void @easy_dyn_debug_flush(ptr, ptr)\n"
               "declare ptr @llvm.frameaddress.p0(i32 immarg)\n";
    }

    const auto classes = program::ClassModel::Build(model, system.charset, epkHandlerPackages);
    struct MethodBody {
        std::vector<Statement> rows;
        std::optional<u32> machineCodeOffset;
        std::optional<Diagnostic> error;
        bool usesIsMissing = false;
    };
    const auto machineCodeOffset = [&](std::span<const Statement> rows) -> std::optional<u32> {
        const auto it = std::ranges::find_if(rows, [&](const Statement &row) {
            return row.hasCall && !(row.flags & 0x20u) && row.library == 0 && row.command < u32(lib.m_nCmdCount) &&
                   lib.m_pBeginCmdInfo[row.command].m_wReserved == u16(ReservedCode::MachineCode);
        });
        if (it == rows.end()) return std::nullopt;
        return it->offset;
    };
    const auto bodyUsesIsMissing = [&](std::span<const Statement> rows) -> bool {
        auto argHasIsMissing = [&](const auto &self, const Argument &a) -> bool {
            if (a.kind == Argument::Kind::Call && a.library == 0 && a.command < u32(lib.m_nCmdCount) &&
                lib.m_pBeginCmdInfo[a.command].m_wReserved == u16(ReservedCode::IsMissing))
                return true;
            for (const auto &c : a.args) if (self(self, c)) return true;
            for (const auto &c : a.receiver) if (self(self, c)) return true;
            for (const auto &c : a.accessors) if (self(self, c)) return true;
            return false;
        };
        for (const auto &row : rows) {
            if (row.flags & 0x20u) continue;
            if (row.hasCall && row.library == 0 && row.command < u32(lib.m_nCmdCount) &&
                lib.m_pBeginCmdInfo[row.command].m_wReserved == u16(ReservedCode::IsMissing))
                return true;
            for (const auto &a : row.arguments)
                if (argHasIsMissing(argHasIsMissing, a)) return true;
        }
        return false;
    };
    const SavedReferences references(input);
    DebugEmitState debugState;
    if (emitDebug)
        debugState.initFromSourceMap(input.sourceMap, main);
    std::map<u32, MethodBody> bodies;
    auto prepare = [&](const program::Handler &method) -> MethodBody & {
        if (auto it = bodies.find(method.id); it != bodies.end()) return it->second;
        if (epkHandlerPackages) {
            if (auto pit = epkHandlerPackages->find(method.id); pit != epkHandlerPackages->end() && !pit->second.empty())
                return bodies.try_emplace(method.id).first->second;
        }
        const auto *owner = model.FindAssembly(method.assembly);
        if (!owner) throw std::runtime_error("LLVM: missing method owner");
        auto rows = program::DecodeHandlerForEmission(method, system.charset, model.FindHandlerIdMap(method.id));
        if (!rows)
            return bodies.emplace(method.id, MethodBody{{}, {}, std::move(rows.error()), false}).first->second;
        references.resolve(*rows, method, *owner);
        const semantics::CompileEvalContext context{&method, owner, &input, method.name, /*evaluateMacros=*/true};
        if (auto error = semantics::PreprocessHandlerStatements(*rows, context))
            return bodies.emplace(method.id, MethodBody{{}, {}, std::move(error), false}).first->second;
        // Bit 0 is ignored by native release statement dispatch; bit 2 marks an editor breakpoint.
        for (auto &row : *rows) {
            if (emitDebug && (row.flags & 4u))
                debugState.markedBreakpoints.emplace(method.id, row.offset);
            row.flags &= ~u16{5};
        }
        const auto offset = machineCodeOffset(*rows);
        const bool isMissing = bodyUsesIsMissing(*rows);
        return bodies.emplace(method.id, MethodBody{std::move(*rows), offset, {}, isMissing}).first->second;
    };
    const auto methodError = [](const program::Handler &method, const Diagnostic &error) {
        return std::format("错误({}): 子程序“{}”的{} (0x{:08X} @sub)", error.code, method.name, error.message, method.id);
    };
    auto targetGuard = [&] {
        std::ostringstream guard;
        std::vector<string> failures;
        const std::set<u32> scheduled(p.ids.begin(), p.ids.end());
        const auto label = [&](u32 node) {
            const auto &handlerName = model.FindHandler(node)->name;
            return handlerName.empty() ? std::format("0x{:08X}", node) : handlerName;
        };
        const auto *modules = input.importedHandlerModules;
        if (checkX64 || !target.supportsInlineX86Asm()) {
            for (const auto &method : model.handlers) {
                if (scheduled.contains(method.id)) continue;
                auto rows = program::DecodeHandlerForEmission(method, system.charset, model.FindHandlerIdMap(method.id));
                if (!rows || !machineCodeOffset(*rows)) continue;
                const auto module = modules && modules->contains(method.id)
                    ? std::format("模块“{}”的", modules->at(method.id)) : string{};
                p.warnings.push_back(std::format(
                    "警告：{}子程序“{}”（0x{:08X}）含置入代码，本次 x64 构建未发射。",
                    module, label(method.id), method.id));
            }
        }
        if (std::ranges::any_of(bodies, [](const auto &item) { return item.second.machineCodeOffset.has_value(); })) {
            std::map<u32, std::vector<u32>> callers;
            if (modules && !modules->empty()) {
                const auto graph = program::BuildCallGraph(model, system.charset, program::BuildVariableIndex(model));
                for (const auto &call : graph.sites) {
                    if (call.library != 0xfffe || !scheduled.contains(call.caller)) continue;
                    callers[call.command].push_back(call.caller);
                    if (call.receiverType && classes.IsClass(call.receiverType))
                        for (auto virtTarget : classes.VirtualTargets(call.receiverType, call.command))
                            callers[virtTarget].push_back(call.caller);
                }
                for (const auto &site : graph.addressTaken)
                    if (scheduled.contains(site.owner)) callers[site.handlerId].push_back(site.owner);
            }
            guard << "define void @easy_require_x86() {\n";
            for (const auto &[id, body] : bodies) {
                if (!body.machineCodeOffset || !scheduled.contains(id)) continue;
                string origin = "子程序“" + label(id) + "”";
                if (modules && modules->contains(id)) {
                    const auto &module = modules->at(id);
                    std::vector<u32> queue{id};
                    std::map<u32, u32> next{{id, 0}};
                    for (size_t i = 0; i < queue.size(); ++i) {
                        const auto current = queue[i];
                        if (input.importedPublicHandlers && input.importedPublicHandlers->contains(current)) {
                            origin.clear();
                            for (auto node = current; node; node = next.at(node)) {
                                if (!origin.empty()) origin += " -> ";
                                origin += label(node);
                            }
                            origin = "公开调用链 " + origin;
                            break;
                        }
                        for (auto caller : callers[current])
                            if (modules->contains(caller) && modules->at(caller) == module &&
                                next.emplace(caller, current).second)
                                queue.push_back(caller);
                    }
                    origin = "模块“" + module + "”的" + origin;
                }
                if (checkX64 || !target.supportsInlineX86Asm()) {
                    const auto *method = model.FindHandler(id);
                    const auto *owner = model.FindAssembly(method->assembly);
                    failures.push_back(std::format("错误：x64 不支持置入代码，来源为{}（{}） {}",
                                                   origin, owner ? owner->name : string{},
                                                   program::FormatStatementLocation(id, *body.machineCodeOffset, &p.debugSources, input.sourceMap)));
                    continue;
                }
                string message;
                for (char ch : "x64 不支持置入代码，来源为" + origin) {
                    if (ch == '"' || ch == '\\') message += '\\';
                    if (ch == '$') message += '$';
                    message += ch == '\r' || ch == '\n' ? ' ' : ch;
                }
                guard << "  call void asm sideeffect \"" << llvmBytes(".if \x24{0:c} == 8\n.error \"" + message + "\"\n.endif")
                    << "\", \"i\"(i64 ptrtoint (ptr getelementptr (ptr, ptr null, i32 1) to i64))\n";
            }
            guard << "  ret void\n}\n";
        }
        if (!failures.empty()) {
            for (const auto &[id, body] : bodies)
                if (body.error && scheduled.contains(id))
                    failures.push_back(methodError(*model.FindHandler(id), *body.error));
            throw CompilationError(std::move(failures));
        }
        return guard.str();
    };
    RecordEmitter records{{libs, target, input.libraryDeclaredLanguages}, model, classes, input, symbols, commands, literals, p.usedCommands, p.ids,
                          [&](const program::Handler &h) { return prepare(h).machineCodeOffset.has_value(); },
                          [&](const program::Handler &h) { return prepare(h).usesIsMissing; }, p.warnings};
    const std::function<u32(size_t)> formSiteCp = [&](size_t idx) -> u32 {
        if (idx >= p.formHandlerUnitTypes.size()) return 0u;
        const u32 unitType = p.formHandlerUnitTypes[idx];
        const u32 libOneBased = (unitType & ~0x20000000u) >> 16;
        if (libOneBased < 2u || libOneBased > libs.size()) return 0u;
        return records.libraryTranscodeCp(static_cast<u16>(libOneBased - 1u));
    };
    records.hostBoundary = target.isAar() || !p.androidLibrary.empty();
    if (records.hostBoundary) {
        checkBounds = true;
        out << "declare i32 @krnl_HostErrorPending()\n";
    }
    std::map<u32, string> exportedMethods;
    std::map<u32, size_t> exportSlots;
    if (exportsPublic) {
        std::set<u32> epkExportedClasses;
        if (p.epackage) {
            for (const auto &a : model.assemblies) {
                if (!a.IsPublicClass() || a.name.empty()) continue;
                u32 cur = a.id;
                for (size_t depth = 0; depth < model.assemblies.size() && cur && cur != 0xFFFFFFFFu; ++depth) {
                    const auto *cls = model.FindAssembly(cur);
                    if (!cls || !cls->IsClass() || cls->name.empty()) break;
                    if (!epkExportedClasses.insert(cls->id).second) break;
                    cur = cls->baseClass;
                }
            }
            for (u32 clsId : epkExportedClasses)
                records.require(clsId);
        }
        std::vector<std::pair<u32, string>> orderedExports;
        for (const auto &handler : model.handlers) {
            const auto *owner = model.FindAssembly(handler.assembly);
            if (!owner) continue;
            if (epkHandlerPackages) {
                if (auto pit = epkHandlerPackages->find(handler.id); pit != epkHandlerPackages->end() && !pit->second.empty())
                    continue;
            }
            std::string_view className;
            if (p.epackage) {
                const bool exportOrdinary = owner->IsOrdinary() && handler.IsPublic();
                const bool exportClassMethod = epkExportedClasses.contains(owner->id);
                if (!exportOrdinary && !exportClassMethod) continue;
                if (exportClassMethod) className = owner->name.c_str();
            } else {
                if (!handler.IsPublic()) continue;
                if (owner->IsClass()) {
                    if (!input.userInfo->exportPublicClassMethods || !owner->IsPublicClass() || owner->name.empty()) continue;
                    className = owner->name.c_str();
                }
            }
            records.requireMethod(handler.id);
            auto publicName = p.epackage
                ? dll_export::EpkSymbolName(handler.name, className)
                : dll_export::MethodName(handler.name.c_str(), className, system.charset);
            exportedMethods.emplace(handler.id, publicName);
            orderedExports.emplace_back(handler.id, std::move(publicName));
        }
        if ((dynamicLink || p.epackage) && !orderedExports.empty()) {
            // Dynamic DLLs preserve legacy ordinal assignment sorted by unsigned export name bytes.
            std::stable_sort(orderedExports.begin(), orderedExports.end(),
                             [](const auto &a, const auto &b) {
                                 return std::strcmp(a.second.c_str(), b.second.c_str()) < 0;
                             });
            p.exportNames.reserve(orderedExports.size());
            p.exportBytes.resize(orderedExports.size(), 0);
            p.exportCdecl.resize(orderedExports.size(), false);
            p.exportCallingConventions.resize(orderedExports.size(), 0);
            for (size_t i = 0; i < orderedExports.size(); ++i) {
                exportSlots.emplace(orderedExports[i].first, i);
                p.exportNames.push_back(orderedExports[i].second);
            }
        }
    }
    if (checkX64 || !target.supportsInlineX86Asm()) {
        // Probe scheduled bodies together so a decode failure cannot hide a confirmed x86-only command.
        bool hasMachineCode = false;
        for (u32 id : p.ids)
            if (const auto *method = model.FindHandler(id))
                hasMachineCode |= prepare(*method).machineCodeOffset.has_value();
        if (hasMachineCode) targetGuard();
    }
    std::vector<u32> globalObjects;
    std::map<u32, ScalarMethod::Local> globals;
    auto addGlobal = [&](const auto &var) {
        if (p.liveStaticClassObjects && classes.IsClass(var.type) && !p.liveStaticClassObjects->contains(var.id))
            return;
        const auto varName = std::format("@easy_global_{:08X}", var.id);
        u32 count = 0;
        try {
            const auto type = records.scalarType(var.type);
            if (var.dimensions) {
                count = records.fixedArray(var.type, var.arrayBounds, var.dimensions).count;
                records.requireArray(var.type, var.arrayBounds);
                out << varName << " = internal global ptr null, align 4\n";
            } else {
                out << varName << " = internal global " << type << " zeroinitializer, align 4\n";
            }
        } catch (const Incomplete &) {
            throw std::runtime_error(std::format("LLVM: unsupported global {} (0x{:08X}, type 0x{:08X}, rank {}, first bound {})", var.name, var.id, var.type, var.dimensions, var.arrayBounds.empty() ? 0 : var.arrayBounds.front()));
        }
        if (records.recordType(var.type) || var.dimensions) {
            if (records.recordType(var.type)) records.require(var.type);
            globalObjects.push_back(var.id);
        }
        globals.emplace(var.id, ScalarMethod::Local{var.type, count, varName, false, var.arrayBounds});
    };
    for (const auto &v : model.globals) addGlobal(v);
    for (const auto &assembly : model.assemblies)
        if (!assembly.IsClass())
            for (const auto &v : assembly.variableList) addGlobal(v);
    if (target.debug == SourceDebug::RuntimeHooks)
        ScalarMethod::emitDebugHooks(out, records, model, globals);
    bool hasAnyEventArgument = false;
    std::set<std::pair<u32, u32>> eventAdapters;
    for (size_t i = 0; i < p.formHandlers.size(); ++i)
        eventAdapters.emplace(p.formHandlers[i].second, formSiteCp(i));
    for (u32 id : eventMethods) {
        const auto *handler = model.FindHandler(id);
        if (!handler) throw std::runtime_error("窗口事件绑定找不到对应的子程序");
        if (records.recordType(handler->resultType)) records.require(handler->resultType);
        for (const auto &arg : handler->argumentVariables) {
            if (arg.type == abi::sdt_all) hasAnyEventArgument = true;
            if (records.recordType(arg.type)) records.require(arg.type);
        }
    }
    const auto enetLibIdx = staticLib ? std::optional<u32>{} : findEnetLibraryIndex(model, libs);
    const auto autoRoutes = staticLib ? decltype(collectAutoRoutes(model, input, enetLibIdx, records, p.warnings)){}
                                      : collectAutoRoutes(model, input, enetLibIdx, records, p.warnings);
    const auto exmlrpcLibIdx = staticLib ? std::optional<u32>{} : findExmlrpcLibraryIndex(model, libs);
    const auto autoRpc = staticLib ? decltype(collectAutoRpc(model, input, exmlrpcLibIdx, records, p.warnings)){}
                                   : collectAutoRpc(model, input, exmlrpcLibIdx, records, p.warnings);
    const auto autoAttrHooks = staticLib ? decltype(collectAutoAttrHooks(model, input, libs, records, p.warnings)){}
                                         : collectAutoAttrHooks(model, input, libs, records, p.warnings);
    const auto autoTimers = staticLib ? decltype(collectAutoTimers(model, input, records)){}
                                      : collectAutoTimers(model, input, records);
    if (records.hostBoundary && (!autoTimers.empty() || !autoRpc.empty() || !autoRoutes.empty() || !autoAttrHooks.empty()))
        throw std::runtime_error("AAR 不能在宿主调用之外执行定时器、RPC、路由或扩展属性挂钩回调");
    bool emittedEpkStub = false;
    size_t nextType = 0, nextMethod = 0;
    while (nextType < records.types.size() || nextMethod < p.ids.size()) {
        if (nextType < records.types.size()) {
            const auto type = records.types[nextType++];
            try {
                out << records.emit(type);
            } catch (const Incomplete &) {
                throw std::runtime_error(std::format("LLVM: unsupported record layout or lifetime for 0x{:08X}", type));
            }
            // 宿主引用易包公开类时，保证该类虚表中的所有易包方法桩都被生成，避免跨包虚调用落空槽。
            if (epkHandlerPackages && edk::ids::AssemblyKindOf(type) == edk::ids::AssemblyKind::Class) {
                if (const auto *clsInfo = classes.Find(type)) {
                    for (const auto &entry : clsInfo->methods) {
                        if (auto pit = epkHandlerPackages->find(entry.handlerId);
                            pit != epkHandlerPackages->end() && !pit->second.empty())
                            records.requireMethod(entry.handlerId);
                    }
                }
            }
            continue;
        }
        const auto id = p.ids[nextMethod++];
        const auto *method = model.FindHandler(id);
        const auto *owner = method ? model.FindAssembly(method->assembly) : nullptr;
        if (!owner)
            throw std::runtime_error(std::format("LLVM: unsupported method owner for 0x{:08X}", id));
        if (epkHandlerPackages) {
            if (auto pit = epkHandlerPackages->find(id); pit != epkHandlerPackages->end() && !pit->second.empty()) {
                emitEpkLazyStub(out, *method, *owner, input, records, pit->second);
                emittedEpkStub = true;
                continue;
            }
        }
        auto &body = prepare(*method);
        if (body.error)
            throw CompilationError({methodError(*method, *body.error)});
        if ((checkX64 || !target.supportsInlineX86Asm()) && body.machineCodeOffset)
            targetGuard();
        auto rows = std::move(body.rows);
        if (records.rawAnyParameters(*method))
            p.warnings.push_back(std::format(
                "!!! 警告： 子程序“{}”使用了置入代码。为保证内存布局确定，按值通用型参数退化为平台整数宽度（一个指针的长度）。 (0x{:08X} @sub)",
                method->name, method->id));
        string exported;
        if (auto it = exportedMethods.find(id); it != exportedMethods.end()) {
            exported = registerExportedMethod(*method, *owner, input, records, p, target,
                                              body.machineCodeOffset.has_value(), it->second, exportSlots);
        }
        ScalarMethod emit{{libs, target, input.libraryDeclaredLanguages}, model, *method, lib, symbols, literals, p.usedCommands, p.units, p.dllIds, p.staticLibraryLists, externalDeclarations, input, rows, checkBounds, globals, records, statementBodies, addressConstants, emitDebug ? &debugState : nullptr};
        emit.runtimeHooks = p.debugSources.find(method->id);
        try {
            emit.trackEventReturn = eventMethods.contains(id) && method->resultType && !body.machineCodeOffset;
            if (emit.trackEventReturn) trackedEventReturns.insert(id);
            out << emit.write(exported, target.isEpk() || target.isAar() || !p.androidLibrary.empty(), staticLib || !emitDebug);
        } catch (const Incomplete &) {
            const auto *row = emit.currentRow;
            const auto detail = row ? std::format(", token 0x{:02X}, library {}, command 0x{:X}",
                                                  row->tag, row->library, row->command) : ", declaration";
            throw std::runtime_error(std::format("LLVM: unsupported semantics in {} (0x{:08X} +0x{:X}{})",
                                                 method->name, id, row ? row->offset : 0, detail));
        }
        commands.insert(emit.commands.begin(), emit.commands.end());
    }
    emitSubptrThunks(out, model, records);
    emitAnyAndDllScratchHelpers(out, records);
    for (const auto &body : statementBodies) out << body;
    out << records.emitArrays();
    if (!p.androidLibrary.empty()) emitAndroidRelease(out, p, records);
    out << records.emitStructDescs();
    if (!autoRoutes.empty() && enetLibIdx) {
        emitAutoRoutesSection(out, autoRoutes, *enetLibIdx, model, input, libs, symbols, records,
                              commands, p.usedCommands, p.usedLibraries);
    }
    if (!autoRpc.empty() && exmlrpcLibIdx) {
        emitAutoRpcSection(out, autoRpc, *exmlrpcLibIdx, model, libs, symbols, records,
                           commands, p.usedCommands, p.usedLibraries);
    }
    if (!autoAttrHooks.empty()) {
        emitAutoAttrHooksSection(out, autoAttrHooks, model, input, libs, symbols, records,
                                 commands, p.usedCommands, p.usedLibraries);
    }
    if (!autoTimers.empty()) {
        emitAutoTimersSection(out, autoTimers, model, libs, symbols, records,
                              commands, p.usedCommands, p.usedLibraries,
                              p.kind == eobjparse::sections::CompileTarget::UniversalApp);
    }
    const bool startupIsAsync = !staticLib && !p.windowEntry && startup && isAsyncHandler(*startup, input);
    const bool startupIsFallible = !staticLib && !p.windowEntry && startup && isFallibleHandler(*startup, input);
    if (!p.androidLibrary.empty() && (startupIsAsync || startupIsFallible))
        throw std::runtime_error("AAR 的 _启动子程序 不能标记为 @异步 或 @可错误。");
    string startupAsyncOpSym;
    if (startupIsAsync || startupIsFallible) {
        p.usedCommands.emplace(0u, ScalarMethod::kAsyncRuntimeOpCmd);
        if (!dynamicLink) {
            if (!symbols[0] || reinterpret_cast<uintptr_t>(symbols[0][ScalarMethod::kAsyncRuntimeOpCmd]) < 0x10000)
                throw std::runtime_error("错误：核心支持库缺少异步运行时命令(749)静态符号");
            startupAsyncOpSym = IrEmitter::registerCommandDecl(commands, symbols[0][ScalarMethod::kAsyncRuntimeOpCmd]);
        }
    }
    if (records.usedCoroutines) {
        const bool coroEndVoid = (input.llvmMajorVersion == 0 || input.llvmMajorVersion >= 21);
        out << "declare token @llvm.coro.id(i32, ptr, ptr, ptr)\n"
            << (target.is64Bit() ? "declare i64 @llvm.coro.size.i64()\n" : "declare i32 @llvm.coro.size.i32()\n")
            << "declare ptr @llvm.coro.begin(token, ptr)\n"
            << "declare token @llvm.coro.save(ptr)\n"
            << "declare i8 @llvm.coro.suspend(token, i1)\n"
            << "declare ptr @llvm.coro.free(token, ptr)\n"
            << (coroEndVoid ? "declare void @llvm.coro.end(ptr, i1, token)\n"
                            : "declare i1 @llvm.coro.end(ptr, i1, token)\n")
            << "declare void @llvm.coro.resume(ptr)\n"
            << "define internal void @easy_coro_resume(ptr %hdl) {\n"
            << "  call void @llvm.coro.resume(ptr %hdl)\n"
            << "  ret void\n}\n";
    }
    eventMethods.insert(records.universalEventMethods.begin(), records.universalEventMethods.end());
    eventAdapters.insert(records.universalEventBindings.begin(), records.universalEventBindings.end());
    if (!eventAdapters.empty()) {
        out << "%EasyEventArg = type { %MDATA_INF, i32 }\n";
        if (hasAnyEventArgument) emitEventValueWidth(out, target);
        for (const auto &[id, cp] : eventAdapters)
            emitEventAdapter(out, records, *model.FindHandler(id), trackedEventReturns.contains(id), cp);
    }
    if (!p.formHandlers.empty())
        out << "@easy_code_base_ptr = internal global ptr @easy_code_base\n";
    if (!p.forms.empty() && !staticLib) {
        out << "@easy_forms = global [" << p.forms.size() << " x i8] c\"" <<
            llvmBytes({reinterpret_cast<const char *>(p.forms.data()), p.forms.size()}) << "\", align 4\n";
    }
    for (const auto &signature : std::views::values(externalDeclarations))
        out << signature << "\n";
    for (const auto &cmd : commands)
        out << "declare void @" << cmd << "(ptr, i32, ptr)\n";
    emitValueAndStringRuntimeHelpers(out, target, records);
    emitLiteralsAndArrayRuntimeHelpers(out, target, addressConstants, literals);
    if (!staticLib) {
        emitDestroyAndStartup(out, StartupEmitContext{
            .model = model,
            .input = input,
            .records = records,
            .p = p,
            .target = target,
            .globalObjects = globalObjects,
            .globals = globals,
            .exportedMethods = exportedMethods,
            .formSiteCp = formSiteCp,
            .startup = startup,
            .mainId = main,
            .mainName = name,
            .dll = dll,
            .dynamicLink = dynamicLink,
            .emitDebug = emitDebug,
            .startupIsAsync = startupIsAsync,
            .startupIsFallible = startupIsFallible,
            .startupAsyncOpSym = startupAsyncOpSym,
            .hasAutoRoutes = !autoRoutes.empty() && enetLibIdx.has_value(),
            .hasAutoRpc = !autoRpc.empty() && exmlrpcLibIdx.has_value(),
            .hasAutoAttrHooks = !autoAttrHooks.empty(),
            .hasAutoTimers = !autoTimers.empty(),
        });
    }
    emitDllTablesAndProgramInfo(out, model, input, libs, symbols, records, globals, p, target,
                                commands, externalDeclarations, emittedEpkStub, emitDebug);
    emitDebugMetadataSection(out, target, records, globals, trackedEventReturns, debugState, p, emitDebug);
    for (auto id : records.deferredVtables) out << records.vtable(id);
    const auto guard = targetGuard();
    const std::string_view triple = target.llvmTriplePrefix();
    const std::string triplePrefix = triple.empty()
        ? std::string{}
        : ("target triple = \"" + std::string(triple) + "\"\n");
    p.llvmModule = triplePrefix + records.definitions.str() + guard + out.str();
}

void EmitLlvmProgram(const program::ProgramModel &model, const projection::Input &input,
                     const std::vector<const edk::abi::lib_info *> &libs, bool checkBounds, EncodedProgram &p,
                     bool checkX64, bool targetX64, bool nativeStaticX64, LinkMode linkMode, SourceDebug debug,
                     const std::map<u32, std::string> *epkHandlerPackages, bool targetLinux) {
    config::TargetSpec spec;
    if (input.compileConditions && input.compileConditions->target && input.compileConditions->target->android()) {
        spec.os = config::TargetOs::Android;
        if (input.compileConditions->target->androidArm64) {
            spec.arch = config::TargetArch::Arm64;
        } else if (input.compileConditions->target->androidArmv7a) {
            spec.arch = config::TargetArch::Armv7a;
        } else {
            spec.arch = config::TargetArch::X64;
        }
    } else if (targetLinux) {
        spec.os = config::TargetOs::Linux;
        spec.arch = config::TargetArch::X64;
    } else {
        spec.os = config::TargetOs::Windows;
        spec.arch = targetX64 ? config::TargetArch::X64 : config::TargetArch::X86;
    }
    spec.link = linkMode;
    spec.debug = debug;
    if (p.epackage) {
        spec.output = config::OutputKind::EasyPackage;
    } else if (!p.androidLibrary.empty()) {
        spec.output = config::OutputKind::AndroidAar;
    } else if (input.systemInfo && input.systemInfo->target == eobjparse::sections::CompileTarget::WindowsDll) {
        spec.output = config::OutputKind::SharedLibrary;
    } else if (input.systemInfo &&
               (input.systemInfo->target == eobjparse::sections::CompileTarget::WindowsModule ||
                input.systemInfo->target == eobjparse::sections::CompileTarget::LinuxModule)) {
        spec.output = config::OutputKind::Module;
    } else {
        spec.output = config::OutputKind::Executable;
    }
    spec.universal = input.systemInfo &&
        input.systemInfo->target == eobjparse::sections::CompileTarget::UniversalApp;
    (void)nativeStaticX64;
    EmitLlvmProgram(model, input, libs, checkBounds, p, spec, checkX64, epkHandlerPackages);
}

} // namespace easyc::codegen
