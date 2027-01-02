// 语义检查回归测试主入口：内置保留码表、核心声明与作用域、DLL/回调导出签名、目标平台支持性与结构体诊断。

#include "sema_test_helpers.hpp"

namespace easyc::tests::sema {

// 内置命令表与 ReservedCode 枚举一致性校验
void TestBuiltinReservedTable() {
    using namespace easyc::command;
    const auto table = BuiltinCommands();
    CHECK(!table.empty());
    CHECK(BuiltinCommandCount() == table.size());

    std::set<u16> cmds;
    std::set<u16> reserveds;
    int prevCmd = -1;
    for (const auto& c : table) {
        CHECK(static_cast<int>(c.command) > prevCmd);
        prevCmd = c.command;
        CHECK(cmds.insert(c.command).second);
        CHECK(reserveds.insert(c.reserved).second);
        CHECK(!c.name.empty());
        CHECK(c.argCount <= kMaxParams);
        CHECK(FindBuiltinCommand(0, c.command) == &c);
        CHECK(FindByReserved(c.reserved) == &c);
    }
    CHECK(FindBuiltinCommand(1, 0) == nullptr);
    CHECK(FindBuiltinCommand(0xFFFFu, 0) == nullptr);
    CHECK(FindByReserved(0x8000u) == nullptr);
    // 0x0001..0x004A 全覆盖校验，防枚举与命令表脱节
    for (u16 r = ReservedValue(ReservedCode::If); r <= ReservedValue(ReservedCode::GetVarDataAddress); ++r)
        CHECK(FindByReserved(r) != nullptr);
}

// 常规语义检查：作用域、类型、重名遮蔽、默认整数、匿名符号、易包、菜单资源、调用结果占位
void TestCoreSemaChecks() {
    // 合法赋值 + 追加参数命令（连续赋值 53）
    {
        auto f = MakeFixture({CallStmt(52, {Var(kParamId), Number(1)}),
                              CallStmt(53, {Var(kParamId), Number(1), Number(2)})});
        const auto res = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk);
        CHECK(res.ok() && res.handlers == 1 && res.statements == 2);
        CHECK(res.OfSeverity(easyc::Severity::Warning).empty());
    }
    // 非逻辑条件仅警告 D1005；未解析引用警告 D1001
    {
        auto f1 = MakeFixture({Call(Tb(Tok::IfStatement), 0, {Var(kParamId)})});
        const auto r1 = easyc::semantics::CheckProgram(f1.model, easyc::text::Charset::Gbk);
        CHECK(r1.ok() && HasDiag(r1.diagnostics, "D1005", easyc::Severity::Warning));

        auto f2 = MakeFixture({CallStmt(52, {Var(0x25999999u), Number(1)})});
        const auto r2 = easyc::semantics::CheckProgram(f2.model, easyc::text::Charset::Gbk);
        CHECK(r2.ok() && r2.unresolvedReferences == 1 && HasDiag(r2.diagnostics, "D1001", easyc::Severity::Warning));
    }
    // SDK 保留码 0x28（选择）走语言级参数个数检查 D1004，普通/非保留码按 SDK 签名放行
    for (const u16 reserved : {u16{0}, u16{0x83EC}, u16{0x28}}) {
        const u32 idx = reserved == 0x28 ? 245 : 201;
        auto f = MakeFixture({CallStmt(idx, {Number(1), Number(2), Number(3), Number(4)})});
        const auto lookup = [=](u16 lib, u32 id) -> std::optional<easyc::project::LibraryCommandInfo> {
            if (lib != 0 || id != idx) return std::nullopt;
            easyc::project::LibraryCommandInfo info{1, 0x8000, 0, reserved, 4};
            info.name = "example";
            info.arguments.resize(4, {kIntType, 0});
            return info;
        };
        const auto r = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk,
            {.findLibraryCommand = lookup});
        CHECK(r.ok() == (reserved != 0x28));
        if (reserved == 0x28) CHECK(HasDiag(r.diagnostics, "D1004"));
    }
    // 未知类型：读取报错 D1003、未用仅警告 D1003、模块区间内合法、损坏记录报错 D1020
    {
        auto fRead = MakeFixture({CallStmt(52, {Var(kParamId), Var(0x25010009u)})});
        fRead.model.handlers[0].localVariables.push_back(MakeVar(0x25010009u, "坏类型", 0xDEADBEEFu));
        const auto rRead = easyc::semantics::CheckProgram(fRead.model, easyc::text::Charset::Gbk);
        CHECK(rRead.diagnostics.size() == 1 && HasDiag(rRead.diagnostics, "D1003"));

        auto fUnused = MakeFixture({});
        fUnused.model.handlers[0].localVariables.push_back(MakeVar(0x2501000Bu, "没人用", 0xDEADBEEFu));
        const auto rUnused = easyc::semantics::CheckProgram(fUnused.model, easyc::text::Charset::Gbk);
        CHECK(rUnused.ok() && HasDiag(rUnused.diagnostics, "D1003", easyc::Severity::Warning));

        auto fMod = MakeFixture({});
        fMod.model.handlers[0].localVariables.push_back(MakeVar(0x2501000Au, "模块类型", 0x410105ECu));
        eobjparse::sections::ModuleRecords mods;
        mods.modules.emplace_back().ranges.push_back({0x41010000u, 0x10000u});
        CHECK(easyc::semantics::CheckProgram(fMod.model, easyc::text::Charset::Gbk, {.modules = &mods}).ok());

        auto fBad = MakeFixture({});
        auto v = MakeVar(0x2501000Cu, "坏记录", 0x00001500u);
        v.suspiciousRecord = true;
        v.recordBytes = 419;
        v.dimensions = 99;
        fBad.model.handlers[0].localVariables.push_back(v);
        const auto rBad = easyc::semantics::CheckProgram(fBad.model, easyc::text::Charset::Gbk);
        CHECK(rBad.diagnostics.size() == 1 && HasDiag(rBad.diagnostics, "D1020"));
    }
    // 外部易包公开子程序报错 10149
    {
        auto f = MakeFixture({});
        easyc::program::Handler h2;
        h2.id = 0x04010002u;
        h2.assembly = kAssemblyId;
        h2.name = "包函数";
        f.model.handlers.push_back(h2);
        eobjparse::sections::PackageInfo pkgs;
        pkgs.packageNames = {"", "测试包"};
        CHECK(easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk,
            {.packages = &pkgs}).ok());
        f.model.handlers.back().flags |= 8;
        const auto r = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk,
            {.packages = &pkgs});
        CHECK(r.diagnostics.size() == 1 && HasDiag(r.diagnostics, "10149"));
    }
    // 重复局部变量 10138 + 未指定类型默认整数警告 + 作用域/条件宏重名警告
    {
        auto f = MakeFixture({});
        f.model.globals.push_back(MakeVar(0x05010004u, "总数", 0));
        auto& locals = f.model.handlers[0].localVariables;
        locals.push_back(MakeVar(0x25010005u, "下标", 0));
        auto r = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk);
        CHECK(r.ok() && r.diagnostics.size() == 2);
        locals.push_back(MakeVar(0x25010006u, "下标", kIntType));
        locals.push_back(MakeVar(0x25010007u, "下标", kIntType));
        r = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk);
        CHECK(!r.ok());
        CHECK(std::ranges::distance(r.OfSeverity(easyc::Severity::Error)) == 2);
        CHECK(std::ranges::distance(r.OfSeverity(easyc::Severity::Warning)) == 2);
        CHECK(HasDiag(r.diagnostics, "10138"));
    }
    {
        auto f = MakeFixture({});
        f.model.handlers[0].localVariables.push_back(MakeVar(0x25010003u, "Field", kIntType));
        f.model.assemblies[0].variableList.push_back(MakeVar(0x15010006u, "Field", kIntType));
        auto g1 = MakeVar(0x05010008u, "参数", kIntType); g1.remark = "$(启用)";
        auto g2 = MakeVar(0x05010009u, "Field", kIntType, 0x0200);
        auto g3 = MakeVar(0x0501000au, "field", kIntType);
        f.model.globals = {g1, g2, g3};
        eobjparse::sections::CompileConditions conds;
        auto w = easyc::semantics::DeclarationWarnings(f.model, easyc::text::Charset::Gbk, conds);
        CHECK(w.size() == 1);
        if (!w.empty())
            CHECK(easyc::semantics::DeclarationWarningText(w[0]) ==
                  "!!! 警告： 发现子程序“测试子程序”中的参数或局部变量名称“Field”与另一程序集变量重名");
        conds.macros = {"启用"};
        conds.activeIndex = 0;
        w = easyc::semantics::DeclarationWarnings(f.model, easyc::text::Charset::Gbk, conds);
        CHECK(w.size() == 2 && w[0].message.ends_with("”与另一全局变量重名") &&
              w[1].message.ends_with("”与另一程序集变量重名"));
    }
    // 匿名符号（低 24 位回退、不进名字索引、匿名全局/局部可解析）+ 菜单资源 + 调用结果占位 0x0500FFFE
    {
        easyc::semantics::Scope scope;
        const easyc::semantics::Symbol sym{0x0501003Cu, easyc::semantics::SymbolKind::Global, "", kIntType};
        CHECK(scope.Add(sym));
        CHECK(scope.FindById(0x0501003Cu) != nullptr && scope.FindById(0x0001003Cu) != nullptr);
        CHECK(scope.FindByName("") == nullptr && !scope.Add(sym));

        auto f = MakeFixture({
            CallStmt(52, {Var(kParamId), Var(0x0501003Cu)}),
            CallStmt(52, {Var(kParamId), Var(0x2501000Eu)}),
            CallStmt(52, {Var(0x26010D92u), CallResult(0x0402B61Cu, 0xFFFEu)}),
        });
        f.model.globals.push_back(MakeVar(0x0501003Cu, "", kIntType));
        f.model.handlers[0].localVariables.push_back(MakeVar(0x2501000Eu, "", kIntType));
        // 无资源段时菜单 ID 解析失败
        CHECK(easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk).unresolvedReferences == 1);
        eobjparse::sections::ProgramResource res;
        auto& form = res.forms.emplace_back();
        form.id = 0x52010001u;
        form.menus.emplace_back().id = 0x26010D92u;
        const auto ok = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk, {.resource = &res});
        CHECK(ok.ok() && ok.unresolvedReferences == 0 && ok.OfSeverity(easyc::Severity::Warning).empty());
    }
}

// DLL 导出、回调签名多错误收集、事件绑定区分与诊断定位标签
void TestDllExportCallbackAndLocationTags() {
    using BT = easyc::program::BuiltinType;
    using easyc::program::TypeId;
    auto subAddr = [](u32 id) {
        edk::bytes out{Tb(Tok::SubprogramAddress)};
        AppendU32(out, id);
        return out;
    };
    auto countCode = [](const auto& ds, const char* code) {
        return std::ranges::count_if(ds, [&](const auto& d) { return d.code == code; });
    };

    eobjparse::sections::SystemInfo dllSys{};
    dllSys.target = eobjparse::sections::CompileTarget::WindowsDll;
    dllSys.charset = easyc::text::Charset::Utf8;

    // 无公开子程序 -> 10109
    {
        auto f = MakeFixture({});
        const auto r = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8, {.systemInfo = &dllSys});
        CHECK(!r.ok() && countCode(r.diagnostics, "10109") == 1);
    }
    // 合法无符号/平台整数/文本/字节集返回值通过
    {
        auto f = MakeFixture({CallStmt(13, {Var(0x25010105u)})});
        auto& h = f.model.handlers[0];
        h.name = "ExportScalars";
        h.flags = 8;
        h.resultType = TypeId(BT::PlatformUInt);
        h.argumentVariables = {
            MakeVar(0x25010101u, "u16v", TypeId(BT::UInt16)),
            MakeVar(0x25010102u, "u32r", TypeId(BT::UInt32), 2),
            MakeVar(0x25010103u, "u64v", TypeId(BT::UInt64)),
            MakeVar(0x25010104u, "isizev", TypeId(BT::PlatformInt)),
            MakeVar(0x25010105u, "usizer", TypeId(BT::PlatformUInt), 2),
            MakeVar(0x25010106u, "txt", TypeId(BT::Text)),
        };
        h.argumentCount = static_cast<u32>(h.argumentVariables.size());
        CHECK(easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8, {.systemInfo = &dllSys}).ok());
        h.resultType = TypeId(BT::Bin);
        CHECK(easyc::semantics::CheckDllExportSignatures(f.model, &dllSys).empty());
    }
    // 非法 DLL 导出多错误一次收齐，.epk 模式豁免
    {
        auto f = MakeFixture({});
        auto& h = f.model.handlers[0];
        h.name = "BadExport";
        h.flags = 8;
        h.resultType = edk::abi::kJsonDataType;
        h.argumentVariables = {
            MakeVar(0x25010201u, "pText", TypeId(BT::Text), 2 | 4 | 8),
            MakeVar(0x25010202u, "pBin", TypeId(BT::Bin), 4),
            MakeVar(0x25010203u, "pUdt", 0x41000001u),
            MakeVar(0x25010204u, "pJson", edk::abi::kJsonDataType),
        };
        h.argumentCount = static_cast<u32>(h.argumentVariables.size());
        const auto diags = easyc::semantics::CheckDllExportSignatures(f.model, &dllSys);
        CHECK(diags.size() == 8);
        CHECK(countCode(diags, "10062") == 1 && countCode(diags, "10060") == 1 &&
              countCode(diags, "10061") == 2 && countCode(diags, "10063") == 3 && countCode(diags, "10111") == 1);
        CHECK(easyc::semantics::CheckDllExportSignatures(
            f.model, &dllSys, nullptr, nullptr, easyc::semantics::ExportAbi::EasyPackage).empty());
    }
    // 对象事件绑定放行，直接取原生子程序地址仍报 10063
    {
        constexpr u32 cbId = 0x04010012u, ptrId = 0x25010302u;
        const auto bind = CallStmt(7, {subAddr(cbId)}, 1, kParamId);
        auto f = MakeFixture({bind, CallStmt(52, {Var(ptrId), subAddr(cbId)})});
        f.model.handlers[0].argumentVariables[0].type = 0x20001u;
        f.model.handlers[0].localVariables.push_back(MakeVar(ptrId, "地址", TypeId(BT::SubPtr)));
        auto& cb = f.model.handlers.emplace_back();
        cb.id = cbId;
        cb.assembly = kAssemblyId;
        cb.argumentVariables.push_back(MakeVar(0x25010303u, "图片", 0x20002u));
        cb.argumentCount = 1;
        easyc::projection::Input input;
        input.program = &f.model;
        input.findLibraryCommand = [](u16 lib, u32 cmd) -> std::optional<easyc::project::LibraryCommandInfo> {
            if (lib != 1 || cmd != 7) return std::nullopt;
            easyc::project::LibraryCommandInfo info;
            info.bindsMemberEvent = true;
            return info;
        };
        const auto errs = easyc::semantics::CheckRequiredCallArguments(
            input, easyc::text::Charset::Utf8, nullptr, nullptr, true);
        CHECK(errs.size() == 1 && errs[0].code == 10063 && errs[0].statementOffset == bind.size());
    }
    // 回调签名合法通过，非法多错误全部收集
    {
        constexpr u32 kGoodCb = 0x04010010u, kBadCb = 0x04010011u, kPtr = 0x25010301u;
        auto f = MakeFixture({CallStmt(52, {Var(kPtr), subAddr(kGoodCb)}), CallStmt(52, {Var(kPtr), subAddr(kBadCb)})});
        f.model.handlers[0].localVariables.push_back(MakeVar(kPtr, "fn", TypeId(BT::SubPtr)));
        auto& good = f.model.handlers.emplace_back();
        good.id = kGoodCb; good.assembly = kAssemblyId; good.name = "GoodCb";
        good.resultType = TypeId(BT::PlatformUInt);
        good.argumentVariables = {MakeVar(0x25010311u, "a", TypeId(BT::UInt16)),
                                  MakeVar(0x25010312u, "b", TypeId(BT::PlatformInt), 2)};
        good.argumentCount = 2;
        auto& bad = f.model.handlers.emplace_back();
        bad.id = kBadCb; bad.assembly = kAssemblyId; bad.name = "BadCb";
        bad.resultType = edk::abi::kJsonDataType;
        bad.argumentVariables = {MakeVar(0x25010321u, "t", TypeId(BT::Text), 2 | 4 | 8),
                                 MakeVar(0x25010322u, "b", TypeId(BT::Bin)),
                                 MakeVar(0x25010323u, "j", edk::abi::kJsonDataType)};
        bad.argumentCount = 3;
        const auto r = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
        CHECK(!r.ok());
        CHECK(countCode(r.diagnostics, "10062") == 1 && countCode(r.diagnostics, "10060") == 1 &&
              countCode(r.diagnostics, "10061") == 1 && countCode(r.diagnostics, "10111") == 1 &&
              countCode(r.diagnostics, "10063") == 2);
    }
    // DLL 命令参数/返回值及嵌套记录含 JSON 均被拒绝
    {
        constexpr u32 kJsonRecId = 0x41010390u, kOuterRecId = 0x41010391u;
        constexpr u32 kDllDirect = 0x0A010391u, kDllRec = 0x0A010392u, kDllAny = 0x0A010393u;
        constexpr u32 kJsonLocal = 0x25010395u;
        auto f = MakeFixture({CallStmt(kDllAny, {Var(kJsonLocal)}, 0xFFFDu)});
        f.model.handlers[0].localVariables.push_back(MakeVar(kJsonLocal, "j", edk::abi::kJsonDataType));

        easyc::program::DataType innerRec{};
        innerRec.id = kJsonRecId;
        innerRec.name = "含JSON结构";
        innerRec.memberList = {MakeVar(0x35010391u, "obj", edk::abi::kJsonDataType)};
        innerRec.memberCount = 1;
        innerRec.membersRaw = eobjparse::sections::EncodeVariables(innerRec.memberList, easyc::text::Charset::Utf8);

        easyc::program::DataType outerRec{};
        outerRec.id = kOuterRecId;
        outerRec.name = "外层结构";
        outerRec.memberList = {MakeVar(0x35010392u, "sub", kJsonRecId)};
        outerRec.memberCount = 1;
        outerRec.membersRaw = eobjparse::sections::EncodeVariables(outerRec.memberList, easyc::text::Charset::Utf8);
        f.model.dataTypes = {innerRec, outerRec};

        easyc::program::DllCommand d1{};
        d1.id = kDllDirect; d1.name = "DllJsonDirect"; d1.library = "test.dll"; d1.api = "DllJsonDirect";
        d1.returnType = edk::abi::kJsonDataType;
        d1.parameterList = {MakeVar(0x25010391u, "p", edk::abi::kJsonDataType)};
        d1.parameterCount = 1;
        d1.parametersRaw = eobjparse::sections::EncodeVariables(d1.parameterList, easyc::text::Charset::Utf8);

        easyc::program::DllCommand d2{};
        d2.id = kDllRec; d2.name = "DllJsonRec"; d2.library = "test.dll"; d2.api = "DllJsonRec";
        d2.returnType = TypeId(BT::Int);
        d2.parameterList = {MakeVar(0x25010392u, "r", kOuterRecId, 2)};
        d2.parameterCount = 1;
        d2.parametersRaw = eobjparse::sections::EncodeVariables(d2.parameterList, easyc::text::Charset::Utf8);

        easyc::program::DllCommand d3{};
        d3.id = kDllAny; d3.name = "DllAny"; d3.library = "test.dll"; d3.api = "DllAny";
        d3.returnType = TypeId(BT::Int);
        d3.parameterList = {MakeVar(0x25010393u, "a", edk::abi::sdt_all)};
        d3.parameterCount = 1;
        d3.parametersRaw = eobjparse::sections::EncodeVariables(d3.parameterList, easyc::text::Charset::Utf8);

        f.model.dllCommands = {d1, d2, d3};
        const auto r = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
        CHECK(!r.ok());
        CHECK(countCode(r.diagnostics, "10016") == 1);
        CHECK(countCode(r.diagnostics, "10057") == 2);
        CHECK(countCode(r.diagnostics, "10053") == 1);
        CHECK(HasDiag(r.diagnostics, "10057", easyc::Severity::Error, "JSON"));
        CHECK(HasDiag(r.diagnostics, "10053", easyc::Severity::Error, "JSON"));
    }
    // 诊断定位标签：@global/@asmvar/@param/@local/@sub
    {
        auto f = MakeFixture({});
        f.model.globals.push_back(MakeVar(0x05010010u, "未定全局", 0));
        f.model.assemblies[0].variableList.push_back(MakeVar(0x15010011u, "未定程序集", 0));
        f.model.handlers[0].argumentVariables.push_back(MakeVar(0x25010012u, "未定参数", 0));
        f.model.handlers[0].localVariables.push_back(MakeVar(0x25010013u, "未定局部", 0));
        const auto defs = easyc::semantics::DefaultIntegerWarnings(f.model, easyc::text::Charset::Utf8);
        CHECK(defs.size() == 4);
        if (defs.size() == 4) {
            CHECK(easyc::semantics::FormatDiagnosticLocationTag(defs[0]) == " (@global:0)");
            CHECK(easyc::semantics::FormatDiagnosticLocationTag(defs[1]) == " (0x09010000 @asmvar:0)");
            CHECK(easyc::semantics::FormatDiagnosticLocationTag(defs[2]) == " (0x04010001 @param:1)");
            CHECK(easyc::semantics::FormatDiagnosticLocationTag(defs[3]) == " (0x04010001 @local:0)");
        }
        f.model.handlers[0].flags |= 8u;
        f.model.handlers[0].resultType = edk::abi::kJsonDataType;
        f.model.handlers[0].argumentVariables[1].flags = 4u;
        const auto dllDiags = easyc::semantics::CheckDllExportSignatures(f.model, &dllSys);
        CHECK(std::ranges::any_of(dllDiags, [](const auto& d) {
            return d.code == "10062" && easyc::semantics::FormatDiagnosticLocationTag(d) == " (0x04010001 @sub)";
        }));
        CHECK(std::ranges::any_of(dllDiags, [](const auto& d) {
            return d.code == "10061" && easyc::semantics::FormatDiagnosticLocationTag(d) == " (0x04010001 @param:1)";
        }));
    }
}

// 目标平台支持性检查：Win/Linux 双向拦截、窗体属性与 UniversalApp 族、不可达跳过、64 位扩展平台表
void TestTargetPlatformSupport() {
    using easyc::semantics::LibraryMetadataSummary;
    using easyc::semantics::LibraryTypeMetadataSummary;
    const auto findLibMeta = [](u16 slot) -> std::optional<LibraryMetadataSummary> {
        switch (slot) {
        case 0: return LibraryMetadataSummary{"系统核心支持库", 0x80000001u};
        case 1: return LibraryMetadataSummary{"跨平台扩展库", 0xC0000000u};
        case 2: return LibraryMetadataSummary{"扩展界面支持库一", 0x80000000u};
        case 3: return LibraryMetadataSummary{"Linux系统服务库", 0x40000000u};
        case 4: return LibraryMetadataSummary{"旧版第三方库", 0x00000000u};
        default: return std::nullopt;
        }
    };
    const auto findTypeMeta = [](u16 slot, u16 ord) -> std::optional<LibraryTypeMetadataSummary> {
        if (slot == 0 && ord == 1)  return LibraryTypeMetadataSummary{"窗口", 0x800000D0u};
        if (slot == 0 && ord == 52) return LibraryTypeMetadataSummary{"JSON", 0xC0000000u};
        if (slot == 0 && ord == 53) return LibraryTypeMetadataSummary{"Linux信号集", 0x40000000u};
        if (slot == 1 && ord == 5)  return LibraryTypeMetadataSummary{"零标志枚举类型", 0x00000000u};
        if (slot == 2 && ord == 1)  return LibraryTypeMetadataSummary{"超级列表框", 0x80000040u};
        if (slot == 3 && ord == 1)  return LibraryTypeMetadataSummary{"Epoll句柄", 0x40000000u};
        if (slot == 4 && ord == 1)  return LibraryTypeMetadataSummary{"旧版句柄", 0x00000000u};
        return std::nullopt;
    };
    const auto findCmd = [](u16 slot, u32 cmd) -> std::optional<easyc::project::LibraryCommandInfo> {
        easyc::project::LibraryCommandInfo i;
        if (slot == 0 && cmd == 192) { i.name = "信息框"; i.state = 0x8000u; return i; }
        if (slot == 0 && cmd == 577) { i.name = "标准输出"; i.state = 0xC020u; return i; }
        if (slot == 0 && cmd == 688) { i.name = "取数据类型标准尺寸"; i.state = 0x8000u; i.reserved = 0x0039u; return i; }
        if (slot == 0 && cmd == 692) { i.name = "调用子程序"; i.state = 0x8020u; i.reserved = 0x003Du; return i; }
        if (slot == 0 && cmd == 750) { i.name = "取Linux进程组"; i.state = 0x4000u; return i; }
        if (slot == 1 && cmd == 1)   { i.name = "当前行号"; i.state = 0x0000u; return i; }
        if (slot == 1 && cmd == 2)   { i.name = "添加右键菜单"; i.state = 0x8000u; return i; }
        if (slot == 1 && cmd == 3)   { i.name = "监听Epoll"; i.state = 0x4000u; return i; }
        if (slot == 2 && cmd == 1)   { i.name = "插入表项"; i.state = 0x8000u; return i; }
        if (slot == 3 && cmd == 1)   { i.name = "守护进程化"; i.state = 0x4000u; return i; }
        if (slot == 4 && cmd == 1)   { i.name = "旧版命令"; i.state = 0x0000u; return i; }
        return std::nullopt;
    };

    // 纯跨平台工程在 Linux / Windows 均通过
    {
        auto f = MakeFixture({CallStmt(577), CallStmt(688), CallStmt(692), CallStmt(1, {}, 1)});
        f.model.mainMethod = kHandlerId;
        f.model.globals.push_back(MakeVar(0x05010010u, "gJson", edk::abi::kJsonDataType));
        f.model.handlers[0].localVariables.push_back(MakeVar(0x25010011u, "eEnum", 0x00020005u));
        eobjparse::sections::SystemInfo sys;
        easyc::projection::Input input{.program = &f.model};
        input.systemInfo = &sys;
        input.findLibraryCommand = findCmd;
        sys.target = eobjparse::sections::CompileTarget::LinuxConsole;
        CHECK(easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Linux, findLibMeta, findTypeMeta).empty());
        sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
        CHECK(easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Windows, findLibMeta, findTypeMeta).empty());
    }

    // 窗体属性读写按所属组件平台与 UI 族检查（含不可达子程序跳过与 savedNames 回退）
    {
        constexpr u32 formId = 0x52010090u;
        const auto width = VarMember(formId, 3, 0x00010001u);
        const auto write = CallStmt(53, {width, Number(7)});
        auto f = MakeFixture({write, CallStmt(53, {Var(kParamId), width})});
        f.model.mainMethod = kHandlerId;
        auto dead = f.model.handlers[0];
        dead.id = 0x040100AAu; dead.name = "未调用";
        f.model.handlers.push_back(std::move(dead));
        eobjparse::sections::ProgramResource res;
        auto& form = res.forms.emplace_back();
        form.id = formId; form.name = "_启动窗口";
        form.units.emplace_back().dataType = 0x00010001u;
        eobjparse::sections::SystemInfo sys;
        easyc::projection::Input input{.program = &f.model};
        input.resource = &res;
        input.systemInfo = &sys;
        input.findLibraryCommand = findCmd;

        sys.target = eobjparse::sections::CompileTarget::LinuxConsole;
        const auto lx = easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Linux, findLibMeta, findTypeMeta);
        CHECK(lx.size() == 2 && lx[0].statementOffset == 0 && lx[1].statementOffset == write.size() &&
              lx[0].handlerId == kHandlerId && lx[0].diagnostic.code == "10202");

        sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
        CHECK(easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Windows, findLibMeta, findTypeMeta).empty());

        sys.target = eobjparse::sections::CompileTarget::UniversalApp;
        const auto app = easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Windows, findLibMeta, findTypeMeta);
        CHECK(app.size() == 2 && app[0].diagnostic.message.find("Win32") != std::string::npos);

        const auto univType = [](u16, u16) { return LibraryTypeMetadataSummary{"窗口", 0x800000D0u | edk::abi::ldt_universal_unit}; };
        CHECK(easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Windows, findLibMeta, univType).empty());

        eobjparse::sections::LostProgram saved;
        saved.SetSavedName(formId, form.name);
        input.savedNames = &saved;
        res.forms.clear();
        sys.target = eobjparse::sections::CompileTarget::LinuxConsole;
        const auto missing = easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Linux, findLibMeta, findTypeMeta);
        CHECK(missing.size() == 2 && missing[0].diagnostic.message.find("_启动窗口") != std::string::npos);
    }

    // UniversalApp 下 Win32 支持库：窗口相关命令拦截，纯弹窗放行；Linux 全拦截
    {
        auto f = MakeFixture({CallStmt(192, {}, 2), CallStmt(200, {}, 2), CallStmt(201, {}, 2)});
        f.model.mainMethod = kHandlerId;
        f.model.libraries.resize(3);
        f.model.libraries[0].guid = edk::abi::kErtLibraryGuid;
        f.model.libraries[2].guid = edk::abi::kWin32LibraryGuid;
        eobjparse::sections::SystemInfo sys;
        sys.target = eobjparse::sections::CompileTarget::UniversalApp;
        easyc::projection::Input input{.program = &f.model};
        input.systemInfo = &sys;
        input.findLibraryCommand = [](u16, u32 id) {
            easyc::project::LibraryCommandInfo cmd;
            cmd.name = id == 192 ? "信息框" : id == 200 ? "载入" : "读取列表";
            if (id == 201) cmd.arguments.push_back({1, 0, "列表"});
            return cmd;
        };
        const auto win = easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Windows, findLibMeta, findTypeMeta);
        CHECK(win.size() == 2 && win[0].diagnostic.message.contains("载入") && win[1].diagnostic.message.contains("超级列表框"));
        const auto lx = easyc::semantics::CheckTargetPlatformSupport(input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Linux, findLibMeta, findTypeMeta);
        CHECK(lx.size() == 3 && lx[0].diagnostic.message.contains("信息框"));
    }

    // Linux 拦 Win-only、Windows 拦 Linux-only，各含 6 处类型 + 3 条命令，均忽略不可达子程序
    auto checkDirection = [&](bool linuxTarget) {
        const u32 badTypeA = linuxTarget ? 0x00010001u : 0x00010035u;
        const u32 badTypeB = linuxTarget ? 0x00030001u : 0x00040001u;
        const u32 okType = linuxTarget ? 0x00040001u : 0x00050001u;
        auto f = MakeFixture(linuxTarget
            ? std::vector<edk::bytes>{CallStmt(577), CallStmt(192), CallStmt(2, {}, 1), CallStmt(1, {}, 2), CallStmt(750), CallStmt(1, {}, 3)}
            : std::vector<edk::bytes>{CallStmt(192), CallStmt(1, {}, 4), CallStmt(750), CallStmt(3, {}, 1), CallStmt(1, {}, 3)});
        auto& m = f.model;
        m.mainMethod = kHandlerId;
        m.globals.push_back(MakeVar(0x05010020u, "gBad", badTypeA));
        m.assemblies[0].variableList.push_back(MakeVar(0x15010021u, "aBad", badTypeB));
        easyc::program::DataType rec;
        rec.id = 0x41010001u; rec.name = "测试结构";
        rec.memberList.push_back(MakeVar(0x35010022u, "mBad", badTypeA));
        m.dataTypes.push_back(std::move(rec));
        m.handlers[0].resultType = badTypeA;
        m.handlers[0].argumentVariables.push_back(MakeVar(0x25010023u, "pBad", badTypeA));
        m.handlers[0].localVariables.push_back(MakeVar(0x25010024u, "lBad", badTypeB));
        m.handlers[0].localVariables.push_back(MakeVar(0x25010025u, "lOk", okType));

        easyc::program::Handler dead;
        dead.id = 0x04010099u; dead.assembly = kAssemblyId; dead.name = "死代码";
        dead.localVariables.push_back(MakeVar(0x25010099u, "deadVar", badTypeA));
        dead.code.statements = CallStmt(linuxTarget ? 192u : 750u);
        m.handlers.push_back(std::move(dead));

        eobjparse::sections::SystemInfo sys;
        sys.target = linuxTarget ? eobjparse::sections::CompileTarget::LinuxConsole : eobjparse::sections::CompileTarget::WindowsConsole;
        easyc::projection::Input input{.program = &m};
        input.systemInfo = &sys;
        input.findLibraryCommand = findCmd;
        const auto diags = easyc::semantics::CheckTargetPlatformSupport(
            input, easyc::text::Charset::Utf8, linuxTarget ? edk::abi::OsFlag::Linux : edk::abi::OsFlag::Windows, findLibMeta, findTypeMeta);
        CHECK(diags.size() == 9);
        int cmdErrs = 0, typeErrs = 0;
        for (const auto& pd : diags) {
            CHECK(pd.handlerId != 0x04010099u);
            if (pd.hasStatementOffset) { CHECK(pd.diagnostic.code == "10201"); ++cmdErrs; }
            else { CHECK(pd.diagnostic.code == "10202"); ++typeErrs; }
        }
        CHECK(cmdErrs == 3 && typeErrs == 6);
    };
    checkDirection(true);
    checkDirection(false);

    // UniversalApp 下未消费的模块类成员 / 全局变量 / 自定义类型 / DLL 参数退化为警告，已消费的仍报错误 10202
    {
        auto f = MakeFixture({CallStmt(577)});
        auto& m = f.model;
        m.mainMethod = kHandlerId;
        m.libraries.resize(3);
        m.libraries[0].guid = edk::abi::kErtLibraryGuid;
        m.libraries[2].guid = edk::abi::kWin32LibraryGuid;
        constexpr u32 kWinEditType = 0x00030001u; // win32 window unit
        easyc::program::Assembly unusedCls;
        unusedCls.id = 0x49010010u;
        unusedCls.name = "类_编辑框透明";
        unusedCls.baseClass = 0u;
        unusedCls.variableList.push_back(MakeVar(0x15010080u, "集_编辑框", kWinEditType));
        m.assemblies.push_back(std::move(unusedCls));
        eobjparse::sections::SystemInfo sys;
        sys.target = eobjparse::sections::CompileTarget::UniversalApp;
        easyc::projection::Input input{.program = &m};
        input.systemInfo = &sys;
        input.findLibraryCommand = findCmd;
        const auto dUnused = easyc::semantics::CheckTargetPlatformSupport(
            input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Windows, findLibMeta, findTypeMeta);
        CHECK(dUnused.size() == 1 && dUnused[0].diagnostic.code == "10202" &&
              dUnused[0].diagnostic.severity == easyc::Severity::Warning);

        // 一旦可达子程序声明了该类的局部变量，该类的 Win32 成员必须恢复为硬错误
        m.handlers[0].localVariables.push_back(MakeVar(0x25010082u, "透明", 0x49010010u));
        const auto dUsed = easyc::semantics::CheckTargetPlatformSupport(
            input, easyc::text::Charset::Utf8, edk::abi::OsFlag::Windows, findLibMeta, findTypeMeta);
        CHECK(dUsed.size() == 1 && dUsed[0].diagnostic.code == "10202" &&
              dUsed[0].diagnostic.severity == easyc::Severity::Error);
    }

    // 64 位扩展平台表（HarmonyOS）：DefaultsRequireLegacyAndroid 继承、Exclude 排除、纯鸿蒙库在 Windows 不误放行
    {
        namespace plat = edk::platform;
        const u64 ohos = plat::Raw(plat::ExtOs::HarmonyOS);
        plat::TableSnapshot corePt{ohos, ohos, ohos, plat::Raw(plat::TableFlags::DefaultsRequireLegacyAndroid), {
            plat::platform_override{static_cast<u32>(plat::EntryKind::Command), 711u,
                                    static_cast<u32>(plat::OverrideMode::Exclude), 0u, ohos},
        }};
        plat::TableSnapshot plainOhos{ohos, ohos, ohos, 0u, {}};
        const auto extLib = [&](u16 slot) -> std::optional<LibraryMetadataSummary> {
            switch (slot) {
            case 0: return LibraryMetadataSummary{"系统核心支持库", 0x80000001u, corePt};
            case 1: return LibraryMetadataSummary{"通用跨平台库", 0xD0000000u, plainOhos};
            case 2: return LibraryMetadataSummary{"鸿蒙原生能力库", 0x00000000u, plainOhos};
            case 3: return LibraryMetadataSummary{"仅安卓旧库", 0x90000000u, std::nullopt};
            default: return std::nullopt;
            }
        };
        const auto extType = [](u16 slot, u16 ord) -> std::optional<LibraryTypeMetadataSummary> {
            if (slot == 1 && ord == 1) return LibraryTypeMetadataSummary{"跨平台对象", 0xD0000000u};
            if (slot == 2 && ord == 1) return LibraryTypeMetadataSummary{"鸿蒙窗口句柄", 0x00000000u};
            return std::nullopt;
        };
        const auto extCmd = [](u16 slot, u32 cmd) -> std::optional<easyc::project::LibraryCommandInfo> {
            easyc::project::LibraryCommandInfo i;
            if (slot == 0 && cmd == 710) { i.name = "写日志"; i.state = 0xD000u; return i; }
            if (slot == 0 && cmd == 711) { i.name = "安卓专有钩子"; i.state = 0xD000u; return i; }
            if (slot == 0 && cmd == 712) { i.name = "信息框"; i.state = 0x8000u; return i; }
            if (slot == 1 && cmd == 1)   { i.name = "计算哈希"; i.state = 0xD000u; return i; }
            if (slot == 2 && cmd == 1)   { i.name = "取鸿蒙版本"; i.state = 0x0000u; return i; }
            if (slot == 3 && cmd == 1)   { i.name = "读安卓偏好"; i.state = 0x9000u; return i; }
            return std::nullopt;
        };
        eobjparse::sections::SystemInfo sys;
        sys.target = eobjparse::sections::CompileTarget::UniversalApp;

        auto okF = MakeFixture({CallStmt(710), CallStmt(1, {}, 1), CallStmt(1, {}, 2)});
        okF.model.mainMethod = kHandlerId;
        okF.model.globals = {MakeVar(0x05010020u, "gCross", 0x00020001u), MakeVar(0x05010021u, "gOhos", 0x00030001u)};
        easyc::projection::Input okIn{.program = &okF.model}; okIn.systemInfo = &sys; okIn.findLibraryCommand = extCmd;
        CHECK(easyc::semantics::CheckTargetPlatformSupport(okIn, easyc::text::Charset::Utf8, plat::ExtOs::HarmonyOS, extLib, extType).empty());

        auto badF = MakeFixture({CallStmt(711), CallStmt(712), CallStmt(1, {}, 3)});
        badF.model.mainMethod = kHandlerId;
        easyc::projection::Input badIn{.program = &badF.model}; badIn.systemInfo = &sys; badIn.findLibraryCommand = extCmd;
        const auto bDiags = easyc::semantics::CheckTargetPlatformSupport(badIn, easyc::text::Charset::Utf8, plat::ExtOs::HarmonyOS, extLib, extType);
        CHECK(bDiags.size() == 3 && std::ranges::all_of(bDiags, [](const auto& d) {
            return d.diagnostic.code == "10201" && d.diagnostic.message.find("HarmonyOS") != std::string::npos;
        }));

        auto winF = MakeFixture({CallStmt(1, {}, 2)});
        winF.model.mainMethod = kHandlerId;
        winF.model.globals.push_back(MakeVar(0x05010022u, "gOhosOnWin", 0x00030001u));
        sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
        easyc::projection::Input winIn{.program = &winF.model}; winIn.systemInfo = &sys; winIn.findLibraryCommand = extCmd;
        const auto wDiags = easyc::semantics::CheckTargetPlatformSupport(winIn, easyc::text::Charset::Utf8, plat::ExtOs::Windows, extLib, extType);
        CHECK(wDiags.size() == 2 && std::ranges::all_of(wDiags, [](const auto& d) {
            return d.diagnostic.message.find("仅支持 HarmonyOS") != std::string::npos;
        }));
    }
}

void TestDataTypeDiagnosticsAndDuplicates() {
    auto f = MakeFixture({});
    // 1) 空结构体 (10013) + 重名结构体 (D1002) + 重名成员 (D1002) 均携带精准结构化定位
    easyc::program::DataType dtEmpty{};
    dtEmpty.id = 0x41010001u;
    dtEmpty.name = "空结构";
    dtEmpty.memberCount = 0;

    easyc::program::DataType dtDup1{};
    dtDup1.id = 0x41010002u;
    dtDup1.name = "账单";
    dtDup1.memberCount = 2;
    easyc::program::Variable m1{};
    m1.id = 0x15010001u; m1.name = "金额"; m1.type = kIntType; m1.decoded = true;
    easyc::program::Variable m2{};
    m2.id = 0x15010002u; m2.name = "金额"; m2.type = kIntType; m2.decoded = true;
    dtDup1.memberList = {m1, m2};

    easyc::program::DataType dtDup2{};
    dtDup2.id = 0x41010003u;
    dtDup2.name = "账单";
    dtDup2.memberCount = 1;
    easyc::program::Variable m3{};
    m3.id = 0x15010003u; m3.name = "编号"; m3.type = kIntType; m3.decoded = true;
    dtDup2.memberList = {m3};

    // 隐藏易模块桩不误报重名
    easyc::program::DataType dtHiddenStub{};
    dtHiddenStub.id = 0x41010004u;
    dtHiddenStub.name = "账单";
    dtHiddenStub.flags = 0x02u;
    dtHiddenStub.memberCount = 1;
    dtHiddenStub.memberList = {m3};

    f.model.dataTypes = {dtEmpty, dtDup1, dtDup2, dtHiddenStub};
    const auto res = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
    CHECK(!res.ok());
    bool got10013 = false;
    bool gotDupType = false;
    bool gotDupMember = false;
    int dupTypeCount = 0;
    for (const auto& d : res.diagnostics) {
        if (d.code == "10013" && d.targetKind == easyc::DiagnosticTargetKind::DataType &&
            d.ownerId == dtEmpty.id) {
            got10013 = true;
        }
        if (d.code == "D1002" && d.targetKind == easyc::DiagnosticTargetKind::DataType) {
            ++dupTypeCount;
            if (d.ownerId == dtDup2.id) gotDupType = true;
        }
        if (d.code == "D1002" && d.targetKind == easyc::DiagnosticTargetKind::DataTypeMember &&
            d.ownerId == dtDup1.id && d.itemIndex == 1) {
            gotDupMember = true;
        }
    }
    CHECK(got10013 && gotDupType && dupTypeCount == 1 && gotDupMember);
}

} // namespace easyc::tests::sema

int main() {
    using namespace easyc::tests::sema;
    TestBuiltinReservedTable();
    TestRawStatementBrackets();
    TestCoreSemaChecks();
    TestNarrowingAndImplicitWindowMember();
    TestJsonSubscriptGating();
    TestDllExportCallbackAndLocationTags();
    TestTargetPlatformSupport();
    TestMaskedStatementSkippedByChecker();
    TestExtendedAttributeSchemaValidation();
    TestHandlerBoundaryEncodingGate();
    TestDeadLoopCheckToggle();
    TestDataTypeDiagnosticsAndDuplicates();

    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": " << (g_checks - g_failures) << '/'
              << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
