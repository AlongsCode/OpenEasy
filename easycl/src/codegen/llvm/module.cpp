#include "llvm/scalar_method.hpp"
#include "llvm/event_adapter.hpp"
#include "dll_export.hpp"
#include "driver/compile.hpp"
#include "llvm/saved_references.hpp"
#include "sdk/eapp_info.h"
#include "edk/dynamic_runtime_abi.h"
#include "easyc/semantics/macro_plugin.hpp"
#include "easyc/util/text.hpp"
#include "easyc/program/calls.hpp"
#include "easyc/project/core_identity.hpp"
#include <windows.h>
#include <cctype>

namespace easyc::codegen {
namespace {

namespace abi = edk::abi;

#include "llvm/text_compare.inc"
#include "llvm/boundary_encoding.inc"

bool readablePtr(const void *p) {
    if (reinterpret_cast<uintptr_t>(p) < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(p, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    return mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
}

std::string libraryStemLower(std::string_view file) {
    const auto slash = file.find_last_of("\\/");
    if (slash != std::string_view::npos) file.remove_prefix(slash + 1);
    const auto dot = file.rfind('.');
    if (dot != std::string_view::npos) file = file.substr(0, dot);
    std::string stem(file);
    for (char &ch : stem)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return stem;
}

// 表结构由目标的 LLVM data layout 排布；输入描述符来自运行 easycl 的 32 位进程。
void emitStaticAppInfo(std::ostringstream &out,
                          const program::ProgramModel &model,
                          const std::vector<const abi::lib_info *> &libs,
                          const std::vector<const char *const *> &symbols,
                          const EncodedProgram &p,
                          const config::TargetSpec &target,
                          const std::set<std::string> &declaredCommands,
                          const std::map<std::string, std::string> &externalDeclarations) {
    using llvm_ir::llvmBytes;
    const bool dll = target.isDllLike();

    static_assert(sizeof(EAppInfo) == 0x34);
    static_assert(sizeof(abi::lib_info) == 144 &&
                  offsetof(abi::lib_info, m_szGuid) == 0x04 &&
                  offsetof(abi::lib_info, m_szName) == 0x24 &&
                  offsetof(abi::lib_info, m_nDataTypeCount) == 0x54 &&
                  offsetof(abi::lib_info, m_pDataType) == 0x58 &&
                  offsetof(abi::lib_info, m_nCmdCount) == 0x64 &&
                  offsetof(abi::lib_info, m_pCmdsFunc) == 0x6C &&
                  offsetof(abi::lib_info, m_pfnNotify) == 0x78);
    static_assert(sizeof(abi::lib_data_type_info) == 56 &&
                  offsetof(abi::lib_data_type_info, m_szName) == 0x00 &&
                  offsetof(abi::lib_data_type_info, m_szEgName) == 0x04 &&
                  offsetof(abi::lib_data_type_info, m_dwState) == 0x14 &&
                  offsetof(abi::lib_data_type_info, m_nPropertyCount) == 0x24 &&
                  offsetof(abi::lib_data_type_info, m_pPropertyBegin) == 0x28 &&
                  offsetof(abi::lib_data_type_info, m_pfnGetInterface) == 0x2C);
    static_assert(sizeof(abi::unit_property) == 20 &&
                  offsetof(abi::unit_property, m_shtType) == 0x0C &&
                  offsetof(abi::unit_property, m_wState) == 0x0E &&
                  offsetof(abi::unit_property, m_szzPickStr) == 0x10);

    out << "%EasyStaticUnitProperty = type { ptr, ptr, ptr, i16, i16, ptr }\n"
           "%EasyStaticLibDataTypeInfo = type { ptr, ptr, ptr, i32, ptr, i32, i32, i32, ptr, i32, ptr, ptr, i32, ptr }\n"
           "%EasyStaticLibInfo = type { i32, ptr, i32, i32, i32, i32, i32, i32, i32, ptr, i32, ptr, i32, "
           "ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, i32, ptr, i32, ptr, i32, ptr, ptr, ptr, ptr, ptr, ptr, ptr, i32, ptr, ptr }\n"
           "%EasyStaticAppInfo = type { i32, i32, i32, ptr, ptr, i32, ptr, i32, i32, ptr, i32, ptr, ptr }\n";

    const int pointerAlign = static_cast<int>(target.pointerBytes());
    auto windowsSymbol = [&](std::string name, int stackBytes) {
        if (!target.isWindows()) return "@\"" + llvmBytes(name) + "\"";
        if (target.usesX86Stdcall()) name = "_" + name + "@" + std::to_string(stackBytes);
        return "@\"\\01" + llvmBytes(name) + "\"";
    };
    std::set<std::string> extraCmdDecls;
    std::set<std::string> notifyDecls;
    std::set<std::string> interfaceDecls;
    std::ostringstream defs;

    auto emitCString = [&](const std::string &sym, const char *raw) -> std::string {
        if (!raw || !readablePtr(raw)) return "null";
        std::string bytes(raw);
        bytes.push_back('\0');
        defs << sym << " = private constant [" << bytes.size() << " x i8] c\""
             << llvmBytes(bytes) << "\", align 1\n";
        return sym;
    };

    const size_t effectiveLibCount = p.usedLibraries.empty()
        ? 0u : (static_cast<size_t>(*p.usedLibraries.rbegin()) + 1u);

    for (size_t li = 0; li < effectiveLibCount && li < libs.size(); ++li) {
        if (!p.usedLibraries.contains(static_cast<u32>(li)))
            continue;
        const abi::lib_info &src = *libs[li];
        const std::string guidRef = emitCString(std::format("@easy_static_lib_{}_guid", li), src.m_szGuid);
        const std::string nameRef = emitCString(std::format("@easy_static_lib_{}_name", li), src.m_szName);

        std::string notifyRef = "null";
        if (src.m_pfnNotify) {
            const auto *nn = reinterpret_cast<const char *>(
                src.m_pfnNotify(abi::NotifyLib::GetNotifyLibFuncName, 0, 0));
            if (readablePtr(nn) && *nn) {
                notifyRef = windowsSymbol(nn, 12);
                notifyDecls.insert(notifyRef);
            }
        }

        std::vector<u32> usedCmds;
        for (const auto &[libIdx, cmdIdx] : p.usedCommands)
            if (libIdx == li) usedCmds.push_back(cmdIdx);

        std::string cmdFuncsRef = "null";
        if (!usedCmds.empty()) {
            const auto *cmdNames = (li < symbols.size() && readablePtr(symbols[li])) ? symbols[li] : nullptr;
            cmdFuncsRef = std::format("@easy_static_lib_{}_cmdfuncs", li);
            defs << cmdFuncsRef << " = private constant [" << usedCmds.size() << " x ptr] [";
            for (size_t k = 0; k < usedCmds.size(); ++k) {
                if (k) defs << ", ";
                const u32 c = usedCmds[k];
                const char *nm = (cmdNames && c < static_cast<u32>(src.m_nCmdCount) && readablePtr(cmdNames[c]))
                    ? cmdNames[c] : nullptr;
                if (nm && *nm) {
                    const std::string quotedSym = "\"" + llvmBytes(nm) + "\"";
                    if (!declaredCommands.contains(quotedSym) && !externalDeclarations.contains(nm))
                        extraCmdDecls.insert(quotedSym);
                    defs << "ptr @" << quotedSym;
                } else {
                    defs << "ptr null";
                }
            }
            defs << "], align " << pointerAlign << "\n";
        }

        const int dataTypeCount = std::max(0, src.m_nDataTypeCount);
        std::string typesRef = "null";
        if (dataTypeCount > 0) {
            const std::string stem = li < model.libraries.size() ? libraryStemLower(model.libraries[li].file) : std::string{};
            std::vector<std::string> entries;
            entries.reserve(static_cast<size_t>(dataTypeCount));
            for (int ti = 0; ti < dataTypeCount; ++ti) {
                if (!src.m_pDataType || !p.usedTypes.contains({static_cast<u32>(li), static_cast<u32>(ti)})) {
                    entries.emplace_back("%EasyStaticLibDataTypeInfo zeroinitializer");
                    continue;
                }
                const abi::lib_data_type_info &dt = src.m_pDataType[ti];
                const std::string dtName = emitCString(std::format("@easy_static_lib_{}_t{}_name", li, ti), dt.m_szName);
                const std::string dtEgName = emitCString(std::format("@easy_static_lib_{}_t{}_eg", li, ti), dt.m_szEgName);

                int propCount = 0;
                std::string propsRef = "null";
                if (dt.m_nPropertyCount > 0 && readablePtr(dt.m_pPropertyBegin)) {
                    propCount = dt.m_nPropertyCount;
                    propsRef = std::format("@easy_static_lib_{}_t{}_props", li, ti);
                    defs << propsRef << " = private constant [" << propCount << " x %EasyStaticUnitProperty] [";
                    for (int k = 0; k < propCount; ++k) {
                        if (k) defs << ", ";
                        const abi::unit_property &prop = dt.m_pPropertyBegin[k];
                        defs << "%EasyStaticUnitProperty { ptr null, ptr null, ptr null, i16 "
                             << static_cast<int>(prop.m_shtType) << ", i16 "
                             << abi::Raw(prop.m_wState) << ", ptr null }";
                    }
                    defs << "], align " << pointerAlign << "\n";
                }

                std::string ifaceRef = "null";
                if (dt.m_pfnGetInterface && readablePtr(dt.m_szEgName) && *dt.m_szEgName && !stem.empty()) {
                    ifaceRef = windowsSymbol(stem + "_GetInterface_" + dt.m_szEgName, 4);
                    interfaceDecls.insert(ifaceRef);
                }

                entries.push_back(std::format(
                    "%EasyStaticLibDataTypeInfo {{ ptr {}, ptr {}, ptr null, i32 0, ptr null, i32 {}, "
                    "i32 0, i32 0, ptr null, i32 {}, ptr {}, ptr {}, i32 0, ptr null }}",
                    dtName, dtEgName, static_cast<int32_t>(abi::Raw(dt.m_dwState)), propCount, propsRef, ifaceRef));
            }
            typesRef = std::format("@easy_static_lib_{}_types", li);
            defs << typesRef << " = private constant [" << dataTypeCount << " x %EasyStaticLibDataTypeInfo] [\n";
            for (size_t ti = 0; ti < entries.size(); ++ti)
                defs << (ti ? ",\n  " : "  ") << entries[ti];
            defs << "\n], align " << pointerAlign << "\n";
        }

        defs << "@easy_static_lib_" << li << " = private constant %EasyStaticLibInfo { "
             << "i32 " << static_cast<int32_t>(src.m_dwLibFormatVer)
             << ", ptr " << guidRef
             << ", i32 " << src.m_nMajorVersion
             << ", i32 " << src.m_nMinorVersion
             << ", i32 " << src.m_nBuildNumber
             << ", i32 " << src.m_nRqSysMajorVer
             << ", i32 " << src.m_nRqSysMinorVer
             << ", i32 " << src.m_nRqSysKrnlLibMajorVer
             << ", i32 " << src.m_nRqSysKrnlLibMinorVer
             << ", ptr " << nameRef
             << ", i32 " << abi::Raw(src.m_nLanguage)
             << ", ptr null"
             << ", i32 " << static_cast<int32_t>(abi::Raw(src.m_dwState))
             << ", ptr null, ptr null, ptr null, ptr null, ptr null, ptr null, ptr null, ptr null"
             << ", i32 " << dataTypeCount
             << ", ptr " << typesRef
             << ", i32 0, ptr null"
             << ", i32 " << static_cast<int32_t>(usedCmds.size())
             << ", ptr null"
             << ", ptr " << cmdFuncsRef
             << ", ptr null, ptr null"
             << ", ptr " << notifyRef
             << ", ptr null, ptr null, i32 0, ptr null, ptr null }, align " << pointerAlign << "\n";
    }

    for (const auto &sym : extraCmdDecls)
        out << "declare void @" << sym << "(ptr, i32, ptr)\n";
    for (const auto &sym : notifyDecls)
        out << (target.usesX86Stdcall() ? "declare x86_stdcallcc i32 "
                                        : (target.is64Bit() ? "declare i64 " : "declare i32 "))
            << sym
            << (target.is64Bit() ? "(i32, i64, i64)\n" : "(i32, i32, i32)\n");
    for (const auto &sym : interfaceDecls)
        out << (target.usesX86Stdcall() ? "declare x86_stdcallcc ptr " : "declare ptr ") << sym << "(i32)\n";

    out << defs.str();

    if (effectiveLibCount > 0) {
        out << "@easy_static_lib_infos = private constant [" << effectiveLibCount << " x ptr] [";
        for (size_t li = 0; li < effectiveLibCount; ++li) {
            if (li) out << ", ";
            if (p.usedLibraries.contains(static_cast<u32>(li)))
                out << "ptr @easy_static_lib_" << li;
            else
                out << "ptr null";
        }
        out << "], align " << pointerAlign << "\n";
    }

    out << "@__eapp_info = constant %EasyStaticAppInfo { "
        << "i32 3"
        << ", i32 " << (dll ? 1 : 0)
        << ", i32 " << static_cast<int32_t>(model.allocatedId)
        << ", ptr @easy_code_base"
        << ", ptr null"
        << ", i32 0"
        << ", ptr " << (p.forms.empty() ? "null" : "@easy_forms")
        << ", i32 " << static_cast<int32_t>(p.forms.size())
        << ", i32 " << static_cast<int32_t>(effectiveLibCount)
        << ", ptr " << (effectiveLibCount == 0 ? "null" : "@easy_static_lib_infos")
        << ", i32 " << static_cast<int32_t>(p.dllIds.size())
        << ", ptr " << (p.dllIds.empty() ? "null" : "@easy_dll_files")
        << ", ptr " << (p.dllIds.empty() ? "null" : "@easy_dll_commands")
        << " }, align " << pointerAlign << "\n";
    if (target.usesOldnamesDefaultLib()) {
        out << "!llvm.linker.options = !{!0}\n"
               "!0 = !{!\"/DEFAULTLIB:OLDNAMES\"}\n";
    }
}

using namespace llvm_ir;
#include "llvm/auto_routes.inc"
#include "llvm/auto_rpc.inc"
#include "llvm/auto_attr_hooks.inc"
#include "llvm/auto_timers.inc"
#include "llvm/android_exports.inc"

} // namespace

void EmitLlvmProgram(const program::ProgramModel &model, const projection::Input &input,
                     const std::vector<const abi::lib_info *> &libs, bool checkBounds, EncodedProgram &p,
                     const config::TargetSpec &target, bool checkX64,
                     const std::map<u32, std::string> *epkHandlerPackages) {
    struct MacroPluginGuard {
        ~MacroPluginGuard() { semantics::UnloadMacroPlugins(); }
    } macroPluginGuard;
    using namespace llvm_ir;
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
        references.resolve(*rows,method,*owner);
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
            const auto &name = model.FindHandler(node)->name;
            return name.empty() ? std::format("0x{:08X}", node) : name;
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
    RecordEmitter records{{libs, target}, model, classes, input, symbols, commands, literals, p.usedCommands, p.ids,
                          [&](const program::Handler &h) { return prepare(h).machineCodeOffset.has_value(); },
                          [&](const program::Handler &h) { return prepare(h).usesIsMissing; }, p.warnings};
    const auto formSiteCp = [&](size_t idx) -> u32 {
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
    std::map<u32,string> exportedMethods;
    std::map<u32,size_t> exportSlots;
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
        const auto name = std::format("@easy_global_{:08X}", var.id);
        u32 count = 0;
        try {
            const auto type = records.scalarType(var.type);
            if (var.dimensions) {
                count = records.fixedArray(var.type, var.arrayBounds, var.dimensions).count;
                records.requireArray(var.type, var.arrayBounds);
                out << name << " = internal global ptr null, align 4\n";
            } else {
                out << name << " = internal global " << type << " zeroinitializer, align 4\n";
            }
        } catch (const Incomplete &) {
            throw std::runtime_error(std::format("LLVM: unsupported global {} (0x{:08X}, type 0x{:08X}, rank {}, first bound {})", var.name, var.id, var.type, var.dimensions, var.arrayBounds.empty() ? 0 : var.arrayBounds.front()));
        }
        if (records.recordType(var.type) || var.dimensions) {
            if (records.recordType(var.type)) records.require(var.type);
            globalObjects.push_back(var.id);
        }
        globals.emplace(var.id, ScalarMethod::Local{var.type, count, name, false, var.arrayBounds});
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
        const auto* handler = model.FindHandler(id);
        if (!handler) throw std::runtime_error("窗口事件绑定找不到对应的子程序");
        if (records.recordType(handler->resultType)) records.require(handler->resultType);
        for (const auto& arg : handler->argumentVariables) {
            if (arg.type == abi::sdt_all) hasAnyEventArgument = true;
            if (records.recordType(arg.type)) records.require(arg.type);
        }
    }
    const auto enetLibIdx = staticLib ? std::optional<size_t>{} : findEnetLibraryIndex(model, libs);
    const auto autoRoutes = staticLib ? decltype(collectAutoRoutes(model, input, enetLibIdx, records, p.warnings)){}
                                      : collectAutoRoutes(model, input, enetLibIdx, records, p.warnings);
    const auto exmlrpcLibIdx = staticLib ? std::optional<size_t>{} : findExmlrpcLibraryIndex(model, libs);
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
                // 易包外部子程序/类方法：在 @easy_method_XXXXXXXX 处生成带缓存槽的懒解析跳转桩。
                if (method->argumentCount != method->argumentVariables.size())
                    throw std::runtime_error(std::format("LLVM: malformed EPK stub parameters for 0x{:08X}", id));
                const bool isClassMethod = owner->IsClass();
                const bool epkAsync = isAsyncHandler(*method, input);
                const bool epkFallible = isFallibleHandler(*method, input);
                const string retTy = epkAsync ? string("i64") : string(records.userReturnType(method->resultType));
                string stubParams = isClassMethod ? "ptr %self" : "";
                string stubPassed = isClassMethod ? "ptr %self" : "";
                for (const auto &a : method->argumentVariables) {
                    if (!stubParams.empty()) {
                        stubParams += ", ";
                        stubPassed += ", ";
                    }
                    const bool indirect = (a.flags & (2 | 8)) || records.recordType(a.type) || ScalarMethod::ownedType(a.type);
                    const string ty = indirect ? "ptr" : records.scalarType(a.type);
                    const string argName = "%arg" + std::to_string(a.id);
                    stubParams += ty + " " + argName;
                    stubPassed += ty + " " + argName;
                    if (a.flags & 4) {
                        const string present = ", i32 %present" + std::to_string(a.id);
                        stubParams += present;
                        stubPassed += present;
                    }
                }
                if (!epkAsync && epkFallible) {
                    if (!stubParams.empty()) {
                        stubParams += ", ";
                        stubPassed += ", ";
                    }
                    stubParams += "ptr %__err_out";
                    stubPassed += "ptr %__err_out";
                }
                const string pkgBytes = pit->second + '\0';
                const string symBytes = dll_export::EpkSymbolName(
                    method->name, isClassMethod ? std::string_view(owner->name) : std::string_view{}) + '\0';
                const string cacheVar = std::format("@easy_epk_cache_{:08X}", id);
                const string pkgVar = std::format("@easy_epk_pkg_{:08X}", id);
                const string symVar = std::format("@easy_epk_sym_{:08X}", id);
                const auto zeroForType = [](std::string_view ty) -> const char * {
                    if (ty == "ptr") return "null";
                    if (ty == "float" || ty == "double") return "0.0";
                    if (ty == "%easy_any") return "zeroinitializer";
                    return "0";
                };
                const char *stubCc = records.handlerCallingConvention(*method);
                const string decStubParams = records.decorateHandlerArgs(*method, stubParams);
                const string decStubPassed = records.decorateHandlerArgs(*method, stubPassed);
                out << cacheVar << " = internal global ptr null\n"
                    << pkgVar << " = private unnamed_addr constant [" << pkgBytes.size() << " x i8] c\""
                    << llvmBytes(pkgBytes) << "\"\n"
                    << symVar << " = private unnamed_addr constant [" << symBytes.size() << " x i8] c\""
                    << llvmBytes(symBytes) << "\"\n"
                    << "define internal " << stubCc << retTy << " @" << scalarName(id)
                    << "(" << decStubParams << ") {\n"
                    << "entry:\n"
                    << "  %cached = load ptr, ptr " << cacheVar << "\n"
                    << "  %hit = icmp ne ptr %cached, null\n"
                    << "  br i1 %hit, label %invoke, label %resolve\n"
                    << "resolve:\n"
                    << "  %resolved = call ptr @krnl_EpkResolve(ptr " << pkgVar << ", ptr " << symVar << ", ptr " << cacheVar << ")\n"
                    << "  %ok = icmp ne ptr %resolved, null\n"
                    << "  br i1 %ok, label %invoke, label %fail\n"
                    << "invoke:\n"
                    << "  %fn = phi ptr [ %cached, %entry ], [ %resolved, %resolve ]\n";
                if (epkAsync || method->resultType) {
                    out << "  %res = call " << stubCc << retTy << " %fn(" << decStubPassed << ")\n"
                        << "  ret " << retTy << " %res\n"
                        << "fail:\n"
                        << "  ret " << retTy << " " << zeroForType(retTy) << "\n}\n";
                } else {
                    out << "  call " << stubCc << "void %fn(" << decStubPassed << ")\n"
                        << "  ret void\n"
                        << "fail:\n"
                        << "  ret void\n}\n";
                }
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
            // COFF symbol names stay ASCII. The .def file maps the Easy ABI's public
            // name to this wrapper, including class methods whose names start with "_".
            const auto ccMode = handlerCallingConventionMode(*method, input);
            u32 bytes = 0u;
            if (target.is64Bit() && target.isWindows() && ccMode == edk::attrs::CallingConvention::Vectorcall) {
                u32 slots = owner->IsClass() ? 1u : 0u;
                for (const auto &param : method->argumentVariables) {
                    slots += 1u;
                    if (param.flags & 4) slots += 1u;
                }
                if (target.isEpk() && !isAsyncHandler(*method, input) && isFallibleHandler(*method, input)) {
                    slots += 1u;
                }
                bytes = slots * 8u;
            } else {
                bytes = owner->IsClass() ? 4u : 0u;
                for (const auto &param : method->argumentVariables) {
                    bytes += records.x86StackBytes(param, !target.isEpk() && body.machineCodeOffset.has_value());
                    if (param.flags & 4) bytes += 4;
                }
                if (target.isEpk() && !isAsyncHandler(*method, input) && isFallibleHandler(*method, input)) {
                    bytes += 4;
                }
            }
            const bool isCdecl = ccMode == edk::attrs::CallingConvention::Cdecl;
            const u8 rawCc = static_cast<u8>(ccMode);
            if ((target.isEpk() && target.isElf()) || staticLib) {
                // ELF 共享库与静态库归档无 .def 重命名表，直接使用公开符号名发射。
                exported = it->second;
                if (auto slotIt = exportSlots.find(id); slotIt != exportSlots.end()) {
                    p.exportBytes[slotIt->second] = bytes;
                    p.exportCdecl[slotIt->second] = isCdecl;
                    p.exportCallingConventions[slotIt->second] = rawCc;
                } else {
                    p.exportNames.push_back(it->second);
                    p.exportBytes.push_back(bytes);
                    p.exportCdecl.push_back(isCdecl);
                    p.exportCallingConventions.push_back(rawCc);
                }
            } else {
                const char *prefix = target.isEpk() ? "easy_epk_export_" : "easy_export_";
                if (auto slotIt = exportSlots.find(id); slotIt != exportSlots.end()) {
                    exported = std::string(prefix) + std::to_string(slotIt->second);
                    p.exportBytes[slotIt->second] = bytes;
                    p.exportCdecl[slotIt->second] = isCdecl;
                    p.exportCallingConventions[slotIt->second] = rawCc;
                } else {
                    exported = std::string(prefix) + std::to_string(p.exportNames.size());
                    p.exportNames.push_back(it->second);
                    p.exportBytes.push_back(bytes);
                    p.exportCdecl.push_back(isCdecl);
                    p.exportCallingConventions.push_back(rawCc);
                }
            }
            if (!p.androidLibrary.empty()) addAndroidExport(p, records, *method, exported);
        }
        ScalarMethod emit{{libs, target}, model, *method, lib, symbols, literals, p.usedCommands, p.units, p.dllIds, p.staticLibraryLists, externalDeclarations, input, rows, checkBounds, globals, records, statementBodies, addressConstants, emitDebug ? &debugState : nullptr};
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
    for (u32 id : records.subptrThunks) {
        const auto *method = model.FindHandler(id);
        if (!method) continue;
        const auto targetName = scalarName(id);
        const string result = records.userReturnType(method->resultType);
        const bool rawAny = records.rawAnyParameters(*method);
        string params, passed;
        std::vector<string> textSlots;
        std::ostringstream prep;
        for (const auto &arg : method->argumentVariables) {
            if (!params.empty()) params += ", ";
            if (!passed.empty()) passed += ", ";
            const auto argName = "%arg" + to_string(arg.id);
            const bool isPlainText = arg.type == abi::sdt_text && !(arg.flags & (2 | 8));
            const string paramTy = isPlainText
                ? string("ptr")
                : (records.indirectParam(arg)
                       ? string("ptr")
                       : (rawAny && arg.type == abi::sdt_all ? string("i32") : records.scalarType(arg.type)));
            params += paramTy + " " + argName;
            string value = argName;
            if (isPlainText) {
                const auto slot = "%text" + to_string(arg.id);
                prep << "  " << slot << " = alloca ptr\n"
                     << "  %copy" << arg.id << " = call ptr @easy_copy(ptr " << argName << ", i1 false)\n"
                     << "  store ptr %copy" << arg.id << ", ptr " << slot << "\n";
                value = slot;
                textSlots.push_back(slot);
            }
            passed += paramTy + " " + value;
            if (arg.flags & 4)
                passed += ", i32 1";
        }
        const char *thunkCc = records.handlerCallingConvention(*method);
        const string decThunkParams = records.decorateHandlerArgs(*method, params);
        const string decThunkPassed = records.decorateHandlerArgs(*method, passed);
        out << "define internal " << thunkCc << result
            << " @easy_subptr_" << std::format("{:08X}", id) << "(" << decThunkParams << ") {\n"
            << prep.str()
            << (method->resultType ? "  %result = " : "  ")
            << "call " << thunkCc << result << " @" << targetName
            << "(" << decThunkPassed << ")\n";
        for (const auto &slot : textSlots)
            out << "  call void @easy_release_string_slot(ptr " << slot << ")\n";
        out << "  ret " << result << (method->resultType ? " %result" : "") << "\n}\n";
    }
    out << R"IR(define internal ptr @easy_any_owned(%easy_any %v) {
  %tag = extractvalue %easy_any %v, 2
  %text = icmp eq i32 %tag, -2147483644
  %binary = icmp eq i32 %tag, -2147483643
  %owned = or i1 %text, %binary
  %slot = alloca %easy_any
  store %easy_any %v, ptr %slot
  %p = load ptr, ptr %slot, align 1
  %result = select i1 %owned, ptr %p, ptr null
  ret ptr %result
}
define internal ptr @easy_dll_scratch(ptr %head, i32 %bytes) {
  %node = call ptr @krnl_MMalloc(i32 ptrtoint (ptr getelementptr (ptr, ptr null, i32 2) to i32))
  %buf = call ptr @krnl_MMalloc(i32 %bytes)
  %prev = load ptr, ptr %head
  store ptr %prev, ptr %node
  %data = getelementptr ptr, ptr %node, i32 1
  store ptr %buf, ptr %data
  store ptr %node, ptr %head
  ret ptr %buf
}
define internal void @easy_dll_scratch_track(ptr %head, ptr %buf) {
entry:
  %nil = icmp eq ptr %buf, null
  br i1 %nil, label %done, label %push
push:
  %node = call ptr @krnl_MMalloc(i32 ptrtoint (ptr getelementptr (ptr, ptr null, i32 2) to i32))
  %prev = load ptr, ptr %head
  store ptr %prev, ptr %node
  %data = getelementptr ptr, ptr %node, i32 1
  store ptr %buf, ptr %data
  store ptr %node, ptr %head
  br label %done
done:
  ret void
}
define internal void @easy_free_dll_scratch(ptr %head) {
entry:
  %first = load ptr, ptr %head
  store ptr null, ptr %head
  br label %loop
loop:
  %node = phi ptr [%first, %entry], [%next, %free]
  %done = icmp eq ptr %node, null
  br i1 %done, label %end, label %free
free:
  %next = load ptr, ptr %node
  %data = getelementptr ptr, ptr %node, i32 1
  %buf = load ptr, ptr %data
  call void @krnl_MFree(ptr %buf)
  call void @krnl_MFree(ptr %node)
  br label %loop
end:
  ret void
}
define internal ptr @easy_dll_binary_array(ptr %array) {
entry:
  %count = call i32 @easy_array_length(ptr %array)
  %empty = icmp eq i32 %count, 0
  br i1 %empty, label %none, label %allocate
none:
  ret ptr null
allocate:
  %bytes = ptrtoint ptr getelementptr (ptr, ptr null, i32 1) to i32
  %size = mul i32 %count, %bytes
  %copy = call ptr @krnl_MMalloc(i32 %size)
  %rank = load i32, ptr %array, align 1
  %offset = add i32 %rank, 1
  %data = getelementptr i32, ptr %array, i32 %offset
  br label %loop
loop:
  %i = phi i32 [0, %allocate], [%next, %loop]
  %src = getelementptr ptr, ptr %data, i32 %i
  %bin = load ptr, ptr %src, align 1
  %missing = icmp eq ptr %bin, null
  %payload = getelementptr i8, ptr %bin, i32 8
  %item = select i1 %missing, ptr null, ptr %payload
  %dst = getelementptr ptr, ptr %copy, i32 %i
  store ptr %item, ptr %dst, align 1
  %next = add i32 %i, 1
  %done = icmp eq i32 %next, %count
  br i1 %done, label %end, label %loop
end:
  ret ptr %copy
}
)IR";
    // Generic %easy_any release & copy dispatching across sdt_text, sdt_bin, and all emitted recordType IDs
    // (custom structs, user classes, and library classes like JSON) via records.inc's @easy_release_<id> / @easy_copy_<id>.
    out << "define internal void @easy_release_any(ptr %slot) {\n"
           "entry:\n"
           "  %v = load %easy_any, ptr %slot, align 1\n"
           "  %tag = extractvalue %easy_any %v, 2\n"
           "  switch i32 %tag, label %clear [\n"
           "    i32 -2147483644, label %free_owned\n"
           "    i32 -2147483643, label %free_owned\n";
    for (u32 recId : records.types) {
        out << std::format("    i32 {}, label %rel_{:08X}\n", static_cast<i32>(recId), recId);
    }
    out << "  ]\n"
           "free_owned:\n"
           "  %p = load ptr, ptr %slot, align 1\n"
           "  call void @krnl_MFree(ptr %p)\n"
           "  br label %clear\n";
    for (u32 recId : records.types) {
        out << std::format("rel_{:08X}:\n  call void @{}(ptr %slot)\n  br label %clear\n",
                           recId, recordOp("release", recId));
    }
    out << "clear:\n"
           "  store %easy_any zeroinitializer, ptr %slot, align 1\n"
           "  ret void\n"
           "}\n"
           "define internal %easy_any @easy_any_copy(%easy_any %v) {\n"
           "entry:\n"
           "  %tag = extractvalue %easy_any %v, 2\n"
           "  %slot = alloca %easy_any, align 4\n"
           "  store %easy_any %v, ptr %slot, align 1\n"
           "  switch i32 %tag, label %keep [\n"
           "    i32 -2147483644, label %clone_text\n"
           "    i32 -2147483643, label %clone_bin\n";
    for (u32 recId : records.types) {
        out << std::format("    i32 {}, label %copy_{:08X}\n", static_cast<i32>(recId), recId);
    }
    out << "  ]\n"
           "clone_text:\n"
           "  %pt = load ptr, ptr %slot, align 1\n"
           "  %nt = call ptr @easy_copy(ptr %pt, i1 false)\n"
           "  store ptr %nt, ptr %slot, align 1\n"
           "  br label %done\n"
           "clone_bin:\n"
           "  %pb = load ptr, ptr %slot, align 1\n"
           "  %nb = call ptr @easy_copy(ptr %pb, i1 true)\n"
           "  store ptr %nb, ptr %slot, align 1\n"
           "  br label %done\n";
    for (u32 recId : records.types) {
        out << std::format("copy_{:08X}:\n"
                           "  %pr_{:08X} = load ptr, ptr %slot, align 1\n"
                           "  %nr_{:08X} = call ptr @{}(ptr %pr_{:08X})\n"
                           "  store ptr %nr_{:08X}, ptr %slot, align 1\n"
                           "  br label %done\n",
                           recId, recId, recId, recordOp("copy", recId), recId, recId);
    }
    out << "done:\n"
           "  %res = load %easy_any, ptr %slot, align 1\n"
           "  ret %easy_any %res\n"
           "keep:\n"
           "  ret %easy_any %v\n"
           "}\n";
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
            startupAsyncOpSym = "\"" + llvmBytes(symbols[0][ScalarMethod::kAsyncRuntimeOpCmd]) + "\"";
            commands.insert(startupAsyncOpSym);
        }
    }
    if (records.usedCoroutines) {
        out << "declare token @llvm.coro.id(i32, ptr, ptr, ptr)\n"
            << (target.is64Bit() ? "declare i64 @llvm.coro.size.i64()\n" : "declare i32 @llvm.coro.size.i32()\n")
            << "declare ptr @llvm.coro.begin(token, ptr)\n"
            << "declare token @llvm.coro.save(ptr)\n"
            << "declare i8 @llvm.coro.suspend(token, i1)\n"
            << "declare ptr @llvm.coro.free(token, ptr)\n"
            << "declare i1 @llvm.coro.end(ptr, i1, token)\n"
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
    out << R"IR(
declare void @llvm.memmove.p0.p0.i32(ptr, ptr, i32, i1 immarg)
declare i64 @krnl_MReadProperty(i32, i32, i32, i32)
declare void @krnl_MWriteProperty(i32, i32, i32, i32, i32, i32)
declare void @krnl_WritePropertyNative(i32, i32, i32, i32, ptr, ptr)
declare i32 @memcmp(ptr, ptr, i32)
define internal %easy_any @easy_load_any(ptr %arg) {
  %payload = load %easy_any, ptr %arg, align 1
  %tagptr = getelementptr %MDATA_INF, ptr %arg, i32 0, i32 1
  %tag = load i32, ptr %tagptr, align 1
  %result = insertvalue %easy_any %payload, i32 %tag, 2
  ret %easy_any %result
}
define internal void @easy_store_any(ptr %arg, %easy_any %v) {
  %lo = extractvalue %easy_any %v, 0
  %hi = extractvalue %easy_any %v, 1
  %tag = extractvalue %easy_any %v, 2
  %hiptr = getelementptr i32, ptr %arg, i32 1
  %tagptr = getelementptr %MDATA_INF, ptr %arg, i32 0, i32 1
  store i32 %lo, ptr %arg, align 1
  store i32 %hi, ptr %hiptr, align 1
  store i32 %tag, ptr %tagptr, align 1
  ret void
}
define internal ptr @easy_binary_or_empty(ptr %p) {
  %empty = icmp eq ptr %p, null
  %r = select i1 %empty, ptr @easy_empty_binary, ptr %p
  ret ptr %r
}
define internal i1 @easy_binary_equal(ptr %a, ptr %b) {
  %l = call ptr @easy_binary_or_empty(ptr %a)
  %r = call ptr @easy_binary_or_empty(ptr %b)
  %lp = getelementptr i32, ptr %l, i32 1
  %rp = getelementptr i32, ptr %r, i32 1
  %ln = load i32, ptr %lp, align 1
  %rn = load i32, ptr %rp, align 1
  %same = icmp eq i32 %ln, %rn
  br i1 %same, label %compare, label %different
compare:
  %ld = getelementptr i32, ptr %l, i32 2
  %rd = getelementptr i32, ptr %r, i32 2
  %cmp = call i32 @memcmp(ptr %ld, ptr %rd, i32 %ln)
  %equal = icmp eq i32 %cmp, 0
  ret i1 %equal
different:
  ret i1 false
}
define internal ptr @easy_concat_binary(ptr %a, ptr %b) {
  %l = call ptr @easy_binary_or_empty(ptr %a)
  %r = call ptr @easy_binary_or_empty(ptr %b)
  %lp = getelementptr i32, ptr %l, i32 1
  %rp = getelementptr i32, ptr %r, i32 1
  %ln = load i32, ptr %lp, align 1
  %rn = load i32, ptr %rp, align 1
  %n = add i32 %ln, %rn
  %empty = icmp eq i32 %n, 0
  br i1 %empty, label %none, label %join
none:
  ret ptr null
join:
  %size = add i32 %n, 8
  %p = call ptr @krnl_MMalloc(i32 %size)
  store i32 1, ptr %p, align 1
  %np = getelementptr i32, ptr %p, i32 1
  store i32 %n, ptr %np, align 1
  %data = getelementptr i32, ptr %p, i32 2
  %ld = getelementptr i32, ptr %l, i32 2
  %rd = getelementptr i32, ptr %r, i32 2
  call void @llvm.memcpy.p0.p0.i32(ptr %data, ptr %ld, i32 %ln, i1 false)
  %tail = getelementptr i8, ptr %data, i32 %ln
  call void @llvm.memcpy.p0.p0.i32(ptr %tail, ptr %rd, i32 %rn, i1 false)
  ret ptr %p
}
declare i32 @strcmp(ptr,ptr)
)IR";
    if (records.usedTextCompare) emitTextCompare(out, target);
    out << (target.is64Bit() ? "declare i64 @strlen(ptr)\n" : "declare i32 @strlen(ptr)\n");
    out << "define internal i32 @easy_length(ptr %s) {\n"
           "entry:\n"
        << (target.is64Bit() ? "  %n = call i64 @strlen(ptr %s)\n  %len = trunc i64 %n to i32\n  ret i32 %len\n"
                             : "  %len = call i32 @strlen(ptr %s)\n  ret i32 %len\n")
        << "}\n";
    if (records.usedBoundaryEncoding) emitBoundaryEncodingHelpers(out, target);
    if (records.usedDllTextPtrCheck) emitDllReadableCStrHelper(out, target);
    out << records.emitRecordTranscodes();
    out << R"IR(define internal ptr @easy_concat_text(ptr %a, ptr %b) {
  %left = call i32 @easy_length(ptr %a)
  %right = call i32 @easy_length(ptr %b)
  %tail = add i32 %right, 1
  %size = add i32 %left, %tail
  %p = call ptr @krnl_MMalloc(i32 %size)
  call void @llvm.memcpy.p0.p0.i32(ptr %p, ptr %a, i32 %left, i1 false)
  %end = getelementptr i8, ptr %p, i32 %left
  call void @llvm.memcpy.p0.p0.i32(ptr %end, ptr %b, i32 %tail, i1 false)
  ret ptr %p
}
declare double @llvm.fabs.f64(double)
declare double @llvm.copysign.f64(double, double)
declare dllimport x86_stdcallcc void @RaiseException(i32, i32, i32, ptr)
declare ptr @_GetDllCmdAdr(i32)
declare ptr @krnl_MMalloc(i32)
declare ptr @krnl_MRealloc(ptr, i32)
declare ptr @_krnl_MADir(ptr, i32, i32, ptr)
declare void @_krnl_MAFindClose(ptr)
declare void @krnl_MFree(ptr)
declare i32 @krnl_MFreeSafe(ptr)
declare void @krnl_MExitProcess(i32) noreturn
declare void @krnl_MReportError(i32, i32, i32)
declare void @llvm.memcpy.p0.p0.i32(ptr, ptr, i32, i1)
define internal ptr @easy_copy(ptr %source, i1 %binary) {
entry:
  %empty = icmp eq ptr %source, null
  br i1 %empty, label %none, label %kind
none:
  ret ptr null
kind:
  br i1 %binary, label %bin, label %text
bin:
  %lenptr = getelementptr i32, ptr %source, i32 1
  %len = load i32, ptr %lenptr, align 1
  %bin_size = add i32 %len, 8
  br label %copy
text:
  %text_len = call i32 @easy_length(ptr %source)
  %text_size = add i32 %text_len, 1
  br label %copy
copy:
  %size = phi i32 [ %bin_size, %bin ], [ %text_size, %text ]
  %owned = call ptr @krnl_MMalloc(i32 %size)
  call void @llvm.memcpy.p0.p0.i32(ptr %owned, ptr %source, i32 %size, i1 false)
  ret ptr %owned
}
define internal void @easy_assign_copy(ptr %slot, ptr %source, i1 %binary) {
entry:
  %old = load ptr, ptr %slot, align 1
  %same = icmp eq ptr %old, %source
  br i1 %same, label %done, label %check_src
check_src:
  %empty = icmp eq ptr %source, null
  br i1 %empty, label %clear, label %kind
clear:
  call void @krnl_MFree(ptr %old)
  store ptr null, ptr %slot, align 1
  ret void
kind:
  br i1 %binary, label %bin, label %text
bin:
  %lenptr = getelementptr i32, ptr %source, i32 1
  %len = load i32, ptr %lenptr, align 1
  %bin_size = add i32 %len, 8
  br label %alloc
text:
  %text_len = call i32 @easy_length(ptr %source)
  %text_size = add i32 %text_len, 1
  br label %alloc
alloc:
  %size = phi i32 [ %bin_size, %bin ], [ %text_size, %text ]
  %no_old = icmp eq ptr %old, null
  br i1 %no_old, label %fresh, label %reuse
fresh:
  %p_fresh = call ptr @krnl_MMalloc(i32 %size)
  br label %copy
reuse:
  %p_reuse = call ptr @krnl_MRealloc(ptr %old, i32 %size)
  br label %copy
copy:
  %owned = phi ptr [ %p_fresh, %fresh ], [ %p_reuse, %reuse ]
  call void @llvm.memcpy.p0.p0.i32(ptr %owned, ptr %source, i32 %size, i1 false)
  store ptr %owned, ptr %slot, align 1
  br label %done
done:
  ret void
}
define internal void @easy_append_text_inplace(ptr %slot, ptr %rhs) {
entry:
  %r_null = icmp eq ptr %rhs, null
  br i1 %r_null, label %done, label %check_rlen
check_rlen:
  %rlen = call i32 @easy_length(ptr %rhs)
  %r_empty = icmp eq i32 %rlen, 0
  br i1 %r_empty, label %done, label %load_old
load_old:
  %old = load ptr, ptr %slot, align 1
  %o_null = icmp eq ptr %old, null
  br i1 %o_null, label %fresh, label %grow
fresh:
  %fsize = add i32 %rlen, 1
  %fp = call ptr @krnl_MMalloc(i32 %fsize)
  call void @llvm.memcpy.p0.p0.i32(ptr %fp, ptr %rhs, i32 %fsize, i1 false)
  store ptr %fp, ptr %slot, align 1
  ret void
grow:
  %llen = call i32 @easy_length(ptr %old)
  %tail = add i32 %rlen, 1
  %total = add i32 %llen, %tail
  %self = icmp eq ptr %old, %rhs
  %p = call ptr @krnl_MRealloc(ptr %old, i32 %total)
  %end = getelementptr i8, ptr %p, i32 %llen
  %src = select i1 %self, ptr %p, ptr %rhs
  call void @llvm.memcpy.p0.p0.i32(ptr %end, ptr %src, i32 %rlen, i1 false)
  %nul = getelementptr i8, ptr %end, i32 %rlen
  store i8 0, ptr %nul, align 1
  store ptr %p, ptr %slot, align 1
  br label %done
done:
  ret void
}
define internal void @easy_append_binary_inplace(ptr %slot, ptr %rhs) {
entry:
  %r_null = icmp eq ptr %rhs, null
  br i1 %r_null, label %done, label %check_rlen
check_rlen:
  %rlenptr = getelementptr i32, ptr %rhs, i32 1
  %rlen = load i32, ptr %rlenptr, align 1
  %r_empty = icmp eq i32 %rlen, 0
  br i1 %r_empty, label %done, label %load_old
load_old:
  %old = load ptr, ptr %slot, align 1
  %o_null = icmp eq ptr %old, null
  br i1 %o_null, label %fresh, label %grow
fresh:
  %fsize = add i32 %rlen, 8
  %fp = call ptr @krnl_MMalloc(i32 %fsize)
  call void @llvm.memcpy.p0.p0.i32(ptr %fp, ptr %rhs, i32 %fsize, i1 false)
  store ptr %fp, ptr %slot, align 1
  ret void
grow:
  %llenptr = getelementptr i32, ptr %old, i32 1
  %llen = load i32, ptr %llenptr, align 1
  %new_len = add i32 %llen, %rlen
  %total = add i32 %new_len, 8
  %self = icmp eq ptr %old, %rhs
  %p = call ptr @krnl_MRealloc(ptr %old, i32 %total)
  store i32 1, ptr %p, align 1
  %plenptr = getelementptr i32, ptr %p, i32 1
  store i32 %new_len, ptr %plenptr, align 1
  %pdata = getelementptr i8, ptr %p, i32 8
  %dst_tail = getelementptr i8, ptr %pdata, i32 %llen
  %src_obj = select i1 %self, ptr %p, ptr %rhs
  %src_data = getelementptr i8, ptr %src_obj, i32 8
  call void @llvm.memcpy.p0.p0.i32(ptr %dst_tail, ptr %src_data, i32 %rlen, i1 false)
  store ptr %p, ptr %slot, align 1
  br label %done
done:
  ret void
}
declare void @llvm.memset.p0.i32(ptr, i8, i32, i1)
define internal i1 @easy_check_index(i32 %idx, i32 %size, i32 %method, i32 %line) {
entry:
  %negative = icmp slt i32 %idx, 0
  br i1 %negative, label %low, label %upper
low:
  call void @krnl_MReportError(i32 4, i32 %method, i32 %line)
  ret i1 true
upper:
  %outside = icmp sge i32 %idx, %size
  br i1 %outside, label %high, label %done
high:
  call void @krnl_MReportError(i32 1, i32 %method, i32 %line)
  ret i1 true
done:
  ret i1 false
}
)IR";
    static_assert(sizeof(abi::mdata_inf) == 12 && offsetof(abi::mdata_inf, m_dtDataType) == 8);
    out << "@easy_empty_text = private constant [1 x i8] zeroinitializer\n"
           "@easy_empty_utf16 = private constant [2 x i8] zeroinitializer, align 2\n"
           "@easy_empty_binary = private constant [2 x i32] [i32 1, i32 0]\n";
    for (const auto &constant : addressConstants) out << constant;
    for (size_t i = 0; i < literals.size(); ++i) {
        const auto &[type, value] = literals[i];
        out << "@easy_literal_" << i << " = private unnamed_addr constant ";
        if (type == abi::sdt_bin) {
            out << "<{ i32, i32, [" << value.size() << " x i8] }> <{ i32 1, i32 " << value.size()
                << ", [" << value.size() << " x i8] c\"" << llvmBytes(value) << "\" }>, align 4\n";
        } else if (type == 0x80000014u) {
            out << "[" << value.size() + 2 << " x i8] c\"" << llvmBytes(value) << "\\00\\00\", align 2\n";
        } else {
            out << "[" << value.size() + 1 << " x i8] c\"" << llvmBytes(value) << "\\00\"\n";
        }
    }
    out << R"IR(declare void @krnl_InitUserProgram()
declare void @_krnl_MANotifyFreeFunc(ptr)
declare void @krnl_MMessageLoop()
declare void @krnl_MLoadBeginWin(i32)
)IR";
    if (target.isWindows()) {
        out << "declare void @_fpreset()\n"
               "declare i32 @_control87(i32, i32)\n";
    }
    out << R"IR(define internal i32 @easy_array_bound(ptr %a, i32 %dim) {
  %nil = icmp eq ptr %a, null
  br i1 %nil, label %empty, label %rank
rank:
  %n = load i32, ptr %a, align 1
  %positive = icmp sgt i32 %dim, 0
  %inrank = icmp sle i32 %dim, %n
  %valid = and i1 %positive, %inrank
  br i1 %valid, label %found, label %empty
found:
  %p = getelementptr i32, ptr %a, i32 %dim
  %bound = load i32, ptr %p, align 1
  ret i32 %bound
empty:
  ret i32 0
}
define internal i32 @easy_array_length(ptr %a) {
entry:
  %empty = icmp eq ptr %a, null
  br i1 %empty, label %none, label %size
none:
  ret i32 0
size:
  %rank = load i32, ptr %a, align 1
  br label %test
test:
  %i = phi i32 [0, %size], [%next, %dim]
  %product = phi i32 [1, %size], [%p, %dim]
  %more = icmp ult i32 %i, %rank
  br i1 %more, label %dim, label %done
dim:
  %next = add i32 %i, 1
  %addr = getelementptr i32, ptr %a, i32 %next
  %bound = load i32, ptr %addr, align 1
  %p = mul i32 %product, %bound
  br label %test
done:
  ret i32 %product
}
declare {i32, i1} @llvm.umul.with.overflow.i32(i32, i32)
declare {i32, i1} @llvm.uadd.with.overflow.i32(i32, i32)
define internal void @easy_release_string_slot(ptr %slot) {
  %s = load ptr, ptr %slot, align 1
  call void @krnl_MFree(ptr %s)
  ret void
}
define internal i1 @easy_resize(ptr %slot, ptr %shape, i32 %rank, i32 %width, i1 %keep, ptr %init, ptr %destroy, i32 %method, i32 %line) {
entry:
  %min = icmp eq i32 %rank, 1
  br label %scan
scan:
  %i = phi i32 [0, %entry], [%next, %valid]
  %count = phi i32 [1, %entry], [%prod, %valid]
  %end = icmp eq i32 %i, %rank
  br i1 %end, label %allocate, label %dim
dim:
  %cell = getelementptr i32, ptr %shape, i32 %i
  %bound = load i32, ptr %cell, align 1
  %positive = icmp sgt i32 %bound, 0
  %zero = icmp eq i32 %bound, 0
  %allowzero = and i1 %min, %zero
  %inrange = or i1 %positive, %allowzero
  %mul = call {i32,i1} @llvm.umul.with.overflow.i32(i32 %count, i32 %bound)
  %prod = extractvalue {i32,i1} %mul, 0
  %over = extractvalue {i32,i1} %mul, 1
  %badbound = xor i1 %inrange, true
  %bad = or i1 %badbound, %over
  br i1 %bad, label %error, label %valid
valid:
  %next = add i32 %i, 1
  br label %scan
error:
  call void @krnl_MReportError(i32 10, i32 %method, i32 %line)
  ret i1 true
allocate:
  %shape_bytes = shl i32 %rank, 2
  %header = add i32 %shape_bytes, 4
  %payload = call {i32,i1} @llvm.umul.with.overflow.i32(i32 %count, i32 %width)
  %bytes = extractvalue {i32,i1} %payload, 0
  %oversize = extractvalue {i32,i1} %payload, 1
  %allocation = call {i32,i1} @llvm.uadd.with.overflow.i32(i32 %bytes, i32 %header)
  %total = extractvalue {i32,i1} %allocation, 0
  %wrap = extractvalue {i32,i1} %allocation, 1
  %invalid = or i1 %wrap, %oversize
  br i1 %invalid, label %error, label %check_inplace
check_inplace:
  %old = load ptr, ptr %slot, align 1
  %has_old = icmp ne ptr %old, null
  %can_check_rank = and i1 %has_old, %keep
  br i1 %can_check_rank, label %check_rank, label %build
check_rank:
  %cur_rank = load i32, ptr %old, align 1
  %same_rank = icmp eq i32 %cur_rank, %rank
  br i1 %same_rank, label %inplace, label %build
inplace:
  %in_old_count = call i32 @easy_array_length(ptr %old)
  %in_smaller = icmp ult i32 %in_old_count, %count
  %in_kept = select i1 %in_smaller, i32 %in_old_count, i32 %count
  %in_discard_count = sub i32 %in_old_count, %in_kept
  %in_has_destroy = icmp ne ptr %destroy, null
  %in_has_discard = icmp ne i32 %in_discard_count, 0
  %in_need_drop = and i1 %in_has_destroy, %in_has_discard
  br i1 %in_need_drop, label %inplace_drop, label %inplace_realloc
inplace_drop:
  %in_old_data = getelementptr i8, ptr %old, i32 %header
  %in_discard = getelementptr ptr, ptr %in_old_data, i32 %in_kept
  call void @easy_each_slot(ptr %in_discard, i32 %in_discard_count, ptr %destroy)
  br label %inplace_realloc
inplace_realloc:
  %ra = call ptr @krnl_MRealloc(ptr %old, i32 %total)
  store i32 %rank, ptr %ra, align 1
  %rdims = getelementptr i32, ptr %ra, i32 1
  call void @llvm.memcpy.p0.p0.i32(ptr %rdims, ptr %shape, i32 %shape_bytes, i1 false)
  %rdata = getelementptr i8, ptr %ra, i32 %header
  %in_grow = sub i32 %count, %in_kept
  %in_need_zero = icmp ne i32 %in_grow, 0
  br i1 %in_need_zero, label %inplace_zero, label %initialize
inplace_zero:
  %in_tail_off = mul i32 %in_kept, %width
  %in_tail_ptr = getelementptr i8, ptr %rdata, i32 %in_tail_off
  %in_tail_bytes = mul i32 %in_grow, %width
  call void @llvm.memset.p0.i32(ptr %in_tail_ptr, i8 0, i32 %in_tail_bytes, i1 false)
  br label %initialize
build:
  %a = call ptr @krnl_MMalloc(i32 %total)
  store i32 %rank, ptr %a, align 1
  %dims = getelementptr i32, ptr %a, i32 1
  call void @llvm.memcpy.p0.p0.i32(ptr %dims, ptr %shape, i32 %shape_bytes, i1 false)
  %data = getelementptr i8, ptr %a, i32 %header
  call void @llvm.memset.p0.i32(ptr %data, i8 0, i32 %bytes, i1 false)
  %none = icmp eq ptr %old, null
  br i1 %none, label %initialize, label %move
move:
  %oldrank = load i32, ptr %old, align 1
  %offset = add i32 %oldrank, 1
  %source = getelementptr i32, ptr %old, i32 %offset
  %old_count = call i32 @easy_array_length(ptr %old)
  %smaller = icmp ult i32 %old_count, %count
  %minimum = select i1 %smaller, i32 %old_count, i32 %count
  %kept = select i1 %keep, i32 %minimum, i32 0
  %length = mul i32 %kept, %width
  call void @llvm.memcpy.p0.p0.i32(ptr %data, ptr %source, i32 %length, i1 false)
  %trivial = icmp eq ptr %destroy, null
  br i1 %trivial, label %free, label %drop
drop:
  %discard = getelementptr ptr, ptr %source, i32 %kept
  %discard_count = sub i32 %old_count, %kept
  call void @easy_each_slot(ptr %discard, i32 %discard_count, ptr %destroy)
  br label %free
free:
  call void @krnl_MFree(ptr %old)
  br label %initialize
initialize:
  %final_a = phi ptr [%ra, %inplace_realloc], [%ra, %inplace_zero], [%a, %build], [%a, %free]
  %final_data = phi ptr [%rdata, %inplace_realloc], [%rdata, %inplace_zero], [%data, %build], [%data, %free]
  %used = phi i32 [%in_kept, %inplace_realloc], [%in_kept, %inplace_zero], [0, %build], [%kept, %free]
  store ptr %final_a, ptr %slot, align 1
  %plain = icmp eq ptr %init, null
  br i1 %plain, label %done, label %construct
construct:
  %tail = getelementptr ptr, ptr %final_data, i32 %used
  %remaining = sub i32 %count, %used
  call void @easy_each_slot(ptr %tail, i32 %remaining, ptr %init)
  br label %done
done:
  ret i1 false
}
define internal void @easy_each_slot(ptr %start, i32 %count, ptr %operation) {
entry:
  br label %check
check:
  %i = phi i32 [0, %entry], [%next, %body]
  %more = icmp ult i32 %i, %count
  br i1 %more, label %body, label %done
body:
  %slot = getelementptr ptr, ptr %start, i32 %i
  call void %operation(ptr %slot)
  %next = add i32 %i, 1
  br label %check
done:
  ret void
}
)IR";
    if (!staticLib) {
    out << "define internal void @easy_destroy() {\n";
    auto globalLifetime = [&](std::string_view operation) {
        for (const auto id : globalObjects) {
            const auto &slot = globals.at(id);
            if (!slot.isArray()) {
                out << "  call void @" << recordOp(operation, slot.type) << "(ptr " << slot.ptr << ")\n";
                continue;
            }
            auto symbol = operation == "new" ? records.arrayInit(slot.type, slot.shape) : recordOp("release_array", slot.type);
            out << "  call void @" << symbol << "(ptr " << slot.ptr << ")\n";
        }
    };
    globalLifetime("release");
    for (const auto &[id, slot] : globals)
        if (!slot.isArray() && slot.type == abi::sdt_all)
            out << "  call void @easy_release_any(ptr " << slot.ptr << ")\n";
        else if (!slot.isArray() && ScalarMethod::ownedType(slot.type))
            out << "  %g" << id << " = load ptr, ptr " << slot.ptr << ", align 4\n"
                << "  call void @krnl_MFree(ptr %g" << id << ")\n"
                << "  store ptr null, ptr " << slot.ptr << ", align 4\n";
    if (!p.epackage && p.androidLibrary.empty()) {
        for (const auto &[id, _] : exportedMethods)
            if (ScalarMethod::ownedType(model.FindHandler(id)->resultType))
                out << "  call void @easy_release_string_slot(ptr @easy_export_result_" << id << ")\n";
    }
    if (emitDebug)
        out << "  call void @easy_dyn_debug_flush(ptr @easy_dbg_text, ptr null)\n";
    out << R"IR(  ret void
}
define i32 @EStartup() {
entry:
)IR";
    if (target.usesStaticAppInfoInEStartup())
        out << "  call void @krnl_SetStaticEAppInfo(ptr @__eapp_info)\n";
    if (!p.formHandlers.empty()) {
        // Resolve unified C-ABI event adapter offsets directly into the form archive.
        out << "  %anchor = load volatile ptr, ptr @easy_code_base_ptr\n"
            << "  %base = ptrtoint ptr %anchor to i64\n";
        for (size_t fi = 0; fi < p.formHandlers.size(); ++fi) {
            const auto &[at, id] = p.formHandlers[fi];
            const auto suffix = records.eventAdapterSuffix(formSiteCp(fi));
            out << "  %adapter" << at << " = ptrtoint ptr @" << scalarName(id) << suffix << " to i64\n"
                << "  %diff" << at << " = sub i64 %adapter" << at << ", %base\n"
                << "  %field" << at << " = getelementptr i8, ptr @easy_forms, i32 " << at << "\n"
                << "  %offset" << at << " = trunc i64 %diff" << at << " to i32\n"
                << "  store i32 %offset" << at << ", ptr %field" << at << ", align 1\n";
        }
    }
    if (target.isElf() && !p.dllIds.empty())
        out << "  call void @krnl_SetStaticDllCommands(i32 " << p.dllIds.size()
            << ", ptr @easy_dll_files, ptr @easy_dll_commands)\n";
    out << "  call void @krnl_InitUserProgram()\n";
    if (target.isWindows()) {
        out << R"IR(  call void @_fpreset()
  ; Restore FNINIT's extended precision after the x86 CRT reset. Precision
  ; control is not available in the Win64 CRT; a zero mask only queries it.
  %win32 = icmp eq ptr getelementptr (ptr, ptr null, i32 1), getelementptr (i8, ptr null, i32 4)
  %pc_mask = select i1 %win32, i32 196608, i32 0
  call i32 @_control87(i32 0, i32 %pc_mask)
)IR";
    }
    out << "  call void @_krnl_MANotifyFreeFunc(ptr @easy_destroy)\n";
    unsigned initStep = 0;
    auto checkStartup = [&] {
        if (!records.hostBoundary) return;
        auto step = to_string(++initStep);
        out << "  %init_err" << step << " = call i32 @krnl_HostErrorPending()\n"
            << "  %init_ok" << step << " = icmp eq i32 %init_err" << step << ", 0\n"
            << "  br i1 %init_ok" << step << ", label %init_next" << step << ", label %init_failed\n"
            << "init_next" << step << ":\n";
    };
    globalLifetime("new");
    checkStartup();
    if (!autoRoutes.empty() && enetLibIdx)
        out << "  call void @easy_register_auto_routes()\n";
    if (!autoRpc.empty() && exmlrpcLibIdx)
        out << "  call void @easy_register_auto_rpc()\n";
    if (!autoAttrHooks.empty())
        out << "  call void @easy_register_attr_hooks()\n";
    for (auto id : p.initializers) {
        const auto *init = model.FindHandler(id);
        if (!init || init->argumentCount || (init->resultType && init->resultType != abi::sdt_int))
            throw std::runtime_error(std::format("LLVM: unsupported module initializer 0x{:08X}", id));
        out << "  call " << records.handlerCallingConvention(*init) << records.userReturnType(init->resultType) << " @" << scalarName(id) << "()\n";
        checkStartup();
    }
    if (!autoTimers.empty())
        out << "  call void @easy_register_auto_timers()\n";
    if (emitDebug)
        out << "  call void @easy_dyn_debug_ready(ptr @easy_dbg_header, ptr @easy_dbg_text, ptr @easy_dbg_threads)\n";
    const bool returnStartupResult = startup && startup->resultType == abi::sdt_int &&
        !p.windowEntry && !startupIsAsync && !startupIsFallible && !dll &&
        (p.kind == eobjparse::sections::CompileTarget::WindowsConsole ||
         p.kind == eobjparse::sections::CompileTarget::LinuxConsole ||
         p.kind == eobjparse::sections::CompileTarget::UniversalApp);
    if (p.windowEntry)
        out << "  call void @krnl_MLoadBeginWin(i32 " << main << ")\n";
    else if (startup && startupIsAsync) {
        const char *stPtrIntTy = target.is64Bit() ? "i64" : "i32";
        const int stPtrTag = static_cast<int>(target.is64Bit() ? abi::sdt_uint64 : abi::sdt_uint32);
        auto emitStAsyncCall = [&](int argc) {
            if (dynamicLink) {
                out << "  call void @easy_dyn_call_lib_cmd(i32 0, i32 " << ScalarMethod::kAsyncRuntimeOpCmd
                    << ", ptr %st_ret, i32 " << argc << ", ptr %st_buf)\n";
            } else {
                out << "  call void @" << startupAsyncOpSym << "(ptr %st_ret, i32 " << argc << ", ptr %st_buf)\n";
            }
        };
        out << "  %st_tid = call " << records.handlerCallingConvention(*startup) << "i64 @" << name << "()\n"
            << "  %st_buf = alloca [3 x %MDATA_INF], align 8\n"
            << "  %st_ret = alloca %MDATA_INF, align 8\n"
            << "  store [3 x %MDATA_INF] zeroinitializer, ptr %st_buf, align 1\n"
            << "  store %MDATA_INF zeroinitializer, ptr %st_ret, align 1\n"
            << "  store i32 5, ptr %st_buf, align 1\n"
            << "  %st_t0 = getelementptr %MDATA_INF, ptr %st_buf, i32 0, i32 1\n"
            << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %st_t0, align 1\n"
            << "  %st_a1 = getelementptr %MDATA_INF, ptr %st_buf, i32 1\n"
            << "  store i64 %st_tid, ptr %st_a1, align 1\n"
            << "  %st_t1 = getelementptr %MDATA_INF, ptr %st_a1, i32 0, i32 1\n"
            << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %st_t1, align 1\n"
            << "  %st_a2 = getelementptr %MDATA_INF, ptr %st_buf, i32 2\n"
            << "  %st_t2 = getelementptr %MDATA_INF, ptr %st_a2, i32 0, i32 1\n"
            << "  store i32 " << stPtrTag << ", ptr %st_t2, align 1\n";
        emitStAsyncCall(3);
        if (startupIsFallible) {
            out << "  %st_err = alloca " << recordName(abi::kErrorInfoDataType) << ", align 8\n"
                << "  store " << recordName(abi::kErrorInfoDataType) << " zeroinitializer, ptr %st_err, align 1\n"
                << "  store i32 11, ptr %st_buf, align 1\n"
                << "  %st_ep = ptrtoint ptr %st_err to " << stPtrIntTy << "\n"
                << "  store " << stPtrIntTy << " %st_ep, ptr %st_a2, align 1\n";
            emitStAsyncCall(3);
            out << "  %st_has_err = load i64, ptr %st_ret, align 1\n"
                << "  store i32 8, ptr %st_buf, align 1\n";
            emitStAsyncCall(2);
            out << "  %st_failed = icmp ne i64 %st_has_err, 0\n"
                << "  br i1 %st_failed, label %st_err_exit, label %st_ok_done\n"
                << "st_err_exit:\n"
                << "  store i32 14, ptr %st_buf, align 1\n"
                << "  store " << stPtrIntTy << " %st_ep, ptr %st_a1, align 1\n"
                << "  store i32 " << stPtrTag << ", ptr %st_t1, align 1\n";
            emitStAsyncCall(2);
            out << "  call void @krnl_MExitProcess(i32 1)\n"
                << "  unreachable\n"
                << "st_ok_done:\n";
        } else {
            out << "  store i32 8, ptr %st_buf, align 1\n";
            emitStAsyncCall(2);
        }
    } else if (startup && startupIsFallible) {
        const char *stPtrIntTy = target.is64Bit() ? "i64" : "i32";
        const int stPtrTag = static_cast<int>(target.is64Bit() ? abi::sdt_uint64 : abi::sdt_uint32);
        out << "  %st_err = alloca " << recordName(abi::kErrorInfoDataType) << ", align 8\n"
            << "  store " << recordName(abi::kErrorInfoDataType) << " zeroinitializer, ptr %st_err, align 1\n"
            << "  call " << records.handlerCallingConvention(*startup) << records.userReturnType(startup->resultType)
            << " @" << name << "(ptr %st_err)\n"
            << "  %st_ecode = load i32, ptr %st_err, align 1\n"
            << "  %st_failed = icmp ne i32 %st_ecode, 0\n"
            << "  br i1 %st_failed, label %st_err_exit, label %st_ok_done\n"
            << "st_err_exit:\n"
            << "  %st_buf = alloca [2 x %MDATA_INF], align 8\n"
            << "  %st_ret = alloca %MDATA_INF, align 8\n"
            << "  store [2 x %MDATA_INF] zeroinitializer, ptr %st_buf, align 1\n"
            << "  store %MDATA_INF zeroinitializer, ptr %st_ret, align 1\n"
            << "  store i32 14, ptr %st_buf, align 1\n"
            << "  %st_t0 = getelementptr %MDATA_INF, ptr %st_buf, i32 0, i32 1\n"
            << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %st_t0, align 1\n"
            << "  %st_a1 = getelementptr %MDATA_INF, ptr %st_buf, i32 1\n"
            << "  %st_ep = ptrtoint ptr %st_err to " << stPtrIntTy << "\n"
            << "  store " << stPtrIntTy << " %st_ep, ptr %st_a1, align 1\n"
            << "  %st_t1 = getelementptr %MDATA_INF, ptr %st_a1, i32 0, i32 1\n"
            << "  store i32 " << stPtrTag << ", ptr %st_t1, align 1\n";
        if (dynamicLink) {
            out << "  call void @easy_dyn_call_lib_cmd(i32 0, i32 " << ScalarMethod::kAsyncRuntimeOpCmd
                << ", ptr %st_ret, i32 2, ptr %st_buf)\n";
        } else {
            out << "  call void @" << startupAsyncOpSym << "(ptr %st_ret, i32 2, ptr %st_buf)\n";
        }
        out << "  call void @krnl_MExitProcess(i32 1)\n"
            << "  unreachable\n"
            << "st_ok_done:\n";
    } else if (startup)
        out << (returnStartupResult ? "  %startup_result = call " : "  call ")
            << records.handlerCallingConvention(*startup) << records.userReturnType(startup->resultType) << " @" << name << "()\n";
    if (!dll && p.kind == eobjparse::sections::CompileTarget::WindowsForm &&
        (p.windowEntry || !p.forms.empty()))
        out << "  call void @krnl_MMessageLoop()\n";
    if (startup) checkStartup();
    out << "  ret i32 " << (dll ? "1" : returnStartupResult ? "%startup_result" : "0") << "\n";
    if (records.hostBoundary) out << "init_failed:\n  ret i32 0\n";
    out << "}\n";
    } // !staticLib
    if (emittedEpkStub)
        out << "declare ptr @krnl_EpkResolve(ptr, ptr, ptr)\n";
    if (target.isEpk() && target.isStatic() && target.isWindows()) {
        out << "define void @EasyEpkEnsureStarted() { ret void }\n"
               "define void @EasyEpkShutdown() { ret void }\n";
    }
    if (!dynamicLink && !staticLib) {
        // FIXME: 静态链接时 com/ocx 一律空桩，用到 COM 的程序编过了也跑不起来，先这样，等 IDE 接上 COM 包装库再说。
        for (auto module : {"com", "cominf", "ocx", "odbcdb", "mp3"}) {
            if (p.usesOdbc && std::string_view(module) == "odbcdb") continue;
            out << "define ptr @" << module << "_LoadLibrary() { ret ptr null }\n"
                << "define void @" << module << "_FreeLibrary() { ret void }\n"
                << "define ptr @" << module << "_GetProcAddress() { ret ptr null }\n";
        }
    }
    if (target.usesStaticAppInfoInEStartup())
        out << "declare void @krnl_SetStaticEAppInfo(ptr)\n";
    if ((target.is64Bit() || target.isElf()) && !p.dllIds.empty())
        out << "declare ptr @krnl_ResolveDllCommand(i32)\n";
    if (target.isElf() && !p.dllIds.empty())
        out << "declare void @krnl_SetStaticDllCommands(i32, ptr, ptr)\n";
    if (!p.dllIds.empty()) {
        for (bool files : {true, false}) {
            const std::string table = files ? "easy_dll_files" : "easy_dll_commands";
            for (size_t i = 0; i < p.dllIds.size(); ++i) {
                const auto &dllEntry = *std::ranges::find(model.dllCommands, p.dllIds[i], &program::DllCommand::id);
                auto value = files ? dllEntry.library : dllEntry.api.empty() ? dllEntry.name : dllEntry.api;
                if (!files && value.starts_with('@')) {
                    const auto rawDllCc = dllCallingConventionMode(dllEntry.id, input);
                    if (rawDllCc == edk::attrs::CallingConvention::Default ||
                        rawDllCc == edk::attrs::CallingConvention::Cdecl)
                        value.erase(0, 1);
                }
                value = text::EncodeFromUtf8(value, input.runtimeCharset);
                value.push_back('\0');
                out << '@' << table << '_' << i << " = private constant [" << value.size()
                    << " x i8] c\"" << llvmBytes(value) << "\"\n";
            }
            out << '@' << table << " = private constant [" << p.dllIds.size() << " x ptr] [";
            for (size_t i = 0; i < p.dllIds.size(); ++i)
                out << (i ? ", " : "") << "ptr @" << table << '_' << i;
            out << "]\n";
        }
    }
    p.usedLibraries.clear();
    if (!libs.empty())
        p.usedLibraries.insert(0);
    auto recordSdkType = [&](u32 type) {
        if ((type & abi::kDataTypeSystemMask) != 0) return;
        const u32 lib = (type & ~0x20000000u) >> 16;
        const u32 idx = type & 0xffffu;
        if (!lib || lib > libs.size() || !idx) return;
        const auto *info = libs[lib - 1];
        if (!info || !info->m_pDataType || int(idx) > info->m_nDataTypeCount) return;
        p.usedTypes.emplace(lib - 1, idx - 1);
        p.usedLibraries.insert(lib - 1);
    };
    for (const auto &[libIdx, _] : p.usedCommands)
        if (libIdx < libs.size()) p.usedLibraries.insert(libIdx);
    for (const auto &[libIdx, _] : p.usedTypes)
        if (libIdx < libs.size()) p.usedLibraries.insert(libIdx);
    for (const u32 type : records.types) {
        recordSdkType(type);
        if (const auto udt = std::ranges::find(model.dataTypes, type, &program::DataType::id);
            udt != model.dataTypes.end()) {
            for (const auto &m : udt->memberList) recordSdkType(m.type);
        } else if (const auto *cls = model.FindAssembly(type)) {
            for (const auto &v : cls->variableList) recordSdkType(v.type);
        }
    }
    for (const auto &[_, slot] : globals)
        recordSdkType(slot.type);
    for (const u32 id : p.ids) {
        if (const auto *h = model.FindHandler(id)) {
            recordSdkType(h->resultType);
            for (const auto &v : h->argumentVariables) recordSdkType(v.type);
            for (const auto &v : h->localVariables) recordSdkType(v.type);
        }
    }
    const size_t effectiveLibCount = p.usedLibraries.empty()
        ? 0u : (static_cast<size_t>(*p.usedLibraries.rbegin()) + 1u);

    if (dynamicLink) {
        out << "declare void @easy_dyn_call_lib_cmd(i32, i32, ptr, i32, ptr)\n"
               "declare void @easy_dyn_ensure_started()\n";
        for (size_t i = 0; i < effectiveLibCount && i < model.libraries.size(); ++i) {
            if (!p.usedLibraries.contains(static_cast<u32>(i)))
                continue;
            std::string value = i ? std::string(eobjparse::library_identity::stem(model.libraries[i].file))
                                  : "ert";
            value.push_back('\0');
            out << "@easy_dyn_lib_name_" << i << " = private constant [" << value.size()
                << " x i8] c\"" << llvmBytes(value) << "\"\n";
        }
        if (effectiveLibCount > 0) {
            out << "@easy_dyn_lib_names = private constant [" << effectiveLibCount << " x ptr] [";
            for (size_t i = 0; i < effectiveLibCount; ++i) {
                if (i) out << ", ";
                if (p.usedLibraries.contains(static_cast<u32>(i)) && i < model.libraries.size())
                    out << "ptr @easy_dyn_lib_name_" << i;
                else
                    out << "ptr null";
            }
            out << "]\n";
        }
        uint32_t flags = 0;
        if (dll) flags |= EASY_DYNAMIC_FLAG_DLL;
        if (p.kind == eobjparse::sections::CompileTarget::WindowsConsole) flags |= EASY_DYNAMIC_FLAG_CONSOLE;
        if (input.runtimeCharset == text::Charset::Utf8) flags |= EASY_DYNAMIC_FLAG_UTF8_RUNTIME;
        if (emitDebug) flags |= EASY_DYNAMIC_FLAG_DEBUG;
        if (p.epackage) flags |= EASY_DYNAMIC_FLAG_EPACKAGE;
        std::string coreGuid = lib.m_szGuid;
        coreGuid.push_back('\0');
        out << "@easy_dyn_core_guid = private constant [" << coreGuid.size()
            << " x i8] c\"" << llvmBytes(coreGuid) << "\"\n"
               "%EasyDynamicProgramDescriptor = type { i32, i32, i32, i32, i32, i32, ptr, ptr, ptr, ptr, ptr, ptr, i32, i32 }\n"
               "@easy_dyn_program_info = constant %EasyDynamicProgramDescriptor { "
               "i32 " << EASY_DYNAMIC_RUNTIME_ABI_VERSION
            << ", i32 " << flags
            << ", i32 " << model.allocatedId
            << ", i32 " << p.forms.size()
            << ", i32 " << effectiveLibCount
            << ", i32 " << p.dllIds.size()
            << ", ptr @easy_code_base"
            << ", ptr " << (p.forms.empty() ? "null" : "@easy_forms")
            << ", ptr " << (effectiveLibCount == 0 ? "null" : "@easy_dyn_lib_names")
            << ", ptr " << (p.dllIds.empty() ? "null" : "@easy_dll_files")
            << ", ptr " << (p.dllIds.empty() ? "null" : "@easy_dll_commands")
            << ", ptr @easy_dyn_core_guid, i32 " << core.major
            << ", i32 " << core.minor
            << " }\n";
    } else if (!staticLib) {
        emitStaticAppInfo(out, model, libs, symbols, p, target, commands, externalDeclarations);
    }
    if (target.debug == SourceDebug::RuntimeHooks) {
        const auto fields = records.debugFields();
        out << "%EasyDebugField = type { i32, i32, i32, i32, i32, i32 }\n"
               "@easy_debug_field_count = hidden constant i32 " << fields.size() << "\n"
               "@easy_debug_fields = hidden constant [" << fields.size() << " x %EasyDebugField] [";
        for (size_t i = 0; i < fields.size(); ++i) {
            const auto &f = fields[i];
            out << (i ? ",\n" : "\n") << "  %EasyDebugField { i32 " << f.owner << ", i32 " << f.id
                << ", i32 " << f.type << ", i32 " << f.offset << ", i32 " << f.width << ", i32 " << f.flags << " }";
        }
        out << "]\n";
    }
    if (target.supportsInlineX86Asm()) {
        out << "attributes #1 = { noinline \"frame-pointer\"=\"all\" }\n"
               "attributes #2 = { \"frame-pointer\"=\"all\" }\n";
    }
    if (emitDebug) {
        p.debugFields = records.debugFields();
        p.debugVariables = std::move(debugState.argVariables);
        out << "attributes #0 = { noinline nounwind optnone \"frame-pointer\"=\"all\" }\n"
               "%EasyDebugSectionHeader = type { i32, i32, i32, i32, i32, ptr, ptr, ptr }\n"
               "%EasyDebugHandlerRecord = type { i32, ptr }\n"
               "%EasyDebugPointRecord = type { i32, i32, ptr, i32 }\n"
               "%EasyDebugGlobalRecord = type { i32, i32, i32, ptr }\n";
        if (!debugState.handlers.empty()) {
            out << "@easy_dbg_handlers = internal constant [" << debugState.handlers.size()
                << " x %EasyDebugHandlerRecord] [\n";
            for (size_t i = 0; i < debugState.handlers.size(); ++i) {
                const u32 id = debugState.handlers[i];
                out << (i ? ",\n" : "") << "  %EasyDebugHandlerRecord { i32 " << id
                    << ", ptr @" << scalarName(id) << (trackedEventReturns.contains(id) ? ".event_body" : "") << " }";
            }
            out << "\n], section \".edbg\"\n";
        }
        if (!debugState.points.empty()) {
            out << "@easy_dbg_points = internal constant [" << debugState.points.size()
                << " x %EasyDebugPointRecord] [\n";
            for (size_t i = 0; i < debugState.points.size(); ++i) {
                const auto &pt = debugState.points[i];
                out << (i ? ",\n" : "") << "  %EasyDebugPointRecord { i32 " << pt.handler
                    << ", i32 " << pt.sourceOffset
                    << ", ptr blockaddress(@" << scalarName(pt.handler)
                    << (trackedEventReturns.contains(pt.handler) ? ".event_body" : "") << ", %" << pt.blockLabel << ")"
                    << ", i32 " << pt.flags << " }";
            }
            out << "\n], section \".edbg\"\n";
        }
        if (!globals.empty()) {
            out << "@easy_dbg_globals = internal constant [" << globals.size()
                << " x %EasyDebugGlobalRecord] [\n";
            size_t idx = 0;
            for (const auto &[varId, slot] : globals) {
                const u32 width = records.irBytes(records.scalarType(slot.type));
                out << (idx++ ? ",\n" : "") << "  %EasyDebugGlobalRecord { i32 " << varId
                    << ", i32 " << width << ", i32 3, ptr " << slot.ptr << " }";
            }
            out << "\n], section \".edbg\"\n";
        }
        out << "@easy_dbg_header = internal constant %EasyDebugSectionHeader { "
               "i32 " << EASY_DEBUG_SECTION_MAGIC
            << ", i32 " << EASY_DEBUG_SECTION_VERSION
            << ", i32 " << debugState.handlers.size()
            << ", i32 " << debugState.points.size()
            << ", i32 " << globals.size()
            << ", ptr " << (debugState.handlers.empty() ? "null" : "@easy_dbg_handlers")
            << ", ptr " << (debugState.points.empty() ? "null" : "@easy_dbg_points")
            << ", ptr " << (globals.empty() ? "null" : "@easy_dbg_globals")
            << " }, section \".edbg\"\n";
        out << "!llvm.dbg.cu = !{!0}\n"
               "!llvm.module.flags = !{!2, !3}\n"
               "!0 = distinct !DICompileUnit(language: DW_LANG_C11, file: !1, isOptimized: false, runtimeVersion: 0, emissionKind: FullDebug)\n"
            << debugState.primaryFileDef() << "\n"
               "!2 = !{i32 2, !\"CodeView\", i32 1}\n"
               "!3 = !{i32 2, !\"Debug Info Version\", i32 3}\n"
               "!4 = !DIBasicType(name: \"int8\", size: 8, encoding: DW_ATE_unsigned_char)\n"
               "!5 = !DIBasicType(name: \"int16\", size: 16, encoding: DW_ATE_signed)\n"
               "!6 = !DIBasicType(name: \"int32\", size: 32, encoding: DW_ATE_signed)\n"
               "!7 = !DIBasicType(name: \"int64\", size: 64, encoding: DW_ATE_signed)\n"
               "!8 = !DISubroutineType(types: !9)\n"
               "!9 = !{!6}\n";
        for (const auto &meta : debugState.metadataDefs)
            out << meta << "\n";
    }
    for (auto id : records.deferredVtables) out << records.vtable(id);
    const auto guard = targetGuard();
    const std::string_view triple = target.llvmTriplePrefix();
    const std::string triplePrefix = triple.empty()
        ? std::string{}
        : ("target triple = \"" + std::string(triple) + "\"\n");
    p.llvmModule = triplePrefix + records.definitions.str() + guard + out.str();
}

void EmitLlvmProgram(const program::ProgramModel &model, const projection::Input &input,
                     const std::vector<const abi::lib_info *> &libs, bool checkBounds, EncodedProgram &p,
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
