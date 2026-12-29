// 语义检查与内置保留码回归测试

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include <edk/abi.hpp>
#include <edk/attributes.hpp>
#include <edk/bytes.hpp>
#include "easyc/command/builtin.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/package_functions.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/semantics/checker.hpp"
#include "easyc/semantics/preprocess.hpp"
#include "easyc/semantics/symbols.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/resource.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(condition)                                                     \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(condition)) {                                                  \
            ++g_failures;                                                    \
            std::cerr << "FAIL " << __LINE__ << ": " << #condition << '\n';  \
        }                                                                    \
    } while (false)

using easyc::u8;
using easyc::u16;
using easyc::u32;
using easyc::u64;
using easyc::program::ProgramModel;
using Tok = eobjparse::program::Token;
using AttrKind = eobjparse::sections::AttrTargetKind;

constexpr u32 kAssemblyId = 0x09010000u;
constexpr u32 kHandlerId = 0x04010001u;
constexpr u32 kParamId = 0x25010001u;
constexpr u32 kIntType = 0x80000301u;

u8 Tb(Tok t) { return eobjparse::program::TokenByte(t); }

void AppendU16(edk::bytes& out, u16 v) {
    out.push_back(static_cast<u8>(v & 0xFFu));
    out.push_back(static_cast<u8>((v >> 8) & 0xFFu));
}

void AppendU32(edk::bytes& out, u32 v) {
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<u8>((v >> (8 * i)) & 0xFFu));
}

edk::bytes Var(u32 id) {
    edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
    AppendU32(out, id);
    out.push_back(Tb(Tok::ReferenceEnd));
    return out;
}

edk::bytes VarMember(u32 id, u32 memberId, u32 ownerType) {
    edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
    AppendU32(out, id);
    out.push_back(Tb(Tok::MemberAccess));
    AppendU32(out, memberId);
    AppendU32(out, ownerType);
    out.push_back(Tb(Tok::ReferenceEnd));
    return out;
}

edk::bytes Number(double v) {
    edk::bytes out{Tb(Tok::NumberLiteral)};
    u8 raw[sizeof(double)] = {};
    std::memcpy(raw, &v, sizeof(double));
    out.insert(out.end(), raw, raw + sizeof(double));
    return out;
}

edk::bytes Call(u8 tag, u32 cmd, const std::vector<edk::bytes>& args,
                u16 lib = 0, u32 receiver = 0, u16 flags = 0) {
    edk::bytes out{tag};
    AppendU32(out, cmd);
    AppendU16(out, lib);
    AppendU16(out, flags);
    AppendU32(out, 0);
    AppendU32(out, 0);
    if (receiver) {
        const auto ref = Var(receiver);
        out.insert(out.end(), ref.begin() + 1, ref.end());
    } else {
        out.push_back(Tb(Tok::NoCallTarget));
    }
    for (const auto& a : args)
        out.insert(out.end(), a.begin(), a.end());
    out.push_back(Tb(Tok::ArgumentsEnd));
    return out;
}

edk::bytes CallStmt(u32 cmd, const std::vector<edk::bytes>& args = {},
                    u16 lib = 0, u32 receiver = 0, u16 flags = 0) {
    return Call(Tb(Tok::CallStatement), cmd, args, lib, receiver, flags);
}

edk::bytes CallExpr(u32 cmd, const std::vector<edk::bytes>& args = {},
                    u16 lib = 0, u32 receiver = 0) {
    return Call(Tb(Tok::CallExpression), cmd, args, lib, receiver);
}

edk::bytes CallResult(u32 cmd, u16 lib) {
    edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
    AppendU32(out, eobjparse::program::kCallResultReferenceId);
    out.push_back(Tb(Tok::ArrayIndexBegin));
    const auto expr = CallExpr(cmd, {}, lib);
    out.insert(out.end(), expr.begin(), expr.end());
    out.push_back(Tb(Tok::ReferenceEnd));
    return out;
}

easyc::program::Variable MakeVar(u32 id, const char* name, u32 type, u16 flags = 0) {
    easyc::program::Variable v;
    v.id = id;
    v.name = name;
    v.type = type;
    v.flags = flags;
    v.decoded = true;
    return v;
}

eobjparse::sections::ExtendedAttribute MakeAttr(u32 tid, u32 oid, AttrKind k, std::string n, std::string v) {
    eobjparse::sections::ExtendedAttribute a;
    a.targetId = tid;
    a.ownerId = oid;
    a.targetKind = k;
    a.name = std::move(n);
    a.value = std::move(v);
    return a;
}

bool HasDiag(const std::vector<easyc::Diagnostic>& ds, std::string_view code,
             easyc::Severity sev = easyc::Severity::Error, std::string_view needle = {}) {
    return std::ranges::any_of(ds, [&](const auto& d) {
        return d.code == code && d.severity == sev &&
               (needle.empty() || d.message.find(needle) != std::string::npos);
    });
}

void SetStmts(easyc::program::Handler& h, const std::vector<edk::bytes>& rows) {
    h.code.statements.clear();
    h.code.offsets.clear();
    for (const auto& r : rows) {
        h.code.offsets.push_back(static_cast<u32>(h.code.statements.size()));
        h.code.statements.insert(h.code.statements.end(), r.begin(), r.end());
    }
}

struct Fixture {
    edk::bytes code;
    ProgramModel model;
};

Fixture MakeFixture(std::vector<edk::bytes> stmts) {
    Fixture f;
    for (const auto& s : stmts)
        f.code.insert(f.code.end(), s.begin(), s.end());

    easyc::program::Assembly a;
    a.id = kAssemblyId;
    a.name = "程序集1";
    f.model.assemblies.push_back(std::move(a));

    easyc::program::Handler h;
    h.id = kHandlerId;
    h.assembly = kAssemblyId;
    h.name = "测试子程序";
    h.argumentVariables.push_back(MakeVar(kParamId, "参数", kIntType));
    h.code.statements = edk::bytes(f.code.data(), f.code.size());
    f.model.handlers.push_back(std::move(h));
    return f;
}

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
            nullptr, nullptr, nullptr, nullptr, nullptr, lookup);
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
        CHECK(easyc::semantics::CheckProgram(fMod.model, easyc::text::Charset::Gbk, nullptr, nullptr, &mods).ok());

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
            nullptr, nullptr, nullptr, &pkgs).ok());
        f.model.handlers.back().flags |= 8;
        const auto r = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk,
            nullptr, nullptr, nullptr, &pkgs);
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
    // 匿名符号（低 24 位兜底、不进名字索引、匿名全局/局部可解析）+ 菜单资源 + 调用结果占位 0x0500FFFE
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
        const auto ok = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Gbk, &res);
        CHECK(ok.ok() && ok.unresolvedReferences == 0 && ok.OfSeverity(easyc::Severity::Warning).empty());
    }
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
            f.model, easyc::text::Charset::Gbk, nullptr, nullptr, nullptr, nullptr,
            nullptr, findCmd, {}, nullptr, {}, nullptr, false, true);
        CHECK(x64.ok());
        const auto w = std::ranges::find(x64.diagnostics, std::string("D1010"), &easyc::Diagnostic::code);
        CHECK(w != x64.diagnostics.end());
        if (w != x64.diagnostics.end())
            CHECK(w->severity == easyc::Severity::Warning &&
                  easyc::semantics::FormatDiagnosticLocationTag(*w) == " (0x04010001 +0x0)");

        const auto x86 = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Gbk, nullptr, nullptr, nullptr, nullptr,
            nullptr, findCmd, {}, nullptr, {}, nullptr, false, false);
        CHECK(!HasDiag(x86.diagnostics, "D1010", easyc::Severity::Warning));

        auto nested = MakeFixture({CallStmt(kHandlerId, {CallExpr(kHandlerId, {CallExpr(0xD7u, {}, 1)}, 0xFFFEu)}, 0xFFFEu)});
        nested.model.handlers[0].argumentCount = 1;
        nested.model.handlers[0].resultType = edk::abi::sdt_int;
        const auto nr = easyc::semantics::CheckProgram(
            nested.model, easyc::text::Charset::Gbk, nullptr, nullptr, nullptr, nullptr,
            nullptr, findCmd, {}, nullptr, {}, nullptr, false, true);
        const auto nw = std::ranges::find(nr.diagnostics, std::string("D1010"), &easyc::Diagnostic::code);
        CHECK(nw != nr.diagnostics.end() &&
              easyc::semantics::FormatDiagnosticLocationTag(*nw) == " (0x04010001 +0x0)");

        auto arrF = MakeFixture({CallStmt(kHandlerId, {CallExpr(0xD8u, {}, 1)}, 0xFFFEu)});
        arrF.model.handlers[0].argumentCount = 1;
        const auto ar = easyc::semantics::CheckProgram(
            arrF.model, easyc::text::Charset::Gbk, nullptr, nullptr, nullptr, nullptr,
            nullptr, findCmd, {}, nullptr, {}, nullptr, false, true);
        CHECK(!HasDiag(ar.diagnostics, "D1010", easyc::Severity::Warning));
    }

    // 隐式根窗口成员 D1011：匹配窗口成员告警，按钮/跨库成员仍报 10029，显式/UniversalApp 关闭隐式兜底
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
            f.model, easyc::text::Charset::Utf8, &res, nullptr, nullptr, nullptr, nullptr, findWinCmd, {}, nullptr, {}, &input);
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
            f.model, easyc::text::Charset::Utf8, &res, nullptr, nullptr, nullptr, nullptr, findWinCmd);
        CHECK(fb.ok() && HasDiag(fb.diagnostics, easyc::semantics::kImplicitWindowMemberWarning,
                                 easyc::Severity::Warning, "_启动窗口.属性3"));
    }
    // 按钮/跨库成员在窗口程序集内仍须报 10029
    {
        auto f = makeWinFix({CallStmt(23, {}, 1), CallStmt(24, {}, 2)});
        const auto r = easyc::semantics::CheckProgram(
            f.model, easyc::text::Charset::Utf8, &res, nullptr, nullptr, nullptr, nullptr, findWinCmd);
        CHECK(std::ranges::count_if(r.diagnostics, [](const auto& d) {
            return d.severity == easyc::Severity::Error && d.code == "10029";
        }) == 2);
    }
    // 反例：显式窗口/子控件/全局命令不报 D1011；UniversalApp 禁用隐式兜底并报 10029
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
            f.model, easyc::text::Charset::Utf8, &res, nullptr, nullptr, nullptr, nullptr, findWinCmd, {}, nullptr, {}, &input);
        CHECK(r.ok() && !HasDiag(r.diagnostics, easyc::semantics::kImplicitWindowMemberWarning, easyc::Severity::Warning));

        auto u = makeWinFix({CallStmt(52, {Var(kLocalInt), VarMember(kRootUnitId, 3, kWinType)}), CallStmt(20, {}, 1)});
        eobjparse::sections::SystemInfo sys;
        sys.target = eobjparse::sections::CompileTarget::UniversalApp;
        input.program = &u.model;
        input.systemInfo = &sys;
        const auto ur = easyc::semantics::CheckProgram(
            u.model, easyc::text::Charset::Utf8, &res, nullptr, nullptr, nullptr, nullptr, findWinCmd, {}, &sys, {}, &input);
        CHECK(!HasDiag(ur.diagnostics, easyc::semantics::kImplicitWindowMemberWarning, easyc::Severity::Warning));
        CHECK(HasDiag(ur.diagnostics, "10029"));
    }
}

// JSON 下标门控：JSON 支持文本与负索引、禁 0；普通数组严禁文本和负索引
void TestJsonSubscriptGating() {
    auto textIdx = [](const char* s) {
        edk::bytes b{Tb(Tok::ArrayIndexBegin), Tb(Tok::TextLiteral)};
        const u32 len = static_cast<u32>(std::strlen(s));
        AppendU32(b, len);
        b.insert(b.end(), reinterpret_cast<const u8*>(s), reinterpret_cast<const u8*>(s) + len);
        return b;
    };
    auto numIdx = [](double v) {
        edk::bytes b{Tb(Tok::ArrayIndexBegin)};
        const auto n = Number(v);
        b.insert(b.end(), n.begin(), n.end());
        return b;
    };
    auto refWith = [](u32 id, std::initializer_list<edk::bytes> accs) {
        edk::bytes out{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
        AppendU32(out, id);
        for (const auto& a : accs) out.insert(out.end(), a.begin(), a.end());
        out.push_back(Tb(Tok::ReferenceEnd));
        return out;
    };

    constexpr u32 kJsonId = 0x25010020u, kArrId = 0x25010021u;
    auto run = [&](edk::bytes lhs, const char* expectedCode) {
        auto f = MakeFixture({CallStmt(52, {std::move(lhs), Number(1)})});
        f.model.handlers[0].localVariables.push_back(MakeVar(kJsonId, "j", edk::abi::kJsonDataType));
        auto arr = MakeVar(kArrId, "a", easyc::program::TypeId(easyc::program::BuiltinType::Int));
        arr.dimensions = 1;
        arr.arrayBounds = {3};
        f.model.handlers[0].localVariables.push_back(arr);
        const auto res = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
        if (!expectedCode) CHECK(res.ok());
        else CHECK(!res.ok() && HasDiag(res.diagnostics, expectedCode));
    };
    run(refWith(kJsonId, {textIdx("users"), numIdx(-1.0), textIdx("age")}), nullptr);
    run(refWith(kArrId, {textIdx("abc")}), "10032");
    run(refWith(kArrId, {numIdx(-1.0)}), "10037");
    run(refWith(kJsonId, {numIdx(0.0)}), "10037");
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
            f.model, easyc::text::Charset::Utf8, nullptr, nullptr, nullptr, nullptr, nullptr, {}, {}, &dllSys);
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
            f.model, easyc::text::Charset::Utf8, nullptr, nullptr, nullptr, nullptr, nullptr, {}, {}, &dllSys).ok());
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
                                 MakeVar(0x25010322u, "b", TypeId(BT::Bin))};
        bad.argumentCount = 2;
        const auto r = easyc::semantics::CheckProgram(f.model, easyc::text::Charset::Utf8);
        CHECK(!r.ok());
        CHECK(countCode(r.diagnostics, "10062") == 1 && countCode(r.diagnostics, "10060") == 1 &&
              countCode(r.diagnostics, "10061") == 1 && countCode(r.diagnostics, "10111") == 1 &&
              countCode(r.diagnostics, "10063") == 1);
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

    // 窗体属性读写按所属组件平台与 UI 族检查（含不可达子程序跳过与 savedNames 兜底）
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

// 扩展属性严格校验：edk::attrs 解析器 + 内置/库 Schema + 定时器/静态局部变量/非 Windows 限制
void TestExtendedAttributeSchemaValidation() {
    using namespace edk::attrs;
    CHECK(try_parse_bool_attr_value("真") == true && try_parse_bool_attr_value("假") == false);
    CHECK(try_parse_bool_attr_value("TRUE") == true && try_parse_bool_attr_value("false") == false);
    CHECK(try_parse_bool_attr_value("1") == true && try_parse_bool_attr_value("0") == false);
    CHECK(try_parse_bool_attr_value("Yes") == true && try_parse_bool_attr_value("NO") == false);
    CHECK(!try_parse_bool_attr_value("").has_value() && try_parse_bool_attr_value("", true) == true);
    CHECK(!try_parse_bool_attr_value("notabool", true).has_value() && !parse_bool_attr_value("abc", true));
    CHECK(try_parse_int_attr_value("\"1000\"", true) == 1000 && !try_parse_int_attr_value("0", true).has_value());
    CHECK(try_parse_int_attr_value("-5", false) == -5 && !try_parse_int_attr_value("123x", false).has_value());
    CHECK(validate_enum_attr_value("gbk", "UTF-8|GBK|UTF-16|ANSI") && !validate_enum_attr_value("BAD", "UTF-8|GBK|UTF-16|ANSI"));
    CHECK(validate_route_path_attr_value("/api/v1/users/:id") && !validate_route_path_attr_value("noslash") && !validate_route_path_attr_value("/api/bad path"));
    CHECK(validate_range_attr_value("1..100") && validate_range_attr_value("-10..10") && validate_range_attr_value("0.5,3.5") && validate_range_attr_value("5..5"));
    for (const char* bad : {"100..1", "bad", "0...5", "-1...5", "1..2.", ".5..1", "1.2.3..5", "1.,2"})
        CHECK(!validate_range_attr_value(bad));

    const auto* be = find_builtin_attr_schema("边界编码");
    CHECK(be && find_builtin_attr_schema("boundary_encoding") == be && find_builtin_attr_schema("encoding") == be);
    CHECK(HasTarget(be->target_mask, TargetMask::DllCommand) &&
          HasTarget(be->target_mask, TargetMask::DllParam) &&
          HasTarget(be->target_mask, TargetMask::Handler));

    ProgramModel m;
    easyc::program::Assembly mainAsm; mainAsm.id = 0x09010001u; mainAsm.name = "程序集1";
    easyc::program::Assembly clsAsm; clsAsm.id = 0x49010002u; clsAsm.name = "类1";
    auto mkH = [](u32 id, u32 asmId, const char* name) {
        easyc::program::Handler h; h.id = id; h.assembly = asmId; h.name = name; return h;
    };
    auto hMain = mkH(0x04010001u, mainAsm.id, "_启动子程序");
    auto staticLoc = MakeVar(0x25010099u, "静态计数", edk::abi::sdt_int, 1u);
    hMain.localVariables.push_back(staticLoc);
    auto hTimerOk = mkH(0x04010002u, mainAsm.id, "定时好");
    auto hTimerParam = mkH(0x04010003u, mainAsm.id, "定时带参");
    hTimerParam.argumentVariables.push_back(MakeVar(0x05010010u, "x", edk::abi::sdt_int));
    auto hClsMethod = mkH(0x04010004u, clsAsm.id, "类定时");
    mainAsm.members = {hMain.id, hTimerOk.id, hTimerParam.id};
    clsAsm.members = {hClsMethod.id};
    m.assemblies = {mainAsm, clsAsm};
    m.handlers = {hMain, hTimerOk, hTimerParam, hClsMethod};
    m.globals = {MakeVar(0x05010001u, "全局A", edk::abi::sdt_int)};

    easyc::program::DataType dt;
    dt.id = 0x41010001u; dt.name = "用户";
    auto fld = MakeVar(0x15010001u, "姓名", edk::abi::sdt_text);
    dt.memberList = {fld}; dt.memberCount = 1;
    dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, easyc::text::Charset::Utf8);
    m.dataTypes = {dt};

    easyc::program::DllCommand dll;
    dll.id = 0x0A010001u; dll.name = "lstrlenA"; dll.library = "kernel32.dll"; dll.api = "lstrlenA";
    dll.returnType = edk::abi::sdt_int;
    auto dp = MakeVar(0x05010020u, "s", edk::abi::sdt_text);
    dll.parameterList = {dp}; dll.parameterCount = 1;
    dll.parametersRaw = eobjparse::sections::EncodeVariables(dll.parameterList, easyc::text::Charset::Utf8);
    m.dllCommands = {dll};

    // 合法属性通过并收集 timerRoots；非 Windows 拒非 UTF-8 @边界编码 (10244)
    {
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "超时", "3000"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "异步", "真"));
        attrs.Add(MakeAttr(hTimerOk.id, 0, AttrKind::Handler, "定时执行", "500"));
        attrs.Add(MakeAttr(dll.id, 0, AttrKind::DllCommand, "边界编码", "GBK"));
        attrs.Add(MakeAttr(dp.id, dll.id, AttrKind::DllParam, "边界编码", "UTF-16"));
        attrs.Add(MakeAttr(fld.id, dt.id, AttrKind::Member, "JSON名", "user_name"));
        attrs.Add(MakeAttr(fld.id, dt.id, AttrKind::Member, "范围", "1..64"));
        std::vector<u32> timerRoots;
        CHECK(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8, {}, true, &timerRoots).empty());
        CHECK(timerRoots.size() == 1 && timerRoots[0] == hTimerOk.id);
        CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8, {}, false), "10244"));
    }
    // 非法值/目标错配/重复/定时器签名/静态局部变量/支持库 Schema 错误与未知属性警告
    {
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "超时", "abc"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "超时", "-5"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "异步", "abc"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "边界编码", "GBK"));
        attrs.Add(MakeAttr(m.globals[0].id, 0, AttrKind::Global, "异步", "真"));
        attrs.Add(MakeAttr(dll.id, 0, AttrKind::DllCommand, "边界编码", "BAD"));
        attrs.Add(MakeAttr(fld.id, dt.id, AttrKind::Member, "JSON名", ""));
        attrs.Add(MakeAttr(fld.id, dt.id, AttrKind::Member, "范围", "bad"));
        attrs.Add(MakeAttr(hTimerOk.id, 0, AttrKind::Handler, "定时执行", "abc"));
        attrs.Add(MakeAttr(hTimerParam.id, 0, AttrKind::Handler, "定时执行", "100"));
        attrs.Add(MakeAttr(hClsMethod.id, 0, AttrKind::Handler, "定时执行", "100"));
        attrs.Add(MakeAttr(staticLoc.id, hMain.id, AttrKind::Local, "边界编码", "GBK"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "超食", "100"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "请求方法", "BADMETHOD"));
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "请求路由", "noslash"));

        std::vector<easyc::project::LibraryAttrSchema> libSchemas = {
            {"请求方法", "Method", "GET", "GET|POST", Raw(TargetMask::Handler), static_cast<u8>(ValueKind::Enum), Raw(SchemaFlags::Repeatable)},
            {"请求路由", "Route", "/", "", Raw(TargetMask::Handler), static_cast<u8>(ValueKind::RoutePath), Raw(SchemaFlags::Repeatable)},
        };
        easyc::projection::Input input{.program = &m};
        input.extendedAttributes = &attrs;
        input.libraryAttrSchemas = libSchemas;
        const auto r = easyc::semantics::CheckProgram(m, easyc::text::Charset::Utf8,
            nullptr, nullptr, nullptr, nullptr, nullptr, {}, {}, nullptr, {}, &input);
        CHECK(!r.ok());
        for (const char* code : {"10230", "10231", "10232", "10241", "10242", "10243", "10246"})
            CHECK(HasDiag(r.diagnostics, code));
        CHECK(HasDiag(r.diagnostics, easyc::semantics::kExtendedAttrWarning, easyc::Severity::Warning));
    }
    // 仅含未知属性时只告警不阻断
    {
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "自定义元数据", "hello"));
        easyc::projection::Input input{.program = &m};
        input.extendedAttributes = &attrs;
        const auto r = easyc::semantics::CheckProgram(m, easyc::text::Charset::Utf8,
            nullptr, nullptr, nullptr, nullptr, nullptr, {}, {}, nullptr, {}, &input);
        CHECK(r.ok() && HasDiag(r.diagnostics, easyc::semantics::kExtendedAttrWarning, easyc::Severity::Warning));
    }

    // @对齐长度 / @pack 扩展属性 Schema 与解析校验
    {
        const auto* pk = find_builtin_attr_schema("对齐长度");
        CHECK(pk && find_builtin_attr_schema("pack") == pk && find_builtin_attr_schema("PACK") == pk);
        CHECK(pk && pk->target_mask == Raw(TargetMask::DataType));
        CHECK(try_parse_struct_pack("自然") == StructPackMode::Natural);
        CHECK(try_parse_struct_pack("1") == StructPackMode::Pack1);
        CHECK(try_parse_struct_pack("2") == StructPackMode::Pack2);
        CHECK(try_parse_struct_pack("4") == StructPackMode::Pack4);
        CHECK(try_parse_struct_pack("8") == StructPackMode::Pack8);
        CHECK(try_parse_struct_pack("16") == StructPackMode::Pack16);
        CHECK(!try_parse_struct_pack("3").has_value() && !try_parse_struct_pack("abc").has_value());
        CHECK(struct_pack_limit(StructPackMode::Default, false) == 1u);
        CHECK(struct_pack_limit(StructPackMode::Default, true) == 0u);
        CHECK(struct_pack_limit(StructPackMode::Natural, false) == 0u);
        CHECK(struct_pack_limit(StructPackMode::Pack2, true) == 2u);

        // 合法值：自然 / 1 / 2 / 4 / 8 / 16 / 空值 + 英文别名 pack
        for (const char* val : {"自然", "1", "2", "4", "8", "16", ""}) {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "对齐长度", val));
            CHECK(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8).empty());
        }
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "pack", "2"));
            CHECK(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8).empty());
        }
        // 非法值 3 / abc -> 10243
        for (const char* bad : {"3", "abc"}) {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "对齐长度", bad));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10243"));
        }
        // 目标错配（标注在子程序上）-> 10241
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "对齐长度", "4"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10241"));
        }
        // 重复标注在同一自定义数据类型 -> 10242
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "对齐长度", "1"));
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "pack", "4"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10242"));
        }
    }

    // 第三方支持库 v2 挂钩属性（带 hookCmdSlot / hookFlags / libraryIndex）语义校验
    {
        std::vector<easyc::project::LibraryAttrSchema> hookSchemas = {
            {"gRPC服务", "grpc_service", "", "", Raw(TargetMask::Assembly), static_cast<u8>(ValueKind::String),
             Raw(SchemaFlags::Required), edk::attrs::kNoHookCmdSlot, 0u, 1u},
            {"gRPC方法", "grpc_method", "", "", Raw(TargetMask::Handler), static_cast<u8>(ValueKind::RoutePath),
             Raw(SchemaFlags::Required), 1, Raw(HookFlags::StartupRegister | HookFlags::PassOwnerAttrs), 1u},
            {"数据表", "table", "", "", Raw(TargetMask::DataType), static_cast<u8>(ValueKind::String),
             Raw(SchemaFlags::Required), 1, Raw(HookFlags::StartupRegister | HookFlags::CollectStruct), 1u},
        };
        eobjparse::sections::ExtendedAttributes okAttrs; okAttrs.present = true;
        okAttrs.Add(MakeAttr(mainAsm.id, 0, AttrKind::Assembly, "gRPC服务", "demo.UserService"));
        okAttrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "gRPC方法", "/demo.UserService/GetUser"));
        okAttrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "数据表", "users"));
        CHECK(easyc::semantics::CheckExtendedAttributes(m, &okAttrs, easyc::text::Charset::Utf8, hookSchemas).empty());

        eobjparse::sections::ExtendedAttributes badAttrs; badAttrs.present = true;
        badAttrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "gRPC方法", "/bad/target"));
        badAttrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "gRPC方法", "no_leading_slash"));
        const auto diags = easyc::semantics::CheckExtendedAttributes(m, &badAttrs, easyc::text::Charset::Utf8, hookSchemas);
        CHECK(HasDiag(diags, "10241") && HasDiag(diags, "10243"));
    }

    // @调用约定 / @calling_convention 扩展属性 Schema、别名解析与冲突校验
    {
        const auto* ccSchema = find_builtin_attr_schema("调用约定");
        CHECK(ccSchema && find_builtin_attr_schema("calling_convention") == ccSchema);
        CHECK(matches_attr_name("调用约定", "calling_convention", "call_conv") &&
              matches_attr_name("调用约定", "calling_convention", "callconv") &&
              matches_attr_name("调用约定", "calling_convention", "cc"));
        CHECK(ccSchema && ccSchema->target_mask == (Raw(TargetMask::Handler) | Raw(TargetMask::DllCommand)));
        CHECK(try_parse_calling_convention("") == CallingConvention::Default);
        CHECK(try_parse_calling_convention("默认") == CallingConvention::Default);
        CHECK(try_parse_calling_convention("default") == CallingConvention::Default);
        CHECK(try_parse_calling_convention("C调用") == CallingConvention::Cdecl);
        CHECK(try_parse_calling_convention("cdecl") == CallingConvention::Cdecl);
        CHECK(try_parse_calling_convention("__cdecl") == CallingConvention::Cdecl);
        CHECK(try_parse_calling_convention("系统调用") == CallingConvention::Stdcall);
        CHECK(try_parse_calling_convention("标准调用") == CallingConvention::Stdcall);
        CHECK(try_parse_calling_convention("stdcall") == CallingConvention::Stdcall);
        CHECK(try_parse_calling_convention("winapi") == CallingConvention::Stdcall);
        CHECK(try_parse_calling_convention("快速调用") == CallingConvention::Fastcall);
        CHECK(try_parse_calling_convention("fastcall") == CallingConvention::Fastcall);
        CHECK(try_parse_calling_convention("__fastcall") == CallingConvention::Fastcall);
        CHECK(try_parse_calling_convention("对象调用") == CallingConvention::Thiscall);
        CHECK(try_parse_calling_convention("成员调用") == CallingConvention::Thiscall);
        CHECK(try_parse_calling_convention("thiscall") == CallingConvention::Thiscall);
        CHECK(try_parse_calling_convention("__thiscall") == CallingConvention::Thiscall);
        CHECK(try_parse_calling_convention("向量调用") == CallingConvention::Vectorcall);
        CHECK(try_parse_calling_convention("vectorcall") == CallingConvention::Vectorcall);
        CHECK(try_parse_calling_convention("__vectorcall") == CallingConvention::Vectorcall);
        CHECK(!try_parse_calling_convention("pascal").has_value());

        // 合法值标注在普通子程序和 DLL 命令上均通过
        for (const char* val : {"默认", "C调用", "系统调用", "标准调用", "快速调用", "对象调用", "向量调用",
                                "cdecl", "stdcall", "fastcall", "thiscall", "vectorcall", "default", ""}) {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", val));
            attrs.Add(MakeAttr(dll.id, 0, AttrKind::DllCommand, "calling_convention", val));
            CHECK(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8).empty());
        }
        // 非法枚举值 -> 10243
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", "pascal"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10243"));
        }
        // 目标错配（标注在自定义数据类型上）-> 10241
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(dt.id, 0, AttrKind::DataType, "调用约定", "C调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10241"));
        }
        // 同一子程序重复标注（中文名与别名）-> 10242
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", "C调用"));
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "cc", "系统调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10242"));
        }
        // 与 @异步 冲突 -> 10251；与 @可错误 冲突 -> 10252
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "异步", ""));
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", "C调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10251"));
        }
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "可错误", ""));
            attrs.Add(MakeAttr(hMain.id, 0, AttrKind::Handler, "调用约定", "C调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10252"));
        }
        // 类方法禁止显式标注 @调用约定 -> 10250
        {
            eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
            attrs.Add(MakeAttr(hClsMethod.id, 0, AttrKind::Handler, "调用约定", "C调用"));
            CHECK(HasDiag(easyc::semantics::CheckExtendedAttributes(m, &attrs, easyc::text::Charset::Utf8), "10250"));
        }
        // StaticLibrary 导出签名校验：非 WindowsDll 工程无公开子程序报 10109，有公开子程序通过
        {
            eobjparse::sections::SystemInfo sys;
            sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
            eobjparse::sections::UserInfo uinfo;
            CHECK(HasDiag(easyc::semantics::CheckDllExportSignatures(
                              m, &sys, &uinfo, nullptr, easyc::semantics::ExportAbi::StaticLibrary),
                          "10109"));
            auto mPub = m;
            mPub.handlers[0].flags |= 8u;
            CHECK(easyc::semantics::CheckDllExportSignatures(
                      mPub, &sys, &uinfo, nullptr, easyc::semantics::ExportAbi::StaticLibrary)
                      .empty());
        }
    }

    // 读自内存 (807) 语义校验（合法变量目标通过；非变量目标报 10051；缺参/空参/多参报错）
    {
        auto okF = MakeFixture({
            CallStmt(807, {Number(4096), Var(kParamId)}),
            CallStmt(52, {Var(kParamId), CallExpr(807, {Number(4096), Var(kParamId), Number(4)})}),
        });
        CHECK(easyc::semantics::CheckProgram(okF.model, easyc::text::Charset::Utf8).ok());

        auto badTarget = MakeFixture({CallStmt(807, {Number(4096), Number(123)})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(badTarget.model, easyc::text::Charset::Utf8).diagnostics, "10051"));

        auto badExprTarget = MakeFixture({CallStmt(52, {Var(kParamId), CallExpr(807, {Number(4096), Number(123)})})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(badExprTarget.model, easyc::text::Charset::Utf8).diagnostics, "10051"));

        auto badUnitTarget = MakeFixture({CallStmt(807, {Number(4096), Var(0x16010001u)})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(badUnitTarget.model, easyc::text::Charset::Utf8).diagnostics, "10051"));

        auto tooFew = MakeFixture({CallStmt(807, {Number(4096)})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(tooFew.model, easyc::text::Charset::Utf8).diagnostics, "10046"));

        auto tooMany = MakeFixture({CallStmt(807, {Number(4096), Var(kParamId), Number(4), Number(8)})});
        CHECK(HasDiag(easyc::semantics::CheckProgram(tooMany.model, easyc::text::Charset::Utf8).diagnostics, "10045"));
    }
}

// 子程序 @边界编码 门控（10244~10249 与 UTF-16 操作限制）
void TestHandlerBoundaryEncodingGate() {
    auto bytesLit = [](std::initializer_list<u8> bs) {
        edk::bytes out{Tb(Tok::ArrayLiteralBegin)};
        for (u8 b : bs) {
            const auto n = Number(static_cast<double>(b));
            out.insert(out.end(), n.begin(), n.end());
        }
        out.push_back(Tb(Tok::ArrayLiteralEnd));
        return out;
    };

    constexpr u32 kMainAsm = 0x09010001u, kClsAsm = 0x49010002u;
    constexpr u32 kTargetH = 0x04010010u, kOtherH = 0x04010011u, kClsMethod = 0x04010012u;
    constexpr u32 kDllId = 0x0A010001u;
    constexpr u32 kInnerType = 0x41010001u, kOuterTextType = 0x41010002u, kPureIntType = 0x41010003u;
    constexpr u32 kGlobalInt = 0x05010001u, kGlobalText = 0x05010002u, kGlobalAll = 0x05010003u;
    constexpr u32 kGlobalOuterText = 0x05010004u, kGlobalPureIntRec = 0x05010005u;
    constexpr u32 kAsmTextVar = 0x15010001u, kClsTextVar = 0x15010002u;
    constexpr u32 kParamText = 0x25010001u, kParamTextRef = 0x25010002u, kParamAllRef = 0x25010003u;
    constexpr u32 kLocalText = 0x25010010u, kLocalInt = 0x25010011u;
    constexpr u32 kFormId = 0x52010001u, kBtnUnitId = 0x16010001u;
    const auto inlineNop = CallStmt(656, {bytesLit({0x90})});

    auto makeModel = [&]() {
        ProgramModel m;
        auto mkLib = [](const char* file, const char* guid) {
            eobjparse::sections::LibraryDescriptor d;
            d.file = file; d.guid = guid; d.wellFormed = true;
            return d;
        };
        m.libraries = {
            mkLib("ert", edk::abi::kErtLibraryGuid),
            mkLib("spec", "A512548E76954B6E92C21055517615B0"),
            mkLib("otherlib", "11111111222233334444555566667777"),
        };
        auto mkDt = [](u32 id, const char* name, u32 fid, const char* fn, u32 ft) {
            easyc::program::DataType d;
            d.id = id; d.name = name;
            d.memberList = {MakeVar(fid, fn, ft)}; d.memberCount = 1;
            d.membersRaw = eobjparse::sections::EncodeVariables(d.memberList, easyc::text::Charset::Utf8);
            return d;
        };
        m.dataTypes = {
            mkDt(kInnerType, "内含文本结构", 0x42010001u, "s", edk::abi::sdt_text),
            mkDt(kOuterTextType, "外层含文本结构", 0x42010002u, "inner", kInnerType),
            mkDt(kPureIntType, "纯整数结构", 0x42010003u, "n", edk::abi::sdt_int),
        };
        m.globals = {
            MakeVar(kGlobalInt, "全局整数", edk::abi::sdt_int),
            MakeVar(kGlobalText, "全局文本", edk::abi::sdt_text),
            MakeVar(kGlobalAll, "全局通用", edk::abi::sdt_all),
            MakeVar(kGlobalOuterText, "全局嵌套文本", kOuterTextType),
            MakeVar(kGlobalPureIntRec, "全局纯整数结构", kPureIntType),
        };
        easyc::program::Assembly a0; a0.id = kMainAsm; a0.name = "主程序集";
        a0.variableList = {MakeVar(kAsmTextVar, "集文本", edk::abi::sdt_text)};
        a0.members = {kTargetH, kOtherH};
        easyc::program::Assembly cls; cls.id = kClsAsm; cls.name = "某类";
        cls.variableList = {MakeVar(kClsTextVar, "类文本成员", edk::abi::sdt_text)};
        cls.members = {kClsMethod};
        m.assemblies = {a0, cls};

        easyc::program::DllCommand dll;
        dll.id = kDllId; dll.name = "lstrlenA"; dll.library = "kernel32.dll"; dll.api = "lstrlenA";
        dll.returnType = edk::abi::sdt_int;
        m.dllCommands = {dll};

        easyc::program::Handler h, other, cm;
        h.id = kTargetH; h.assembly = kMainAsm; h.name = "置入测试"; h.resultType = edk::abi::sdt_int;
        h.argumentVariables = {
            MakeVar(kParamText, "文本入", edk::abi::sdt_text),
            MakeVar(kParamTextRef, "文本参", edk::abi::sdt_text, 2),
            MakeVar(kParamAllRef, "通用参", edk::abi::sdt_all, 2),
        };
        h.localVariables = {MakeVar(kLocalText, "局文本", edk::abi::sdt_text), MakeVar(kLocalInt, "局整数", edk::abi::sdt_int)};
        other.id = kOtherH; other.assembly = kMainAsm; other.name = "外部子程序"; other.resultType = edk::abi::sdt_int;
        cm.id = kClsMethod; cm.assembly = kClsAsm; cm.name = "类置入方法"; cm.resultType = edk::abi::sdt_int;
        SetStmts(cm, {inlineNop, CallStmt(52, {Var(kClsTextVar), Var(kClsTextVar)})});
        m.handlers = {h, other, cm};
        return m;
    };

    eobjparse::sections::ProgramResource res;
    {
        auto& form = res.forms.emplace_back();
        form.id = kFormId; form.name = "窗口1";
        auto& btn = form.units.emplace_back();
        btn.id = kBtnUnitId; btn.name = "按钮1"; btn.dataType = 0x00010006u;
    }
    const easyc::semantics::LibraryCommandLookup libLookup = [](u16 lib, u32 cmd) -> std::optional<easyc::project::LibraryCommandInfo> {
        easyc::project::LibraryCommandInfo info;
        if (lib == 0 && cmd == 100) { info.name = "取文本长度"; info.returnType = edk::abi::sdt_int; return info; }
        if (lib == 1 && cmd == 1)   { info.name = "取变量地址"; info.returnType = edk::abi::sdt_int; return info; }
        if (lib == 1 && cmd == 3)   { info.name = "取变量数据地址"; info.returnType = edk::abi::sdt_int; return info; }
        if (lib == 1 && cmd == 4)   { info.name = "调试输出"; return info; }
        if (lib == 2 && cmd == 0)   { info.name = "第三方命令"; return info; }
        return std::nullopt;
    };
    auto checkGate = [&](ProgramModel& m, const char* enc, bool win = true, u32 hid = 0u, const char* extraAttr = nullptr) {
        if (hid == 0u) hid = kTargetH;
        eobjparse::sections::ExtendedAttributes attrs; attrs.present = true;
        attrs.Add(MakeAttr(hid, 0, AttrKind::Handler, "边界编码", enc));
        if (extraAttr) attrs.Add(MakeAttr(hid, 0, AttrKind::Handler, extraAttr, "真"));
        return easyc::semantics::CheckExtendedAttributes(
            m, &attrs, easyc::text::Charset::Utf8, {}, win, nullptr, &res, libLookup);
    };

    // 合法纯置入代码（GBK/UTF-16/ANSI）+ 允许原语 + 非文本全局 + spec 取址；非 Windows 报 10244
    for (const char* enc : {"GBK", "UTF-16", "ANSI"}) {
        auto m = makeModel();
        SetStmts(m.handlers[0], {
            CallStmt(52, {Var(kLocalInt), CallExpr(689, {Var(kParamText)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(690, {Var(kLocalText)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(691, {Var(kLocalInt)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(809, {Var(kParamText)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(810, {Var(kLocalText)})}),
            CallStmt(807, {Var(kLocalInt), Var(kLocalInt)}),
            CallStmt(52, {Var(kLocalInt), CallExpr(205, {Number(1)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(688, {Number(1)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(1, {Var(kParamText)}, 1)}),
            CallStmt(52, {Var(kLocalInt), CallExpr(3, {Var(kParamText)}, 1)}),
            CallStmt(52, {Var(kGlobalInt), Number(42)}),
            CallStmt(52, {VarMember(kGlobalPureIntRec, 0x42010003u, kPureIntType), Number(7)}),
            inlineNop,
            CallStmt(13, {Var(kLocalInt)}),
        });
        CHECK(checkGate(m, enc, true).empty());
        CHECK(HasDiag(checkGate(m, enc, false), "10244"));
    }

    // UTF-8 无限制
    {
        auto m = makeModel();
        SetStmts(m.handlers[0], {CallStmt(kOtherH, {}, 0xFFFEu), CallStmt(52, {Var(kGlobalText), Var(kParamText)})});
        CHECK(checkGate(m, "UTF-8").empty());
    }
    // 10245 禁与 @异步/@可错误 混用；10246 仅屏蔽置入代码视为缺失
    for (const char* combo : {"异步", "可错误"}) {
        auto m = makeModel();
        SetStmts(m.handlers[0], {inlineNop});
        CHECK(HasDiag(checkGate(m, "GBK", true, kTargetH, combo), "10245"));
    }
    {
        auto m = makeModel();
        SetStmts(m.handlers[0], {CallStmt(656, {bytesLit({0x90})}, 0, 0, 0x20u), CallStmt(13, {Number(0)})});
        CHECK(HasDiag(checkGate(m, "GBK"), "10246"));
    }
    // 10249 禁非参考或数组 SDT_ALL 参数
    for (u16 fl : {u16{0}, u16{8}, u16{10}}) {
        auto m = makeModel();
        m.handlers[0].argumentVariables.push_back(MakeVar(0x25010099u, "非法通用参", edk::abi::sdt_all, fl));
        SetStmts(m.handlers[0], {inlineNop});
        CHECK(HasDiag(checkGate(m, "GBK"), "10249", easyc::Severity::Error, "非法通用参"));
    }
    // 10247 禁用户调用/自递归/DLL/核心运行时命令/spec调试输出/第三方库/JSON下标
    {
        edk::bytes jsonIdx{Tb(Tok::VariableReference), Tb(Tok::ReferenceBegin)};
        AppendU32(jsonIdx, 0x25010075u);
        jsonIdx.push_back(Tb(Tok::ArrayIndexBegin));
        jsonIdx.push_back(Tb(Tok::TextLiteral));
        AppendU32(jsonIdx, 1u);
        jsonIdx.push_back('k');
        jsonIdx.push_back(Tb(Tok::ReferenceEnd));

        struct BadCall { edk::bytes stmt; const char* needle; };
        const std::vector<BadCall> bads = {
            {CallStmt(kOtherH, {}, 0xFFFEu), "外部子程序"},
            {CallStmt(kTargetH, {}, 0xFFFEu), "置入测试"},
            {CallStmt(kDllId, {}, 0xFFFDu), "lstrlenA"},
            {CallStmt(52, {Var(kLocalInt), CallExpr(100, {Var(kParamText)})}), "取文本长度"},
            {CallStmt(148), "寻找文件"},
            {CallStmt(692, {Var(kLocalInt)}), "调用子程序"},
            {CallStmt(4, {Var(kParamText)}, 1), "调试输出"},
            {CallStmt(0, {}, 2), "第三方命令"},
            {CallStmt(52, {Var(kLocalText), jsonIdx}), "JSON"},
        };
        for (const auto& b : bads) {
            auto m = makeModel();
            m.handlers[0].localVariables.push_back(MakeVar(0x25010075u, "j", edk::abi::kJsonDataType));
            SetStmts(m.handlers[0], {inlineNop, b.stmt});
            CHECK(HasDiag(checkGate(m, "GBK"), "10247", easyc::Severity::Error, b.needle));
        }
    }
    // 10248 禁触碰外部文本/通用/嵌套文本结构/窗体控件/类文本成员/静态局部文本/控件参数属性/全局字体与JSON
    {
        struct BadRef { edk::bytes stmt; const char* needle; u32 hid; };
        const std::vector<BadRef> bads = {
            {CallStmt(52, {Var(kGlobalText), Var(kLocalText)}), "全局文本", kTargetH},
            {CallStmt(52, {Var(kLocalText), Var(kAsmTextVar)}), "集文本", kTargetH},
            {CallStmt(52, {Var(kLocalInt), Var(kGlobalAll)}), "全局通用", kTargetH},
            {CallStmt(52, {Var(kLocalInt), VarMember(kGlobalOuterText, 0x42010002u, kOuterTextType)}), "全局嵌套文本", kTargetH},
            {CallStmt(52, {Var(kLocalText), VarMember(kBtnUnitId, 9u, 0x00010006u)}), "按钮1", kTargetH},
            {{}, "类文本成员", kClsMethod},
        };
        for (const auto& b : bads) {
            auto m = makeModel();
            if (b.hid == kTargetH) SetStmts(m.handlers[0], {inlineNop, b.stmt});
            CHECK(HasDiag(checkGate(m, "GBK", true, b.hid), "10248", easyc::Severity::Error, b.needle));
        }
        auto mSt = makeModel();
        mSt.handlers[0].localVariables.push_back(MakeVar(0x25010088u, "静局文本", edk::abi::sdt_text, 1u));
        SetStmts(mSt.handlers[0], {inlineNop});
        CHECK(HasDiag(checkGate(mSt, "GBK"), "10248", easyc::Severity::Error, "静局文本"));

        auto mBtn = makeModel();
        mBtn.handlers[0].argumentVariables.push_back(MakeVar(0x25010070u, "btn", 0x00010006u));
        SetStmts(mBtn.handlers[0], {inlineNop, CallStmt(52, {Var(kLocalText), VarMember(0x25010070u, 9u, 0x00010006u)})});
        CHECK(HasDiag(checkGate(mBtn, "GBK"), "10248"));

        for (u32 sdkType : {0x00010004u, 0x00030004u, static_cast<u32>(edk::abi::kJsonDataType)}) {
            auto mSdk = makeModel();
            mSdk.globals.push_back(MakeVar(0x05010077u, "全局SDK对象", sdkType));
            SetStmts(mSdk.handlers[0], {inlineNop, CallStmt(52, {Var(kLocalInt), CallExpr(689, {Var(0x05010077u)})})});
            CHECK(HasDiag(checkGate(mSdk, "GBK"), "10248", easyc::Severity::Error, "全局SDK对象"));
        }
    }
    // UTF-16 禁文本相加/比较/整结构复制/整数组复制，允许整数运算及标量文本与字段赋值
    {
        auto runUtf16 = [&](const std::vector<edk::bytes>& extra, bool reject) {
            auto m = makeModel();
            m.handlers[0].localVariables.push_back(MakeVar(0x25010060u, "r1", kInnerType));
            m.handlers[0].localVariables.push_back(MakeVar(0x25010061u, "r2", kInnerType));
            auto a1 = MakeVar(0x25010062u, "arr1", edk::abi::sdt_text); a1.dimensions = 1; a1.arrayBounds = {2};
            auto a2 = MakeVar(0x25010063u, "arr2", edk::abi::sdt_text); a2.dimensions = 1; a2.arrayBounds = {2};
            m.handlers[0].localVariables.push_back(a1);
            m.handlers[0].localVariables.push_back(a2);
            std::vector<edk::bytes> stmts{inlineNop};
            stmts.insert(stmts.end(), extra.begin(), extra.end());
            SetStmts(m.handlers[0], stmts);
            const auto ds = checkGate(m, "UTF-16");
            CHECK(reject ? HasDiag(ds, "10247") : ds.empty());
        };
        runUtf16({CallStmt(52, {Var(kLocalText), CallExpr(19, {Var(kParamText), Var(kLocalText)})})}, true);
        runUtf16({CallStmt(52, {Var(kLocalInt), CallExpr(38, {Var(kParamText), Var(kLocalText)})})}, true);
        runUtf16({CallStmt(52, {Var(0x25010060u), Var(0x25010061u)})}, true);
        runUtf16({CallStmt(52, {Var(0x25010062u), Var(0x25010063u)})}, true);
        runUtf16({
            CallStmt(52, {Var(kLocalInt), CallExpr(19, {Var(kLocalInt), Number(1)})}),
            CallStmt(52, {Var(kLocalInt), CallExpr(38, {Var(kLocalInt), Number(1)})}),
            CallStmt(52, {Var(kLocalText), Var(kParamText)}),
            CallStmt(52, {VarMember(0x25010060u, 0x42010001u, kInnerType), Var(kParamText)}),
        }, false);
    }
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
            f.model, easyc::text::Charset::Utf8,
            nullptr, nullptr, nullptr, nullptr, nullptr, {}, {}, nullptr, {}, nullptr, false, false, nullptr, false);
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
            f.model, easyc::text::Charset::Utf8,
            nullptr, nullptr, nullptr, nullptr, nullptr, {}, {}, nullptr, {}, &attrIn);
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
            f.model, easyc::text::Charset::Utf8,
            nullptr, nullptr, nullptr, nullptr, nullptr, {}, {}, nullptr, {}, &badIn);
        CHECK(!badRes.ok() && HasDiag(badRes.diagnostics, "10241") && HasDiag(badRes.diagnostics, "10243"));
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

}  // namespace

int main() {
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
