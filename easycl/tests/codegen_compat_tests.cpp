// 代码生成回归测试：官方扩展库窗口类型重定位、菜单属性、链式对象调用、跨结构体封送与模块兼容性回归。

#include "codegen_test_helpers.hpp"

namespace easyc::tests::codegen {

// 批量实测回归：relocate_window_type 扩展、win32::菜单属性读取、嵌套 SDK POD 结构体 DLL 封送、
// 链式 SDK 临时对象接收者、以及已编译 .ec 模块内部免除宿主严格 10165 拦截。
void TestBatchRealWorldCompatibilityFixes() {
    // 1. edk::runtime::relocate_window_type 覆盖官方扩展库引用旧 krnln 类型（对象/字体/标签）
    using edk::runtime::relocate_window_type;
    CHECK(relocate_window_type("F86EC5989E044d42BC98C692C0B54727", 0x00010030u, 13) == 0x000E0030u); // eExcel2000
    CHECK(relocate_window_type("F30A56A231354a4a81AB13B54EF21665", 0x00010030u, 5) == 0x00060030u);  // eWord2000
    CHECK(relocate_window_type("39A8BFA9AFF74dc9AC2C9ED581FB0510", 0x00010030u, 5) == 0x00060030u);  // ePPT2000
    CHECK(relocate_window_type("5014D8FA6DCA40b68FA626D8183666EB", 0x00010030u, 2) == 0x00030030u);  // HtmlView
    CHECK(relocate_window_type("AF6AD80AA4244A59AFB3D83ECF5173CC", 0x00010004u, 4) == 0x00050004u);  // iext2
    CHECK(relocate_window_type("707ca37322474f6ca841f0e224f4b620", 0x0001000au, 4) == 0x0005000au);  // internet
    CHECK(relocate_window_type("unknown", 0x00010030u, 5) == 0x00010030u);

    SyntheticEnv env;
    // 在槽 3 (win32) 注册类型 3「菜单」（不带 WindowUnit 标志，但带标题属性）和对象成员命令 WriteProp
    abi::unit_property menuProps[1]{};
    menuProps[0].m_szName = "标题"; menuProps[0].m_szEgName = "caption"; menuProps[0].m_shtType = abi::PropertyKind::Text;
    env.win32Types[2].m_szName = "菜单"; env.win32Types[2].m_szEgName = "menu";
    env.win32Types[2].m_dwState = abi::DataTypeState::None;
    env.win32Types[2].m_nPropertyCount = 1; env.win32Types[2].m_pPropertyBegin = menuProps;

    abi::arg_info writePropArgs[1]{}; writePropArgs[0].m_dtType = abi::sdt_text;
    abi::cmd_info win32Cmds[1]{};
    win32Cmds[0].m_szName = "写属性"; win32Cmds[0].m_szEgName = "WriteProp";
    win32Cmds[0].m_shtCategory = -1; win32Cmds[0].m_dtRetValType = abi::sdt_bool;
    win32Cmds[0].m_nArgCount = 1; win32Cmds[0].m_pBeginArgInfo = writePropArgs;
    env.win32Lib.m_nCmdCount = 1; env.win32Lib.m_pBeginCmdInfo = win32Cmds;

    // 在槽 2 (thirdLib) 注册 GetApp() -> win32::对象 (0x00030030) 和 POD 结构类型 1「矩形」(4 x i32)
    abi::cmd_info thirdCmds[1]{};
    thirdCmds[0].m_szName = "取程序对象"; thirdCmds[0].m_szEgName = "GetApp";
    thirdCmds[0].m_shtCategory = 1; thirdCmds[0].m_dtRetValType = 0x00030030u;
    env.thirdLib.m_nCmdCount = 1; env.thirdLib.m_pBeginCmdInfo = thirdCmds;

    auto m = env.makeBaseModel();
    const u32 asmId = m.assemblies[0].id, mainId = m.handlers[0].id;

    // 2. win32::菜单 (0x00030003) 应按 i64 窗口组件句柄处理，读取 .标题 走 @krnl_MReadProperty
    constexpr u32 menuSubId = 0x040A0001u, menuParamId = 0x250A0001u, txtLocId = 0x250A0002u;
    SetStatements(AddHandler(m, menuSubId, asmId, "on_menu", abi::sdt_int, 0,
                             {MakeVar(menuParamId, "item", 0x00030003u)},
                             {MakeVar(txtLocId, "cap", abi::sdt_text)}), {
        CallStmt(0, 0, {VarRef(txtLocId), VarRef(menuParamId, {{1u, 0x00030003u}})}),
        CallStmt(1, 0, {NumArg(0)}),
    });

    // 3. 链式 SDK 调用接收者：thirdLib.GetApp().WriteProp("DisplayAlerts")
    edk::bytes chainedCall{Tb(Tok::CallStatement)};
    AppendU32(chainedCall, 0u); AppendU16(chainedCall, 2u); AppendU16(chainedCall, 0u);
    AppendU32(chainedCall, 0u); AppendU32(chainedCall, 0u);
    chainedCall.push_back(Tb(Tok::ReferenceBegin));
    AppendU32(chainedCall, eobjparse::program::kCallResultReferenceId);
    chainedCall.push_back(Tb(Tok::ArrayIndexBegin));
    const auto innerCall = CallExpr(0u, 1u, {});
    chainedCall.insert(chainedCall.end(), innerCall.begin(), innerCall.end());
    chainedCall.push_back(Tb(Tok::ReferenceEnd));
    const auto argTxt = TextArg("DisplayAlerts");
    chainedCall.insert(chainedCall.end(), argTxt.begin(), argTxt.end());
    chainedCall.push_back(Tb(Tok::ArgumentsEnd));

    // 4. 用户结构嵌套 SDK POD 结构 (thirdTypes[0], 3 x i32) 传入 DLL 命令
    constexpr u32 outerDtId = 0x410A0001u, copyDllId = 0x0A0A0001u, outerVarId = 0x250A0003u;
    {
        easyc::program::DataType dt;
        dt.id = outerDtId; dt.name = "WrapSdkPod";
        dt.memberList = {
            MakeVar(0x350A0001u, "pod", 0x00020001u),
            MakeVar(0x350A0002u, "tail", abi::sdt_int),
        };
        dt.memberCount = 2;
        dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
        m.dataTypes.push_back(std::move(dt));
    }
    AddDll(m, copyDllId, "CopyWrap", 0, {{0x0A0A0101u, outerDtId, 0}});
    m.handlers[0].localVariables.push_back(MakeVar(outerVarId, "w", outerDtId));
    SetStatements(m.handlers[0], {
        chainedCall,
        CallStmt(copyDllId, 0xFFFDu, {VarRef(outerVarId)}),
        CallStmt(1, 0, {NumArg(0)}),
    });
    const auto out = Emit(m, env.libs(), {mainId, menuSubId});
    const auto menuFn = FnBody(out.llvmModule, "@easy_method_040A0001(");
    const auto mainFn = FnBody(out.llvmModule, "@easy_method_04010001(");
    CHECK(Has(menuFn, "i64 %arg") && Has(menuFn, "@krnl_MReadProperty("));
    CHECK(Has(mainFn, "easy_dyn_call_lib_cmd(i32 1, i32 0,") && Has(mainFn, "easy_dyn_call_lib_cmd(i32 2, i32 0,"));
    CHECK(Has(mainFn, "<{<{i32, i32, i32}>, i32}>"));

    // 5. 导入 .ec 模块内部子程序免除宿主严格 10165 拦截（如精易模块 11.1.5 内部传字面量给 取指针_文本型）
    auto m3 = env.makeBaseModel();
    constexpr u32 modHelperId = 0x040A0010u, modCallerId = 0x040A0011u;
    SetStatements(AddHandler(m3, modHelperId, asmId, "ptr_of_text", abi::sdt_int, 0,
                             {MakeVar(0x250A0010u, "s", abi::sdt_text, 2)}), {CallStmt(1, 0, {NumArg(0)})});
    SetStatements(AddHandler(m3, modCallerId, asmId, "mod_caller", abi::sdt_int), {
        CallStmt(modHelperId, 0xFFFEu, {TextArg("0123456789")}),
        CallStmt(1, 0, {NumArg(0)}),
    });
    eobjparse::sections::SystemInfo sys;
    sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
    sys.charset = easyc::text::Charset::Utf8;
    eobjparse::sections::UserInfo uinfo;
    std::map<u32, std::string> importedMods{{modCallerId, "精易模块"}};
    easyc::projection::Input in;
    in.program = &m3; in.systemInfo = &sys; in.userInfo = &uinfo;
    in.runtimeCharset = easyc::text::Charset::Utf8;
    in.settings.rawByRefPassing = 0;
    in.importedHandlerModules = &importedMods;
    easyc::codegen::EncodedProgram modOut;
    modOut.kind = sys.target;
    modOut.ids = {mainId, modHelperId, modCallerId};
    easyc::codegen::EmitLlvmProgram(m3, in, env.libs(), false, modOut, false, false, false,
                                    easyc::codegen::LinkMode::Dynamic,
                                    easyc::codegen::SourceDebug::Disabled, nullptr, false);
    CHECK(Has(FnBody(modOut.llvmModule, "@easy_method_040A0011("), "@easy_method_040A0010(ptr"));

    // 6. 旧版 .ec 顶层裸表达式赋值（如 `相减(a, b) = 1`）：按求值顺序执行两侧表达式，不抛 unsupported semantics
    {
        auto m4 = env.makeBaseModel();
        constexpr u32 helperId = 0x040A0020u;
        SetStatements(AddHandler(m4, helperId, asmId, "sub_helper", abi::sdt_int), {
            CallStmt(1u, 0u, {NumArg(2)}),
        });
        SetStatements(m4.handlers[0], {
            CallStmt(0u, 0u, {CallExpr(helperId, 0xFFFEu), NumArg(1)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto assignOut = Emit(m4, env.libs(), {mainId, helperId});
        const auto mainFn4 = FnBody(assignOut.llvmModule, "@easy_method_04010001(");
        CHECK(Has(mainFn4, "@easy_method_040A0020()") && Has(mainFn4, "ret i32 0"));
    }

    // 7. 返回窗口组件的子程序调用直接读写属性（如 `代码框_取颜色组件(i).颜色 = 值`）
    {
        auto m5 = env.makeBaseModel();
        constexpr u32 kCtrlType = 0x00030001u;  // win32 (lib index 2 -> libId 3), type 1
        abi::unit_property winProps[2]{};
        winProps[0].m_szName = "左边"; winProps[0].m_shtType = abi::PropertyKind::Int;
        winProps[1].m_szName = "颜色"; winProps[1].m_shtType = abi::PropertyKind::Color;
        abi::lib_data_type_info winTypes[1]{};
        winTypes[0].m_szName = "颜色框";
        winTypes[0].m_dwState = abi::DataTypeState::WindowUnit;
        winTypes[0].m_nPropertyCount = 2;
        winTypes[0].m_pPropertyBegin = winProps;
        abi::lib_info win32Ctrl = env.win32Lib;
        win32Ctrl.m_nDataTypeCount = 1;
        win32Ctrl.m_pDataType = winTypes;

        constexpr u32 kGetCtrl = 0x040A0030u;
        constexpr u32 kColorLocal = 0x050A0031u;
        SetStatements(AddHandler(m5, kGetCtrl, asmId, "get_ctrl", kCtrlType, 0,
                                 {MakeVar(0x250A0030u, "c", kCtrlType)}), {
            CallStmt(1u, 0u, {VarRef(0x250A0030u)}),
        });
        // 构造 CallResult(get_ctrl(c)).属性2 的编码字节流
        auto callPropRef = [&](u32 propOneBased) {
            edk::bytes b{
                Tb(Tok::VariableReference),
                Tb(Tok::ReferenceBegin),
            };
            AppendU32(b, 0x0500FFFEu);
            b.push_back(Tb(Tok::ArrayIndexBegin));
            b.append(CallExpr(kGetCtrl, 0xFFFEu, {VarRef(0x050A0032u)}));
            b.push_back(Tb(Tok::MemberAccess));
            AppendU32(b, propOneBased);
            AppendU32(b, kCtrlType);
            b.push_back(Tb(Tok::ReferenceEnd));
            return b;
        };
        m5.handlers[0].localVariables = {
            MakeVar(kColorLocal, "clr", abi::sdt_int),
            MakeVar(0x050A0032u, "ctrl", kCtrlType),
        };
        SetStatements(m5.handlers[0], {
            CallStmt(0u, 0u, {callPropRef(2u), NumArg(255)}),
            CallStmt(0u, 0u, {VarRef(kColorLocal), callPropRef(2u)}),
            CallStmt(1u, 0u, {VarRef(kColorLocal)}),
        });
        const auto propOut = Emit(m5, {&env.ertLib, &env.thirdLib, &win32Ctrl}, {mainId, kGetCtrl});
        const auto mainFn5 = FnBody(propOut.llvmModule, "@easy_method_04010001(");
        CHECK(Has(mainFn5, "@easy_method_040A0030(") &&
              Has(mainFn5, "@krnl_MWriteProperty(") &&
              Has(mainFn5, "@krnl_MReadProperty("));
    }

    // 8. x64 指针型参考参数（如 EThread::启动线程 的 线程句柄）接旧 32 位 整数型 变量：
    //    走临时 64 位栈槽中转并在返回后截断写回，避免 8 字节越界写 4 字节变量。
    {
        auto m6 = env.makeBaseModel();
        abi::arg_info ptrRefArg{};
        ptrRefArg.m_szName = "handle_out";
        ptrRefArg.m_dtType = abi::sdt_ptr;
        ptrRefArg.m_dwState = abi::ArgState::ReceiveVar;
        abi::cmd_info ptrCmd{};
        ptrCmd.m_szName = "MakeHandle";
        ptrCmd.m_szEgName = "MakeHandle";
        ptrCmd.m_shtCategory = 1;
        ptrCmd.m_dtRetValType = abi::sdt_bool;
        ptrCmd.m_nArgCount = 1;
        ptrCmd.m_pBeginArgInfo = &ptrRefArg;
        abi::lib_info ptrLib = env.thirdLib;
        ptrLib.m_nCmdCount = 1;
        ptrLib.m_pBeginCmdInfo = &ptrCmd;

        constexpr u32 kHandleVar = 0x050A0040u;
        m6.handlers[0].localVariables = {MakeVar(kHandleVar, "h", abi::sdt_int)};
        SetStatements(m6.handlers[0], {
            CallStmt(0u, 1u, {VarRef(kHandleVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto x64Out = Emit(m6, {&env.ertLib, &ptrLib, &env.win32Lib}, {mainId}, true);
        const auto mainFn6 = FnBody(x64Out.llvmModule, "@easy_method_04010001(");
        const bool hasD1010 = std::ranges::any_of(x64Out.warnings, [](const std::string& w) {
            return Has(w, "警告(D1010)") && Has(w, "MakeHandle") && Has(w, "平台正整数型");
        });
        CHECK(Has(mainFn6, "%sdk_ptr_ref") && Has(mainFn6, "alloca i64") && Has(mainFn6, "trunc i64") && hasD1010);

        m6.handlers[0].localVariables = {MakeVar(kHandleVar, "h", abi::sdt_ptr)};
        const auto x64Clean = Emit(m6, {&env.ertLib, &ptrLib, &env.win32Lib}, {mainId}, true);
        CHECK(x64Clean.warnings.empty());
    }

    // 9. 被屏蔽（0x20|0x40，实参为空）的 判断 / 如果 在标量栈帧与混合置入代码栈帧中均能正常生成代码
    {
        auto m7 = env.makeBaseModel();
        constexpr u32 kLocal = 0x050A0050u;
        constexpr u32 kMixed = 0x040A0051u;
        const u8 incX[] = {0xFF, 0x45, 0xFC};
        auto buildRows = [&](bool mixed) {
            std::vector<edk::bytes> stmts{
                TagOnly(Tok::SwitchBegin),
                Call(Tb(Tok::CaseStatement), 0u, 0u, {}, 0x0060u),
                CallStmt(0u, 0u, {VarRef(kLocal), NumArg(7)}),
                TagOnly(Tok::CaseBranchEnd),
                TagOnly(Tok::DefaultSeparator),
                TagOnly(Tok::DefaultBranchEnd),
                TagOnly(Tok::SwitchEnd),
                Call(Tb(Tok::IfStatement), 0u, 0u, {}, 0x0060u),
                mixed ? CallStmt(2u, 0u, {ByteArrayArg(incX)}) : CallStmt(0u, 0u, {VarRef(kLocal), NumArg(8)}),
                TagOnly(Tok::ElseSeparator),
                CallStmt(0u, 0u, {VarRef(kLocal), NumArg(9)}),
                TagOnly(Tok::IfBranchEnd),
                TagOnly(Tok::IfEnd),
                CallStmt(1u, 0u, {VarRef(kLocal)}),
            };
            return stmts;
        };
        m7.handlers[0].localVariables = {MakeVar(kLocal, "v", abi::sdt_int)};
        SetStatements(m7.handlers[0], buildRows(false));
        SetStatements(AddHandler(m7, kMixed, asmId, "shielded_mixed", abi::sdt_int, 0, {},
                                 {MakeVar(kLocal, "v", abi::sdt_int)}), buildRows(true));
        const auto shOut = Emit(m7, env.libs(), {mainId, kMixed});
        const auto scalarFn = FnBody(shOut.llvmModule, "@easy_method_04010001(");
        CHECK(Has(scalarFn, "br i1 true, label %case_body") && Has(scalarFn, "store i32 7,"));
        CHECK(Has(shOut.llvmModule, "easy_method_040A0051") && Has(shOut.llvmModule, ".byte 255,69,252"));
    }

    // 10. 跨自定义结构体传参给 DLL 命令（如不同模块各自声明一份 WSADATA 结构）：按实参实际结构布局封送
    {
        auto m8 = env.makeBaseModel();
        constexpr u32 kDeclRec = 0x410A0060u, kArgRec = 0x410A0061u;
        constexpr u32 kDllId = 0x0A0A0060u, kArgVar = 0x050A0060u;
        {
            easyc::program::DataType dt;
            dt.id = kDeclRec; dt.name = "SocketInfoA";
            dt.memberList = {MakeVar(0x350A0060u, "a", abi::sdt_int), MakeVar(0x350A0061u, "b", abi::sdt_int)};
            dt.memberCount = 2;
            dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
            m8.dataTypes.push_back(std::move(dt));
        }
        {
            easyc::program::DataType dt;
            dt.id = kArgRec; dt.name = "SocketInfoB";
            auto fixedBytes = MakeVar(0x350A0063u, "desc", abi::sdt_byte);
            fixedBytes.dimensions = 1;
            fixedBytes.arrayBounds = {4};
            dt.memberList = {MakeVar(0x350A0062u, "ver", abi::sdt_short), fixedBytes};
            dt.memberCount = 2;
            dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
            m8.dataTypes.push_back(std::move(dt));
        }
        AddDll(m8, kDllId, "WSAStartup", abi::sdt_int,
               {{0x0A0A0601u, abi::sdt_short, 0}, {0x0A0A0602u, kDeclRec, 2}});
        constexpr u32 kConnectDllId = 0x0A0A0061u;
        AddDll(m8, kConnectDllId, "connect", abi::sdt_int,
               {{0x0A0A0611u, abi::sdt_int, 0}, {0x0A0A0612u, abi::sdt_int, 0}, {0x0A0A0613u, abi::sdt_int, 0}});
        m8.handlers[0].localVariables = {MakeVar(kArgVar, "ws", kArgRec)};
        SetStatements(m8.handlers[0], {
            CallStmt(kDllId, 0xFFFDu, {NumArg(257), VarRef(kArgVar)}),
            CallStmt(kConnectDllId, 0xFFFDu, {NumArg(1), VarRef(kArgVar), NumArg(16)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto dllOut = Emit(m8, env.libs(), {mainId});
        const auto dllFn = FnBody(dllOut.llvmModule, "@easy_method_04010001(");
        CHECK(Has(dllFn, "alloca <{i16, [4 x i8]}>") && Has(dllFn, "(i32 1, ptr %dll_record"));
    }

    // 11. DLL 参数允许 逻辑型 <-> 整型 隐式转换（如 Win32 OpenProcess(1, 假, pid)）
    //     且外部编译插件宏（ReservedCode::Macro）报明确 10161 诊断而非内部 unsupported semantics。
    {
        auto m9 = env.makeBaseModel();
        constexpr u32 kOpenProcId = 0x0A0A0070u;
        constexpr u32 kBoolParamDllId = 0x0A0A0071u;
        AddDll(m9, kOpenProcId, "OpenProcess", abi::sdt_int,
               {{0x0A0A0701u, abi::sdt_int, 0}, {0x0A0A0702u, abi::sdt_int, 0}, {0x0A0A0703u, abi::sdt_int, 0}});
        AddDll(m9, kBoolParamDllId, "SetFlag", abi::sdt_int,
               {{0x0A0A0711u, abi::sdt_bool, 0}});
        SetStatements(m9.handlers[0], {
            CallStmt(kOpenProcId, 0xFFFDu, {NumArg(1), BoolArg(false), NumArg(42)}),
            CallStmt(kBoolParamDllId, 0xFFFDu, {NumArg(7)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        const auto out9 = Emit(m9, env.libs(), {mainId});
        const auto fn9 = FnBody(out9.llvmModule, "@easy_method_04010001(");
        CHECK(Has(fn9, "icmp ne i32 0, 0") && Has(fn9, "icmp ne i32 7, 0"));

        auto mMacro = env.makeBaseModel();
        SetStatements(mMacro.handlers[0], {
            CallStmt(1u, 0u, {CallExpr(672u, 0u, {TextArg("Ling")})}),
        });
        bool got10161 = false;
        try {
            const auto outM = Emit(mMacro, env.libs(), {mainId});
            got10161 = std::ranges::any_of(outM.diagnostics, [](const auto& d) {
                return Has(d, "10161") && Has(d, "Ling");
            });
        } catch (const std::exception& err) {
            got10161 = Has(err.what(), "10161") && Has(err.what(), "Ling");
        }
        CHECK(got10161);

        // 非法插件名（路径穿越）报 10161；非常量实参报 10160
        auto mBadName = env.makeBaseModel();
        SetStatements(mBadName.handlers[0], {
            CallStmt(1u, 0u, {CallExpr(672u, 0u, {TextArg("../evil")})}),
        });
        bool gotBadName10161 = false;
        try {
            const auto outB = Emit(mBadName, env.libs(), {mainId});
            gotBadName10161 = std::ranges::any_of(outB.diagnostics, [](const auto& d) { return Has(d, "10161"); });
        } catch (const std::exception& err) {
            gotBadName10161 = Has(err.what(), "10161");
        }
        CHECK(gotBadName10161);

        auto mVarArg = env.makeBaseModel();
        constexpr u32 kLocalX = 0x250A0079u;
        mVarArg.handlers[0].localVariables = {MakeVar(kLocalX, "x", abi::sdt_int)};
        SetStatements(mVarArg.handlers[0], {
            CallStmt(1u, 0u, {CallExpr(672u, 0u, {TextArg("Ling"), VarRef(kLocalX)})}),
        });
        bool got10160 = false;
        try {
            const auto outV = Emit(mVarArg, env.libs(), {mainId});
            got10160 = std::ranges::any_of(outV.diagnostics, [](const auto& d) { return Has(d, "10160"); });
        } catch (const std::exception& err) {
            got10160 = Has(err.what(), "10160");
        }
        CHECK(got10160);
    }

    // 12. 置入代码仅含 mov eax, [ebp+0]; mov [ebp-4], eax 时由 MOV-only 优雅回退至影子帧；
    //     变体型数组（win32::Variant）作为 DLL 参数在 x86(16B) 与 x64(24B) 下自动封送/写回；
    //     DataType 成员含历史 >200 维数哨兵（0xF8）时按原版规则归一为非数组。
    {
        auto m10 = env.makeBaseModel();
        constexpr u32 kVarType = 0x00030031u; // win32::变体型
        constexpr u32 kDllAcc = 0x0A0A0080u;
        constexpr u32 kLocalEbp = 0x250A0080u;
        constexpr u32 kLocalVars = 0x250A0081u;
        constexpr u32 kLegacyRec = 0x410A0080u;
        constexpr u32 kLocalRec = 0x250A0082u;
        constexpr u32 kEbpFn = 0x040A0081u;
        const u8 readSavedEbp[] = {0x8B, 0x45, 0x00, 0x89, 0x45, 0xFC};

        {
            easyc::program::DataType dt;
            dt.id = kLegacyRec; dt.name = "LegacySentinelRec";
            auto f0 = MakeVar(0x350A0080u, "a", abi::sdt_text);
            auto f1 = MakeVar(0x350A0081u, "b", abi::sdt_text);
            f1.dimensions = 0xF8u;
            f1.rawDimensionSpec = 0x04FFFFFFu;
            dt.memberList = {f0, f1};
            dt.memberCount = 2;
            dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
            m10.dataTypes.push_back(std::move(dt));
        }
        AddDll(m10, kDllAcc, "AccessibleChildren", abi::sdt_int,
               {{0x0A0A0801u, kVarType, 8}});

        auto varArr = MakeVar(kLocalVars, "rgvar", kVarType, 0, 1);
        varArr.arrayBounds = {1};
        m10.handlers[0].localVariables = {varArr, MakeVar(kLocalRec, "rec", kLegacyRec)};
        SetStatements(m10.handlers[0], {
            CallStmt(kDllAcc, 0xFFFDu, {VarRef(kLocalVars)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        SetStatements(AddHandler(m10, kEbpFn, asmId, "read_saved_ebp", abi::sdt_int, 0, {},
                                 {MakeVar(kLocalEbp, "caller_ebp", abi::sdt_int)}), {
            CallStmt(2u, 0u, {ByteArrayArg(readSavedEbp)}),
            CallStmt(1u, 0u, {VarRef(kLocalEbp)}),
        });
        const auto out86 = Emit(m10, env.libs(), {mainId, kEbpFn});
        const auto fn86 = FnBody(out86.llvmModule, "@easy_method_04010001(");
        const auto ebpFn = FnBody(out86.llvmModule, "@easy_method_040A0081(");
        CHECK(Has(ebpFn, "movl (%ebp),%esi\\0Amovl %esi,(%edi)") &&
              Has(fn86, "getelementptr [2 x i64]") &&
              Has(fn86, "call void @krnl_MFree"));

        // x64 下验证变体型数组以 [3 x i64] (24B VARIANT) 封送且历史哨兵记录正常生成
        const auto out64 = Emit(m10, env.libs(), {mainId}, /*x64=*/true);
        const auto fn64 = FnBody(out64.llvmModule, "@easy_method_04010001(");
        CHECK(Has(fn64, "getelementptr [3 x i64]") && Has(fn64, "call void @krnl_MFree"));
    }

    // 13. DLL 结构体文本写回前通过 @easy_dll_is_readable_cstr (VirtualQuery) 校验指针可读性
    //     （兼容旧工程将 WSADATA.szDescription 声明为 文本型[257] 时被原生 API 写入原始 ASCII 字节）
    {
        auto m11 = env.makeBaseModel();
        constexpr u32 kWsaRec = 0x410A0090u, kWsaDll = 0x0A0A0090u, kWsaVar = 0x250A0090u;
        {
            easyc::program::DataType dt;
            dt.id = kWsaRec; dt.name = "WsaTextArr";
            auto desc = MakeVar(0x350A0091u, "szDescription", abi::sdt_text, 0, 1);
            desc.arrayBounds = {4};
            dt.memberList = {MakeVar(0x350A0090u, "wVersion", abi::sdt_short), desc};
            dt.memberCount = 2;
            dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
            m11.dataTypes.push_back(std::move(dt));
        }
        AddDll(m11, kWsaDll, "WSAStartup", abi::sdt_int,
               {{0x0A0A0901u, abi::sdt_short, 0}, {0x0A0A0902u, kWsaRec, 2}});
        m11.handlers[0].localVariables = {MakeVar(kWsaVar, "wsa", kWsaRec)};
        SetStatements(m11.handlers[0], {
            CallStmt(kWsaDll, 0xFFFDu, {NumArg(2), VarRef(kWsaVar)}),
            CallStmt(1u, 0u, {NumArg(0)}),
        });
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add({.targetId = kWsaDll, .targetKind = AttrKind::DllCommand, .name = "边界编码", .value = "GBK"});
        for (bool x64 : {false, true}) {
            const auto outU8 = Emit(m11, env.libs(), {mainId}, x64);
            const auto outGbk = Emit(m11, env.libs(), {mainId}, x64, &attrs);
            CHECK(Has(outU8.llvmModule, "call i1 @easy_dll_is_readable_cstr(") &&
                  Has(outU8.llvmModule, "@VirtualQuery(") &&
                  Has(outGbk.llvmModule, "call i1 @easy_dll_is_readable_cstr("));
        }
    }

    // 14. 整数型目标直接算术（b = b + 1）走原生 add i32 而非 fadd double + fptosi；
    //     长整数型目标（i64 = i32 + i32）走 add i64 保无溢出且不进 x87 FPU。
    {
        auto m12 = env.makeBaseModel();
        constexpr u32 kB = 0x250A0095u, kWide = 0x250A0096u;
        m12.handlers[0].localVariables = {MakeVar(kB, "b", abi::sdt_int), MakeVar(kWide, "w", abi::sdt_int64)};
        // SyntheticEnv: cmd 0 = Assign, cmd 3? Let's use Assign(0) with Add(5) — check builtin IDs!
        // Instead of guessing SyntheticEnv cmd indices, verify via real command index lookup:
        u32 addCmd = 0;
        for (int ci = 0; ci < env.ertLib.m_nCmdCount; ++ci) {
            if (env.ertLib.m_pBeginCmdInfo[ci].m_wReserved == u16(easyc::command::ReservedCode::Add)) {
                addCmd = static_cast<u32>(ci);
                break;
            }
        }
        if (addCmd != 0u) {
            SetStatements(m12.handlers[0], {
                CallStmt(0u, 0u, {VarRef(kB), CallExpr(addCmd, 0u, {VarRef(kB), NumArg(1)})}),
                CallStmt(0u, 0u, {VarRef(kWide), CallExpr(addCmd, 0u, {VarRef(kB), NumArg(2)})}),
                CallStmt(1u, 0u, {VarRef(kB)}),
            });
            const auto out12 = Emit(m12, env.libs(), {mainId});
            const auto fn12 = FnBody(out12.llvmModule, "@easy_method_04010001(");
            CHECK(Has(fn12, "add i32 ") && Has(fn12, "add i64 ") &&
                  !Has(fn12, "fadd double") && !Has(fn12, "fptosi double"));
        }
    }
}

} // namespace easyc::tests::codegen
