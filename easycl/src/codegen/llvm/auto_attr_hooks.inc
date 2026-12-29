// Included inside easyc::codegen::llvm_ir in module.cpp.
// 通用声明式扩展属性启动期挂钩（基于 attr_schema_item::hook_cmd_slot >= 0）：
//   支持任意支持库通过 NasGetAttrSchema(1040) v2 声明槽号，编译器自动收集挂载了该属性的子程序、
//   自定义数据类型、程序集与类模块，生成通用 PfnAttrHookInvoke 调用 Thunk 与静态元数据描述表，
//   并在启动期自动调用对应支持库的 hook_cmd_slot 槽位完成免注册挂载（兼容静态链接与动态 .fne/.so）。

struct AutoAttrHookSpec {
    u32 libIdx = 0;
    u32 cmdSlot = 0;
    u32 hookFlags = 0;
    edk::attrs::AttrHookTargetKind targetKind = edk::attrs::AttrHookTargetKind::Handler;
    u32 targetId = 0;
    u32 ownerId = 0;
    string attrName;
    string attrValue;
    string ownerName;
    string targetName;
    bool isAsync = false;
    bool isFallible = false;
    bool isClassItem = false;
};

inline std::vector<AutoAttrHookSpec> collectAutoAttrHooks(
    const program::ProgramModel &model,
    const projection::Input &input,
    std::span<const abi::lib_info *const> libs,
    RecordEmitter &records,
    std::vector<string> &warnings) {
    std::vector<AutoAttrHookSpec> specs;
    if (!input.extendedAttributes || input.libraryAttrSchemas.empty()) return specs;

    struct HookSchemaRef {
        const project::LibraryAttrSchema *schema = nullptr;
        u32 libIdx = 0;
        u32 cmdSlot = 0;
    };
    std::vector<HookSchemaRef> hookedSchemas;
    for (const auto &s : input.libraryAttrSchemas) {
        if (s.hookCmdSlot < 0) continue;
        if (s.libraryIndex >= libs.size() || !libs[s.libraryIndex]) continue;
        const auto slot = static_cast<u32>(s.hookCmdSlot);
        if (static_cast<int>(slot) >= libs[s.libraryIndex]->m_nCmdCount) {
            warnings.push_back(std::format(
                "警告: 扩展属性“@{}”声明的注册槽号 {} 超出支持库命令数上限，已跳过自动注册。",
                s.name, slot));
            continue;
        }
        hookedSchemas.push_back({&s, s.libraryIndex, slot});
    }
    if (hookedSchemas.empty()) return specs;

    auto findHookSchema = [&](std::string_view attrName, edk::attrs::TargetMask targetBit)
        -> const HookSchemaRef * {
        for (const auto &hs : hookedSchemas) {
            if (hs.schema->targetMask != 0u &&
                !edk::attrs::HasTarget(hs.schema->targetMask, targetBit))
                continue;
            if (edk::attrs::matches_attr_name(hs.schema->name, hs.schema->alias, attrName))
                return &hs;
        }
        return nullptr;
    };

    // 1. Handlers (子程序 / 类方法)
    for (const auto &h : model.handlers) {
        const auto hAttrs = input.extendedAttributes->FindForTarget(h.id, 0u);
        if (hAttrs.empty()) continue;
        const auto *asmObj = model.FindAssembly(h.assembly);
        const bool isClassMethod =
            edk::ids::AssemblyKindOf(h.assembly) == edk::ids::AssemblyKind::Class;
        const bool hAsync = isAsyncHandler(h, input);
        const bool hFallible = isFallibleHandler(h, input);

        for (const auto *ea : hAttrs) {
            if (!ea || ea->targetKind != eobjparse::sections::AttrTargetKind::Handler) continue;
            const auto *hs = findHookSchema(ea->name, edk::attrs::TargetMask::Handler);
            if (!hs) continue;

            if (isClassMethod) {
                warnings.push_back(std::format(
                    "警告: 类方法“{}”上的启动期钩子属性“@{}”暂不支持自动实例化，请改为程序集子程序。",
                    h.name, hs->schema->name));
                continue;
            }
            if (h.flags & 8u) {
                // Skip compiler-synthesized/hidden internal stubs if flagged
            }

            records.requireMethod(h.id);
            if (h.resultType != 0u) {
                if (records.recordType(h.resultType)) records.require(h.resultType);
                if (edk::ids::KindByte(h.resultType) == 0x41u) records.requireStructDesc(h.resultType);
            }
            for (const auto &p : h.argumentVariables) {
                if (records.recordType(p.type)) records.require(p.type);
                if (edk::ids::KindByte(p.type) == 0x41u) records.requireStructDesc(p.type);
            }
            if (!hAsync && hFallible) {
                records.require(abi::kErrorInfoDataType);
            }

            AutoAttrHookSpec sp;
            sp.libIdx = hs->libIdx;
            sp.cmdSlot = hs->cmdSlot;
            sp.hookFlags = hs->schema->hookFlags;
            sp.targetKind = edk::attrs::AttrHookTargetKind::Handler;
            sp.targetId = h.id;
            sp.ownerId = h.assembly;
            sp.attrName = hs->schema->name;
            sp.attrValue = ea->value;
            sp.ownerName = asmObj ? asmObj->name : "";
            sp.targetName = h.name;
            sp.isAsync = hAsync;
            sp.isFallible = hFallible;
            sp.isClassItem = isClassMethod;
            specs.push_back(std::move(sp));
        }
    }

    // 2. Custom DataTypes (自定义数据类型，如 @数据表 / @PB消息)
    for (const auto &dt : model.dataTypes) {
        const auto dtAttrs = input.extendedAttributes->FindForTarget(dt.id, 0u);
        if (dtAttrs.empty()) continue;
        for (const auto *ea : dtAttrs) {
            if (!ea || ea->targetKind != eobjparse::sections::AttrTargetKind::DataType) continue;
            const auto *hs = findHookSchema(ea->name, edk::attrs::TargetMask::DataType);
            if (!hs) continue;

            records.require(dt.id);
            records.requireStructDesc(dt.id);

            AutoAttrHookSpec sp;
            sp.libIdx = hs->libIdx;
            sp.cmdSlot = hs->cmdSlot;
            sp.hookFlags = hs->schema->hookFlags;
            sp.targetKind = edk::attrs::AttrHookTargetKind::DataType;
            sp.targetId = dt.id;
            sp.ownerId = 0u;
            sp.attrName = hs->schema->name;
            sp.attrValue = ea->value;
            sp.targetName = dt.name;
            specs.push_back(std::move(sp));
        }
    }

    // 3. Assemblies & Classes (程序集 / 类模块)
    for (const auto &a : model.assemblies) {
        const auto aAttrs = input.extendedAttributes->FindForTarget(a.id, 0u);
        if (aAttrs.empty()) continue;
        const bool isCls = edk::ids::AssemblyKindOf(a.id) == edk::ids::AssemblyKind::Class;
        const auto targetBit = isCls ? edk::attrs::TargetMask::Class : edk::attrs::TargetMask::Assembly;
        const auto expectedKind = isCls ? eobjparse::sections::AttrTargetKind::Class
                                        : eobjparse::sections::AttrTargetKind::Assembly;
        for (const auto *ea : aAttrs) {
            if (!ea || ea->targetKind != expectedKind) continue;
            const auto *hs = findHookSchema(ea->name, targetBit);
            if (!hs) continue;

            AutoAttrHookSpec sp;
            sp.libIdx = hs->libIdx;
            sp.cmdSlot = hs->cmdSlot;
            sp.hookFlags = hs->schema->hookFlags;
            sp.targetKind = isCls ? edk::attrs::AttrHookTargetKind::Class
                                  : edk::attrs::AttrHookTargetKind::Assembly;
            sp.targetId = a.id;
            sp.ownerId = 0u;
            sp.attrName = hs->schema->name;
            sp.attrValue = ea->value;
            sp.targetName = a.name;
            sp.isClassItem = isCls;
            specs.push_back(std::move(sp));
        }
    }

    return specs;
}

inline void emitAutoAttrHooksSection(
    std::ostringstream &out,
    const std::vector<AutoAttrHookSpec> &hooks,
    const program::ProgramModel &model,
    const projection::Input &input,
    std::span<const abi::lib_info *const> libs,
    const std::vector<const char *const *> &symbols,
    RecordEmitter &records,
    std::set<string> &commands,
    std::set<std::pair<u32, u32>> &usedCommands,
    std::set<u32> &usedLibraries) {
    (void)libs;
    if (hooks.empty()) return;

    const bool is64 = records.target.is64Bit();
    const bool dynamicLink = records.target.isDynamic();
    const u32 ptrBytes = records.target.pointerBytes();
    const char *ptrAlign = is64 ? "8" : "4";
    const char *ptrIntTy = is64 ? "i64" : "i32";
    const u32 ptrTag = is64 ? abi::sdt_uint64 : abi::sdt_uint32;
    const u32 regStructSize = 10u * ptrBytes + 40u;

    out << "%EasyAttrHookParam = type { ptr, ptr, ptr, i32, i32 }\n"
           "%EasyAttrHookReg = type { ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, ptr, "
           "i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 }\n";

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

    auto emitLibCall = [&](std::ostringstream &fn, u32 libIdx, u32 cmdIdx, const string &sym,
                           const string &retPtr, int argc, const string &bufPtr) {
        if (dynamicLink) {
            fn << "  call void @easy_dyn_call_lib_cmd(i32 " << libIdx << ", i32 " << cmdIdx
               << ", ptr " << retPtr << ", i32 " << argc << ", ptr " << bufPtr << ")\n";
        } else {
            fn << "  call void @" << sym << "(ptr " << retPtr << ", i32 " << argc << ", ptr " << bufPtr << ")\n";
        }
    };

    std::ostringstream consts;
    size_t strSeq = 0;
    size_t kvArrSeq = 0;
    auto emitUtf8 = [&](std::string_view utf8) -> string {
        const string name = std::format("@.easy_hk_str_{}", strSeq++);
        consts << name << " = private unnamed_addr constant [" << (utf8.size() + 1)
               << " x i8] c\"" << llvmBytes(utf8) << "\\00\", align 1\n";
        return name;
    };
    auto emitAttrsFor = [&](u32 targetId, u32 ownerId) -> std::pair<string, u32> {
        if (!input.extendedAttributes || targetId == 0u) return {"null", 0u};
        const auto found = input.extendedAttributes->FindForTarget(targetId, ownerId);
        if (found.empty()) return {"null", 0u};
        std::vector<string> items;
        items.reserve(found.size());
        for (const auto *ea : found) {
            if (!ea || ea->name.empty()) continue;
            items.push_back(std::format("%EasyAttrKv {{ ptr {}, ptr {} }}",
                                        emitUtf8(ea->name), emitUtf8(ea->value)));
        }
        if (items.empty()) return {"null", 0u};
        const string arrName = std::format("@.easy_hk_attrs_{}", kvArrSeq++);
        consts << arrName << " = private constant [" << items.size() << " x %EasyAttrKv] [\n";
        for (size_t i = 0; i < items.size(); ++i)
            consts << (i ? ",\n  " : "  ") << items[i];
        consts << "\n], align " << ptrAlign << "\n";
        return {arrName, static_cast<u32>(items.size())};
    };

    std::ostringstream regBody;
    regBody << "define internal void @easy_register_attr_hooks() {\nentry:\n"
            << "  %rbuf = alloca [1 x %MDATA_INF], align 8\n"
            << "  %rret = alloca %MDATA_INF, align 8\n";

    std::map<u32, string> handlerThunks;

    for (size_t hi = 0; hi < hooks.size(); ++hi) {
        const auto &sp = hooks[hi];
        const string attrNameSym = emitUtf8(sp.attrName);
        const string attrValSym = emitUtf8(sp.attrValue);
        const string ownerNameSym = emitUtf8(sp.ownerName);
        const string targetNameSym = emitUtf8(sp.targetName);
        const auto [ownerAttrsSym, ownerAttrsCnt] = emitAttrsFor(sp.ownerId, 0u);
        const auto [targetAttrsSym, targetAttrsCnt] = emitAttrsFor(sp.targetId, 0u);

        string paramsSym = "null";
        u32 paramCount = 0u;
        string targetStructSym = "null";
        string thunkSym = "null";
        u32 regFlags = 0u;
        u32 returnType = 0u;
        if (sp.isAsync) regFlags |= 1u;
        if (sp.isFallible) regFlags |= 2u;
        if (sp.isClassItem) regFlags |= 4u;

        if (sp.targetKind == edk::attrs::AttrHookTargetKind::DataType) {
            targetStructSym = "@" + recordOp("struct_desc", sp.targetId);
        } else if (sp.targetKind == edk::attrs::AttrHookTargetKind::Handler) {
            const auto *h = model.FindHandler(sp.targetId);
            if (!h) continue;
            returnType = h->resultType;
            if (returnType != 0u) regFlags |= 8u;
            if (edk::ids::KindByte(returnType) == 0x41u) {
                targetStructSym = "@" + recordOp("struct_desc", returnType);
            }
            paramCount = static_cast<u32>(h->argumentVariables.size());
            if (paramCount > 0u) {
                std::vector<string> pEntries;
                pEntries.reserve(paramCount);
                for (const auto &p : h->argumentVariables) {
                    const string pNameSym = emitUtf8(p.name);
                    const string pDescSym = (edk::ids::KindByte(p.type) == 0x41u)
                        ? ("@" + recordOp("struct_desc", p.type)) : string("null");
                    const auto [pAttrsSym, pAttrsCnt] = emitAttrsFor(p.id, h->id);
                    pEntries.push_back(std::format(
                        "%EasyAttrHookParam {{ ptr {}, ptr {}, ptr {}, i32 {}, i32 {} }}",
                        pNameSym, pDescSym, pAttrsSym, static_cast<i32>(p.type), pAttrsCnt));
                }
                paramsSym = std::format("@.easy_hk_params_{}", hi);
                consts << paramsSym << " = private constant [" << pEntries.size() << " x %EasyAttrHookParam] [\n";
                for (size_t i = 0; i < pEntries.size(); ++i)
                    consts << (i ? ",\n  " : "  ") << pEntries[i];
                consts << "\n], align " << ptrAlign << "\n";
            }

            // Emit universal PfnAttrHookInvoke thunk once per handler
            auto [tit, needThunk] = handlerThunks.try_emplace(
                h->id, std::format("@easy_attr_hook_thunk_{:08X}", h->id));
            thunkSym = tit->second;
            if (needThunk) {
                std::ostringstream fn;
                fn << "define internal i32 " << thunkSym
                   << "(i32 %argc, ptr %args, ptr %out_ret, ptr %out_err) {\nentry:\n"
                   << "  %ok_n = icmp eq i32 %argc, " << h->argumentVariables.size() << "\n"
                   << "  br i1 %ok_n, label %invoke, label %bad_args\n"
                   << "bad_args:\n"
                   << "  ret i32 -1\n"
                   << "invoke:\n";

                string callArgs;
                for (size_t pi = 0; pi < h->argumentVariables.size(); ++pi) {
                    const auto &p = h->argumentVariables[pi];
                    const string pfx = std::format("p{}_", pi);
                    const bool byRef = (p.flags & 2u) != 0u;
                    if (!callArgs.empty()) callArgs += ", ";
                    fn << "  %" << pfx << "slot = getelementptr %MDATA_INF, ptr %args, i32 " << pi << "\n";

                    if (byRef) {
                        // 显式“参考”参数：调用方在 MDataInf 中已传入变量槽位地址 (T* / void**)
                        fn << "  %" << pfx << "refp = load ptr, ptr %" << pfx << "slot, align 1\n";
                        callArgs += "ptr %" + pfx + "refp";
                    } else if (records.indirectParam(p)) {
                        // 易语言按槽位地址 (void**) 间接传递的非参考参数（结构体/JSON/文本型/字节集/数组）
                        fn << "  %" << pfx << "raw = load ptr, ptr %" << pfx << "slot, align 1\n"
                           << "  %" << pfx << "box = alloca ptr, align 8\n"
                           << "  store ptr %" << pfx << "raw, ptr %" << pfx << "box, align 1\n";
                        callArgs += "ptr %" + pfx + "box";
                    } else if (p.type == abi::sdt_all) {
                        fn << "  %" << pfx << "any = call %easy_any @easy_load_any(ptr %" << pfx << "slot)\n";
                        callArgs += "%easy_any %" + pfx + "any";
                    } else {
                        const string irTy = string(records.scalarType(p.type));
                        fn << "  %" << pfx << "v = load " << irTy << ", ptr %" << pfx << "slot, align 1\n";
                        callArgs += irTy + " %" + pfx + "v";
                    }
                    if (p.flags & 4u) callArgs += ", i32 1";
                }

                const bool syncFallible = !sp.isAsync && sp.isFallible;
                if (syncFallible) {
                    fn << "  %hk_err_local = alloca " << recordName(abi::kErrorInfoDataType) << ", align 8\n"
                       << "  store " << recordName(abi::kErrorInfoDataType) << " zeroinitializer, ptr %hk_err_local, align 1\n"
                       << "  %hk_err_has_out = icmp ne ptr %out_err, null\n"
                       << "  %hk_err_ptr = select i1 %hk_err_has_out, ptr %out_err, ptr %hk_err_local\n";
                    if (!callArgs.empty()) callArgs += ", ";
                    callArgs += "ptr %hk_err_ptr";
                }

                const char *handlerCc = records.handlerCallingConvention(*h);
                callArgs = records.decorateHandlerArgs(*h, callArgs);

                auto emitFallibleReturnCheck = [&](const string &okLbl) {
                    if (!syncFallible) return;
                    fn << "  %hk_ecode = load i32, ptr %hk_err_ptr, align 1\n"
                       << "  %hk_failed = icmp ne i32 %hk_ecode, 0\n"
                       << "  br i1 %hk_failed, label %hk_err_exit, label %" << okLbl << "\n"
                       << "hk_err_exit:\n"
                       << "  ret i32 1\n"
                       << okLbl << ":\n";
                };

                if (sp.isAsync) {
                    fn << "  %tid = call " << handlerCc << "i64 @" << scalarName(h->id)
                       << "(" << callArgs << ")\n"
                       << "  %has_ret = icmp ne ptr %out_ret, null\n"
                       << "  br i1 %has_ret, label %store_ret, label %done\n"
                       << "store_ret:\n"
                       << "  store %MDATA_INF zeroinitializer, ptr %out_ret, align 1\n"
                       << "  store i64 %tid, ptr %out_ret, align 1\n"
                       << "  %rt_tag = getelementptr %MDATA_INF, ptr %out_ret, i32 0, i32 1\n"
                       << "  store i32 " << static_cast<int>(abi::sdt_int64) << ", ptr %rt_tag, align 1\n"
                       << "  br label %done\n"
                       << "done:\n"
                       << "  ret i32 0\n}\n";
                } else if (h->resultType != 0u) {
                    const string retTy = records.userReturnType(h->resultType);
                    fn << "  %hres = call " << handlerCc << retTy << " @" << scalarName(h->id)
                       << "(" << callArgs << ")\n";
                    emitFallibleReturnCheck("hk_ok_ret");
                    fn << "  %has_ret = icmp ne ptr %out_ret, null\n"
                       << "  br i1 %has_ret, label %store_ret, label %done\n"
                       << "store_ret:\n"
                       << "  store %MDATA_INF zeroinitializer, ptr %out_ret, align 1\n";
                    if (h->resultType == abi::sdt_all) {
                        fn << "  call void @easy_store_any(ptr %out_ret, %easy_any %hres)\n";
                    } else {
                        fn << "  store " << retTy << " %hres, ptr %out_ret, align 1\n"
                           << "  %rt_tag = getelementptr %MDATA_INF, ptr %out_ret, i32 0, i32 1\n"
                           << "  store i32 " << static_cast<int>(h->resultType) << ", ptr %rt_tag, align 1\n";
                    }
                    fn << "  br label %done\n"
                       << "done:\n"
                       << "  ret i32 0\n}\n";
                } else {
                    fn << "  call " << handlerCc << "void @" << scalarName(h->id)
                       << "(" << callArgs << ")\n";
                    emitFallibleReturnCheck("hk_ok_void");
                    fn << "  ret i32 0\n}\n";
                }
                out << fn.str();
            }
        }

        const string regGlobal = std::format("@.easy_hk_reg_{}", hi);
        consts << regGlobal << " = private constant %EasyAttrHookReg { "
               << "ptr " << attrNameSym
               << ", ptr " << attrValSym
               << ", ptr " << ownerNameSym
               << ", ptr " << targetNameSym
               << ", ptr " << ownerAttrsSym
               << ", ptr " << targetAttrsSym
               << ", ptr " << paramsSym
               << ", ptr " << targetStructSym
               << ", ptr " << thunkSym
               << ", ptr null"
               << ", i32 " << edk::attrs::kAttrHookAbiVersion
               << ", i32 " << regStructSize
               << ", i32 " << static_cast<u32>(sp.targetKind)
               << ", i32 " << regFlags
               << ", i32 " << static_cast<i32>(sp.targetId)
               << ", i32 " << ownerAttrsCnt
               << ", i32 " << targetAttrsCnt
               << ", i32 " << paramCount
               << ", i32 " << static_cast<i32>(returnType)
               << ", i32 0 }, align " << ptrAlign << "\n";

        const string cmdSym = getCmdSymbol(sp.libIdx, sp.cmdSlot);
        const string rp = std::format("hk{}_", hi);
        regBody << "  store [1 x %MDATA_INF] zeroinitializer, ptr %rbuf, align 1\n"
                << "  store %MDATA_INF zeroinitializer, ptr %rret, align 1\n"
                << "  %" << rp << "p = ptrtoint ptr " << regGlobal << " to " << ptrIntTy << "\n"
                << "  store " << ptrIntTy << " %" << rp << "p, ptr %rbuf, align 1\n"
                << "  %" << rp << "t = getelementptr %MDATA_INF, ptr %rbuf, i32 0, i32 1\n"
                << "  store i32 " << static_cast<int>(ptrTag) << ", ptr %" << rp << "t, align 1\n";
        emitLibCall(regBody, sp.libIdx, sp.cmdSlot, cmdSym, "%rret", 1, "%rbuf");
    }

    regBody << "  ret void\n}\n";
    out << consts.str() << regBody.str();
}
