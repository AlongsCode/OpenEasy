// Included inside easyc::codegen::llvm_ir in module.cpp.
// 声明式 ERPC 方法/中间件/事件收集、参数自动绑定 Thunk（按参数名提取 JSON/结构体/标量 + 自动注入 RPC上下文）
// 以及启动期注册（调用 远程服务支持库 Exmlrpc 隐藏槽位 51「_RPC运行」）。

struct AutoRpcSpec {
    enum class Kind { Method, Middleware, Event };
    u32 handlerId = 0;
    Kind kind = Kind::Method;
    std::vector<string> keys;      // Method: full method names; Middleware: prefix strings
    std::vector<int> eventKinds;   // Event: 0=上线, 1=断开, 2=消息
    bool isAsync = false;
    bool isFallible = false;
};

inline std::optional<u32> findExmlrpcLibraryIndex(const program::ProgramModel &model,
                                                  std::span<const abi::lib_info *const> libs) {
    constexpr std::string_view kExmlrpcGuid = "A36CFD538657479eBD7C0D287BBB3D95";
    for (size_t i = 0; i < libs.size(); ++i) {
        if (libs[i] && libs[i]->m_szGuid && _stricmp(libs[i]->m_szGuid, kExmlrpcGuid.data()) == 0)
            return static_cast<u32>(i);
        if (i < model.libraries.size()) {
            const string stem = libraryStemLower(model.libraries[i].file);
            if (stem == "exmlrpc") return static_cast<u32>(i);
        }
    }
    return std::nullopt;
}

inline string joinRpcMethodName(std::string_view servicePrefix, std::string_view method) {
    string s(servicePrefix), m(method);
    while (!s.empty() && (s.back() == '.' || s.back() == '/')) s.pop_back();
    while (!m.empty() && (m.front() == '.' || m.front() == '/')) m.erase(m.begin());
    if (s.empty()) return m;
    if (m.find('.') != string::npos || m.find('/') != string::npos) return m;
    return s + "." + m;
}

inline int parseRpcEventKind(std::string_view raw) {
    string v(raw);
    for (char &ch : v) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (v == "上线" || v == "连接" || v == "connect" || v == "online" || v == "0") return 0;
    if (v == "断开" || v == "下线" || v == "disconnect" || v == "offline" || v == "1") return 1;
    return 2; // 消息 / 请求 / message / 2 / 默认
}

inline bool matchesErpcServiceAttr(std::string_view name) {
    return edk::attrs::matches_attr_name("eRPC服务", "erpc_service", name) ||
           edk::attrs::matches_attr_name("RPC服务", "RpcService", name);
}

inline bool matchesErpcMethodAttr(std::string_view name) {
    return edk::attrs::matches_attr_name("eRPC方法", "erpc_method", name) ||
           edk::attrs::matches_attr_name("RPC方法", "RpcMethod", name);
}

inline bool matchesErpcMiddlewareAttr(std::string_view name) {
    return edk::attrs::matches_attr_name("eRPC中间件", "erpc_middleware", name) ||
           edk::attrs::matches_attr_name("RPC中间件", "RpcMiddleware", name);
}

inline bool matchesErpcEventAttr(std::string_view name) {
    return edk::attrs::matches_attr_name("eRPC事件", "erpc_event", name) ||
           edk::attrs::matches_attr_name("RPC事件", "RpcEvent", name);
}

inline std::vector<AutoRpcSpec> collectAutoRpc(const program::ProgramModel &model,
                                               const projection::Input &input,
                                               std::optional<u32> exmlrpcLibIdx,
                                               RecordEmitter &records,
                                               std::vector<string> &warnings) {
    std::vector<AutoRpcSpec> specs;
    if (!input.extendedAttributes || !exmlrpcLibIdx) return specs;

    const u32 ctxType = ((*exmlrpcLibIdx + 1u) << 16) | 3u;

    struct SeenRpcOwner {
        u32 handlerId = 0;
        string handlerName;
    };
    std::map<string, SeenRpcOwner> globalMethods;
    std::vector<std::pair<string, string>> namedMwRefs; // (handlerName, prefix)
    std::set<std::pair<u32, string>> seenMw;

    auto requireHandlerTypes = [&](const program::Handler &h) {
        records.requireMethod(h.id);
        if (h.resultType == abi::kJsonDataType) {
            records.require(abi::kJsonDataType);
        } else if (edk::ids::KindByte(h.resultType) == 0x41u) {
            records.require(h.resultType);
            records.requireStructDesc(h.resultType);
            records.require(abi::kJsonDataType);
        }
        for (const auto &param : h.argumentVariables) {
            if (param.type == ctxType || records.recordType(param.type))
                records.require(param.type);
            if (edk::ids::KindByte(param.type) == 0x41u) {
                records.requireStructDesc(param.type);
                records.require(abi::kJsonDataType);
            } else if (param.type == abi::kJsonDataType) {
                records.require(abi::kJsonDataType);
            }
        }
    };

    auto isGlobalPrefixVal = [](const string &v) -> bool {
        return v.empty() || v == "*" || v == "真" || v == "true" || v == "TRUE" || v == "1";
    };

    // Collect assembly-level @eRPC服务 and @eRPC中间件 named handler references
    for (const auto &asmObj : model.assemblies) {
        if (asmObj.IsClass()) continue;
        string asmSvc;
        std::vector<string> asmMwNames;
        for (const auto *ea : input.extendedAttributes->FindForTarget(asmObj.id, 0)) {
            const string v = stripRouteAttrQuotes(ea->value);
            if (matchesErpcServiceAttr(ea->name)) {
                asmSvc = v;
            } else if (matchesErpcMiddlewareAttr(ea->name)) {
                if (!v.empty() && !isGlobalPrefixVal(v)) asmMwNames.push_back(v);
            }
        }
        for (const auto &mn : asmMwNames)
            namedMwRefs.emplace_back(mn, asmSvc);
    }

    for (const auto &h : model.handlers) {
        const auto *owner = model.FindAssembly(h.assembly);
        if (!owner || owner->IsClass()) continue;

        std::vector<string> methodAttrs;
        std::vector<string> mwAttrs;
        std::vector<int> eventKinds;

        auto scanHandlerAttrs = [&](u32 ownerId) {
            for (const auto *ea : input.extendedAttributes->FindForTarget(h.id, ownerId)) {
                const string val = stripRouteAttrQuotes(ea->value);
                if (matchesErpcMethodAttr(ea->name)) {
                    methodAttrs.push_back(val.empty() ? h.name : val);
                } else if (matchesErpcMiddlewareAttr(ea->name)) {
                    mwAttrs.push_back(val);
                } else if (matchesErpcEventAttr(ea->name)) {
                    const int ek = parseRpcEventKind(val);
                    if (!std::ranges::contains(eventKinds, ek)) eventKinds.push_back(ek);
                }
            }
        };
        scanHandlerAttrs(0);
        if (methodAttrs.empty() && mwAttrs.empty() && eventKinds.empty()) scanHandlerAttrs(h.assembly);

        string svcPrefix;
        for (const auto *ea : input.extendedAttributes->FindForTarget(owner->id, 0)) {
            if (matchesErpcServiceAttr(ea->name)) {
                svcPrefix = stripRouteAttrQuotes(ea->value);
                break;
            }
        }

        const bool hAsync = isAsyncHandler(h, input);
        const bool hFallible = isFallibleHandler(h, input);

        // 1) @eRPC事件 handler
        if (!eventKinds.empty()) {
            requireHandlerTypes(h);
            if (hFallible && !hAsync) records.require(abi::kErrorInfoDataType);
            specs.push_back(AutoRpcSpec{
                h.id, AutoRpcSpec::Kind::Event, {}, std::move(eventKinds), hAsync, hFallible});
        }

        // 2) Declared @eRPC中间件 handler (when handler has no @eRPC方法)
        if (methodAttrs.empty()) {
            if (!mwAttrs.empty()) {
                std::vector<string> prefixes;
                for (const auto &mv : mwAttrs) {
                    if (mv == "假" || mv == "false" || mv == "FALSE" || mv == "0") continue;
                    string pfx;
                    if (isGlobalPrefixVal(mv)) {
                        pfx = svcPrefix;
                    } else if (!svcPrefix.empty() && mv != svcPrefix &&
                               !mv.starts_with(svcPrefix + ".") && mv.find('.') == string::npos) {
                        pfx = mv;
                    } else {
                        pfx = mv;
                    }
                    if (seenMw.emplace(h.id, pfx).second) prefixes.push_back(std::move(pfx));
                }
                if (!prefixes.empty()) {
                    requireHandlerTypes(h);
                    if (hFallible && !hAsync) records.require(abi::kErrorInfoDataType);
                    specs.push_back(AutoRpcSpec{
                        h.id, AutoRpcSpec::Kind::Middleware, std::move(prefixes), {}, hAsync, hFallible});
                }
            }
            continue;
        }

        // 3) Declared @eRPC方法 handler
        std::set<string> localSeen;
        std::vector<string> finalMethods;
        for (const auto &rawM : methodAttrs) {
            const string fullName = joinRpcMethodName(svcPrefix, rawM);
            if (fullName.empty()) continue;
            if (!localSeen.insert(fullName).second) {
                warnings.push_back(std::format(
                    "警告：子程序“{}”(0x{:08X}) 重复绑定了 @eRPC方法 “{}”，已自动去重。",
                    h.name, h.id, fullName));
                continue;
            }
            if (const auto git = globalMethods.find(fullName); git != globalMethods.end()) {
                throw std::runtime_error(std::format(
                    "错误：@eRPC方法 冲突 — “{}”同时绑定到了子程序“{}”(0x{:08X}) 与“{}”(0x{:08X})。",
                    fullName, git->second.handlerName, git->second.handlerId, h.name, h.id));
            }
            globalMethods.emplace(fullName, SeenRpcOwner{h.id, h.name});
            finalMethods.push_back(fullName);
        }

        // Named middleware refs attached onto this @eRPC方法 handler
        for (const auto &mv : mwAttrs) {
            if (!mv.empty() && !isGlobalPrefixVal(mv)) {
                for (const auto &fm : finalMethods)
                    namedMwRefs.emplace_back(mv, fm);
            }
        }

        if (!finalMethods.empty()) {
            requireHandlerTypes(h);
            if (hFallible && !hAsync) records.require(abi::kErrorInfoDataType);
            specs.push_back(AutoRpcSpec{
                h.id, AutoRpcSpec::Kind::Method, std::move(finalMethods), {}, hAsync, hFallible});
        }
    }

    // Resolve named @eRPC中间件 references
    for (const auto &[mwName, mwPrefix] : namedMwRefs) {
        const program::Handler *target = nullptr;
        for (const auto &h : model.handlers) {
            const auto *owner = model.FindAssembly(h.assembly);
            if (!owner || owner->IsClass()) continue;
            if (h.name == mwName) {
                target = &h;
                break;
            }
        }
        if (!target) {
            warnings.push_back(std::format("警告：@eRPC中间件 引用的子程序“{}”不存在，已忽略。", mwName));
            continue;
        }
        if (!seenMw.emplace(target->id, mwPrefix).second) continue;
        requireHandlerTypes(*target);
        const bool mwAsync = isAsyncHandler(*target, input);
        const bool mwFallible = isFallibleHandler(*target, input);
        if (mwFallible && !mwAsync) records.require(abi::kErrorInfoDataType);
        specs.push_back(AutoRpcSpec{
            target->id, AutoRpcSpec::Kind::Middleware, {mwPrefix}, {}, mwAsync, mwFallible});
    }

    return specs;
}

inline void emitAutoRpcSection(std::ostringstream &out,
                               const std::vector<AutoRpcSpec> &specs,
                               u32 exmlrpcLibIdx,
                               const program::ProgramModel &model,
                               std::span<const abi::lib_info *const> libs,
                               const std::vector<const char *const *> &symbols,
                               RecordEmitter &records,
                               std::set<string> &commands,
                               std::set<std::pair<u32, u32>> &usedCommands,
                               std::set<u32> &usedLibraries) {
    if (specs.empty()) return;
    const bool is64 = records.target.is64Bit();
    const bool dynamicLink = records.target.isDynamic();
    constexpr u32 kExmlrpcOpCmd = 51u;
    constexpr u32 kKrnlnValCmd = 89u;
    constexpr u32 kKrnlnJsonParseCmd = 697u;
    constexpr u32 kKrnlnJsonFromStructDescCmd = 741u;
    constexpr u32 kKrnlnJsonToStructDescCmd = 742u;

    if (exmlrpcLibIdx >= libs.size() || !libs[exmlrpcLibIdx] ||
        libs[exmlrpcLibIdx]->m_nCmdCount <= static_cast<int>(kExmlrpcOpCmd))
        throw std::runtime_error("远程服务支持库（Exmlrpc）版本过低，缺少 _RPC运行(51) 声明式桥接槽位。");

    auto getCmdSymbol = [&](u32 libIdx, u32 cmdIdx) -> string {
        usedLibraries.insert(libIdx);
        usedCommands.emplace(libIdx, cmdIdx);
        if (dynamicLink) return {};
        if (libIdx >= symbols.size() || !symbols[libIdx])
            throw std::runtime_error(std::format("错误：支持库 {} 未提供静态库符号表", libIdx));
        const char *sym = symbols[libIdx][cmdIdx];
        if (reinterpret_cast<uintptr_t>(sym) < 0x10000 || !*sym)
            throw std::runtime_error(std::format("错误：支持库 {} 命令 {} 缺少静态符号", libIdx, cmdIdx));
        const string quoted = "\"" + llvmBytes(sym) + "\"";
        commands.insert(quoted);
        return quoted;
    };

    const string rpcOpSym = getCmdSymbol(exmlrpcLibIdx, kExmlrpcOpCmd);
    const char *ptrIntTy = is64 ? "i64" : "i32";
    const u32 ptrTag = is64 ? abi::sdt_uint64 : abi::sdt_uint32;
    const u32 ctxType = ((exmlrpcLibIdx + 1u) << 16) | 3u;

    auto emitLibCall = [&](std::ostringstream &fn, u32 libIdx, u32 cmdIdx, const string &sym,
                           const string &retPtr, int argc, const string &bufPtr) {
        if (dynamicLink) {
            fn << "  call void @easy_dyn_call_lib_cmd(i32 " << libIdx << ", i32 " << cmdIdx
               << ", ptr " << retPtr << ", i32 " << argc << ", ptr " << bufPtr << ")\n";
        } else {
            fn << "  call void @" << sym << "(ptr " << retPtr << ", i32 " << argc << ", ptr " << bufPtr << ")\n";
        }
    };

    // 独立整数与布尔解析辅助（不依赖 enet/auto_routes.inc）
    out << R"IR(
define internal i64 @easy_rpc_parse_i64(ptr %s) {
entry:
  %nil = icmp eq ptr %s, null
  br i1 %nil, label %zero, label %ws
zero:
  ret i64 0
ws:
  %p0 = phi ptr [ %s, %entry ], [ %p0n, %ws_next ]
  %c0 = load i8, ptr %p0, align 1
  %is_sp = icmp eq i8 %c0, 32
  %is_tb = icmp eq i8 %c0, 9
  %is_ws = or i1 %is_sp, %is_tb
  br i1 %is_ws, label %ws_next, label %sign
ws_next:
  %p0n = getelementptr i8, ptr %p0, i32 1
  br label %ws
sign:
  %is_neg = icmp eq i8 %c0, 45
  %is_pos = icmp eq i8 %c0, 43
  %has_sgn = or i1 %is_neg, %is_pos
  %p1 = getelementptr i8, ptr %p0, i32 1
  %p_start = select i1 %has_sgn, ptr %p1, ptr %p0
  br label %loop
loop:
  %cur = phi ptr [ %p_start, %sign ], [ %next, %digit ]
  %acc = phi i64 [ 0, %sign ], [ %acc2, %digit ]
  %ch = load i8, ptr %cur, align 1
  %ge0 = icmp uge i8 %ch, 48
  %le9 = icmp ule i8 %ch, 57
  %is_d = and i1 %ge0, %le9
  br i1 %is_d, label %digit, label %done
digit:
  %d8 = sub i8 %ch, 48
  %d64 = zext i8 %d8 to i64
  %acc10 = mul i64 %acc, 10
  %acc2 = add i64 %acc10, %d64
  %next = getelementptr i8, ptr %cur, i32 1
  br label %loop
done:
  %negv = sub i64 0, %acc
  %res = select i1 %is_neg, i64 %negv, i64 %acc
  ret i64 %res
}
define internal i32 @easy_rpc_parse_bool(ptr %s) {
entry:
  %nil = icmp eq ptr %s, null
  br i1 %nil, label %ret0, label %chk
chk:
  %c0 = load i8, ptr %s, align 1
  %is_1 = icmp eq i8 %c0, 49
  %is_t = icmp eq i8 %c0, 116
  %is_T = icmp eq i8 %c0, 84
  %is_zh = icmp eq i8 %c0, -25
  %a1 = or i1 %is_1, %is_t
  %a2 = or i1 %is_T, %is_zh
  %ok = or i1 %a1, %a2
  %res = select i1 %ok, i32 1, i32 0
  ret i32 %res
ret0:
  ret i32 0
}
)IR";

    std::ostringstream strConsts;
    size_t strSeq = 0;
    auto makeCstrGlobal = [&](const string &val) -> string {
        string z = val;
        z.push_back('\0');
        const string name = std::format("@easy_rpc_str_{}", strSeq++);
        strConsts << name << " = private unnamed_addr constant [" << z.size()
                  << " x i8] c\"" << llvmBytes(z) << "\"\n";
        return name;
    };

    std::ostringstream regBody;
    regBody << "define internal void @easy_register_auto_rpc() {\nentry:\n"
            << "  %rbuf = alloca [4 x %MDATA_INF], align 8\n"
            << "  %rret = alloca %MDATA_INF, align 8\n";

    for (size_t si = 0; si < specs.size(); ++si) {
        const auto &sp = specs[si];
        const auto *h = model.FindHandler(sp.handlerId);
        if (!h) continue;
        const string thunkName = std::format("@easy_rpc_thunk_{:08X}_{}", sp.handlerId, si);
        const bool isMw = (sp.kind == AutoRpcSpec::Kind::Middleware);
        const bool isEvent = (sp.kind == AutoRpcSpec::Kind::Event);

        std::ostringstream fn;
        fn << "define internal i64 " << thunkName << "(i64 %ctx_id) {\nentry:\n";

        string callArgs;
        std::vector<string> freeTextVars;
        std::vector<std::pair<u32, string>> releaseRecSlots;

        for (size_t pi = 0; pi < h->argumentVariables.size(); ++pi) {
            const auto &p = h->argumentVariables[pi];
            const string pfx = std::format("p{}_", pi);
            if (!callArgs.empty()) callArgs += ", ";

            // 1) Auto-inject RPC上下文 (op = 7)
            if (p.type == ctxType) {
                fn << "  %" << pfx << "buf = alloca [2 x %MDATA_INF], align 8\n"
                   << "  %" << pfx << "ret = alloca %MDATA_INF, align 8\n"
                   << "  store [2 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "buf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "ret, align 1\n"
                   << "  store i32 7, ptr %" << pfx << "buf, align 1\n"
                   << "  %" << pfx << "t0 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << pfx << "t0, align 1\n"
                   << "  %" << pfx << "a1 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 1\n"
                   << "  store i64 %ctx_id, ptr %" << pfx << "a1, align 1\n"
                   << "  %" << pfx << "t1 = getelementptr %MDATA_INF, ptr %" << pfx << "a1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %" << pfx << "t1, align 1\n";
                emitLibCall(fn, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%" + pfx + "ret", 2, "%" + pfx + "buf");
                fn << "  %" << pfx << "hdl = load " << ptrIntTy << ", ptr %" << pfx << "ret, align 1\n"
                   << "  %" << pfx << "obj = call ptr @krnl_MMalloc(i32 " << records.target.pointerBytes() << ")\n"
                   << "  store " << ptrIntTy << " %" << pfx << "hdl, ptr %" << pfx << "obj, align 1\n"
                   << "  %" << pfx << "slot = alloca ptr, align 8\n"
                   << "  store ptr %" << pfx << "obj, ptr %" << pfx << "slot, align 1\n";
                callArgs += "ptr %" + pfx + "slot";
                releaseRecSlots.emplace_back(ctxType, "%" + pfx + "slot");
                if (p.flags & 4) callArgs += ", i32 1";
                continue;
            }

            // 2) Binary raw payload (op = 6)
            if (p.type == abi::sdt_bin) {
                fn << "  %" << pfx << "buf = alloca [2 x %MDATA_INF], align 8\n"
                   << "  %" << pfx << "ret = alloca %MDATA_INF, align 8\n"
                   << "  store [2 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "buf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "ret, align 1\n"
                   << "  store i32 6, ptr %" << pfx << "buf, align 1\n"
                   << "  %" << pfx << "t0 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << pfx << "t0, align 1\n"
                   << "  %" << pfx << "a1 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 1\n"
                   << "  store i64 %ctx_id, ptr %" << pfx << "a1, align 1\n"
                   << "  %" << pfx << "t1 = getelementptr %MDATA_INF, ptr %" << pfx << "a1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %" << pfx << "t1, align 1\n";
                emitLibCall(fn, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%" + pfx + "ret", 2, "%" + pfx + "buf");
                fn << "  %" << pfx << "bin = load ptr, ptr %" << pfx << "ret, align 1\n"
                   << "  %" << pfx << "slot = alloca ptr, align 8\n"
                   << "  store ptr %" << pfx << "bin, ptr %" << pfx << "slot, align 1\n";
                callArgs += "ptr %" + pfx + "slot";
                freeTextVars.push_back("%" + pfx + "bin");
                if (p.flags & 4) callArgs += ", i32 1";
                continue;
            }

            // 3) JSON / Custom struct -> op = 5 (ctx_get_param_json_text); Scalar -> op = 4 (ctx_get_param_text)
            const bool isJsonOrStruct = (p.type == abi::kJsonDataType || edk::ids::KindByte(p.type) == 0x41u);
            const int getOp = isJsonOrStruct ? 5 : 4;
            const string keyGlobal = makeCstrGlobal(p.name);
            fn << "  %" << pfx << "buf = alloca [3 x %MDATA_INF], align 8\n"
               << "  %" << pfx << "ret = alloca %MDATA_INF, align 8\n"
               << "  store [3 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "buf, align 1\n"
               << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "ret, align 1\n"
               << "  store i32 " << getOp << ", ptr %" << pfx << "buf, align 1\n"
               << "  %" << pfx << "t0 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << pfx << "t0, align 1\n"
               << "  %" << pfx << "a1 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 1\n"
               << "  store i64 %ctx_id, ptr %" << pfx << "a1, align 1\n"
               << "  %" << pfx << "t1 = getelementptr %MDATA_INF, ptr %" << pfx << "a1, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %" << pfx << "t1, align 1\n"
               << "  %" << pfx << "a2 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 2\n"
               << "  store ptr " << keyGlobal << ", ptr %" << pfx << "a2, align 1\n"
               << "  %" << pfx << "t2 = getelementptr %MDATA_INF, ptr %" << pfx << "a2, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << pfx << "t2, align 1\n";
            emitLibCall(fn, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%" + pfx + "ret", 3, "%" + pfx + "buf");
            fn << "  %" << pfx << "raw = load ptr, ptr %" << pfx << "ret, align 1\n";
            freeTextVars.push_back("%" + pfx + "raw");

            if (p.type == abi::sdt_text) {
                fn << "  %" << pfx << "slot = alloca ptr, align 8\n"
                   << "  store ptr %" << pfx << "raw, ptr %" << pfx << "slot, align 1\n";
                callArgs += "ptr %" + pfx + "slot";
            } else if (p.type == abi::sdt_bool) {
                fn << "  %" << pfx << "b = call i32 @easy_rpc_parse_bool(ptr %" << pfx << "raw)\n";
                if (p.flags & 2) {
                    fn << "  %" << pfx << "bs = alloca i32, align 4\n"
                       << "  store i32 %" << pfx << "b, ptr %" << pfx << "bs, align 4\n";
                    callArgs += "ptr %" + pfx + "bs";
                } else {
                    callArgs += "i32 %" + pfx + "b";
                }
            } else if (p.type == abi::sdt_double || p.type == abi::sdt_float) {
                const string valSym = getCmdSymbol(0u, kKrnlnValCmd);
                fn << "  %" << pfx << "vbuf = alloca [1 x %MDATA_INF], align 8\n"
                   << "  %" << pfx << "vret = alloca %MDATA_INF, align 8\n"
                   << "  store [1 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "vbuf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "vret, align 1\n"
                   << "  store ptr %" << pfx << "raw, ptr %" << pfx << "vbuf, align 1\n"
                   << "  %" << pfx << "vt0 = getelementptr %MDATA_INF, ptr %" << pfx << "vbuf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << pfx << "vt0, align 1\n";
                emitLibCall(fn, 0u, kKrnlnValCmd, valSym, "%" + pfx + "vret", 1, "%" + pfx + "vbuf");
                fn << "  %" << pfx << "dbl = load double, ptr %" << pfx << "vret, align 1\n";
                if (p.type == abi::sdt_float) {
                    fn << "  %" << pfx << "flt = fptrunc double %" << pfx << "dbl to float\n";
                    callArgs += "float %" + pfx + "flt";
                } else {
                    callArgs += "double %" + pfx + "dbl";
                }
            } else if (isJsonOrStruct) {
                const string parseSym = getCmdSymbol(0u, kKrnlnJsonParseCmd);
                fn << "  %" << pfx << "jslot = alloca ptr, align 8\n"
                   << "  store ptr null, ptr %" << pfx << "jslot, align 1\n"
                   << "  call void @" << recordOp("new", abi::kJsonDataType) << "(ptr %" << pfx << "jslot)\n"
                   << "  %" << pfx << "jobj = load ptr, ptr %" << pfx << "jslot, align 1\n"
                   << "  %" << pfx << "pbuf = alloca [2 x %MDATA_INF], align 8\n"
                   << "  %" << pfx << "pret = alloca %MDATA_INF, align 8\n"
                   << "  store [2 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "pbuf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "pret, align 1\n"
                   << "  store ptr %" << pfx << "jobj, ptr %" << pfx << "pbuf, align 1\n"
                   << "  %" << pfx << "pt0 = getelementptr %MDATA_INF, ptr %" << pfx << "pbuf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::kJsonDataType) << ", ptr %" << pfx << "pt0, align 1\n"
                   << "  %" << pfx << "pa1 = getelementptr %MDATA_INF, ptr %" << pfx << "pbuf, i32 1\n"
                   << "  store ptr %" << pfx << "raw, ptr %" << pfx << "pa1, align 1\n"
                   << "  %" << pfx << "pt1 = getelementptr %MDATA_INF, ptr %" << pfx << "pa1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << pfx << "pt1, align 1\n";
                emitLibCall(fn, 0u, kKrnlnJsonParseCmd, parseSym, "%" + pfx + "pret", 2, "%" + pfx + "pbuf");
                releaseRecSlots.emplace_back(abi::kJsonDataType, "%" + pfx + "jslot");
                if (p.type == abi::kJsonDataType) {
                    callArgs += "ptr %" + pfx + "jslot";
                } else {
                    const string toStructSym = getCmdSymbol(0u, kKrnlnJsonToStructDescCmd);
                    const string descGlobal = records.requireStructDesc(p.type);
                    fn << "  %" << pfx << "stslot = alloca ptr, align 8\n"
                       << "  store ptr null, ptr %" << pfx << "stslot, align 1\n"
                       << "  call void @" << recordOp("new", p.type) << "(ptr %" << pfx << "stslot)\n"
                       << "  %" << pfx << "stobj = load ptr, ptr %" << pfx << "stslot, align 1\n"
                       << "  %" << pfx << "sbuf = alloca [3 x %MDATA_INF], align 8\n"
                       << "  %" << pfx << "sret = alloca %MDATA_INF, align 8\n"
                       << "  store [3 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "sbuf, align 1\n"
                       << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "sret, align 1\n"
                       << "  store ptr %" << pfx << "jobj, ptr %" << pfx << "sbuf, align 1\n"
                       << "  %" << pfx << "st0 = getelementptr %MDATA_INF, ptr %" << pfx << "sbuf, i32 0, i32 1\n"
                       << "  store i32 " << static_cast<int>(abi::kJsonDataType) << ", ptr %" << pfx << "st0, align 1\n"
                       << "  %" << pfx << "sa1 = getelementptr %MDATA_INF, ptr %" << pfx << "sbuf, i32 1\n"
                       << "  %" << pfx << "desc_i = ptrtoint ptr " << descGlobal << " to " << ptrIntTy << "\n"
                       << "  store " << ptrIntTy << " %" << pfx << "desc_i, ptr %" << pfx << "sa1, align 1\n"
                       << "  %" << pfx << "st1 = getelementptr %MDATA_INF, ptr %" << pfx << "sa1, i32 0, i32 1\n"
                       << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << pfx << "st1, align 1\n"
                       << "  %" << pfx << "sa2 = getelementptr %MDATA_INF, ptr %" << pfx << "sbuf, i32 2\n"
                       << "  %" << pfx << "st_i = ptrtoint ptr %" << pfx << "stobj to " << ptrIntTy << "\n"
                       << "  store " << ptrIntTy << " %" << pfx << "st_i, ptr %" << pfx << "sa2, align 1\n"
                       << "  %" << pfx << "st2 = getelementptr %MDATA_INF, ptr %" << pfx << "sa2, i32 0, i32 1\n"
                       << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << pfx << "st2, align 1\n";
                    emitLibCall(fn, 0u, kKrnlnJsonToStructDescCmd, toStructSym, "%" + pfx + "sret", 3, "%" + pfx + "sbuf");
                    releaseRecSlots.emplace_back(p.type, "%" + pfx + "stslot");
                    callArgs += "ptr %" + pfx + "stslot";
                }
            } else {
                const string irTy = records.scalarType(p.type);
                fn << "  %" << pfx << "i64 = call i64 @easy_rpc_parse_i64(ptr %" << pfx << "raw)\n";
                string valIr = "%" + pfx + "i64";
                if (irTy != "i64") {
                    fn << "  %" << pfx << "iv = trunc i64 %" << pfx << "i64 to " << irTy << "\n";
                    valIr = "%" + pfx + "iv";
                }
                if (p.flags & 2) {
                    fn << "  %" << pfx << "is = alloca " << irTy << ", align 8\n"
                       << "  store " << irTy << " " << valIr << ", ptr %" << pfx << "is, align 1\n";
                    callArgs += "ptr %" + pfx + "is";
                } else {
                    callArgs += irTy + " " + valIr;
                }
            }
            if (p.flags & 4) callArgs += ", i32 1";
        }

        // Sync @可错误 trailing error slot
        const bool syncFallible = !sp.isAsync && sp.isFallible;
        if (syncFallible) {
            fn << "  %rpc_err = alloca " << recordName(abi::kErrorInfoDataType) << ", align 8\n"
               << "  store " << recordName(abi::kErrorInfoDataType) << " zeroinitializer, ptr %rpc_err, align 1\n";
            if (!callArgs.empty()) callArgs += ", ";
            callArgs += "ptr %rpc_err";
        }

        auto emitSyncFallibleGuard = [&](const string &okLbl) {
            if (!syncFallible) return;
            fn << "  %rpc_ecode = load i32, ptr %rpc_err, align 1\n"
               << "  %rpc_failed = icmp ne i32 %rpc_ecode, 0\n"
               << "  br i1 %rpc_failed, label %rpc_err_reply, label %" << okLbl << "\n"
               << "rpc_err_reply:\n"
               << "  %rpc_msg_gep = getelementptr " << recordName(abi::kErrorInfoDataType) << ", ptr %rpc_err, i32 0, i32 1\n"
               << "  %rpc_msg_ptr = load ptr, ptr %rpc_msg_gep, align 1\n"
               << "  %rpc_src_gep = getelementptr " << recordName(abi::kErrorInfoDataType) << ", ptr %rpc_err, i32 0, i32 2\n"
               << "  %rpc_src_ptr = load ptr, ptr %rpc_src_gep, align 1\n"
               << "  %rpc_trace_gep = getelementptr " << recordName(abi::kErrorInfoDataType) << ", ptr %rpc_err, i32 0, i32 3\n"
               << "  %rpc_trace_ptr = load ptr, ptr %rpc_trace_gep, align 1\n"
               << "  %rpc_msg_nil = icmp eq ptr %rpc_msg_ptr, null\n"
               << "  %rpc_msg_safe = select i1 %rpc_msg_nil, ptr @easy_empty_text, ptr %rpc_msg_ptr\n"
               << "  %rpc_trace_nil = icmp eq ptr %rpc_trace_ptr, null\n"
               << "  %rpc_trace_safe = select i1 %rpc_trace_nil, ptr @easy_empty_text, ptr %rpc_trace_ptr\n"
               << "  %ebuf = alloca [6 x %MDATA_INF], align 8\n"
               << "  %eret = alloca %MDATA_INF, align 8\n"
               << "  store [6 x %MDATA_INF] zeroinitializer, ptr %ebuf, align 1\n"
               << "  store %MDATA_INF zeroinitializer, ptr %eret, align 1\n"
               << "  store i32 10, ptr %ebuf, align 1\n"
               << "  %et0 = getelementptr %MDATA_INF, ptr %ebuf, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %et0, align 1\n"
               << "  %ea1 = getelementptr %MDATA_INF, ptr %ebuf, i32 1\n"
               << "  store i64 %ctx_id, ptr %ea1, align 1\n"
               << "  %et1 = getelementptr %MDATA_INF, ptr %ea1, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %et1, align 1\n"
               << "  %ea2 = getelementptr %MDATA_INF, ptr %ebuf, i32 2\n"
               << "  store i32 %rpc_ecode, ptr %ea2, align 1\n"
               << "  %et2 = getelementptr %MDATA_INF, ptr %ea2, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %et2, align 1\n"
               << "  %ea3 = getelementptr %MDATA_INF, ptr %ebuf, i32 3\n"
               << "  store ptr %rpc_msg_safe, ptr %ea3, align 1\n"
               << "  %et3 = getelementptr %MDATA_INF, ptr %ea3, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %et3, align 1\n"
               << "  %ea4 = getelementptr %MDATA_INF, ptr %ebuf, i32 4\n"
               << "  store i32 " << (isMw ? 1 : 0) << ", ptr %ea4, align 1\n"
               << "  %et4 = getelementptr %MDATA_INF, ptr %ea4, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %et4, align 1\n"
               << "  %ea5 = getelementptr %MDATA_INF, ptr %ebuf, i32 5\n"
               << "  store ptr %rpc_trace_safe, ptr %ea5, align 1\n"
               << "  %et5 = getelementptr %MDATA_INF, ptr %ea5, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %et5, align 1\n";
            emitLibCall(fn, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%eret", 6, "%ebuf");
            fn << "  call void @krnl_MFree(ptr %rpc_msg_ptr)\n"
               << "  call void @krnl_MFree(ptr %rpc_src_ptr)\n"
               << "  call void @krnl_MFree(ptr %rpc_trace_ptr)\n"
               << "  br label %rpc_cleanup\n"
               << okLbl << ":\n";
        };

        const char *handlerCc = records.handlerCallingConvention(*h);
        callArgs = records.decorateHandlerArgs(*h, callArgs);
        if (sp.isAsync) {
            fn << "  %tid = call " << handlerCc << "i64 @" << scalarName(sp.handlerId)
               << "(" << callArgs << ")\n";
        } else if (isMw) {
            if (h->resultType == abi::sdt_bool) {
                fn << "  %mw_ok = call " << handlerCc << "i32 @" << scalarName(sp.handlerId)
                   << "(" << callArgs << ")\n";
                emitSyncFallibleGuard("mw_ok_chk");
                fn << "  %mw_stop = icmp eq i32 %mw_ok, 0\n"
                   << "  br i1 %mw_stop, label %mw_abort, label %mw_done\n"
                   << "mw_abort:\n"
                   << "  %abuf = alloca [2 x %MDATA_INF], align 8\n"
                   << "  %aret = alloca %MDATA_INF, align 8\n"
                   << "  store [2 x %MDATA_INF] zeroinitializer, ptr %abuf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %aret, align 1\n"
                   << "  store i32 9, ptr %abuf, align 1\n"
                   << "  %at0 = getelementptr %MDATA_INF, ptr %abuf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %at0, align 1\n"
                   << "  %aa1 = getelementptr %MDATA_INF, ptr %abuf, i32 1\n"
                   << "  store i64 %ctx_id, ptr %aa1, align 1\n"
                   << "  %at1 = getelementptr %MDATA_INF, ptr %aa1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %at1, align 1\n";
                emitLibCall(fn, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%aret", 2, "%abuf");
                fn << "  br label %mw_done\n"
                   << "mw_done:\n";
            } else if (h->resultType) {
                const string retTy = records.userReturnType(h->resultType);
                fn << "  %mw_ign = call " << handlerCc << retTy << " @" << scalarName(sp.handlerId)
                   << "(" << callArgs << ")\n";
                emitSyncFallibleGuard("mw_ret_free");
                if (ScalarMethod::ownedType(h->resultType)) {
                    fn << "  call void @krnl_MFree(ptr %mw_ign)\n";
                } else if (records.recordType(h->resultType)) {
                    fn << "  %mwrslot = alloca ptr, align 8\n"
                       << "  store ptr %mw_ign, ptr %mwrslot, align 1\n"
                       << "  call void @" << recordOp("release", h->resultType) << "(ptr %mwrslot)\n";
                }
            } else {
                fn << "  call " << handlerCc << "void @" << scalarName(sp.handlerId)
                   << "(" << callArgs << ")\n";
                emitSyncFallibleGuard("mw_void_ok");
            }
        } else if (h->resultType) {
            const string retTy = records.userReturnType(h->resultType);
            fn << "  %hres = call " << handlerCc << retTy << " @" << scalarName(sp.handlerId)
               << "(" << callArgs << ")\n";
            emitSyncFallibleGuard("rpc_ok_write");
            const bool retIsCustomStruct = (edk::ids::KindByte(h->resultType) == 0x41u);
            if (retIsCustomStruct) {
                // Serialize custom struct return value into JSON via krnln 741 (_从结构描述)
                const string fromStructSym = getCmdSymbol(0u, kKrnlnJsonFromStructDescCmd);
                const string descGlobal = records.requireStructDesc(h->resultType);
                fn << "  %rjslot = alloca ptr, align 8\n"
                   << "  store ptr null, ptr %rjslot, align 1\n"
                   << "  call void @" << recordOp("new", abi::kJsonDataType) << "(ptr %rjslot)\n"
                   << "  %rjobj = load ptr, ptr %rjslot, align 1\n"
                   << "  %rsbuf = alloca [3 x %MDATA_INF], align 8\n"
                   << "  %rsret = alloca %MDATA_INF, align 8\n"
                   << "  store [3 x %MDATA_INF] zeroinitializer, ptr %rsbuf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %rsret, align 1\n"
                   << "  store ptr %rjobj, ptr %rsbuf, align 1\n"
                   << "  %rst0 = getelementptr %MDATA_INF, ptr %rsbuf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::kJsonDataType) << ", ptr %rst0, align 1\n"
                   << "  %rsa1 = getelementptr %MDATA_INF, ptr %rsbuf, i32 1\n"
                   << "  %rdesc_i = ptrtoint ptr " << descGlobal << " to " << ptrIntTy << "\n"
                   << "  store " << ptrIntTy << " %rdesc_i, ptr %rsa1, align 1\n"
                   << "  %rst1 = getelementptr %MDATA_INF, ptr %rsa1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %rst1, align 1\n"
                   << "  %rsa2 = getelementptr %MDATA_INF, ptr %rsbuf, i32 2\n"
                   << "  %rst_i = ptrtoint ptr %hres to " << ptrIntTy << "\n"
                   << "  store " << ptrIntTy << " %rst_i, ptr %rsa2, align 1\n"
                   << "  %rst2 = getelementptr %MDATA_INF, ptr %rsa2, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %rst2, align 1\n";
                emitLibCall(fn, 0u, kKrnlnJsonFromStructDescCmd, fromStructSym, "%rsret", 3, "%rsbuf");
                fn << "  %wbuf = alloca [4 x %MDATA_INF], align 8\n"
                   << "  %wret = alloca %MDATA_INF, align 8\n"
                   << "  store [4 x %MDATA_INF] zeroinitializer, ptr %wbuf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %wret, align 1\n"
                   << "  store i32 8, ptr %wbuf, align 1\n"
                   << "  %wt0 = getelementptr %MDATA_INF, ptr %wbuf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %wt0, align 1\n"
                   << "  %wa1 = getelementptr %MDATA_INF, ptr %wbuf, i32 1\n"
                   << "  store i64 %ctx_id, ptr %wa1, align 1\n"
                   << "  %wt1 = getelementptr %MDATA_INF, ptr %wa1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %wt1, align 1\n"
                   << "  %wa2 = getelementptr %MDATA_INF, ptr %wbuf, i32 2\n"
                   << "  store ptr %rjobj, ptr %wa2, align 1\n"
                   << "  %wt2 = getelementptr %MDATA_INF, ptr %wa2, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::kJsonDataType) << ", ptr %wt2, align 1\n"
                   << "  %wa3 = getelementptr %MDATA_INF, ptr %wbuf, i32 3\n"
                   << "  store i32 " << (isEvent ? 1 : 0) << ", ptr %wa3, align 1\n"
                   << "  %wt3 = getelementptr %MDATA_INF, ptr %wa3, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %wt3, align 1\n";
                emitLibCall(fn, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%wret", 4, "%wbuf");
                fn << "  call void @" << recordOp("release", abi::kJsonDataType) << "(ptr %rjslot)\n"
                   << "  %hrslot = alloca ptr, align 8\n"
                   << "  store ptr %hres, ptr %hrslot, align 1\n"
                   << "  call void @" << recordOp("release", h->resultType) << "(ptr %hrslot)\n";
            } else {
                fn << "  %wbuf = alloca [4 x %MDATA_INF], align 8\n"
                   << "  %wret = alloca %MDATA_INF, align 8\n"
                   << "  store [4 x %MDATA_INF] zeroinitializer, ptr %wbuf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %wret, align 1\n"
                   << "  store i32 8, ptr %wbuf, align 1\n"
                   << "  %wt0 = getelementptr %MDATA_INF, ptr %wbuf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %wt0, align 1\n"
                   << "  %wa1 = getelementptr %MDATA_INF, ptr %wbuf, i32 1\n"
                   << "  store i64 %ctx_id, ptr %wa1, align 1\n"
                   << "  %wt1 = getelementptr %MDATA_INF, ptr %wa1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %wt1, align 1\n"
                   << "  %wa2 = getelementptr %MDATA_INF, ptr %wbuf, i32 2\n";
                if (h->resultType == abi::sdt_all) {
                    fn << "  call void @easy_store_any(ptr %wa2, %easy_any %hres)\n";
                } else {
                    fn << "  store " << retTy << " %hres, ptr %wa2, align 1\n"
                       << "  %wt2 = getelementptr %MDATA_INF, ptr %wa2, i32 0, i32 1\n"
                       << "  store i32 " << static_cast<int>(h->resultType) << ", ptr %wt2, align 1\n";
                }
                fn << "  %wa3 = getelementptr %MDATA_INF, ptr %wbuf, i32 3\n"
                   << "  store i32 " << (isEvent ? 1 : 0) << ", ptr %wa3, align 1\n"
                   << "  %wt3 = getelementptr %MDATA_INF, ptr %wa3, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %wt3, align 1\n";
                emitLibCall(fn, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%wret", 4, "%wbuf");
                if (ScalarMethod::ownedType(h->resultType)) {
                    fn << "  call void @krnl_MFree(ptr %hres)\n";
                } else if (records.recordType(h->resultType)) {
                    fn << "  %hrslot = alloca ptr, align 8\n"
                       << "  store ptr %hres, ptr %hrslot, align 1\n"
                       << "  call void @" << recordOp("release", h->resultType) << "(ptr %hrslot)\n";
                }
            }
        } else {
            fn << "  call " << handlerCc << "void @" << scalarName(sp.handlerId)
               << "(" << callArgs << ")\n";
            emitSyncFallibleGuard("rpc_void_ok");
        }

        if (syncFallible) {
            fn << "  br label %rpc_cleanup\nrpc_cleanup:\n";
        }
        for (const auto &[recTy, slotPtr] : releaseRecSlots)
            fn << "  call void @" << recordOp("release", recTy) << "(ptr " << slotPtr << ")\n";
        for (const auto &rawPtr : freeTextVars)
            fn << "  call void @krnl_MFree(ptr " << rawPtr << ")\n";
        fn << (sp.isAsync ? "  ret i64 %tid\n}\n" : "  ret i64 0\n}\n");
        out << fn.str();

        // Emit startup registration call(s)
        if (sp.kind == AutoRpcSpec::Kind::Event) {
            for (size_t ei = 0; ei < sp.eventKinds.size(); ++ei) {
                const string rp = std::format("re{}_{}_", si, ei);
                regBody << "  store [4 x %MDATA_INF] zeroinitializer, ptr %rbuf, align 1\n"
                        << "  store %MDATA_INF zeroinitializer, ptr %rret, align 1\n"
                        << "  store i32 3, ptr %rbuf, align 1\n"
                        << "  %" << rp << "t0 = getelementptr %MDATA_INF, ptr %rbuf, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t0, align 1\n"
                        << "  %" << rp << "a1 = getelementptr %MDATA_INF, ptr %rbuf, i32 1\n"
                        << "  store i32 " << sp.eventKinds[ei] << ", ptr %" << rp << "a1, align 1\n"
                        << "  %" << rp << "t1 = getelementptr %MDATA_INF, ptr %" << rp << "a1, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t1, align 1\n"
                        << "  %" << rp << "a2 = getelementptr %MDATA_INF, ptr %rbuf, i32 2\n"
                        << "  %" << rp << "th = ptrtoint ptr " << thunkName << " to " << ptrIntTy << "\n"
                        << "  store " << ptrIntTy << " %" << rp << "th, ptr %" << rp << "a2, align 1\n"
                        << "  %" << rp << "t2 = getelementptr %MDATA_INF, ptr %" << rp << "a2, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << rp << "t2, align 1\n"
                        << "  %" << rp << "a3 = getelementptr %MDATA_INF, ptr %rbuf, i32 3\n"
                        << "  store i32 " << (sp.isAsync ? 1 : 0) << ", ptr %" << rp << "a3, align 1\n"
                        << "  %" << rp << "t3 = getelementptr %MDATA_INF, ptr %" << rp << "a3, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t3, align 1\n";
                emitLibCall(regBody, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%rret", 4, "%rbuf");
            }
        } else {
            const int regOp = isMw ? 2 : 1;
            for (size_t ki = 0; ki < sp.keys.size(); ++ki) {
                const string rp = std::format("rk{}_{}_", si, ki);
                const string kGlobal = makeCstrGlobal(sp.keys[ki]);
                regBody << "  store [4 x %MDATA_INF] zeroinitializer, ptr %rbuf, align 1\n"
                        << "  store %MDATA_INF zeroinitializer, ptr %rret, align 1\n"
                        << "  store i32 " << regOp << ", ptr %rbuf, align 1\n"
                        << "  %" << rp << "t0 = getelementptr %MDATA_INF, ptr %rbuf, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t0, align 1\n"
                        << "  %" << rp << "a1 = getelementptr %MDATA_INF, ptr %rbuf, i32 1\n"
                        << "  store ptr " << kGlobal << ", ptr %" << rp << "a1, align 1\n"
                        << "  %" << rp << "t1 = getelementptr %MDATA_INF, ptr %" << rp << "a1, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << rp << "t1, align 1\n"
                        << "  %" << rp << "a2 = getelementptr %MDATA_INF, ptr %rbuf, i32 2\n"
                        << "  %" << rp << "th = ptrtoint ptr " << thunkName << " to " << ptrIntTy << "\n"
                        << "  store " << ptrIntTy << " %" << rp << "th, ptr %" << rp << "a2, align 1\n"
                        << "  %" << rp << "t2 = getelementptr %MDATA_INF, ptr %" << rp << "a2, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << rp << "t2, align 1\n"
                        << "  %" << rp << "a3 = getelementptr %MDATA_INF, ptr %rbuf, i32 3\n"
                        << "  store i32 " << (sp.isAsync ? 1 : 0) << ", ptr %" << rp << "a3, align 1\n"
                        << "  %" << rp << "t3 = getelementptr %MDATA_INF, ptr %" << rp << "a3, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t3, align 1\n";
                emitLibCall(regBody, exmlrpcLibIdx, kExmlrpcOpCmd, rpcOpSym, "%rret", 4, "%rbuf");
            }
        }
    }

    regBody << "  ret void\n}\n";
    out << strConsts.str() << regBody.str();
}
