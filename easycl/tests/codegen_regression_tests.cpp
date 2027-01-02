// 代码生成回归测试主入口：变体型尺寸与库作用域、控件字体属性、语句标志/D1011/TargetSpec/CodeView 调试信息与 IrEmitter 校验。

#include "codegen_test_helpers.hpp"

namespace easyc::tests::codegen {

// Variant x86/x64 尺寸差异与第三方库同名 ComObject/Variant 作用域隔离
void TestVariantSizeAndLibraryScoping() {
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    m.handlers[0].localVariables = {
        MakeVar(0x05010001u, "v_win_com", 0x00030030u),
        MakeVar(0x05010002u, "v_win_var", 0x00030031u),
        MakeVar(0x05010003u, "v_ext_com", 0x00020001u),
        MakeVar(0x05010004u, "v_ext_var", 0x00020002u),
    };
    for (bool x64 : {false, true}) {
        const auto ir = Emit(m, env.libs(), {m.handlers[0].id}, x64).llvmModule;
        CHECK(Has(ir, "%easy_record_00030030 = type <{ptr, ptr}>"));
        CHECK(Has(ir, x64 ? "%easy_record_00030031 = type <{i64, ptr, ptr, i64}>"
                          : "%easy_record_00030031 = type <{i64, ptr, ptr}>"));
        CHECK(Has(ir, "%easy_record_00020001 = type <{i32, i32, i32}>"));
        CHECK(Has(ir, "%easy_record_00020002 = type <{i32, i32, i32}>"));
    }
}

// 字体整属性读写与第三方控件子属性解析
void TestFontWholePropertyAndThirdPartyControl() {
    SyntheticEnv env;
    auto m = env.makeBaseModel();
    auto& h = m.handlers[0];
    constexpr u32 kGridUnit = 0x16010002u, kGridType = 0x00020003u, kFontType = 0x00030004u;
    h.localVariables = {MakeVar(0x05010001u, "f", kFontType), MakeVar(0x05010002u, "s", abi::sdt_text)};
    SetStatements(h, {
        CallStmt(0, 0, {VarRef(0x05010001u), VarRef(kGridUnit, {{1, kGridType}})}),
        CallStmt(0, 0, {VarRef(kGridUnit, {{1, kGridType}}), VarRef(0x05010001u)}),
        CallStmt(0, 0, {VarRef(0x05010002u), VarRef(kGridUnit, {{1, kGridType}, {1, kFontType}})}),
    });
    eobjparse::sections::SystemInfo sys;
    sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
    sys.charset = easyc::text::Charset::Utf8;
    easyc::projection::Input in{.program = &m};
    in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
    for (bool x64 : {false, true}) {
        easyc::codegen::EncodedProgram out;
        out.ids = {h.id};
        out.units[kGridUnit] = {0x52010001u, kGridUnit, kGridType};
        easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, out, false, x64, x64,
                                        easyc::codegen::LinkMode::Dynamic);
        CHECK(Has(out.llvmModule, "@krnl_MReadProperty(i32 1375797249, i32 369164290, i32 0, i32 -1)"));
        CHECK(Has(out.llvmModule, "@krnl_WritePropertyNative(i32 1375797249, i32 369164290, i32 0, i32 -1, ptr "));
        CHECK(Has(out.llvmModule, "@krnl_MReadProperty(i32 1375797249, i32 369164290, i32 0, i32 0)"));
    }
}

// 编辑器无害 UI 标志（0x0001..0x0007 放行，未编译 0x0040 拦截）、隐式窗口成员 D1011 警告、多目标 Triple 与多文件调试信息
void TestFlagsWarningsTargetSpecsAndDebugInfo() {
    // 1. 编辑器无害标志 0x0001/0x0002/0x0004 vs 0x0040（普通 LLVM 与混合原生栈帧双路径）
    {
        abi::cmd_info cmds[7]{};
        using RC = easyc::command::ReservedCode;
        auto sc = [&](int i, const char* nm, RC rc, int n) { cmds[i].m_szName = nm; cmds[i].m_wReserved = static_cast<u16>(rc); cmds[i].m_nArgCount = n; };
        sc(0, "赋值", RC::Assign, 2);       sc(1, "返回", RC::Return, 1);       sc(2, "置入代码", RC::MachineCode, 1);
        sc(3, "判断循环首", RC::While, 1);  sc(4, "判断循环尾", RC::WhileTail, 0);
        sc(5, "判断", RC::Switch, 1);       sc(6, "不等于", RC::NotEqual, 2);
        abi::lib_info ert{}; ert.m_dwLibFormatVer = abi::lib_format_ver; ert.m_szGuid = abi::kErtLibraryGuid;
        ert.m_nMajorVersion = 1; ert.m_nLanguage = abi::lang::utf8; ert.m_nCmdCount = 7; ert.m_pBeginCmdInfo = cmds;

        auto run = [&](u16 tailFlags, bool mixed) {
            easyc::program::ProgramModel m;
            m.libraries.push_back(SyntheticEnv::mkLib("ert", abi::kErtLibraryGuid));
            m.assemblies.push_back({.id = 0x09010001u, .name = "启动程序集"});
            m.mainMethod = 0x04010001u;
            const u8 incX[] = {0xFF, 0x45, 0xFC};
            auto& h = AddHandler(m, 0x04010001u, 0x09010001u, "flag_test", abi::sdt_int, 0, {}, {MakeVar(0x25010001u, "x", abi::sdt_int)});
            SetStatements(h, {
                TagOnly(Tok::SwitchBegin),
                Call(Tb(Tok::CaseStatement), 5, 0, {CallExpr(6, 0, {VarRef(0x25010001u), NumArg(0)})}, 0x0002u),
                CallStmt(1, 0, {NumArg(0)}, 0x0001u), TagOnly(Tok::CaseBranchEnd), TagOnly(Tok::DefaultSeparator),
                Call(Tb(Tok::LoopBegin), 3, 0, {CallExpr(6, 0, {VarRef(0x25010001u), NumArg(0)})}, 0x0004u),
                mixed ? CallStmt(2, 0, {ByteArrayArg(incX)}, 0x0002u) : CallStmt(0, 0, {VarRef(0x25010001u), NumArg(0)}, 0x0002u),
                TagOnly(Tok::LoopBodyEnd), Call(Tb(Tok::LoopTail), 4, 0, {}, tailFlags),
                CallStmt(1, 0, {VarRef(0x25010001u)}, 0x0002u), TagOnly(Tok::DefaultBranchEnd), TagOnly(Tok::SwitchEnd),
            });
            return Emit(m, {&ert}, {0x04010001u}).llvmModule;
        };
        for (bool mixed : {false, true}) {
            CHECK(Has(run(0x0002u, mixed), "@easy_method_04010001("));
            bool threw = false;
            try { (void)run(0x0040u, mixed); } catch (const std::runtime_error&) { threw = true; }
            CHECK(threw);
        }
    }

    // 2. 代码生成阶段隐式根窗口成员 D1011 非阻断警告（正反例）
    {
        constexpr u32 kWinAsm = 0x19010001u, kH = 0x04010001u, kForm = 0x52010001u, kRoot = 0x06010001u, kLoc = 0x25010001u, kWinT = 0x00020001u;
        abi::cmd_info ertCmds[53]{};
        ertCmds[52].m_szName = "赋值"; ertCmds[52].m_szEgName = "Assign";
        ertCmds[52].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::Assign); ertCmds[52].m_nArgCount = 2;
        abi::lib_info ert{}; ert.m_dwLibFormatVer = abi::lib_format_ver; ert.m_szGuid = abi::kErtLibraryGuid; ert.m_szName = "ert";
        ert.m_nMajorVersion = 1; ert.m_nLanguage = abi::lang::utf8; ert.m_nCmdCount = 53; ert.m_pBeginCmdInfo = ertCmds;

        abi::unit_property winProps[3]{};
        winProps[0].m_szName = "左边"; winProps[1].m_szName = "顶边"; winProps[2].m_szName = "宽度";
        for (auto& p : winProps) p.m_shtType = abi::PropertyKind::Int;
        int winCmdIdx[1] = {0};
        abi::lib_data_type_info winTypes[1]{};
        winTypes[0].m_szName = "窗口"; winTypes[0].m_dwState = abi::DataTypeState::WindowUnit;
        winTypes[0].m_nPropertyCount = 3; winTypes[0].m_pPropertyBegin = winProps; winTypes[0].m_nCmdCount = 1; winTypes[0].m_pnCmdsIndex = winCmdIdx;
        abi::cmd_info winCmds[1]{}; winCmds[0].m_szName = "销毁"; winCmds[0].m_szEgName = "Destroy"; winCmds[0].m_shtCategory = -1;
        abi::lib_info winLib{}; winLib.m_dwLibFormatVer = abi::lib_format_ver; winLib.m_szGuid = "win32-test-guid"; winLib.m_szName = "win32";
        winLib.m_nMajorVersion = 1; winLib.m_nLanguage = abi::lang::utf8; winLib.m_nDataTypeCount = 1; winLib.m_pDataType = winTypes;
        winLib.m_nCmdCount = 1; winLib.m_pBeginCmdInfo = winCmds;

        eobjparse::sections::ProgramResource res;
        auto& form = res.forms.emplace_back();
        form.id = kForm; form.name = "_启动窗口"; form.record.assemblyId = kWinAsm;
        form.units.push_back({kRoot, kWinT});
        eobjparse::sections::SystemInfo sys; sys.target = eobjparse::sections::CompileTarget::WindowsForm; sys.charset = easyc::text::Charset::Utf8;

        auto runWin = [&](std::vector<edk::bytes> stmts) {
            easyc::program::ProgramModel m;
            m.libraries = {SyntheticEnv::mkLib("ert", abi::kErtLibraryGuid), SyntheticEnv::mkLib("win32", "win32-test-guid")};
            auto& a = m.assemblies.emplace_back(); a.id = kWinAsm; a.owner = kForm; a.name = "启动窗口";
            auto& h = AddHandler(m, kH, kWinAsm, "__启动窗口_创建完毕", 0, 0, {}, {MakeVar(kLoc, "x", abi::sdt_int)});
            SetStatements(h, stmts);
            easyc::projection::Input in{.program = &m}; in.resource = &res; in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
            easyc::codegen::EncodedProgram out; out.windowEntry = true; out.ids = {kH};
            out.units[kForm] = {kForm, kRoot, kWinT}; out.units[kRoot] = {kForm, kRoot, kWinT};
            easyc::codegen::EmitLlvmProgram(m, in, {&ert, &winLib}, false, out, false, false, false, easyc::codegen::LinkMode::Dynamic);
            return out;
        };
        const auto pos = runWin({CallStmt(52, 0, {VarRef(kLoc), VarRef(kRoot, {{3, kWinT}})}), CallStmt(52, 0, {VarRef(kRoot, {{3, kWinT}}), NumArg(500)}), CallStmt(0, 1)});
        CHECK(pos.diagnostics.empty());
        CHECK(std::ranges::any_of(pos.warnings, [](const auto& w) { return Has(w, "D1011") && Has(w, "_启动窗口.宽度"); }));
        CHECK(std::ranges::any_of(pos.warnings, [](const auto& w) { return Has(w, "D1011") && Has(w, "_启动窗口.销毁 ()"); }));
        const auto neg = runWin({CallStmt(52, 0, {VarRef(kLoc), VarRef(kForm, {{3, kForm}})}), CallStmt(0, 1, {}, 0, kForm)});
        CHECK(neg.diagnostics.empty() && std::ranges::none_of(neg.warnings, [](const auto& w) { return Has(w, "D1011"); }));
    }

    // 3. TargetSpec 重载：Win32 动态 / Win64 静态 / Linux / Android / HarmonyOS Triple 与调用约定
    {
        using namespace easyc::config;
        SyntheticEnv env;
        auto m = env.makeBaseModel();
        const u32 entryId = m.handlers[0].id;
        eobjparse::sections::SystemInfo sys; sys.target = eobjparse::sections::CompileTarget::WindowsConsole; sys.charset = easyc::text::Charset::Utf8;
        easyc::projection::Input in{.program = &m}; in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
        const auto stdcallDef = std::format("define internal x86_stdcallcc i32 @easy_method_{:08X}(", entryId);
        const auto cdeclDef = std::format("define internal i32 @easy_method_{:08X}(", entryId);

        auto emitSpec = [&](const TargetSpec& s) {
            easyc::codegen::EncodedProgram out; out.ids = {entryId};
            easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, out, s);
            CHECK(out.target == s);
            return out.llvmModule;
        };
        TargetSpec w32; w32.os = TargetOs::Windows; w32.arch = TargetArch::X86; w32.link = LinkMode::Dynamic;
        const auto ir32 = emitSpec(w32);
        CHECK(!Has(ir32, "target triple =") && Has(ir32, stdcallDef) && !Has(ir32, "@krnl_SetStaticEAppInfo"));

        const struct { TargetOs os; TargetArch arch; const char* triple; } targets[] = {
            {TargetOs::Windows, TargetArch::X64, "x86_64-pc-windows-msvc"},
            {TargetOs::Linux, TargetArch::X64, "x86_64-unknown-linux-gnu"},
            {TargetOs::Android, TargetArch::Arm64, "aarch64-linux-android28"},
            {TargetOs::Android, TargetArch::Armv7a, "armv7a-linux-androideabi28"},
            {TargetOs::Android, TargetArch::X64, "x86_64-linux-android28"},
            {TargetOs::HarmonyOS, TargetArch::Arm64, "aarch64-linux-ohos"},
            {TargetOs::HarmonyOS, TargetArch::X64, "x86_64-linux-ohos"},
        };
        for (const auto& t : targets) {
            TargetSpec s; s.os = t.os; s.arch = t.arch; s.link = LinkMode::Static; s.debug = SourceDebug::Disabled; s.output = OutputKind::Executable;
            const auto ir = emitSpec(s);
            CHECK(ir.starts_with(std::string("target triple = \"") + t.triple + "\"\n"));
            CHECK(Has(ir, cdeclDef) && !Has(ir, stdcallDef) && Has(ir, "@krnl_SetStaticEAppInfo"));
        }
    }

    // 4. 多文件 SourceMap + SourceIndex 偏移回溯 + CodeView / 无 SourceMap 默认回退 / Disabled 零调试 IR
    {
        using namespace easyc::config;
        SyntheticEnv env;
        auto m = env.makeBaseModel();
        const u32 asmId = m.assemblies[0].id;
        AddHandler(m, 0x04010002u, asmId, "辅助过程", abi::sdt_int);
        auto& mainH = m.handlers[0];
        auto& helperH = m.handlers[1];
        const auto callH = CallStmt(helperH.id, 0xFFFEu), ret0 = CallStmt(1, 0, {NumArg(0)}), ret1 = CallStmt(1, 0, {NumArg(1)});
        SetStatements(mainH, {callH, callH, ret0});
        SetStatements(helperH, {ret1});

        const u32 m0 = mainH.code.offsets[0], m1 = mainH.code.offsets[1], m2 = mainH.code.offsets[2], h0 = helperH.code.offsets[0];
        const u32 mOrig1 = 0x10u, mOrig2 = 0x10u + (m2 - m1), hOrig0 = 0x80u;
        easyc::program::SourceIndex dbgSrc;
        dbgSrc.handlers[mainH.id].passes = {{{m1, mOrig1}}};
        dbgSrc.handlers[helperH.id].passes = {{{0u, hOrig0}}};

        easyc::program::SourceMap sm;
        sm.declarations[{easyc::DiagnosticTargetKind::Subroutine, mainH.id, asmId, 0u}] = {"src/main.ez", 5, 1};
        sm.declarations[{easyc::DiagnosticTargetKind::Subroutine, helperH.id, asmId, 0u}] = {"lib/helper.ez", 18, 1};
        sm.statements[{mainH.id, mOrig1}] = {"src/main.ez", 7, 5};
        sm.statements[{mainH.id, mOrig2}] = {"src/main.ez", 8, 9};
        sm.statements[{helperH.id, hOrig0}] = {"lib/helper.ez", 20, 4};

        eobjparse::sections::SystemInfo sys; sys.target = eobjparse::sections::CompileTarget::WindowsConsole; sys.charset = easyc::text::Charset::Utf8;
        TargetSpec cv; cv.os = TargetOs::Windows; cv.arch = TargetArch::X86; cv.link = LinkMode::Dynamic; cv.debug = SourceDebug::CodeView;

        auto emitCv = [&](const easyc::program::SourceMap* smPtr, TargetSpec spec, bool dbg) {
            easyc::projection::Input in{.program = &m}; in.systemInfo = &sys; in.runtimeCharset = easyc::text::Charset::Utf8;
            in.debugBuild = dbg; in.sourceMap = smPtr;
            easyc::codegen::EncodedProgram out; out.ids = {mainH.id, helperH.id}; out.debugSources = dbgSrc;
            easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, out, spec);
            return out.llvmModule;
        };

        const auto ir = emitCv(&sm, cv, true);
        CHECK(Has(ir, "!1 = !DIFile(filename: \"main.ez\", directory: \"src\")") && Has(ir, "!DIFile(filename: \"helper.ez\", directory: \"lib\")") && !Has(ir, "easy_program.e"));
        CHECK(Has(ir, "!DISubprogram(name: \"easy_method_04010001\", scope: !1, file: !1, line: 5,") && Has(ir, "!DISubprogram(name: \"easy_method_04010002\", scope: !10, file: !10, line: 18,"));
        auto metaId = [&](std::string_view needle) -> std::string {
            const auto p = ir.find(needle);
            if (p == std::string::npos) return {};
            const auto ls = ir.rfind('\n', p), st = ls == std::string::npos ? 0 : ls + 1, eq = ir.find(" = ", st);
            return (eq == std::string::npos || eq > p) ? "" : ir.substr(st, eq - st);
        };
        const auto l7 = metaId("!DILocation(line: 7, column: 5, scope: !"), l8 = metaId("!DILocation(line: 8, column: 9, scope: !"), l20 = metaId("!DILocation(line: 20, column: 4, scope: !");
        CHECK(!l7.empty() && !l8.empty() && !l20.empty());
        CHECK(Has(ir, "call void asm sideeffect \"nop\", \"~{dirflag},~{fpsr},~{flags}\"(), !dbg " + l7));
        CHECK(Has(ir, "ret i32 0, !dbg " + l8) && Has(ir, "ret i32 1, !dbg " + l20));

        const auto ptsPos = ir.find("@easy_dbg_points =");
        CHECK(ptsPos != std::string::npos);
        if (ptsPos != std::string::npos) {
            const auto pts = std::string_view(ir).substr(ptsPos, ir.find("], section \".edbg\"", ptsPos) - ptsPos);
            CHECK(Has(pts, "i32 " + std::to_string(mainH.id) + ", i32 " + std::to_string(mOrig1)));
            CHECK(Has(pts, "i32 " + std::to_string(mainH.id) + ", i32 " + std::to_string(mOrig2)));
            CHECK(Has(pts, "i32 " + std::to_string(helperH.id) + ", i32 " + std::to_string(hOrig0)));
            CHECK(!Has(pts, "i32 " + std::to_string(mainH.id) + ", i32 " + std::to_string(m0) + ","));
            CHECK(!Has(pts, "i32 " + std::to_string(helperH.id) + ", i32 " + std::to_string(h0) + ","));
        }
        CHECK(!Has(ir, "@easy_debug_enter") && !Has(ir, "@easy_debug_point") && !Has(ir, "@easy_debug_leave"));

        const auto fb = emitCv(nullptr, cv, true);
        CHECK(Has(fb, "!1 = !DIFile(filename: \"easy_program.e\", directory: \".\")") && Has(fb, "!DISubprogram(name: \"easy_method_04010001\", scope: !1, file: !1, line: 1,"));

        TargetSpec rel = cv; rel.debug = SourceDebug::Disabled;
        const auto off = emitCv(&sm, rel, false);
        CHECK(!Has(off, "!DIFile") && !Has(off, "@easy_dbg_") && !Has(off, "@easy_debug_"));
    }
}

// IrEmitter 单元测试与核心 LLVM IR Golden 形态校验（含非调试 internal 链接优化 vs CodeView 调试外部符号）
void TestIrEmitterAndGoldenIrShapes() {
    using easyc::codegen::llvm_ir::IrEmitter;
    using namespace easyc::config;

    // 1. 转义、符号引号、平台符号修饰与零值字面量
    CHECK(IrEmitter::escapeBytes("abc") == "abc");
    CHECK(IrEmitter::escapeBytes(std::string_view("a\"b\\c\0\n\xFF", 8)) == "a\\22b\\5Cc\\00\\0A\\FF");
    CHECK(IrEmitter::quoteSymbol("krnl_Foo") == "\"krnl_Foo\"");
    CHECK(IrEmitter::quotedGlobal("a\"b") == "@\"a\\22b\"");

    TargetSpec win32; win32.os = TargetOs::Windows; win32.arch = TargetArch::X86;
    TargetSpec win64; win64.os = TargetOs::Windows; win64.arch = TargetArch::X64;
    TargetSpec lin64; lin64.os = TargetOs::Linux;   lin64.arch = TargetArch::X64;
    CHECK(IrEmitter::windowsSymbol("NotifySys", win32, 12) == "@\"\\01_NotifySys@12\"");
    CHECK(IrEmitter::windowsSymbol("NotifySys", win64, 12) == "@\"\\01NotifySys\"");
    CHECK(IrEmitter::windowsSymbol("NotifySys", lin64, 12) == "@\"NotifySys\"");

    CHECK(IrEmitter::zeroLiteral("ptr") == "null");
    CHECK(IrEmitter::zeroLiteral("float") == "0.0");
    CHECK(IrEmitter::zeroLiteral("double") == "0.0");
    CHECK(IrEmitter::zeroLiteral("%easy_any") == "zeroinitializer");
    CHECK(IrEmitter::zeroLiteral("i32") == "0");
    CHECK(IrEmitter::libraryStemLower("C:\\libs\\Exmlrpc.FNE") == "exmlrpc");
    CHECK(IrEmitter::libraryStemLower("lib/Internet.so") == "internet");

    // 2. 外部声明去重与命令符号登记
    std::map<std::string, std::string> extDecls;
    CHECK(IrEmitter::registerExternDecl(extDecls, "@foo", "declare void @foo()"));
    CHECK(!IrEmitter::registerExternDecl(extDecls, "@foo", "declare i32 @foo()"));
    CHECK(extDecls.size() == 1u && extDecls.at("@foo") == "declare void @foo()");

    std::set<std::string> cmdDecls;
    const auto q1 = IrEmitter::registerCommandDecl(cmdDecls, "krnl_Test");
    const auto q2 = IrEmitter::registerCommandDecl(cmdDecls, "krnl_Test");
    CHECK(q1 == "\"krnl_Test\"" && q2 == q1 && cmdDecls.size() == 1u && cmdDecls.contains("\"krnl_Test\""));

    // 3. Golden .ll 片段发射（常量、定义、基本块、分支、条件 !dbg 附加）
    {
        IrEmitter em;
        em.emitCStringConst("@.str.hi", "hi\n", /*unnamedAddr=*/true, /*align=*/1);
        em.emitBytesConst("@.raw.bin", std::string_view("\x01\x02", 2));
        em.declareFn("void @sink(ptr)");
        em.debugLocSuffix = ", !dbg !42";
        em.beginDefine("internal", "x86_stdcallcc ", "i32", "@golden_fn", "i1 %cond");
        em.label("entry");
        const auto p = em.value("getelementptr i8, ptr @.str.hi, i32 0");
        em.condBr("%cond", "yes", "no");
        em.label("yes");
        em.line("call void @sink(ptr " + p + ")");
        em.ret("i32 1");
        em.label("no");
        em.ret("i32 0");
        em.endDefine();

        const std::string expectedGolden =
            "@.str.hi = private unnamed_addr constant [4 x i8] c\"hi\\0A\\00\", align 1\n"
            "@.raw.bin = private constant [2 x i8] c\"\\01\\02\"\n"
            "declare void @sink(ptr)\n"
            "define internal x86_stdcallcc i32 @golden_fn(i1 %cond) {\n"
            "entry:\n"
            "  %v0 = getelementptr i8, ptr @.str.hi, i32 0\n"
            "  br i1 %cond, label %yes, label %no\n"
            "yes:\n"
            "  call void @sink(ptr %v0), !dbg !42\n"
            "  ret i32 1, !dbg !42\n"
            "no:\n"
            "  ret i32 0, !dbg !42\n"
            "}\n";
        CHECK(em.str() == expectedGolden);
    }

    // 4. 完整 Golden .ll 形态校验：非调试模式 internal 链接 vs CodeView 调试模式外部链接
    {
        SyntheticEnv env;
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        SetStatements(m.handlers[0], {CallStmt(1u, 0u, {NumArg(42)})});

        eobjparse::sections::SystemInfo sys;
        sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
        sys.charset = easyc::text::Charset::Utf8;
        easyc::projection::Input in{.program = &m};
        in.systemInfo = &sys;
        in.runtimeCharset = easyc::text::Charset::Utf8;

        TargetSpec relSpec;
        relSpec.os = TargetOs::Windows;
        relSpec.arch = TargetArch::X86;
        relSpec.link = LinkMode::Dynamic;
        relSpec.debug = SourceDebug::Disabled;
        easyc::codegen::EncodedProgram epRel;
        epRel.ids = {mainId};
        easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, epRel, relSpec);

        const std::string_view relMain = FnBody(epRel.llvmModule, "@easy_method_04010001(");
        const std::string expectedRelMain =
            "define internal x86_stdcallcc i32 @easy_method_04010001() #2 {\n"
            "entry:\n"
            "  ret i32 42\n"
            "after_return0:\n"
            "  ret i32 zeroinitializer\n"
            "}";
        CHECK(relMain == expectedRelMain);
        CHECK(Has(epRel.llvmModule, "@easy_dyn_core_guid = private constant ["));
        CHECK(Has(epRel.llvmModule, "@easy_dyn_program_info = constant %EasyDynamicProgramDescriptor {"));

        TargetSpec dbgSpec = relSpec;
        dbgSpec.debug = SourceDebug::CodeView;
        in.debugBuild = true;
        easyc::codegen::EncodedProgram epDbg;
        epDbg.ids = {mainId};
        easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, epDbg, dbgSpec);
        CHECK(Has(epDbg.llvmModule, "define x86_stdcallcc i32 @easy_method_04010001() #0 !dbg !"));
        CHECK(!Has(epDbg.llvmModule, "define internal x86_stdcallcc i32 @easy_method_04010001("));
    }
}

// 接入外部 clang 官方 LLVM IR Verifier：覆盖 x86/x64/Linux/Android/CodeView/内联汇编/DLL ABI/协程 IR 校验与反例拒绝
void TestClangOfficialIrVerification() {
    using namespace easyc::config;
    auto checkIr = [](std::string_view label, std::string_view ir, std::string_view triple) {
        std::string err;
        const bool ok = VerifyLlvmIrWithClang(ir, triple, &err);
        if (!ok) {
            std::cerr << "CLANG VERIFY FAILED [" << label << "] (" << triple << "):\n" << err << '\n';
        }
        CHECK(ok);
    };

    // 0. 负例验证：故意构造 SSA 未定义值与类型不匹配 IR，确认 clang Verifier 真实拒绝
    {
        std::string err;
        const bool rejected = !VerifyLlvmIrWithClang(
            "define i32 @bad() {\nentry:\n  %x = add i32 %undef_var, i64 1\n  ret i32 %x\n}\n",
            "x86_64-pc-windows-msvc", &err);
        CHECK(rejected && !err.empty());
    }

    // 1. 多目标代表性模块（Win32 动态、Win64 动态、Win64 静态、Linux x64 静态、Android arm64 静态、CodeView 调试）
    {
        SyntheticEnv env;
        auto m = env.makeBaseModel();
        const u32 mainId = m.handlers[0].id;
        const u32 asmId = m.assemblies[0].id;
        constexpr u32 kRecId = 0x41010001u, kDllId = 0x0A010001u, kHelperId = 0x04010002u;
        AddDataType(m, kRecId, "用户记录", {
            MakeVar(0x01010001u, "编号", abi::sdt_int),
            MakeVar(0x01010002u, "名称", abi::sdt_text),
        });
        AddDll(m, kDllId, "MessageBoxA", abi::sdt_int, {
            {0x0A010011u, abi::sdt_int, 0},
            {0x0A010012u, abi::sdt_text, 0},
            {0x0A010013u, abi::sdt_text, 0},
            {0x0A010014u, abi::sdt_int, 0},
        }, "user32.dll");
        auto& helper = AddHandler(m, kHelperId, asmId, "辅助函数", abi::sdt_int, 0,
                                  {MakeVar(0x06010001u, "输入", abi::sdt_int)});
        SetStatements(helper, {CallStmt(1u, 0u, {VarRef(0x06010001u)})});

        m.handlers[0].localVariables = {
            MakeVar(0x25010001u, "r", kRecId),
            MakeVar(0x25010002u, "v_var", 0x00030031u),
            MakeVar(0x25010003u, "s", abi::sdt_text),
            MakeVar(0x25010004u, "n", abi::sdt_int),
        };
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(0x25010003u), TextArg("你好OpenEasy")}),
            CallStmt(0u, 0u, {VarRef(0x25010004u), CallExpr(kHelperId, 0xFFFEu, {NumArg(7)})}),
            CallStmt(kDllId, 0xFFFDu, {NumArg(0), VarRef(0x25010003u), TextArg("标题"), NumArg(0)}),
            CallStmt(1u, 0u, {VarRef(0x25010004u)}),
        });

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.entries.push_back({.targetId = kDllId, .ownerId = 0u, .targetKind = AttrKind::DllCommand,
                                 .name = "边界编码", .value = "GBK"});

        const auto win32Dyn = Emit(m, env.libs(), {mainId, kHelperId}, false, &attrs);
        checkIr("win32-dynamic-dll-gbk", win32Dyn.llvmModule, "i686-pc-windows-msvc");

        const auto win64Dyn = Emit(m, env.libs(), {mainId, kHelperId}, true, &attrs);
        checkIr("win64-dynamic-dll-gbk", win64Dyn.llvmModule, "x86_64-pc-windows-msvc");

        // CodeView 调试信息 IR 校验
        eobjparse::sections::SystemInfo sys;
        sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
        sys.charset = easyc::text::Charset::Utf8;
        easyc::projection::Input in{.program = &m};
        in.systemInfo = &sys;
        in.runtimeCharset = easyc::text::Charset::Utf8;
        in.debugBuild = true;
        TargetSpec cvSpec;
        cvSpec.os = TargetOs::Windows;
        cvSpec.arch = TargetArch::X86;
        cvSpec.link = LinkMode::Dynamic;
        cvSpec.debug = SourceDebug::CodeView;
        easyc::codegen::EncodedProgram epCv;
        epCv.ids = {mainId, kHelperId};
        easyc::codegen::EmitLlvmProgram(m, in, env.libs(), false, epCv, cvSpec);
        checkIr("win32-codeview-debug", epCv.llvmModule, "i686-pc-windows-msvc");

        // Linux x64 & Android arm64 静态目标 IR 校验
        auto mPortable = env.makeBaseModel();
        SetStatements(mPortable.handlers[0], {CallStmt(1u, 0u, {NumArg(42)})});
        easyc::projection::Input inP{.program = &mPortable};
        inP.systemInfo = &sys;
        inP.runtimeCharset = easyc::text::Charset::Utf8;

        for (const auto& [label, os, arch] : std::vector<std::tuple<const char*, TargetOs, TargetArch>>{
                 {"win64-static", TargetOs::Windows, TargetArch::X64},
                 {"linux-x64-static", TargetOs::Linux, TargetArch::X64},
                 {"android-arm64-static", TargetOs::Android, TargetArch::Arm64},
             }) {
            TargetSpec s;
            s.os = os;
            s.arch = arch;
            s.link = LinkMode::Static;
            s.debug = SourceDebug::Disabled;
            s.output = OutputKind::Executable;
            easyc::codegen::EncodedProgram ep;
            ep.ids = {mPortable.handlers[0].id};
            easyc::codegen::EmitLlvmProgram(mPortable, inP, env.libs(), false, ep, s);
            checkIr(label, ep.llvmModule, s.clangTriple());
        }
    }

    // 2. x86 混合原生栈帧（置入代码）模块 IR 校验
    {
        SyntheticEnv env;
        auto m = env.makeBaseModel();
        const u8 nopCode[] = {0x90u};
        m.handlers[0].localVariables = {MakeVar(0x25010001u, "x", abi::sdt_int)};
        SetStatements(m.handlers[0], {
            CallStmt(0u, 0u, {VarRef(0x25010001u), NumArg(12)}),
            CallStmt(2u, 0u, {ByteArrayArg(nopCode)}),
            CallStmt(1u, 0u, {VarRef(0x25010001u)}),
        });
        const auto ep = Emit(m, env.libs(), {m.handlers[0].id}, false);
        checkIr("win32-mixed-native-frame", ep.llvmModule, "i686-pc-windows-msvc");
    }

    // 3. 真实 @异步 协程（LLVM presplitcoroutine + llvm.coro.*）模块 IR 校验（Win32 & Win64）
    {
        std::vector<abi::cmd_info> cmds(750);
        cmds[0].m_szName = "赋值"; cmds[0].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::Assign); cmds[0].m_nArgCount = 2;
        cmds[1].m_szName = "返回"; cmds[1].m_wReserved = static_cast<u16>(easyc::command::ReservedCode::Return); cmds[1].m_nArgCount = 1;
        cmds[749].m_szName = "_异步运行"; cmds[749].m_shtCategory = 1; cmds[749].m_dtRetValType = abi::sdt_int64;

        abi::lib_info ert{};
        ert.m_dwLibFormatVer = abi::lib_format_ver;
        ert.m_szGuid = abi::kErtLibraryGuid;
        ert.m_szName = "ert";
        ert.m_nMajorVersion = 1;
        ert.m_nLanguage = abi::lang::utf8;
        ert.m_nCmdCount = static_cast<std::int32_t>(cmds.size());
        ert.m_pBeginCmdInfo = cmds.data();

        easyc::program::ProgramModel m;
        m.libraries.push_back(SyntheticEnv::mkLib("ert", abi::kErtLibraryGuid));
        constexpr u32 kAsm = 0x09010001u, kMain = 0x04010001u, kAsync = 0x04010002u;
        m.assemblies.push_back({.id = kAsm, .name = "启动程序集", .members = {kMain, kAsync}});
        m.mainMethod = kMain;
        auto& hMain = AddHandler(m, kMain, kAsm, "_启动子程序", abi::sdt_int);
        auto& hAsync = AddHandler(m, kAsync, kAsm, "异步任务", abi::sdt_int, 0,
                                  {MakeVar(0x06010001u, "参数一", abi::sdt_int)});
        SetStatements(hAsync, {CallStmt(1u, 0u, {VarRef(0x06010001u)})});
        SetStatements(hMain, {CallStmt(1u, 0u, {NumArg(0)})});

        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.entries.push_back({.targetId = kAsync, .ownerId = 0u, .targetKind = AttrKind::Handler,
                                 .name = "异步", .value = ""});

        // 验证 LLVM <= 20（i1）与 LLVM >= 21（void）的 @llvm.coro.end 双版本发射
        const auto epLegacy20 = Emit(m, {&ert}, {kMain, kAsync}, false, &attrs, false, false,
                                     eobjparse::sections::CompileTarget::WindowsConsole, 20);
        CHECK(Has(epLegacy20.llvmModule, "declare i1 @llvm.coro.end(ptr, i1, token)") &&
              Has(epLegacy20.llvmModule, "call i1 @llvm.coro.end("));
        const auto epModern22 = Emit(m, {&ert}, {kMain, kAsync}, false, &attrs, false, false,
                                     eobjparse::sections::CompileTarget::WindowsConsole, 22);
        CHECK(Has(epModern22.llvmModule, "declare void @llvm.coro.end(ptr, i1, token)") &&
              Has(epModern22.llvmModule, "call void @llvm.coro.end("));

        const int clangMajor = DetectClangMajorVersion();
        for (bool x64 : {false, true}) {
            const auto ep = Emit(m, {&ert}, {kMain, kAsync}, x64, &attrs, false, false,
                                 eobjparse::sections::CompileTarget::WindowsConsole, clangMajor);
            CHECK(Has(ep.llvmModule, "presplitcoroutine") && Has(ep.llvmModule, "@llvm.coro.begin"));
            checkIr(x64 ? "win64-async-coroutine" : "win32-async-coroutine",
                    ep.llvmModule,
                    x64 ? "x86_64-pc-windows-msvc" : "i686-pc-windows-msvc");
        }
    }
}

} // namespace easyc::tests::codegen

int main() {
    using namespace easyc::tests::codegen;
    try {
        TestX86LeafValidator();
        TestVariantSizeAndLibraryScoping();
        TestFontWholePropertyAndThirdPartyControl();
        TestDllByrefManagedRecordPassing();
        TestInlineAsmShadowMovAndByRefStrictness();
        TestSourceAssemblyRawAnyAndFastcall();
        TestX86RegisterFloatReturnAbiAndNoX87Leak();
        TestMixedNativeFrameArchitectureC();
        TestDllBoundaryEncodingCodegen();
        TestNonUtf8LibraryAutomaticBoundaryTranscoding();
        TestHandlerBoundaryEncodingCodegen();
        TestFlagsWarningsTargetSpecsAndDebugInfo();
        TestBatchRealWorldCompatibilityFixes();
        TestStructPackLayoutReadWriteMemAndVarAddr();
        TestCallingConventionAndStaticArchiveIr();
        TestCallSubprogramTextAndBinaryAbi();
        TestReflectV2ReceiveStructDescAndAutoAttrHooks();
        TestIrEmitterAndGoldenIrShapes();
        TestClangOfficialIrVerification();
    } catch (const std::exception& e) {
        std::cerr << "UNCAUGHT EXCEPTION: " << e.what() << '\n';
        return 1;
    }
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": "
              << (g_checks - g_failures) << '/' << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
