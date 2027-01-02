#include "llvm/module_internal.hpp"
#include "sdk/eapp_info.h"
#include "edk/dynamic_runtime_abi.h"
#include "easyc/util/text.hpp"

#include <windows.h>
#include <algorithm>
#include <cstddef>
#include <format>

namespace easyc::codegen::llvm_ir::detail {
namespace {

namespace abi = edk::abi;

bool readablePtr(const void *p) {
    if (reinterpret_cast<uintptr_t>(p) < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(p, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    return mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
}

// 表结构由目标的 LLVM data layout 排布；输入描述符来自 MetaAbiView 或测试构造的宿主 ABI 视图。
void emitStaticAppInfo(std::ostringstream &out,
                       const program::ProgramModel &model,
                       const std::vector<const abi::lib_info *> &libs,
                       const std::vector<const char *const *> &symbols,
                       const EncodedProgram &p,
                       const config::TargetSpec &target,
                       const std::set<std::string> &declaredCommands,
                       const std::map<std::string, std::string> &externalDeclarations) {
    const bool dll = target.isDllLike();

#if UINTPTR_MAX == 0xFFFFFFFFu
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
#elif UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFull
    static_assert(sizeof(EAppInfo) == 0x58);
    static_assert(sizeof(abi::unit_property) == 40 &&
                  offsetof(abi::unit_property, m_shtType) == 0x18 &&
                  offsetof(abi::unit_property, m_wState) == 0x1A &&
                  offsetof(abi::unit_property, m_szzPickStr) == 0x20);
#endif

    out << "%EasyStaticUnitProperty = type { ptr, ptr, ptr, i16, i16, ptr }\n"
           "%EasyStaticLibDataTypeInfo = type { ptr, ptr, ptr, i32, ptr, i32, i32, i32, ptr, i32, ptr, ptr, i32, ptr }\n"
           "%EasyStaticLibInfo = type { i32, ptr, i32, i32, i32, i32, i32, i32, i32, ptr, i32, ptr, i32, "
           "ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, i32, ptr, i32, ptr, i32, ptr, ptr, ptr, ptr, ptr, ptr, ptr, i32, ptr, ptr }\n"
           "%EasyStaticAppInfo = type { i32, i32, i32, ptr, ptr, i32, ptr, i32, i32, ptr, i32, ptr, ptr }\n";

    const int pointerAlign = static_cast<int>(target.pointerBytes());
    auto windowsSymbol = [&](std::string_view name, int stackBytes) {
        return IrEmitter::windowsSymbol(name, target, stackBytes);
    };
    std::set<std::string> extraCmdDecls;
    std::set<std::string> notifyDecls;
    std::set<std::string> interfaceDecls;
    std::ostringstream defs;

    auto emitCString = [&](const std::string &sym, const char *raw) -> std::string {
        if (!raw || !readablePtr(raw)) return "null";
        IrEmitter::writeCStringConst(defs, sym, raw, /*unnamedAddr=*/false, /*align=*/1);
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
                    const std::string quotedSym = IrEmitter::quoteSymbol(nm);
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
            const std::string stem = li < model.libraries.size() ? IrEmitter::libraryStemLower(model.libraries[li].file) : std::string{};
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

} // namespace

void emitDllTablesAndProgramInfo(std::ostringstream &out,
                                 const program::ProgramModel &model,
                                 const projection::Input &input,
                                 const std::vector<const abi::lib_info *> &libs,
                                 const std::vector<const char *const *> &symbols,
                                 RecordEmitter &records,
                                 const std::map<u32, ScalarMethod::Local> &globals,
                                 EncodedProgram &p,
                                 const config::TargetSpec &target,
                                 const std::set<std::string> &commands,
                                 const std::map<std::string, std::string> &externalDeclarations,
                                 bool emittedEpkStub,
                                 bool emitDebug) {
    const bool dll = target.isDllLike();
    const bool staticLib = target.isStaticLib();
    const bool dynamicLink = target.isDynamic();
    const auto &lib = *libs[0];
    const auto &core = model.libraries.front();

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
                IrEmitter::writeCStringConst(out, std::format("@{}_{}", table, i), value);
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
        const u32 libIdx = (type & ~0x20000000u) >> 16;
        const u32 idx = type & 0xffffu;
        if (!libIdx || libIdx > libs.size() || !idx) return;
        const auto *info = libs[libIdx - 1];
        if (!info || !info->m_pDataType || int(idx) > info->m_nDataTypeCount) return;
        p.usedTypes.emplace(libIdx - 1, idx - 1);
        p.usedLibraries.insert(libIdx - 1);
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
            IrEmitter::writeCStringConst(out, std::format("@easy_dyn_lib_name_{}", i), value);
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
        IrEmitter::writeCStringConst(out, "@easy_dyn_core_guid", lib.m_szGuid);
        out << "%EasyDynamicProgramDescriptor = type { i32, i32, i32, i32, i32, i32, ptr, ptr, ptr, ptr, ptr, ptr, i32, i32 }\n"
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
}

void emitDebugMetadataSection(std::ostringstream &out,
                              const config::TargetSpec &target,
                              RecordEmitter &records,
                              const std::map<u32, ScalarMethod::Local> &globals,
                              const std::set<u32> &trackedEventReturns,
                              DebugEmitState &debugState,
                              EncodedProgram &p,
                              bool emitDebug) {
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
}

} // namespace easyc::codegen::llvm_ir::detail
