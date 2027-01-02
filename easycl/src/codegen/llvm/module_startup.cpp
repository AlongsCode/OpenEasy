#include "llvm/module_internal.hpp"
#include "llvm/android_exports.hpp"
#include "dll_export.hpp"

#include <format>
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

namespace abi = edk::abi;

void emitEpkLazyStub(std::ostringstream &out,
                     const program::Handler &method,
                     const program::Assembly &owner,
                     const projection::Input &input,
                     RecordEmitter &records,
                     const std::string &packageName) {
    // 易包外部子程序/类方法：在 @easy_method_XXXXXXXX 处生成带缓存槽的懒解析跳转桩。
    if (method.argumentCount != method.argumentVariables.size())
        throw std::runtime_error(std::format("LLVM: malformed EPK stub parameters for 0x{:08X}", method.id));
    const bool isClassMethod = owner.IsClass();
    const bool epkAsync = isAsyncHandler(method, input);
    const bool epkFallible = isFallibleHandler(method, input);
    const std::string retTy = epkAsync ? std::string("i64") : std::string(records.userReturnType(method.resultType));
    std::string stubParams = isClassMethod ? "ptr %self" : "";
    std::string stubPassed = isClassMethod ? "ptr %self" : "";
    for (const auto &a : method.argumentVariables) {
        if (!stubParams.empty()) {
            stubParams += ", ";
            stubPassed += ", ";
        }
        const bool indirect = (a.flags & (2 | 8)) || records.recordType(a.type) || ScalarMethod::ownedType(a.type);
        const std::string ty = indirect ? "ptr" : records.scalarType(a.type);
        const std::string argName = "%arg" + std::to_string(a.id);
        stubParams += ty + " " + argName;
        stubPassed += ty + " " + argName;
        if (a.flags & 4) {
            const std::string present = ", i32 %present" + std::to_string(a.id);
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
    const std::string symStr = dll_export::EpkSymbolName(
        method.name, isClassMethod ? std::string_view(owner.name) : std::string_view{});
    const std::string cacheVar = std::format("@easy_epk_cache_{:08X}", method.id);
    const std::string pkgVar = std::format("@easy_epk_pkg_{:08X}", method.id);
    const std::string symVar = std::format("@easy_epk_sym_{:08X}", method.id);
    const char *stubCc = records.handlerCallingConvention(method);
    const std::string decStubParams = records.decorateHandlerArgs(method, stubParams);
    const std::string decStubPassed = records.decorateHandlerArgs(method, stubPassed);
    out << cacheVar << " = internal global ptr null\n";
    IrEmitter::writeCStringConst(out, pkgVar, packageName, /*unnamedAddr=*/true);
    IrEmitter::writeCStringConst(out, symVar, symStr, /*unnamedAddr=*/true);
    out << "define internal " << stubCc << retTy << " @" << scalarName(method.id)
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
    if (epkAsync || method.resultType) {
        out << "  %res = call " << stubCc << retTy << " %fn(" << decStubPassed << ")\n"
            << "  ret " << retTy << " %res\n"
            << "fail:\n"
            << "  ret " << retTy << " " << IrEmitter::zeroLiteral(retTy) << "\n}\n";
    } else {
        out << "  call " << stubCc << "void %fn(" << decStubPassed << ")\n"
            << "  ret void\n"
            << "fail:\n"
            << "  ret void\n}\n";
    }
}

std::string registerExportedMethod(const program::Handler &method,
                                   const program::Assembly &owner,
                                   const projection::Input &input,
                                   RecordEmitter &records,
                                   EncodedProgram &p,
                                   const config::TargetSpec &target,
                                   bool hasMachineCode,
                                   const std::string &publicName,
                                   const std::map<u32, size_t> &exportSlots) {
    // COFF symbol names stay ASCII. The .def file maps the Easy ABI's public
    // name to this wrapper, including class methods whose names start with "_".
    const bool staticLib = target.isStaticLib();
    const auto ccMode = handlerCallingConventionMode(method, input);
    u32 bytes = 0u;
    if (target.is64Bit() && target.isWindows() && ccMode == edk::attrs::CallingConvention::Vectorcall) {
        u32 slots = owner.IsClass() ? 1u : 0u;
        for (const auto &param : method.argumentVariables) {
            slots += 1u;
            if (param.flags & 4) slots += 1u;
        }
        if (target.isEpk() && !isAsyncHandler(method, input) && isFallibleHandler(method, input)) {
            slots += 1u;
        }
        bytes = slots * 8u;
    } else {
        bytes = owner.IsClass() ? 4u : 0u;
        for (const auto &param : method.argumentVariables) {
            bytes += records.x86StackBytes(param, !target.isEpk() && hasMachineCode);
            if (param.flags & 4) bytes += 4;
        }
        if (target.isEpk() && !isAsyncHandler(method, input) && isFallibleHandler(method, input)) {
            bytes += 4;
        }
    }
    const bool isCdecl = ccMode == edk::attrs::CallingConvention::Cdecl;
    const u8 rawCc = static_cast<u8>(ccMode);
    std::string exported;
    if ((target.isEpk() && target.isElf()) || staticLib) {
        // ELF 共享库与静态库归档无 .def 重命名表，直接使用公开符号名发射。
        exported = publicName;
        if (auto slotIt = exportSlots.find(method.id); slotIt != exportSlots.end()) {
            p.exportBytes[slotIt->second] = bytes;
            p.exportCdecl[slotIt->second] = isCdecl;
            p.exportCallingConventions[slotIt->second] = rawCc;
        } else {
            p.exportNames.push_back(publicName);
            p.exportBytes.push_back(bytes);
            p.exportCdecl.push_back(isCdecl);
            p.exportCallingConventions.push_back(rawCc);
        }
    } else {
        const char *prefix = target.isEpk() ? "easy_epk_export_" : "easy_export_";
        if (auto slotIt = exportSlots.find(method.id); slotIt != exportSlots.end()) {
            exported = std::string(prefix) + std::to_string(slotIt->second);
            p.exportBytes[slotIt->second] = bytes;
            p.exportCdecl[slotIt->second] = isCdecl;
            p.exportCallingConventions[slotIt->second] = rawCc;
        } else {
            exported = std::string(prefix) + std::to_string(p.exportNames.size());
            p.exportNames.push_back(publicName);
            p.exportBytes.push_back(bytes);
            p.exportCdecl.push_back(isCdecl);
            p.exportCallingConventions.push_back(rawCc);
        }
    }
    if (!p.androidLibrary.empty()) addAndroidExport(p, records, method, exported);
    return exported;
}

void emitDestroyAndStartup(std::ostringstream &out, const StartupEmitContext &ctx) {
    const auto &model = ctx.model;
    auto &records = ctx.records;
    const auto &p = ctx.p;
    const auto &target = ctx.target;
    const auto &globalObjects = ctx.globalObjects;
    const auto &globals = ctx.globals;
    const auto &exportedMethods = ctx.exportedMethods;
    const auto *startup = ctx.startup;
    const auto &name = ctx.mainName;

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
    if (!p.epackage && !target.isAar() && p.androidLibrary.empty()) {
        for (const auto &[id, _] : exportedMethods)
            if (const auto *h = model.FindHandler(id); h && ScalarMethod::ownedType(h->resultType))
                out << "  call void @easy_release_string_slot(ptr @easy_export_result_" << id << ")\n";
    }
    for (u32 id : records.subptrThunks) {
        if (const auto *h = model.FindHandler(id); h && ScalarMethod::ownedType(h->resultType)) {
            const auto slot = std::format("@easy_subptr_result_{:08X}", id);
            out << "  call void @easy_release_string_slot(ptr " << slot << ")\n"
                << "  store ptr null, ptr " << slot << "\n";
        }
    }
    if (ctx.emitDebug)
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
            const auto suffix = records.eventAdapterSuffix(ctx.formSiteCp(fi));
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
        auto step = std::to_string(++initStep);
        out << "  %init_err" << step << " = call i32 @krnl_HostErrorPending()\n"
            << "  %init_ok" << step << " = icmp eq i32 %init_err" << step << ", 0\n"
            << "  br i1 %init_ok" << step << ", label %init_next" << step << ", label %init_failed\n"
            << "init_next" << step << ":\n";
    };
    globalLifetime("new");
    checkStartup();
    if (ctx.hasAutoRoutes)
        out << "  call void @easy_register_auto_routes()\n";
    if (ctx.hasAutoRpc)
        out << "  call void @easy_register_auto_rpc()\n";
    if (ctx.hasAutoAttrHooks)
        out << "  call void @easy_register_attr_hooks()\n";
    for (auto id : p.initializers) {
        const auto *init = model.FindHandler(id);
        if (!init || init->argumentCount || (init->resultType && init->resultType != abi::sdt_int))
            throw std::runtime_error(std::format("LLVM: unsupported module initializer 0x{:08X}", id));
        out << "  call " << records.handlerCallingConvention(*init) << records.userReturnType(init->resultType) << " @" << scalarName(id) << "()\n";
        checkStartup();
    }
    if (ctx.hasAutoTimers)
        out << "  call void @easy_register_auto_timers()\n";
    if (ctx.emitDebug)
        out << "  call void @easy_dyn_debug_ready(ptr @easy_dbg_header, ptr @easy_dbg_text, ptr @easy_dbg_threads)\n";
    const bool returnStartupResult = startup && startup->resultType == abi::sdt_int &&
        !p.windowEntry && !ctx.startupIsAsync && !ctx.startupIsFallible && !ctx.dll &&
        (p.kind == eobjparse::sections::CompileTarget::WindowsConsole ||
         p.kind == eobjparse::sections::CompileTarget::LinuxConsole ||
         p.kind == eobjparse::sections::CompileTarget::UniversalApp);
    if (p.windowEntry)
        out << "  call void @krnl_MLoadBeginWin(i32 " << ctx.mainId << ")\n";
    else if (startup && ctx.startupIsAsync) {
        const char *stPtrIntTy = target.is64Bit() ? "i64" : "i32";
        const int stPtrTag = static_cast<int>(target.is64Bit() ? abi::sdt_uint64 : abi::sdt_uint32);
        auto emitStAsyncCall = [&](int argc) {
            if (ctx.dynamicLink) {
                out << "  call void @easy_dyn_call_lib_cmd(i32 0, i32 " << ScalarMethod::kAsyncRuntimeOpCmd
                    << ", ptr %st_ret, i32 " << argc << ", ptr %st_buf)\n";
            } else {
                out << "  call void @" << ctx.startupAsyncOpSym << "(ptr %st_ret, i32 " << argc << ", ptr %st_buf)\n";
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
        if (ctx.startupIsFallible) {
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
    } else if (startup && ctx.startupIsFallible) {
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
        if (ctx.dynamicLink) {
            out << "  call void @easy_dyn_call_lib_cmd(i32 0, i32 " << ScalarMethod::kAsyncRuntimeOpCmd
                << ", ptr %st_ret, i32 2, ptr %st_buf)\n";
        } else {
            out << "  call void @" << ctx.startupAsyncOpSym << "(ptr %st_ret, i32 2, ptr %st_buf)\n";
        }
        out << "  call void @krnl_MExitProcess(i32 1)\n"
            << "  unreachable\n"
            << "st_ok_done:\n";
    } else if (startup) {
        out << (returnStartupResult ? "  %startup_result = call " : "  call ")
            << records.handlerCallingConvention(*startup) << records.userReturnType(startup->resultType) << " @" << name << "()\n";
    }
    if (!ctx.dll && p.kind == eobjparse::sections::CompileTarget::WindowsForm &&
        (p.windowEntry || !p.forms.empty()))
        out << "  call void @krnl_MMessageLoop()\n";
    if (startup) checkStartup();
    out << "  ret i32 " << (ctx.dll ? "1" : returnStartupResult ? "%startup_result" : "0") << "\n";
    if (records.hostBoundary) out << "init_failed:\n  ret i32 0\n";
    out << "}\n";
}

} // namespace easyc::codegen::llvm_ir::detail
