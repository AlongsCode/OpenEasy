// SourceMap / SourceIndex 多趟偏移映射与诊断定位格式化测试

#include "easyc/program/source_map.hpp"
#include "easyc/program/source_offsets.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/semantics/checker.hpp"
#include "driver/compile.hpp"
#include "driver/restore_statements.hpp"
#include "llvm/saved_references.hpp"
#include "eobjparse/program/token.hpp"

#include <edk/abi.hpp>
#include <edk/bytes.hpp>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            ++g_failures;                                                    \
            std::cerr << "FAIL " << __LINE__ << ": " << #cond << '\n';       \
        }                                                                    \
    } while (false)

using easyc::Diagnostic;
using easyc::DiagnosticTargetKind;
using easyc::u16;
using easyc::u32;
using easyc::u8;
using easyc::program::DeclSourceKey;
using easyc::program::SourceIndex;
using easyc::program::SourceLocation;
using easyc::program::SourceMap;
using Tok = eobjparse::program::Token;

void AppendU16(edk::bytes& out, u16 v) { out.push_back(u8(v)); out.push_back(u8(v >> 8)); }
void AppendU32(edk::bytes& out, u32 v) { for (int i = 0; i < 4; ++i) out.push_back(u8(v >> (8 * i))); }

edk::bytes PendingRow(std::string_view text) {
    edk::bytes out{eobjparse::program::TokenByte(Tok::CallStatement)};
    AppendU32(out, 0); AppendU16(out, 0xFFFFu); AppendU16(out, 0x0040u);
    AppendU32(out, static_cast<u32>(text.size()));
    out.append(text.data(), text.size());
    AppendU32(out, 0);
    out.push_back(eobjparse::program::TokenByte(Tok::NoCallTarget));
    out.push_back(eobjparse::program::TokenByte(Tok::ArgumentsEnd));
    return out;
}

edk::bytes CallStmt(u32 cmd, u16 lib) {
    edk::bytes out{eobjparse::program::TokenByte(Tok::CallStatement)};
    AppendU32(out, cmd); AppendU16(out, lib); AppendU16(out, 0);
    AppendU32(out, 0); AppendU32(out, 0);
    out.push_back(eobjparse::program::TokenByte(Tok::NoCallTarget));
    out.push_back(eobjparse::program::TokenByte(Tok::ArgumentsEnd));
    return out;
}

void SetRows(easyc::program::Handler& h, const std::vector<edk::bytes>& rows) {
    h.code.statements.clear();
    h.code.offsets.clear();
    for (const auto& r : rows) {
        h.code.offsets.push_back(static_cast<u32>(h.code.statements.size()));
        h.code.statements.append(r);
    }
}

void TestLocationFormattingAndMultiPassIndex() {
    CHECK(!SourceLocation{}.valid());
    CHECK(!(SourceLocation{"m.e26", 0, 5}.valid()));
    CHECK(!(SourceLocation{"", 10, 2}.valid()));
    CHECK((SourceLocation{"src/main.e26", 42, 0}.format() == "src/main.e26:42"));
    CHECK((SourceLocation{"src/main.e26", 42, 7}.format() == "src/main.e26:42:7"));

    // 声明表 ownerId 归一化查找
    constexpr u32 kH = 0x04010001u, kAsm = 0x09010001u;
    SourceMap map;
    map.declarations[{DiagnosticTargetKind::Subroutine, kH, 0u, 0u}] = {"app.e26", 10, 1};
    map.declarations[{DiagnosticTargetKind::Parameter, kH, kAsm, 1u}] = {"app.e26", 11, 5};
    CHECK(map.findDeclaration(DiagnosticTargetKind::Subroutine, kH, kAsm, 0u) != nullptr);
    CHECK(map.findDeclaration(DiagnosticTargetKind::Parameter, kH, 0u, 1u) != nullptr);
    CHECK(map.findDeclaration(DiagnosticTargetKind::Parameter, kH, kAsm, 2u) == nullptr);

    // 三趟改写（条件过滤 + 合成前缀 + 语句恢复）反查原偏移及兜底格式
    SourceIndex index;
    index.handlers[kH].passes = {{{0x00u, 0x30u}}, {{0x18u, 0x00u}}, {{0x00u, 0x00u}, {0x40u, 0x38u}}};
    map.statements[{kH, 0x30u}] = {"src/entry.e26", 15, 4};
    map.statements[{kH, 0x50u}] = {"src/entry.e26", 20, 0};
    CHECK(!index.handlers[kH].original(0x00u).has_value());
    CHECK(easyc::FormatStatementLocation(kH, 0x00u, &index, &map) == "(0x04010001 +0x0)");
    CHECK(easyc::FormatStatementLocation(kH, 0x18u, &index, &map) == "src/entry.e26:15:4");
    CHECK(easyc::FormatStatementLocation(kH, 0x40u, &index, &map) == "src/entry.e26:20");
    CHECK(easyc::FormatStatementLocation(kH, 0x44u, &index, &map) == "(0x04010001 +0x54)");
    CHECK(easyc::FormatStatementLocation(kH, 0x40u, &index, nullptr) == "(0x04010001 +0x50)");

    // 各类 DiagnosticTargetKind 命中与回退标签格式
    map.declarations[{DiagnosticTargetKind::GlobalVariable, 0u, 0u, 0u}] = {"globals.e26", 1, 1};
    map.declarations[{DiagnosticTargetKind::DataTypeMember, 0u, 0x41010002u, 2u}] = {"types.e26", 14, 5};
    auto mkD = [](DiagnosticTargetKind k, u32 hid, u32 oid, int idx, u32 off = 0) {
        Diagnostic d; d.targetKind = k; d.handlerId = hid; d.ownerId = oid; d.itemIndex = idx; d.statementOffset = off; return d;
    };
    const auto dGlob = mkD(DiagnosticTargetKind::GlobalVariable, 0, 0, 0);
    const auto dMem = mkD(DiagnosticTargetKind::DataTypeMember, 0, 0x41010002u, 2);
    const auto dStmt = mkD(DiagnosticTargetKind::Statement, kH, 0, -1, 0x30u);
    CHECK(easyc::FormatDiagnosticLocation(dGlob, nullptr, &map) == "globals.e26:1:1");
    CHECK(easyc::FormatDiagnosticLocation(dMem, nullptr, &map) == "types.e26:14:5");
    CHECK(easyc::semantics::FormatDiagnosticLocationTag(dStmt, nullptr, &map) == " src/entry.e26:15:4");
    CHECK(easyc::FormatDiagnosticLocation(dGlob, nullptr, nullptr) == "(@global:0)");
    CHECK(easyc::FormatDiagnosticLocation(dMem, nullptr, nullptr) == "(0x41010002 @member:2)");
    CHECK(easyc::semantics::FormatDiagnosticLocationTag(dStmt) == " (0x04010001 +0x30)");
}

void TestPipelineSourceMapIntegration() {
    easyc::program::ProgramModel model;
    auto& asm0 = model.assemblies.emplace_back();
    asm0.id = 0x09010001u; asm0.name = "启动程序集"; asm0.members = {0x04010001u};
    auto& h = model.handlers.emplace_back();
    h.id = 0x04010001u; h.assembly = asm0.id; h.name = "测试过滤";
    SetRows(h, {PendingRow(".条件判断开始 (假)"), CallStmt(0x04010099u, 0xFFFEu),
                PendingRow(".条件判断结束"), CallStmt(0x04010099u, 0xFFFEu)});
    const u32 origLive = h.code.offsets[3];

    SourceMap map;
    map.statements[{h.id, origLive}] = {"src/cond.e26", 44, 5};
    SourceIndex sources;
    sources.handlers.try_emplace(h.id);
    eobjparse::sections::ProgramResource res;
    eobjparse::sections::PackageInfo pkg;
    eobjparse::sections::LostProgram saved;
    eobjparse::sections::CompileConditions cc;

    // 1. 条件过滤更新 SourceIndex，SavedReferences 经映射输出源码位置
    CHECK(easyc::project::FilterConditionalMethods(
        model, res, pkg, saved, cc, nullptr, easyc::text::Charset::Utf8, false, &sources, nullptr, &map).has_value());
    CHECK(h.code.offsets == std::vector<u32>{0u});
    CHECK(easyc::FormatStatementLocation(h.id, 0u, &sources, &map) == "src/cond.e26:44:5");

    easyc::projection::Input input;
    input.program = &model; input.resource = &res; input.savedNames = &saved; input.sourceMap = &map;
    std::vector<std::string> diags;
    easyc::codegen::llvm_ir::SavedReferences(input).check(h, asm0, easyc::text::Charset::Utf8, false, diags, &sources);
    CHECK(diags.size() == 1 && diags[0].find("src/cond.e26:44:5") != std::string::npos);

    // 2. 条件标记错误与待编译语句恢复失败均输出源码位置（无 SourceMap 时回退字节偏移）
    auto badCond = model;
    SetRows(badCond.handlers[0], {PendingRow(".条件判断结束")});
    SourceMap errMap;
    errMap.statements[{h.id, 0u}] = {"src/bad.e26", 9, 1};
    auto eMap = easyc::project::FilterConditionalMethods(
        badCond, res, pkg, saved, cc, nullptr, easyc::text::Charset::Utf8, false, nullptr, nullptr, &errMap);
    auto eRaw = easyc::project::FilterConditionalMethods(
        badCond, res, pkg, saved, cc, nullptr, easyc::text::Charset::Utf8, false, nullptr, nullptr, nullptr);
    CHECK(!eMap && eMap.error().find("src/bad.e26:9:1") != std::string::npos);
    CHECK(!eRaw && eRaw.error().find("字节偏移 0") != std::string::npos);

    auto badSaved = model;
    badSaved.libraries.resize(1);
    SetRows(badSaved.handlers[0], {PendingRow("不存在的命令_xyz ()")});
    edk::abi::lib_info dummyLib{};
    dummyLib.m_nLanguage = edk::abi::lang::utf8;
    auto checkRestoreErr = [&](const SourceMap* sm, std::string_view needle) {
        try {
            easyc::codegen::RestoreSavedStatements(badSaved, res, {&dummyLib}, easyc::text::Charset::Utf8, {}, {}, nullptr, sm);
            return false;
        } catch (const easyc::codegen::CompilationError& e) {
            return !e.diagnostics.empty() && e.diagnostics[0].find(needle) != std::string::npos;
        }
    };
    CHECK(checkRestoreErr(&errMap, "src/bad.e26:9:1"));
    CHECK(checkRestoreErr(nullptr, "字节偏移 0"));

    // 3. CheckProgram 10042 缺参错误通过 SourceIndex + SourceMap 映射
    easyc::program::ProgramModel cm;
    auto& ca = cm.assemblies.emplace_back();
    ca.id = 0x09010001u; ca.name = "程序集1"; ca.members = {0x04010001u, 0x04010002u};
    auto& callee = cm.handlers.emplace_back();
    callee.id = 0x04010002u; callee.assembly = ca.id; callee.name = "需要参数"; callee.argumentCount = 1;
    callee.argumentVariables.push_back({.id = 0x25010001u, .type = edk::abi::sdt_int, .name = "a"});
    SetRows(callee, {CallStmt(0u, 0xFFFFu)});
    auto& caller = cm.handlers.emplace_back();
    caller.id = 0x04010001u; caller.assembly = ca.id; caller.name = "主过程";
    cm.mainMethod = caller.id;
    SetRows(caller, {CallStmt(0x04010002u, 0xFFFEu)});

    SourceIndex ci;
    ci.handlers[caller.id].passes = {{{0x00u, 0x40u}}};
    SourceMap cmap;
    cmap.statements[{caller.id, 0x40u}] = {"src/caller.e26", 12, 5};
    easyc::projection::Input cin;
    cin.program = &cm; cin.sourceMap = &cmap;
    eobjparse::sections::SystemInfo sys;
    sys.target = eobjparse::sections::CompileTarget::WindowsConsole;
    sys.charset = easyc::text::Charset::Utf8;
    const auto withMap = easyc::semantics::CheckProgram(
        cm, easyc::text::Charset::Utf8, nullptr, nullptr, nullptr, nullptr, nullptr,
        {}, {}, &sys, {}, &cin, false, false, &ci);
    CHECK(std::ranges::any_of(withMap.diagnostics, [&](const Diagnostic& d) {
        return d.code == "10042" && d.message.find("src/caller.e26:12:5") != std::string::npos;
    }));
    cin.sourceMap = nullptr;
    const auto noMap = easyc::semantics::CheckProgram(
        cm, easyc::text::Charset::Utf8, nullptr, nullptr, nullptr, nullptr, nullptr,
        {}, {}, &sys, {}, &cin, false, false, nullptr);
    CHECK(std::ranges::any_of(noMap.diagnostics, [](const Diagnostic& d) {
        return d.code == "10042" && d.message.find("语句 0x00000000") != std::string::npos;
    }));
}

}  // namespace

int main() {
    TestLocationFormattingAndMultiPassIndex();
    TestPipelineSourceMapIntegration();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": " << (g_checks - g_failures) << '/'
              << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
