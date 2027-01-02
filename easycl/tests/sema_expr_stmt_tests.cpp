// 语义检查回归测试：原始语句括号与字面量词法、64 位窄化与隐式根窗口成员警告、屏蔽语句跳过及死循环检查。

#include "sema_test_helpers.hpp"

namespace easyc::tests::sema {

// 原始未编译语句（flags 0x40）括号/下标/字面量词法错误码回归
void TestRawStatementBrackets() {
    const auto rawStmt = [](std::string_view src, u16 flags) {
        edk::bytes row{Tb(Tok::CallStatement)};
        AppendU32(row, 0);
        AppendU16(row, 0xFFFFu);
        AppendU16(row, flags);
        AppendU32(row, static_cast<u32>(src.size() + 1));
        row.append(src.data(), src.size());
        row.push_back(0);
        AppendU32(row, 0);
        row.push_back(Tb(Tok::NoCallTarget));
        row.push_back(Tb(Tok::ArgumentsEnd));
        return row;
    };
    struct Case { const char* src; u16 flags; unsigned err; };
    const Case cases[] = {
        {"items [“key”] = 1", 0x40, 16},     {"items ［“key”］ ＝ 1", 0x40, 16},
        {"items [#key] = 1", 0x40, 16},       {"items [TRUE] = 1", 0x40, 16},
        {"items [＂key＂] = 1", 0x40, 16},    {"items [1+“key”] = 1", 0x40, 16},
        {"items [-“key”] = 1", 0x40, 6},      {"items [1++“key”] = 1", 0x40, 14},
        {"items [{1}] = 1", 0x40, 16},        {"items [name[1]] = 1", 0x40, 0},
        {"items [(1)] = 1", 0x40, 0},         {"items [1+] = 1", 0x40, 14},
        {"items [] = 1", 0x40, 14},           {"items = “key]”", 0x40, 0},
        {"' items [“key”] = 1", 0x40, 0},     {"items [“key”] = 1", 0, 0},
        {"1[2]", 0x40, 15},                   {"(1)[2]", 0x40, 15},
        {"items[(1]", 0x40, 17},              {"items[(values[1]]", 0x40, 17},
        {"items[1]]", 0x40, 18},              {"items[", 0x40, 18},
        {"items[1+", 0x40, 18},               {"items[(1", 0x40, 9},
        {"items[{1", 0x40, 40},               {"1(2)", 0x40, 7},
        {"items[1](2)", 0x40, 7},             {"items.(1)", 0x40, 7},
        {"f(items[1+)", 0x40, 8},             {")", 0x40, 8},
        {"f(-)", 0x40, 6},                    {"1)", 0x40, 9},
        {"f(", 0x40, 9},                      {"f(items[1)", 0x40, 10},
        {"items[1)", 0x40, 9},                {"items[(1)", 0x40, 18},
        {"items[(“text”]", 0x40, 16},         {"f(1,)", 0x40, 0},
        {"f(,)", 0x40, 0},                    {"f(items[1])", 0x40, 0},
        {"items = “unfinished", 0x40, 5},     {",)", 0x40, 11},
        {"items = [unfinished", 0x40, 12},    {"items = {1)}", 0x40, 42},
        {"“text”.member", 0x40, 19},
    };
    for (const auto& c : cases) {
        auto f = MakeFixture({rawStmt(c.src, c.flags)});
        f.model.handlers[0].localVariables = {
            MakeVar(0x25010002u, "items", kIntType),
            MakeVar(0x25010003u, "name", kIntType),
        };
        const auto res = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
        CHECK(res.diagnostics.size() == (c.err ? 1u : 0u));
        if (c.err && !res.diagnostics.empty())
            CHECK(res.diagnostics.front().code == std::to_string(c.err));
    }
    auto multi = MakeFixture({rawStmt("1(2)", 0x40), rawStmt("items[(1]", 0x40), rawStmt("items[1", 0x40)});
    const auto res = easyc::semantics::CheckProgram(multi.model, easyc::text::Charset::Utf8);
    CHECK(res.statements == 3 && res.diagnostics.size() == 3);
    if (res.diagnostics.size() == 3)
        CHECK(res.diagnostics[0].code == "7" && res.diagnostics[1].code == "17" && res.diagnostics[2].code == "18");
}

// D1010（64 位窄化警告）与 D1011（隐式根窗口成员警告）及定位标签
void TestNarrowingAndImplicitWindowMember() {
    easyc::project::LibraryCommandInfo ptrCmd;
    ptrCmd.name = "取窗口句柄";
    ptrCmd.returnType = edk::abi::sdt_int_ptr;
    easyc::project::LibraryCommandInfo arrCmd;
    arrCmd.name = "取句柄数组";
    arrCmd.returnType = edk::abi::sdt_int_ptr;
    arrCmd.state = edk::abi::Raw(edk::abi::CommandState::ReturnArray);

    const auto findCmd = [&](u16 lib, u32 id) -> std::optional<easyc::project::LibraryCommandInfo> {
        if (lib == 1 && id == 0xD7u) return ptrCmd;
        if (lib == 1 && id == 0xD8u) return arrCmd;
        return std::nullopt;
    };

    // 直接/嵌套调用在 x64 下报 D1010 并带语句偏移标签；x86 不报；ReturnArray 不误报
    {
        auto f = MakeFixture({CallStmt(kHandlerId, {CallExpr(0xD7u, {}, 1)}, 0xFFFEu)});
        f.model.handlers[0].argumentCount = 1;
        const auto x64 = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Gbk, {.findLibraryCommand = findCmd, .targetPointer64 = true});
        CHECK(x64.ok());
        const auto w = std::ranges::find(x64.diagnostics, std::string("D1010"), &easyc::Diagnostic::code);
        CHECK(w != x64.diagnostics.end());
        if (w != x64.diagnostics.end())
            CHECK(w->severity == easyc::Severity::Warning &&
                  easyc::semantics::FormatDiagnosticLocationTag(*w) == " (0x04010001 +0x0)");

        const auto x86 = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Gbk, {.findLibraryCommand = findCmd, .targetPointer64 = false});
        CHECK(!HasDiag(x86.diagnostics, "D1010", easyc::Severity::Warning));

        auto nested = MakeFixture({CallStmt(kHandlerId, {CallExpr(kHandlerId, {CallExpr(0xD7u, {}, 1)}, 0xFFFEu)}, 0xFFFEu)});
        nested.model.handlers[0].argumentCount = 1;
        nested.model.handlers[0].resultType = edk::abi::sdt_int;
        const auto nr = easyc::semantics::CheckProgram(
            nested.model, easyc::text::Charset::Gbk, {.findLibraryCommand = findCmd, .targetPointer64 = true});
        const auto nw = std::ranges::find(nr.diagnostics, std::string("D1010"), &easyc::Diagnostic::code);
        CHECK(nw != nr.diagnostics.end() &&
              easyc::semantics::FormatDiagnosticLocationTag(*nw) == " (0x04010001 +0x0)");

        auto arrF = MakeFixture({CallStmt(kHandlerId, {CallExpr(0xD8u, {}, 1)}, 0xFFFEu)});
        arrF.model.handlers[0].argumentCount = 1;
        const auto ar = easyc::semantics::CheckProgram(
            arrF.model, easyc::text::Charset::Gbk, {.findLibraryCommand = findCmd, .targetPointer64 = true});
        CHECK(!HasDiag(ar.diagnostics, "D1010", easyc::Severity::Warning));
    }

    // 隐式根窗口成员 D1011：匹配窗口成员告警，按钮/跨库成员仍报 10029，显式/UniversalApp 关闭隐式回退
    constexpr u32 kWinAsmId = 0x19010011u, kFormId = 0x52010012u;
    constexpr u32 kRootUnitId = 0x06010001u; // 故意与 kParamId 低 24 位相同，验证不撞低 24 位
    constexpr u32 kChildUnitId = 0x16010014u, kWinType = 0x00020001u, kLocalInt = 0x25010015u;

    eobjparse::sections::ProgramResource res;
    auto& form = res.forms.emplace_back();
    form.id = kFormId;
    form.name = "_启动窗口";
    form.record.assemblyId = kWinAsmId;
    form.units.push_back({kRootUnitId, kWinType});
    auto& btn = form.units.emplace_back();
    btn.id = kChildUnitId;
    btn.name = "按钮1";
    btn.dataType = 0x0002000Bu;

    const auto findWinCmd = [](u16 lib, u32 id) -> std::optional<easyc::project::LibraryCommandInfo> {
        easyc::project::LibraryCommandInfo info;
        if (lib == 1 && id == 20) { info.category = -1; info.name = "销毁"; info.ownerTypes = {1}; return info; }
        if (lib == 1 && id == 21) { info.category = -1; info.name = "取用户区宽度"; info.returnType = kIntType; info.ownerTypes = {1}; return info; }
        if (lib == 1 && id == 22) { info.category = 1; info.name = "载入"; info.argumentCount = 1; info.arguments.push_back({kWinType, 0, "窗口"}); return info; }
        if (lib == 1 && id == 23) { info.category = -1; info.name = "置按钮状态"; info.ownerTypes = {11}; return info; }
        if (lib == 2 && id == 24) { info.category = -1; info.name = "第三方成员"; info.ownerTypes = {1}; return info; }
        return std::nullopt;
    };
    const auto findProp = [](u16 lib, u16 type, u32 idx) -> std::optional<easyc::project::LibraryUnitProperty> {
        if (lib == 1 && type == 1 && idx == 2) {
            easyc::project::LibraryUnitProperty p;
            p.unitTypeName = "窗口"; p.propertyName = "宽度";
            return p;
        }
        return std::nullopt;
    };
    auto makeWinFix = [&](std::vector<edk::bytes> stmts) {
        auto f = MakeFixture(std::move(stmts));
        f.model.assemblies[0].id = kWinAsmId;
        f.model.assemblies[0].owner = kFormId;
        f.model.assemblies[0].name = "启动窗口";
        f.model.handlers[0].assembly = kWinAsmId;
        f.model.handlers[0].localVariables.push_back(MakeVar(kLocalInt, "x", kIntType));
        return f;
    };

    // 正例：隐式属性读写 + 无接收者方法调用 -> 4 条 D1011，无回调时退化为 属性3
    {
        auto f = makeWinFix({
            CallStmt(52, {Var(kLocalInt), VarMember(kRootUnitId, 3, kWinType)}),
            CallStmt(52, {VarMember(kRootUnitId, 3, kWinType), Number(500)}),
            CallStmt(20, {}, 1),
            CallStmt(52, {Var(kLocalInt), CallExpr(21, {}, 1)}),
        });
        easyc::projection::Input input;
        input.program = &f.model;
        input.resource = &res;
        input.findUnitProperty = findProp;
        const auto r = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8,
            {.resource = &res, .compileInput = &input, .findLibraryCommand = findWinCmd});
        CHECK(r.ok());
        std::vector<easyc::Diagnostic> ws;
        for (const auto& d : r.diagnostics)
            if (d.code == easyc::semantics::kImplicitWindowMemberWarning) ws.push_back(d);
        CHECK(ws.size() == 4);
        if (ws.size() == 4) {
            CHECK(easyc::semantics::DeclarationWarningText(ws[0]).starts_with("警告(D1011): "));
            CHECK(ws[0].message.find("_启动窗口.宽度") != std::string::npos);
            CHECK(ws[2].message.find("_启动窗口.销毁 ()") != std::string::npos);
            CHECK(ws[3].message.find("_启动窗口.取用户区宽度 ()") != std::string::npos);
        }
        const auto fb = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8, {.resource = &res, .findLibraryCommand = findWinCmd});
        CHECK(fb.ok() && HasDiag(fb.diagnostics, easyc::semantics::kImplicitWindowMemberWarning,
                                 easyc::Severity::Warning, "_启动窗口.属性3"));
    }
    // 按钮/跨库成员在窗口程序集内仍须报 10029
    {
        auto f = makeWinFix({CallStmt(23, {}, 1), CallStmt(24, {}, 2)});
        const auto r = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8, {.resource = &res, .findLibraryCommand = findWinCmd});
        CHECK(std::ranges::count_if(r.diagnostics, [](const auto& d) {
            return d.severity == easyc::Severity::Error && d.code == "10029";
        }) == 2);
    }
    // 反例：显式窗口/子控件/全局命令不报 D1011；UniversalApp 禁用隐式回退并报 10029
    {
        auto f = makeWinFix({
            CallStmt(52, {Var(kLocalInt), VarMember(kFormId, 3, kFormId)}),
            CallStmt(20, {}, 1, kFormId),
            CallStmt(52, {Var(kLocalInt), VarMember(kChildUnitId, 3, 0x0002000Bu)}),
            CallStmt(22, {Var(kFormId)}, 1),
        });
        easyc::projection::Input input;
        input.program = &f.model;
        input.resource = &res;
        input.findUnitProperty = findProp;
        const auto r = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8,
            {.resource = &res, .compileInput = &input, .findLibraryCommand = findWinCmd});
        CHECK(r.ok() && !HasDiag(r.diagnostics, easyc::semantics::kImplicitWindowMemberWarning, easyc::Severity::Warning));

        auto u = makeWinFix({CallStmt(52, {Var(kLocalInt), VarMember(kRootUnitId, 3, kWinType)}), CallStmt(20, {}, 1)});
        eobjparse::sections::SystemInfo sys;
        sys.target = eobjparse::sections::CompileTarget::UniversalApp;
        input.program = &u.model;
        input.systemInfo = &sys;
        const auto ur = easyc::semantics::CheckProgram(
            u.model, easyc::text::Charset::Utf8,
            {.resource = &res, .systemInfo = &sys, .compileInput = &input, .findLibraryCommand = findWinCmd});
        CHECK(!HasDiag(ur.diagnostics, easyc::semantics::kImplicitWindowMemberWarning, easyc::Severity::Warning));
        CHECK(HasDiag(ur.diagnostics, "10029"));
    }
}

// 屏蔽标志（flags & 0x20）：跳过检查、配对循环尾不报错、不参与常量折叠/循环体裁剪
void TestMaskedStatementSkippedByChecker() {
    constexpr u32 kBadVar = 0x25099999u;
    auto f1 = MakeFixture({
        Call(Tb(Tok::CallStatement), 52u, {Var(kBadVar), Number(1.0)}, 0, 0, 0x20u),
        Call(Tb(Tok::LoopBegin), 57u, {Var(kBadVar)}, 0, 0, 0x20u),
    });
    CHECK(easyc::semantics::CheckProgram(f1.model, easyc::text::Charset::Utf8).diagnostics.empty());

    auto f2 = MakeFixture({
        Call(Tb(Tok::LoopBegin), 60u, {}, 0, 0, 0x20u),
        edk::bytes{Tb(Tok::LoopBodyEnd)},
        Call(Tb(Tok::LoopTail), 61u, {Var(kBadVar)}, 0, 0, 0u),
    });
    CHECK(easyc::semantics::CheckProgram(f2.model, easyc::text::Charset::Utf8).diagnostics.empty());

    easyc::program::Statement maskedCase{};
    maskedCase.tag = Tb(Tok::CaseStatement);
    maskedCase.flags = 0x20u;
    maskedCase.hasCall = true;
    maskedCase.command = 55u;
    maskedCase.arguments.push_back({easyc::program::Argument::Kind::Boolean});
    CHECK(!easyc::semantics::ReleaseBranchCondition(maskedCase, "test", nullptr).has_value());

    easyc::program::Statement loopB{}, bodyCall{}, bodyEnd{}, loopT{};
    loopB.tag = Tb(Tok::LoopBegin); loopB.flags = 0x20u; loopB.hasCall = true; loopB.command = 56u;
    loopB.arguments.push_back({easyc::program::Argument::Kind::Number});
    bodyCall.tag = Tb(Tok::CallStatement); bodyCall.hasCall = true; bodyCall.library = 0xFFFEu; bodyCall.command = 0x04010099u;
    bodyEnd.tag = Tb(Tok::LoopBodyEnd);
    loopT.tag = Tb(Tok::LoopTail); loopT.hasCall = true; loopT.command = 57u;
    std::vector<easyc::program::Statement> rows = {loopB, bodyCall, bodyEnd, loopT};
    easyc::semantics::CompileEvalContext ctx{};
    ctx.label = "test";
    CHECK(!easyc::semantics::PreprocessHandlerStatements(rows, ctx).has_value());
    CHECK(std::ranges::any_of(rows, [](const auto& s) { return s.command == 0x04010099u; }));
}

void TestDeadLoopCheckToggle() {
    auto boolLit = [](bool v) {
        edk::bytes out{Tb(Tok::BooleanLiteral)};
        AppendU16(out, v ? 1u : 0u);
        return out;
    };
    // 1) 无出口 判断循环首 (真)：默认报 10064；关闭死循环检查时不报错
    {
        auto f = MakeFixture({
            Call(Tb(Tok::LoopBegin), 3u, {boolLit(true)}),
            edk::bytes{Tb(Tok::LoopBodyEnd)},
            Call(Tb(Tok::LoopTail), 4u, {}),
        });
        const auto on = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
        CHECK(HasDiag(on.diagnostics, "10064"));
        const auto off = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8, {.checkDeadLoop = false});
        CHECK(!HasDiag(off.diagnostics, "10064"));
    }
    // 2) 循环体内含 结束 () 视为有效退出路径，默认检查也不误报 10064
    {
        auto f = MakeFixture({
            Call(Tb(Tok::LoopBegin), 3u, {boolLit(true)}),
            CallStmt(14u, {}),
            edk::bytes{Tb(Tok::LoopBodyEnd)},
            Call(Tb(Tok::LoopTail), 4u, {}),
        });
        const auto on = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
        CHECK(!HasDiag(on.diagnostics, "10064"));
    }
    // 3) DLL 命令调用 .lib / .a 静态库及 @静态调用 属性校验（不再误报旧版 10144）
    {
        auto f = MakeFixture({});
        easyc::program::DllCommand d1{};
        d1.id = 0x0A010051u; d1.name = "LibAdd"; d1.library = "mymath.lib"; d1.api = "mylib_Add"; d1.returnType = edk::abi::sdt_int;
        easyc::program::DllCommand d2{};
        d2.id = 0x0A010052u; d2.name = "StaticBare"; d2.library = "mymath"; d2.api = "mylib_Sub"; d2.returnType = edk::abi::sdt_int;
        f.model.dllCommands = {d1, d2};
        SetStmts(f.model.handlers[0], {
            CallStmt(d1.id, {}, 0xFFFDu),
            CallStmt(d2.id, {}, 0xFFFDu),
        });
        eobjparse::sections::ExtendedAttributes attrs;
        attrs.present = true;
        attrs.Add({.targetId = d2.id, .targetKind = eobjparse::sections::AttrTargetKind::DllCommand,
                   .name = "静态调用", .value = "真"});
        easyc::projection::Input attrIn{.program = &f.model};
        attrIn.extendedAttributes = &attrs;
        const auto ok = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8, {.compileInput = &attrIn});
        CHECK(ok.ok() && !HasDiag(ok.diagnostics, "10144"));

        // @静态调用 非布尔值或挂在非 DLL 目标上均报错
        eobjparse::sections::ExtendedAttributes bad;
        bad.present = true;
        bad.Add({.targetId = d2.id, .targetKind = eobjparse::sections::AttrTargetKind::DllCommand,
                 .name = "static_link", .value = "maybe"});
        bad.Add({.targetId = f.model.handlers[0].id, .targetKind = eobjparse::sections::AttrTargetKind::Handler,
                 .name = "静态调用", .value = "真"});
        easyc::projection::Input badIn{.program = &f.model};
        badIn.extendedAttributes = &bad;
        const auto badRes = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8, {.compileInput = &badIn});
        CHECK(!badRes.ok() && HasDiag(badRes.diagnostics, "10241") && HasDiag(badRes.diagnostics, "10243"));
    }
}

} // namespace easyc::tests::sema
