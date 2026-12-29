// Included inside easyc::codegen::llvm_ir in module.cpp.
// 自动路由收集、参数自动绑定 Thunk（@路径参数/@查询参数/@请求头/@Cookie/@请求体/JSON/结构体/HTTP请求/HTTP响应）
// 以及启动期自动路由注册（调用 互联网支持库 internet v3.0 隐藏槽位 92「_路由运行」）。

struct AutoRouteBinding {
    string method;
    string path;
};

struct AutoRouteSpec {
    u32 handlerId = 0;
    std::vector<AutoRouteBinding> bindings;
    string tags;
    bool isAsync = false;
    bool isMiddleware = false;
    bool isFallible = false;
};

inline string stripRouteAttrQuotes(std::string_view raw) {
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.front()))) raw.remove_prefix(1);
    while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.remove_suffix(1);
    if (raw.size() >= 2 && ((raw.front() == '"' && raw.back() == '"') || (raw.front() == '\'' && raw.back() == '\''))) {
        raw.remove_prefix(1);
        raw.remove_suffix(1);
    } else if (raw.size() >= 6 && raw.starts_with("\xE2\x80\x9C") && raw.ends_with("\xE2\x80\x9D")) {
        raw.remove_prefix(3);
        raw.remove_suffix(3);
    }
    return string(raw);
}

inline string joinRoutePaths(std::string_view prefix, std::string_view path) {
    string p1(prefix), p2(path);
    while (!p1.empty() && p1.back() == '/') p1.pop_back();
    if (p2.empty()) p2 = "/";
    if (p2.front() != '/') p2.insert(p2.begin(), '/');
    if (p1.empty()) return p2;
    if (p1.front() != '/') p1.insert(p1.begin(), '/');
    return p1 + p2;
}

inline string normalizeRouteMethod(std::string_view raw) {
    string out(raw);
    for (char &ch : out) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    if (out == "*") return "ANY";
    return out;
}

// 与 enet/src/runtime.rs::match_route_pattern 保持一致的规范化路由槽位键：
// - 忽略多余斜杠（/api//user/:id/ 等价于 /api/user/:id）
// - :param 与 {param} 视为同一单段占位符槽位（/user/:id 与 /user/:uid 冲突）
// - * / ** / *rest 视为尾通配符槽位（匹配后续全部段）
inline string normalizeRoutePattern(std::string_view path) {
    string key;
    size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && path[i] == '/') ++i;
        if (i >= path.size()) break;
        size_t j = i;
        while (j < path.size() && path[j] != '/') ++j;
        const std::string_view seg = path.substr(i, j - i);
        if (seg == "*" || seg == "**" || seg.front() == '*') {
            key += "/\x02";
            break;
        }
        if ((seg.front() == ':' && seg.size() > 1) ||
            (seg.front() == '{' && seg.back() == '}' && seg.size() > 2)) {
            key += "/\x01";
        } else {
            key.push_back('/');
            key.append(seg);
        }
        i = j;
    }
    return key.empty() ? string("/") : key;
}

inline std::vector<string> splitRouteTagGroups(std::string_view tags) {
    std::vector<string> groups;
    size_t p = 0;
    while (p < tags.size()) {
        const size_t sep = tags.find_first_of(",|; \t", p);
        std::string_view tok = (sep == std::string_view::npos) ? tags.substr(p) : tags.substr(p, sep - p);
        if (!tok.empty()) {
            string s(tok);
            if (!std::ranges::contains(groups, s)) groups.push_back(std::move(s));
        }
        if (sep == std::string_view::npos) break;
        p = sep + 1;
    }
    if (groups.empty()) groups.emplace_back();
    return groups;
}

inline std::optional<u32> findEnetLibraryIndex(const program::ProgramModel &model,
                                               std::span<const abi::lib_info *const> libs) {
    constexpr std::string_view kInternetGuid = "707ca37322474f6ca841f0e224f4b620";
    for (size_t i = 0; i < libs.size(); ++i) {
        if (libs[i] && libs[i]->m_szGuid && _stricmp(libs[i]->m_szGuid, kInternetGuid.data()) == 0)
            return static_cast<u32>(i);
        if (i < model.libraries.size()) {
            const string stem = libraryStemLower(model.libraries[i].file);
            if (stem == "internet") return static_cast<u32>(i);
        }
    }
    return std::nullopt;
}

inline std::vector<AutoRouteSpec> collectAutoRoutes(const program::ProgramModel &model,
                                                    const projection::Input &input,
                                                    std::optional<u32> enetLibIdx,
                                                    RecordEmitter &records,
                                                    std::vector<string> &warnings) {
    std::vector<AutoRouteSpec> routes;
    if (!input.extendedAttributes || !enetLibIdx) return routes;

    const u32 reqType = ((*enetLibIdx + 1u) << 16) | 2u;
    const u32 respType = ((*enetLibIdx + 1u) << 16) | 3u;

    struct SeenRouteOwner {
        u32 handlerId = 0;
        string handlerName;
        string rawPath;
    };
    // key = (tagGroup, canonicalMethod, canonicalPattern)
    std::map<std::tuple<string, string, string>, SeenRouteOwner> globalRoutes;
    // Named middleware references: (handlerName, prefix, tags)
    std::vector<std::tuple<string, string, string>> namedMwRefs;
    std::set<std::pair<u32, string>> seenMw;

    auto requireHandlerTypes = [&](const program::Handler &h) {
        records.requireMethod(h.id);
        if (h.resultType == abi::kJsonDataType)
            records.require(abi::kJsonDataType);
        for (const auto &param : h.argumentVariables) {
            if (param.type == reqType || param.type == respType || records.recordType(param.type))
                records.require(param.type);
            if (edk::ids::KindByte(param.type) == 0x41u) {
                records.requireStructDesc(param.type);
                records.require(abi::kJsonDataType);
            } else if (param.type == abi::kJsonDataType) {
                records.require(abi::kJsonDataType);
            }
        }
    };

    auto isMwPrefixValue = [](const string &v) -> bool {
        return v.empty() || v == "*" || v.front() == '/' ||
               v == "真" || v == "true" || v == "TRUE" || v == "1";
    };

    // Collect assembly-level named @中间件 refs
    for (const auto &asmObj : model.assemblies) {
        if (asmObj.IsClass()) continue;
        string asmPrefix;
        std::vector<string> asmMwNames;
        for (const auto *ea : input.extendedAttributes->FindForTarget(asmObj.id, 0)) {
            const string v = stripRouteAttrQuotes(ea->value);
            if (edk::attrs::matches_attr_name("路由前缀", "RoutePrefix", ea->name)) {
                asmPrefix = v;
            } else if (edk::attrs::matches_attr_name("中间件", "Middleware", ea->name)) {
                if (!v.empty() && !isMwPrefixValue(v)) asmMwNames.push_back(v);
            }
        }
        for (const auto &mn : asmMwNames)
            namedMwRefs.emplace_back(mn, asmPrefix, string{});
    }

    for (const auto &h : model.handlers) {
        const auto *owner = model.FindAssembly(h.assembly);
        if (!owner || owner->IsClass()) continue;

        std::vector<AutoRouteBinding> rawBindings;
        std::vector<string> genericMethods;
        std::vector<string> genericPaths;
        std::vector<string> mwAttrs;
        string tags;
        auto pushMethodsSplit = [&](const string &raw) {
            size_t p = 0;
            while (p < raw.size()) {
                size_t sep = raw.find_first_of("|,;/ ", p);
                string tok = (sep == string::npos) ? raw.substr(p) : raw.substr(p, sep - p);
                for (char &ch : tok) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                if (!tok.empty()) genericMethods.push_back(std::move(tok));
                if (sep == string::npos) break;
                p = sep + 1;
            }
        };
        auto scanHandlerAttrs = [&](u32 ownerId) {
            for (const auto *ea : input.extendedAttributes->FindForTarget(h.id, ownerId)) {
                const string val = stripRouteAttrQuotes(ea->value);
                if (edk::attrs::matches_attr_name("GET", {}, ea->name)) {
                    rawBindings.push_back({"GET", val.empty() ? "/" : val});
                } else if (edk::attrs::matches_attr_name("POST", {}, ea->name)) {
                    rawBindings.push_back({"POST", val.empty() ? "/" : val});
                } else if (edk::attrs::matches_attr_name("PUT", {}, ea->name)) {
                    rawBindings.push_back({"PUT", val.empty() ? "/" : val});
                } else if (edk::attrs::matches_attr_name("DELETE", {}, ea->name)) {
                    rawBindings.push_back({"DELETE", val.empty() ? "/" : val});
                } else if (edk::attrs::matches_attr_name("PATCH", {}, ea->name)) {
                    rawBindings.push_back({"PATCH", val.empty() ? "/" : val});
                } else if (edk::attrs::matches_attr_name("请求路由", "Route", ea->name)) {
                    if (!val.empty()) genericPaths.push_back(val);
                } else if (edk::attrs::matches_attr_name("请求方法", "Method", ea->name)) {
                    if (!val.empty()) pushMethodsSplit(val);
                } else if (edk::attrs::matches_attr_name("路由标签", "RouteTag", ea->name)) {
                    if (!val.empty()) {
                        if (!tags.empty()) tags += ",";
                        tags += val;
                    }
                } else if (edk::attrs::matches_attr_name("中间件", "Middleware", ea->name)) {
                    mwAttrs.push_back(val);
                }
            }
        };
        scanHandlerAttrs(0);
        if (rawBindings.empty() && genericPaths.empty() && mwAttrs.empty()) scanHandlerAttrs(h.assembly);

        if (!genericPaths.empty()) {
            if (genericMethods.empty()) genericMethods.push_back("GET");
            for (const auto &m : genericMethods) {
                for (const auto &gp : genericPaths) {
                    rawBindings.push_back({m, gp});
                }
            }
        }

        string prefix;
        for (const auto *ea : input.extendedAttributes->FindForTarget(owner->id, 0)) {
            if (edk::attrs::matches_attr_name("路由前缀", "RoutePrefix", ea->name)) {
                prefix = stripRouteAttrQuotes(ea->value);
                break;
            }
        }

        // Case A: Subprogram with @中间件 and NO route bindings -> declared prefix/global middleware handler
        if (rawBindings.empty()) {
            if (mwAttrs.empty()) continue;
            std::vector<AutoRouteBinding> mwBindings;
            for (const auto &mv : mwAttrs) {
                if (mv == "假" || mv == "false" || mv == "FALSE" || mv == "0") continue;
                string mwPrefix;
                if (mv.empty() || mv == "真" || mv == "true" || mv == "TRUE" || mv == "1" || mv == "*") {
                    mwPrefix = prefix;
                } else if (mv.front() == '/') {
                    mwPrefix = prefix.empty() ? mv : (mv.starts_with(prefix) ? mv : joinRoutePaths(prefix, mv));
                } else {
                    mwPrefix = joinRoutePaths(prefix, mv);
                }
                if (seenMw.emplace(h.id, mwPrefix).second)
                    mwBindings.push_back({"MW", mwPrefix});
            }
            if (!mwBindings.empty()) {
                requireHandlerTypes(h);
                const bool hAsync = isAsyncHandler(h, input);
                const bool hFallible = isFallibleHandler(h, input);
                if (hFallible && !hAsync) records.require(abi::kErrorInfoDataType);
                routes.push_back(AutoRouteSpec{h.id, std::move(mwBindings), tags, hAsync, true, hFallible});
            }
            continue;
        }

        const auto tagGroups = splitRouteTagGroups(tags);
        std::map<std::pair<string, string>, string> localSeen;
        std::vector<AutoRouteBinding> finalBindings;
        for (const auto &b : rawBindings) {
            const string fullPath = joinRoutePaths(prefix, b.path);
            const string canonMethod = normalizeRouteMethod(b.method);
            const string canonPath = normalizeRoutePattern(fullPath);

            // 同一子程序内重复声明等价路由 -> 编译警告并自动去重
            const auto localKey = std::make_pair(canonMethod, canonPath);
            if (const auto lit = localSeen.find(localKey); lit != localSeen.end()) {
                warnings.push_back(std::format(
                    "警告：子程序“{}”(0x{:08X}) 重复绑定了路由 {} {}（与 {} 等价），已自动去重。",
                    h.name, h.id, canonMethod, fullPath, lit->second));
                continue;
            }
            localSeen.emplace(localKey, fullPath);

            // 不同子程序在同一路由标签组下绑定到相同路由槽位 -> 编译错误
            for (const auto &tg : tagGroups) {
                const auto gkey = std::make_tuple(tg, canonMethod, canonPath);
                if (const auto git = globalRoutes.find(gkey); git != globalRoutes.end()) {
                    const string tagNote = tg.empty() ? string{} : std::format("（路由标签：{}）", tg);
                    throw std::runtime_error(std::format(
                        "错误：路由冲突{} — {} {} 与 {} {} 指向同一路由槽位，同时绑定到了子程序“{}”(0x{:08X}) 与“{}”(0x{:08X})。",
                        tagNote, canonMethod, git->second.rawPath, canonMethod, fullPath,
                        git->second.handlerName, git->second.handlerId, h.name, h.id));
                }
                globalRoutes.emplace(gkey, SeenRouteOwner{h.id, h.name, fullPath});
            }

            finalBindings.push_back({canonMethod, fullPath});
        }

        // Case B: Route handler referencing named middlewares via `@中间件 子程序名`
        for (const auto &mv : mwAttrs) {
            if (!mv.empty() && !isMwPrefixValue(mv)) {
                for (const auto &fb : finalBindings)
                    namedMwRefs.emplace_back(mv, fb.path, tags);
            }
        }

        requireHandlerTypes(h);
        const bool hAsync = isAsyncHandler(h, input);
        const bool hFallible = isFallibleHandler(h, input);
        if (hFallible && !hAsync) records.require(abi::kErrorInfoDataType);
        routes.push_back(AutoRouteSpec{h.id, std::move(finalBindings), tags, hAsync, false, hFallible});
    }

    // Resolve Case B named middleware references to handler IDs
    for (const auto &[mwName, mwPrefix, mwTags] : namedMwRefs) {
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
            warnings.push_back(std::format("警告：@中间件 引用的子程序“{}”不存在，已忽略。", mwName));
            continue;
        }
        if (!seenMw.emplace(target->id, mwPrefix).second) continue;
        requireHandlerTypes(*target);
        const bool mwAsync = isAsyncHandler(*target, input);
        const bool mwFallible = isFallibleHandler(*target, input);
        if (mwFallible && !mwAsync) records.require(abi::kErrorInfoDataType);
        routes.push_back(AutoRouteSpec{
            target->id, {AutoRouteBinding{"MW", mwPrefix}}, mwTags, mwAsync, true, mwFallible});
    }
    return routes;
}

inline void emitAutoRoutesSection(std::ostringstream &out,
                                  const std::vector<AutoRouteSpec> &routes,
                                  u32 enetLibIdx,
                                  const program::ProgramModel &model,
                                  const projection::Input &input,
                                  std::span<const abi::lib_info *const> libs,
                                  const std::vector<const char *const *> &symbols,
                                  RecordEmitter &records,
                                  std::set<string> &commands,
                                  std::set<std::pair<u32, u32>> &usedCommands,
                                  std::set<u32> &usedLibraries) {
    if (routes.empty()) return;
    const bool is64 = records.target.is64Bit();
    const bool dynamicLink = records.target.isDynamic();
    constexpr u32 kEnetRouteOpCmd = 92u;
    constexpr u32 kKrnlnValCmd = 89u;
    constexpr u32 kKrnlnJsonParseCmd = 697u;
    constexpr u32 kKrnlnJsonToStructDescCmd = 742u;

    if (enetLibIdx >= libs.size() || !libs[enetLibIdx] || libs[enetLibIdx]->m_nCmdCount <= static_cast<int>(kEnetRouteOpCmd))
        throw std::runtime_error("互联网支持库（internet）版本过低，缺少 _路由运行(92) 桥接槽位，请升级至 internet v3.0。");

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

    const string enetOpSym = getCmdSymbol(enetLibIdx, kEnetRouteOpCmd);
    const char *ptrIntTy = is64 ? "i64" : "i32";
    const u32 ptrTag = is64 ? abi::sdt_uint64 : abi::sdt_uint32;
    const u32 reqType = ((enetLibIdx + 1u) << 16) | 2u;
    const u32 respType = ((enetLibIdx + 1u) << 16) | 3u;

    auto emitLibCall = [&](std::ostringstream &fn, u32 libIdx, u32 cmdIdx, const string &sym,
                           const string &retPtr, int argc, const string &bufPtr) {
        if (dynamicLink) {
            fn << "  call void @easy_dyn_call_lib_cmd(i32 " << libIdx << ", i32 " << cmdIdx
               << ", ptr " << retPtr << ", i32 " << argc << ", ptr " << bufPtr << ")\n";
        } else {
            fn << "  call void @" << sym << "(ptr " << retPtr << ", i32 " << argc << ", ptr " << bufPtr << ")\n";
        }
    };

    // 纯 LLVM ASCII 整数与布尔解析辅助（避免依赖各平台 libc/locale）
    out << R"IR(
define internal i64 @easy_route_parse_i64(ptr %s) {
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
define internal i32 @easy_route_parse_bool(ptr %s) {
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
        const string name = std::format("@easy_rt_str_{}", strSeq++);
        strConsts << name << " = private unnamed_addr constant [" << z.size()
                  << " x i8] c\"" << llvmBytes(z) << "\"\n";
        return name;
    };

    std::ostringstream regBody;
    regBody << "define internal void @easy_register_auto_routes() {\nentry:\n"
            << "  %rbuf = alloca [6 x %MDATA_INF], align 8\n"
            << "  %rret = alloca %MDATA_INF, align 8\n";

    for (size_t ri = 0; ri < routes.size(); ++ri) {
        const auto &rt = routes[ri];
        const auto *h = model.FindHandler(rt.handlerId);
        if (!h) continue;
        const string thunkName = rt.isMiddleware
            ? std::format("@easy_mw_thunk_{:08X}_{}", rt.handlerId, ri)
            : std::format("@easy_route_thunk_{:08X}", rt.handlerId);

        std::ostringstream fn;
        fn << "define internal i64 " << thunkName << "(i64 %ctx_id) {\nentry:\n";

        string callArgs;
        std::vector<string> freeTextVars;
        std::vector<std::pair<u32, string>> releaseRecSlots;

        for (size_t pi = 0; pi < h->argumentVariables.size(); ++pi) {
            const auto &p = h->argumentVariables[pi];
            const string pfx = std::format("p{}_", pi);

            // Determine parameter binding source from parameter extended attributes
            int sourceKind = 0; // 1=path, 2=query, 3=header, 4=cookie, 5=body, 6=auto
            string bindKey = p.name;
            if (input.extendedAttributes) {
                for (const auto *ea : input.extendedAttributes->FindForTarget(p.id, h->id)) {
                    const string v = stripRouteAttrQuotes(ea->value);
                    if (edk::attrs::matches_attr_name("路径参数", "PathParam", ea->name)) {
                        sourceKind = 1;
                        if (!v.empty()) bindKey = v;
                    } else if (edk::attrs::matches_attr_name("查询参数", "QueryParam", ea->name)) {
                        sourceKind = 2;
                        if (!v.empty()) bindKey = v;
                    } else if (edk::attrs::matches_attr_name("请求头", "Header", ea->name)) {
                        sourceKind = 3;
                        if (!v.empty()) bindKey = v;
                    } else if (edk::attrs::matches_attr_name("Cookie", "cookie", ea->name)) {
                        sourceKind = 4;
                        if (!v.empty()) bindKey = v;
                    } else if (edk::attrs::matches_attr_name("请求体", "Body", ea->name)) {
                        if (edk::attrs::parse_bool_attr_value(ea->value, true))
                            sourceKind = 5;
                    }
                }
            }

            if (!callArgs.empty()) callArgs += ", ";

            // Special direct handle injection for HTTP请求 / HTTP响应 parameters
            if (sourceKind == 0 && (p.type == reqType || p.type == respType)) {
                const int op = (p.type == reqType) ? 4 : 5;
                fn << "  %" << pfx << "buf = alloca [2 x %MDATA_INF], align 8\n"
                   << "  %" << pfx << "ret = alloca %MDATA_INF, align 8\n"
                   << "  store [2 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "buf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "ret, align 1\n"
                   << "  store i32 " << op << ", ptr %" << pfx << "buf, align 1\n"
                   << "  %" << pfx << "t0 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << pfx << "t0, align 1\n"
                   << "  %" << pfx << "a1 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 1\n"
                   << "  store i64 %ctx_id, ptr %" << pfx << "a1, align 1\n"
                   << "  %" << pfx << "t1 = getelementptr %MDATA_INF, ptr %" << pfx << "a1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %" << pfx << "t1, align 1\n";
                emitLibCall(fn, enetLibIdx, kEnetRouteOpCmd, enetOpSym, "%" + pfx + "ret", 2, "%" + pfx + "buf");
                fn << "  %" << pfx << "hdl = load " << ptrIntTy << ", ptr %" << pfx << "ret, align 1\n"
                   << "  %" << pfx << "obj = call ptr @krnl_MMalloc(i32 " << records.target.pointerBytes() << ")\n"
                   << "  store " << ptrIntTy << " %" << pfx << "hdl, ptr %" << pfx << "obj, align 1\n"
                   << "  %" << pfx << "slot = alloca ptr, align 8\n"
                   << "  store ptr %" << pfx << "obj, ptr %" << pfx << "slot, align 1\n";
                callArgs += "ptr %" + pfx + "slot";
                releaseRecSlots.emplace_back(p.type, "%" + pfx + "slot");
                if (p.flags & 4) callArgs += ", i32 1";
                continue;
            }

            if (sourceKind == 0) {
                if (p.type == abi::kJsonDataType || edk::ids::KindByte(p.type) == 0x41u || p.type == abi::sdt_bin)
                    sourceKind = 5;
                else
                    sourceKind = 6;
            }

            // Binary body extraction (op = 3)
            if (p.type == abi::sdt_bin) {
                fn << "  %" << pfx << "buf = alloca [2 x %MDATA_INF], align 8\n"
                   << "  %" << pfx << "ret = alloca %MDATA_INF, align 8\n"
                   << "  store [2 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "buf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "ret, align 1\n"
                   << "  store i32 3, ptr %" << pfx << "buf, align 1\n"
                   << "  %" << pfx << "t0 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << pfx << "t0, align 1\n"
                   << "  %" << pfx << "a1 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 1\n"
                   << "  store i64 %ctx_id, ptr %" << pfx << "a1, align 1\n"
                   << "  %" << pfx << "t1 = getelementptr %MDATA_INF, ptr %" << pfx << "a1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %" << pfx << "t1, align 1\n";
                emitLibCall(fn, enetLibIdx, kEnetRouteOpCmd, enetOpSym, "%" + pfx + "ret", 2, "%" + pfx + "buf");
                fn << "  %" << pfx << "bin = load ptr, ptr %" << pfx << "ret, align 1\n"
                   << "  %" << pfx << "slot = alloca ptr, align 8\n"
                   << "  store ptr %" << pfx << "bin, ptr %" << pfx << "slot, align 1\n";
                callArgs += "ptr %" + pfx + "slot";
                freeTextVars.push_back("%" + pfx + "bin");
                if (p.flags & 4) callArgs += ", i32 1";
                continue;
            }

            // Text extraction via op = 2 (ctx_get_param)
            const string keyGlobal = makeCstrGlobal(bindKey);
            fn << "  %" << pfx << "buf = alloca [4 x %MDATA_INF], align 8\n"
               << "  %" << pfx << "ret = alloca %MDATA_INF, align 8\n"
               << "  store [4 x %MDATA_INF] zeroinitializer, ptr %" << pfx << "buf, align 1\n"
               << "  store %MDATA_INF zeroinitializer, ptr %" << pfx << "ret, align 1\n"
               << "  store i32 2, ptr %" << pfx << "buf, align 1\n"
               << "  %" << pfx << "t0 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << pfx << "t0, align 1\n"
               << "  %" << pfx << "a1 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 1\n"
               << "  store i64 %ctx_id, ptr %" << pfx << "a1, align 1\n"
               << "  %" << pfx << "t1 = getelementptr %MDATA_INF, ptr %" << pfx << "a1, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %" << pfx << "t1, align 1\n"
               << "  %" << pfx << "a2 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 2\n"
               << "  store i32 " << sourceKind << ", ptr %" << pfx << "a2, align 1\n"
               << "  %" << pfx << "t2 = getelementptr %MDATA_INF, ptr %" << pfx << "a2, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << pfx << "t2, align 1\n"
               << "  %" << pfx << "a3 = getelementptr %MDATA_INF, ptr %" << pfx << "buf, i32 3\n"
               << "  store ptr " << keyGlobal << ", ptr %" << pfx << "a3, align 1\n"
               << "  %" << pfx << "t3 = getelementptr %MDATA_INF, ptr %" << pfx << "a3, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << pfx << "t3, align 1\n";
            emitLibCall(fn, enetLibIdx, kEnetRouteOpCmd, enetOpSym, "%" + pfx + "ret", 4, "%" + pfx + "buf");
            fn << "  %" << pfx << "raw = load ptr, ptr %" << pfx << "ret, align 1\n";
            freeTextVars.push_back("%" + pfx + "raw");

            if (p.type == abi::sdt_text) {
                fn << "  %" << pfx << "slot = alloca ptr, align 8\n"
                   << "  store ptr %" << pfx << "raw, ptr %" << pfx << "slot, align 1\n";
                callArgs += "ptr %" + pfx + "slot";
            } else if (p.type == abi::sdt_bool) {
                fn << "  %" << pfx << "b = call i32 @easy_route_parse_bool(ptr %" << pfx << "raw)\n";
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
            } else if (p.type == abi::kJsonDataType || edk::ids::KindByte(p.type) == 0x41u) {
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
                // Integer types (i8/i16/i32/i64/int_ptr/uint*)
                const string irTy = records.scalarType(p.type);
                fn << "  %" << pfx << "i64 = call i64 @easy_route_parse_i64(ptr %" << pfx << "raw)\n";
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

        // Invoke user handler (sync or @异步; route or @中间件; optional @可错误)
        const bool syncFallible = !rt.isAsync && rt.isFallible;
        if (syncFallible) {
            fn << "  %rt_err = alloca " << recordName(abi::kErrorInfoDataType) << ", align 8\n"
               << "  store " << recordName(abi::kErrorInfoDataType) << " zeroinitializer, ptr %rt_err, align 1\n";
            if (!callArgs.empty()) callArgs += ", ";
            callArgs += "ptr %rt_err";
        }
        auto emitSyncFallibleGuard = [&](const string &okLbl) {
            if (!syncFallible) return;
            fn << "  %rt_ecode = load i32, ptr %rt_err, align 1\n"
               << "  %rt_failed = icmp ne i32 %rt_ecode, 0\n"
               << "  br i1 %rt_failed, label %rt_err_reply, label %" << okLbl << "\n"
               << "rt_err_reply:\n"
               << "  %rt_msg_gep = getelementptr " << recordName(abi::kErrorInfoDataType) << ", ptr %rt_err, i32 0, i32 1\n"
               << "  %rt_msg_ptr = load ptr, ptr %rt_msg_gep, align 1\n"
               << "  %rt_src_gep = getelementptr " << recordName(abi::kErrorInfoDataType) << ", ptr %rt_err, i32 0, i32 2\n"
               << "  %rt_src_ptr = load ptr, ptr %rt_src_gep, align 1\n"
               << "  %rt_trace_gep = getelementptr " << recordName(abi::kErrorInfoDataType) << ", ptr %rt_err, i32 0, i32 3\n"
               << "  %rt_trace_ptr = load ptr, ptr %rt_trace_gep, align 1\n"
               << "  %rt_msg_nil = icmp eq ptr %rt_msg_ptr, null\n"
               << "  %rt_msg_safe = select i1 %rt_msg_nil, ptr @easy_empty_text, ptr %rt_msg_ptr\n"
               << "  %ebuf = alloca [5 x %MDATA_INF], align 8\n"
               << "  %eret = alloca %MDATA_INF, align 8\n"
               << "  store [5 x %MDATA_INF] zeroinitializer, ptr %ebuf, align 1\n"
               << "  store %MDATA_INF zeroinitializer, ptr %eret, align 1\n"
               << "  store i32 9, ptr %ebuf, align 1\n"
               << "  %et0 = getelementptr %MDATA_INF, ptr %ebuf, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %et0, align 1\n"
               << "  %ea1 = getelementptr %MDATA_INF, ptr %ebuf, i32 1\n"
               << "  store i64 %ctx_id, ptr %ea1, align 1\n"
               << "  %et1 = getelementptr %MDATA_INF, ptr %ea1, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %et1, align 1\n"
               << "  %ea2 = getelementptr %MDATA_INF, ptr %ebuf, i32 2\n"
               << "  store i32 %rt_ecode, ptr %ea2, align 1\n"
               << "  %et2 = getelementptr %MDATA_INF, ptr %ea2, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %et2, align 1\n"
               << "  %ea3 = getelementptr %MDATA_INF, ptr %ebuf, i32 3\n"
               << "  store ptr %rt_msg_safe, ptr %ea3, align 1\n"
               << "  %et3 = getelementptr %MDATA_INF, ptr %ea3, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %et3, align 1\n"
               << "  %ea4 = getelementptr %MDATA_INF, ptr %ebuf, i32 4\n"
               << "  store i32 " << (rt.isMiddleware ? 1 : 0) << ", ptr %ea4, align 1\n"
               << "  %et4 = getelementptr %MDATA_INF, ptr %ea4, i32 0, i32 1\n"
               << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %et4, align 1\n";
            emitLibCall(fn, enetLibIdx, kEnetRouteOpCmd, enetOpSym, "%eret", 5, "%ebuf");
            fn << "  call void @krnl_MFree(ptr %rt_msg_ptr)\n"
               << "  call void @krnl_MFree(ptr %rt_src_ptr)\n"
               << "  call void @krnl_MFree(ptr %rt_trace_ptr)\n"
               << "  br label %rt_cleanup\n"
               << okLbl << ":\n";
        };

        const char *handlerCc = records.handlerCallingConvention(*h);
        callArgs = records.decorateHandlerArgs(*h, callArgs);
        if (rt.isAsync) {
            fn << "  %tid = call " << handlerCc << "i64 @" << scalarName(rt.handlerId)
               << "(" << callArgs << ")\n";
        } else if (rt.isMiddleware) {
            if (h->resultType == abi::sdt_bool) {
                fn << "  %mw_ok = call " << handlerCc << "i32 @" << scalarName(rt.handlerId)
                   << "(" << callArgs << ")\n";
                emitSyncFallibleGuard("mw_ok_chk");
                fn << "  %mw_stop = icmp eq i32 %mw_ok, 0\n"
                   << "  br i1 %mw_stop, label %mw_abort, label %mw_done\n"
                   << "mw_abort:\n"
                   << "  %abuf = alloca [2 x %MDATA_INF], align 8\n"
                   << "  %aret = alloca %MDATA_INF, align 8\n"
                   << "  store [2 x %MDATA_INF] zeroinitializer, ptr %abuf, align 1\n"
                   << "  store %MDATA_INF zeroinitializer, ptr %aret, align 1\n"
                   << "  store i32 8, ptr %abuf, align 1\n"
                   << "  %at0 = getelementptr %MDATA_INF, ptr %abuf, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %at0, align 1\n"
                   << "  %aa1 = getelementptr %MDATA_INF, ptr %abuf, i32 1\n"
                   << "  store i64 %ctx_id, ptr %aa1, align 1\n"
                   << "  %at1 = getelementptr %MDATA_INF, ptr %aa1, i32 0, i32 1\n"
                   << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %at1, align 1\n";
                emitLibCall(fn, enetLibIdx, kEnetRouteOpCmd, enetOpSym, "%aret", 2, "%abuf");
                fn << "  br label %mw_done\n"
                   << "mw_done:\n";
            } else if (h->resultType) {
                const string retTy = records.userReturnType(h->resultType);
                fn << "  %mw_ign = call " << handlerCc << retTy << " @" << scalarName(rt.handlerId)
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
                fn << "  call " << handlerCc << "void @" << scalarName(rt.handlerId)
                   << "(" << callArgs << ")\n";
                emitSyncFallibleGuard("mw_void_ok");
            }
        } else if (h->resultType) {
            const string retTy = records.userReturnType(h->resultType);
            fn << "  %hres = call " << handlerCc << retTy << " @" << scalarName(rt.handlerId)
               << "(" << callArgs << ")\n";
            emitSyncFallibleGuard("rt_ok_write");
            fn << "  %wbuf = alloca [3 x %MDATA_INF], align 8\n"
               << "  %wret = alloca %MDATA_INF, align 8\n"
               << "  store [3 x %MDATA_INF] zeroinitializer, ptr %wbuf, align 1\n"
               << "  store %MDATA_INF zeroinitializer, ptr %wret, align 1\n"
               << "  store i32 6, ptr %wbuf, align 1\n"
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
            emitLibCall(fn, enetLibIdx, kEnetRouteOpCmd, enetOpSym, "%wret", 3, "%wbuf");
            if (ScalarMethod::ownedType(h->resultType)) {
                fn << "  call void @krnl_MFree(ptr %hres)\n";
            } else if (records.recordType(h->resultType)) {
                fn << "  %hrslot = alloca ptr, align 8\n"
                   << "  store ptr %hres, ptr %hrslot, align 1\n"
                   << "  call void @" << recordOp("release", h->resultType) << "(ptr %hrslot)\n";
            }
        } else {
            fn << "  call " << handlerCc << "void @" << scalarName(rt.handlerId)
               << "(" << callArgs << ")\n";
            emitSyncFallibleGuard("rt_void_ok");
        }
        if (syncFallible) {
            fn << "  br label %rt_cleanup\nrt_cleanup:\n";
        }

        // Cleanup bound parameters
        for (const auto &[recTy, slotPtr] : releaseRecSlots)
            fn << "  call void @" << recordOp("release", recTy) << "(ptr " << slotPtr << ")\n";
        for (const auto &rawPtr : freeTextVars)
            fn << "  call void @krnl_MFree(ptr " << rawPtr << ")\n";

        fn << (rt.isAsync ? "  ret i64 %tid\n}\n" : "  ret i64 0\n}\n");
        out << fn.str();

        // Append registration call(s) to @easy_register_auto_routes (all bindings share the same Thunk!)
        const string tGlobal = makeCstrGlobal(rt.tags);
        for (size_t bi = 0; bi < rt.bindings.size(); ++bi) {
            const string rp = std::format("r{}_{}_", ri, bi);
            if (rt.isMiddleware) {
                const string pGlobal = makeCstrGlobal(rt.bindings[bi].path);
                regBody << "  store [6 x %MDATA_INF] zeroinitializer, ptr %rbuf, align 1\n"
                        << "  store %MDATA_INF zeroinitializer, ptr %rret, align 1\n"
                        << "  store i32 7, ptr %rbuf, align 1\n"
                        << "  %" << rp << "t0 = getelementptr %MDATA_INF, ptr %rbuf, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t0, align 1\n"
                        << "  %" << rp << "a1 = getelementptr %MDATA_INF, ptr %rbuf, i32 1\n"
                        << "  store ptr " << pGlobal << ", ptr %" << rp << "a1, align 1\n"
                        << "  %" << rp << "t1 = getelementptr %MDATA_INF, ptr %" << rp << "a1, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << rp << "t1, align 1\n"
                        << "  %" << rp << "a2 = getelementptr %MDATA_INF, ptr %rbuf, i32 2\n"
                        << "  %" << rp << "th = ptrtoint ptr " << thunkName << " to " << ptrIntTy << "\n"
                        << "  store " << ptrIntTy << " %" << rp << "th, ptr %" << rp << "a2, align 1\n"
                        << "  %" << rp << "t2 = getelementptr %MDATA_INF, ptr %" << rp << "a2, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << rp << "t2, align 1\n"
                        << "  %" << rp << "a3 = getelementptr %MDATA_INF, ptr %rbuf, i32 3\n"
                        << "  store i32 " << (rt.isAsync ? 1 : 0) << ", ptr %" << rp << "a3, align 1\n"
                        << "  %" << rp << "t3 = getelementptr %MDATA_INF, ptr %" << rp << "a3, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t3, align 1\n"
                        << "  %" << rp << "a4 = getelementptr %MDATA_INF, ptr %rbuf, i32 4\n"
                        << "  store ptr " << tGlobal << ", ptr %" << rp << "a4, align 1\n"
                        << "  %" << rp << "t4 = getelementptr %MDATA_INF, ptr %" << rp << "a4, i32 0, i32 1\n"
                        << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << rp << "t4, align 1\n";
                emitLibCall(regBody, enetLibIdx, kEnetRouteOpCmd, enetOpSym, "%rret", 5, "%rbuf");
                continue;
            }
            const string mGlobal = makeCstrGlobal(rt.bindings[bi].method);
            const string pGlobal = makeCstrGlobal(rt.bindings[bi].path);
            regBody << "  store [6 x %MDATA_INF] zeroinitializer, ptr %rbuf, align 1\n"
                    << "  store %MDATA_INF zeroinitializer, ptr %rret, align 1\n"
                    << "  store i32 1, ptr %rbuf, align 1\n"
                    << "  %" << rp << "t0 = getelementptr %MDATA_INF, ptr %rbuf, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t0, align 1\n"
                    << "  %" << rp << "a1 = getelementptr %MDATA_INF, ptr %rbuf, i32 1\n"
                    << "  store ptr " << mGlobal << ", ptr %" << rp << "a1, align 1\n"
                    << "  %" << rp << "t1 = getelementptr %MDATA_INF, ptr %" << rp << "a1, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << rp << "t1, align 1\n"
                    << "  %" << rp << "a2 = getelementptr %MDATA_INF, ptr %rbuf, i32 2\n"
                    << "  store ptr " << pGlobal << ", ptr %" << rp << "a2, align 1\n"
                    << "  %" << rp << "t2 = getelementptr %MDATA_INF, ptr %" << rp << "a2, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << rp << "t2, align 1\n"
                    << "  %" << rp << "a3 = getelementptr %MDATA_INF, ptr %rbuf, i32 3\n"
                    << "  %" << rp << "th = ptrtoint ptr " << thunkName << " to " << ptrIntTy << "\n"
                    << "  store " << ptrIntTy << " %" << rp << "th, ptr %" << rp << "a3, align 1\n"
                    << "  %" << rp << "t3 = getelementptr %MDATA_INF, ptr %" << rp << "a3, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << rp << "t3, align 1\n"
                    << "  %" << rp << "a4 = getelementptr %MDATA_INF, ptr %rbuf, i32 4\n"
                    << "  store i32 " << (rt.isAsync ? 1 : 0) << ", ptr %" << rp << "a4, align 1\n"
                    << "  %" << rp << "t4 = getelementptr %MDATA_INF, ptr %" << rp << "a4, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(abi::sdt_int) << ", ptr %" << rp << "t4, align 1\n"
                    << "  %" << rp << "a5 = getelementptr %MDATA_INF, ptr %rbuf, i32 5\n"
                    << "  store ptr " << tGlobal << ", ptr %" << rp << "a5, align 1\n"
                    << "  %" << rp << "t5 = getelementptr %MDATA_INF, ptr %" << rp << "a5, i32 0, i32 1\n"
                    << "  store i32 " << static_cast<int>(abi::sdt_text) << ", ptr %" << rp << "t5, align 1\n";
            emitLibCall(regBody, enetLibIdx, kEnetRouteOpCmd, enetOpSym, "%rret", 6, "%rbuf");
        }
    }

    regBody << "  ret void\n}\n";
    out << strConsts.str() << regBody.str();
}
