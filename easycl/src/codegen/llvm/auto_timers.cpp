#include "llvm/auto_timers.hpp"
#include "llvm/ir_emitter.hpp"
#include <algorithm>
#include <format>
#include <stdexcept>

namespace easyc::codegen::llvm_ir::detail {

// 声明式 @定时执行(毫秒) 子程序收集、类型安全 Thunk（支持同步 void/逻辑型 与 @异步 协程）
// 以及启动期自动注册（调用核心库槽位 771「_定时运行」）。

bool isAutoTimerAttrName(std::string_view name) {
    return edk::attrs::matches_attr_name("定时执行", "interval", name);
}

std::optional<int64_t> parseAutoTimerIntervalMs(std::string_view raw) {
    return edk::attrs::try_parse_int_attr_value(raw, /*require_positive=*/true);
}

std::vector<AutoTimerSpec> collectAutoTimers(const program::ProgramModel &model,
                                             const projection::Input &input,
                                             RecordEmitter &records) {
    std::vector<AutoTimerSpec> specs;
    if (!input.extendedAttributes) return specs;

    for (const auto &h : model.handlers) {
        const auto *owner = model.FindAssembly(h.assembly);
        if (!owner || owner->IsClass()) continue;

        const eobjparse::sections::ExtendedAttribute *found = nullptr;
        auto scan = [&](u32 ownerId) {
            for (const auto *ea : input.extendedAttributes->FindForTarget(h.id, ownerId)) {
                if (isAutoTimerAttrName(ea->name)) {
                    found = ea;
                    return;
                }
            }
        };
        scan(0);
        if (!found) scan(h.assembly);
        if (!found) continue;

        const auto ms = parseAutoTimerIntervalMs(found->value);
        if (!ms) {
            throw std::runtime_error(std::format("错误(10231): @定时执行 的间隔毫秒数必须为正整数：{}", h.name));
        }
        if (!h.argumentVariables.empty()) {
            throw std::runtime_error(std::format("错误(10232): @定时执行 子程序不能有参数：{}", h.name));
        }
        if (h.resultType != 0u && h.resultType != abi::sdt_bool) {
            throw std::runtime_error(
                std::format("错误(10233): @定时执行 子程序返回值仅支持留空或逻辑型（返回假自动停止）：{}", h.name));
        }
        if (isFallibleHandler(h, input)) {
            throw std::runtime_error(
                std::format("错误(10234): @定时执行 子程序不支持直接标记 @可错误，请在子程序内使用 .尝试/.出错 块：{}",
                            h.name));
        }

        records.requireMethod(h.id);
        AutoTimerSpec spec;
        spec.handlerId = h.id;
        spec.intervalMs = *ms;
        spec.isAsync = isAsyncHandler(h, input);
        spec.returnsBool = (h.resultType == abi::sdt_bool);
        specs.push_back(spec);
    }
    return specs;
}

void emitAutoTimersSection(std::ostream &out,
                           const std::vector<AutoTimerSpec> &specs,
                           const program::ProgramModel &model,
                           std::span<const abi::lib_info *const> libs,
                           std::span<const char *const *const> symbols,
                           const RecordEmitter &records,
                           std::set<std::string> &commands,
                           std::set<std::pair<u32, u32>> &usedCommands,
                           std::set<u32> &usedLibraries,
                           bool isUniversalApp) {
    if (specs.empty()) return;
    const bool is64 = records.target.is64Bit();
    const bool dynamicLink = records.target.isDynamic();

    constexpr u32 kCoreTimerOpCmd = 771u; // ERT 隐藏命令槽位 771「_定时运行」
    constexpr int kTimerFlagBackground = 1 << 1;
    constexpr int kTimerFlagRequireUi = 1 << 2;

    if (libs.empty() || !libs[0] || libs[0]->m_nCmdCount <= static_cast<int>(kCoreTimerOpCmd)) {
        throw std::runtime_error("错误：核心支持库版本过旧，不支持 @定时执行 运行时槽位(771)，请更新 ERT 核心运行时");
    }

    const bool anyAsync = std::ranges::any_of(specs, [](const AutoTimerSpec &s) { return s.isAsync; });
    usedCommands.emplace(0u, kCoreTimerOpCmd);
    usedLibraries.insert(0u);
    string timerOpSym;
    if (!dynamicLink) {
        if (symbols.empty() || !symbols[0] ||
            reinterpret_cast<uintptr_t>(symbols[0][kCoreTimerOpCmd]) < 0x10000) {
            throw std::runtime_error("错误：核心支持库缺少 @定时执行 运行时命令(771)静态符号");
        }
        timerOpSym = IrEmitter::registerCommandDecl(commands, symbols[0][kCoreTimerOpCmd]);
    }

    string asyncOpSym;
    if (anyAsync) {
        usedCommands.emplace(0u, kAsyncRuntimeOpCmd);
        if (!dynamicLink) {
            if (symbols.empty() || !symbols[0] ||
                reinterpret_cast<uintptr_t>(symbols[0][kAsyncRuntimeOpCmd]) < 0x10000) {
                throw std::runtime_error("错误：核心支持库缺少异步运行时命令(749)静态符号");
            }
            asyncOpSym = IrEmitter::registerCommandDecl(commands, symbols[0][kAsyncRuntimeOpCmd]);
        }
    }

    const char *ptrIntTy = is64 ? "i64" : "i32";
    const u32 ptrTag = is64 ? abi::sdt_uint64 : abi::sdt_uint32;

    auto emitCoreCall = [&](std::ostream &s, u32 cmdId, const string &sym,
                            const string &retPtr, int argc, const string &bufPtr) {
        if (dynamicLink) {
            s << "  call void @easy_dyn_call_lib_cmd(i32 0, i32 " << cmdId
              << ", ptr " << retPtr << ", i32 " << argc << ", ptr " << bufPtr << ")\n";
        } else {
            s << "  call void @" << sym << "(ptr " << retPtr << ", i32 " << argc << ", ptr " << bufPtr << ")\n";
        }
    };

    IrEmitter regBody;
    regBody.beginDefine("internal", "", "void", "@easy_register_auto_timers", "");
    regBody.label("entry");
    regBody.line("%rbuf = alloca [5 x %MDATA_INF], align 8");
    regBody.line("%rret = alloca %MDATA_INF, align 8");

    for (size_t i = 0; i < specs.size(); ++i) {
        const auto &sp = specs[i];
        const auto *h = model.FindHandler(sp.handlerId);
        if (!h) continue;
        const string callee = "@" + scalarName(sp.handlerId);
        const string thunkName = std::format("@easy_auto_timer_thunk_{:08X}_{}", sp.handlerId, i);

        // Emit C-ABI thunk: extern "C" fn() -> i32 (1=keep running, 0=stop)
        const char *handlerCc = records.handlerCallingConvention(*h);
        IrEmitter thunk;
        thunk.beginDefine("internal", "", "i32", thunkName, "");
        thunk.label("entry");
        if (sp.isAsync) {
            thunk.out << "  %tid = call " << handlerCc << "i64 " << callee << "()\n"
                      << "  %abuf = alloca [3 x %MDATA_INF], align 8\n"
                      << "  %aret = alloca %MDATA_INF, align 8\n"
                      << "  %outv = alloca %MDATA_INF, align 8\n"
                      << "  store [3 x %MDATA_INF] zeroinitializer, ptr %abuf, align 1\n"
                      << "  store %MDATA_INF zeroinitializer, ptr %aret, align 1\n"
                      << "  store %MDATA_INF zeroinitializer, ptr %outv, align 1\n"
                      << "  store i32 5, ptr %abuf, align 1\n"
                      << "  %t0 = getelementptr %MDATA_INF, ptr %abuf, i32 0, i32 1\n"
                      << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %t0, align 1\n"
                      << "  %a1 = getelementptr %MDATA_INF, ptr %abuf, i32 1\n"
                      << "  store i64 %tid, ptr %a1, align 1\n"
                      << "  %t1 = getelementptr %MDATA_INF, ptr %a1, i32 0, i32 1\n"
                      << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %t1, align 1\n"
                      << "  %a2 = getelementptr %MDATA_INF, ptr %abuf, i32 2\n"
                      << "  %optr = ptrtoint ptr %outv to " << ptrIntTy << "\n"
                      << "  store " << ptrIntTy << " %optr, ptr %a2, align 1\n"
                      << "  %t2 = getelementptr %MDATA_INF, ptr %a2, i32 0, i32 1\n"
                      << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %t2, align 1\n";
            emitCoreCall(thunk.out, kAsyncRuntimeOpCmd, asyncOpSym, "%aret", 3, "%abuf");
            if (sp.returnsBool) {
                thunk.line("%bv = load i32, ptr %outv, align 1");
                thunk.line("%nz = icmp ne i32 %bv, 0");
                thunk.line("%res = zext i1 %nz to i32");
                thunk.ret("i32 %res");
            } else {
                thunk.ret("i32 1");
            }
        } else if (sp.returnsBool) {
            thunk.out << "  %bv = call " << handlerCc << "i32 " << callee << "()\n";
            thunk.line("%nz = icmp ne i32 %bv, 0");
            thunk.line("%res = zext i1 %nz to i32");
            thunk.ret("i32 %res");
        } else {
            thunk.out << "  call " << handlerCc << "void " << callee << "()\n";
            thunk.ret("i32 1");
        }
        thunk.endDefine();
        out << thunk.str();

        // Emit startup registration call into @easy_register_auto_timers()
        const int flags = sp.isAsync ? kTimerFlagBackground : (isUniversalApp ? kTimerFlagRequireUi : 0);
        const string p = std::format("tm{}_", i);
        regBody.out << "  store [5 x %MDATA_INF] zeroinitializer, ptr %rbuf, align 1\n"
                    << "  store %MDATA_INF zeroinitializer, ptr %rret, align 1\n"
                    << "  store i32 1, ptr %rbuf, align 1\n"
                    << "  %" << p << "t0 = getelementptr %MDATA_INF, ptr %rbuf, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << p << "t0, align 1\n"
                    << "  %" << p << "a1 = getelementptr %MDATA_INF, ptr %rbuf, i32 1\n"
                    << "  store i64 " << sp.intervalMs << ", ptr %" << p << "a1, align 1\n"
                    << "  %" << p << "t1 = getelementptr %MDATA_INF, ptr %" << p << "a1, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %" << p << "t1, align 1\n"
                    << "  %" << p << "a2 = getelementptr %MDATA_INF, ptr %rbuf, i32 2\n"
                    << "  store i32 " << flags << ", ptr %" << p << "a2, align 1\n"
                    << "  %" << p << "t2 = getelementptr %MDATA_INF, ptr %" << p << "a2, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << p << "t2, align 1\n"
                    << "  %" << p << "a3 = getelementptr %MDATA_INF, ptr %rbuf, i32 3\n"
                    << "  %" << p << "th = ptrtoint ptr " << thunkName << " to " << ptrIntTy << "\n"
                    << "  store " << ptrIntTy << " %" << p << "th, ptr %" << p << "a3, align 1\n"
                    << "  %" << p << "t3 = getelementptr %MDATA_INF, ptr %" << p << "a3, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << p << "t3, align 1\n"
                    << "  %" << p << "a4 = getelementptr %MDATA_INF, ptr %rbuf, i32 4\n"
                    << "  %" << p << "ky = ptrtoint ptr " << callee << " to " << ptrIntTy << "\n"
                    << "  store " << ptrIntTy << " %" << p << "ky, ptr %" << p << "a4, align 1\n"
                    << "  %" << p << "t4 = getelementptr %MDATA_INF, ptr %" << p << "a4, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << p << "t4, align 1\n";
        emitCoreCall(regBody.out, kCoreTimerOpCmd, timerOpSym, "%rret", 5, "%rbuf");
    }

    regBody.retVoid();
    regBody.endDefine();
    out << regBody.str();
}

} // namespace easyc::codegen::llvm_ir::detail
