// 静态局部变量迁移与程序语句解码/重索引测试

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <edk/bytes.hpp>
#include "easyc/program/decode.hpp"
#include "easyc/program/statement.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/program/types.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/program/token.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::cerr << "FAIL " << __LINE__ << ": " << #cond << '\n';           \
        }                                                                        \
    } while (false)

using easyc::u16;
using easyc::u32;
using easyc::u8;
using Tok = eobjparse::program::Token;
constexpr u32 kIntType = easyc::program::TypeId(easyc::program::BuiltinType::Int);

void AppendU16(edk::bytes& out, u16 v) {
    out.push_back(static_cast<u8>(v & 0xFFu));
    out.push_back(static_cast<u8>((v >> 8) & 0xFFu));
}

void AppendU32(edk::bytes& out, u32 v) {
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<u8>((v >> (8 * i)) & 0xFFu));
}

edk::bytes DeclBlob(const std::vector<std::pair<u32, edk::bytes>>& rows) {
    edk::bytes out(rows.size() * 8, 0);
    auto put = [&](std::size_t at, u32 v) { std::memcpy(out.mutable_data() + at, &v, 4); };
    std::size_t off = 0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        put(i * 4, rows[i].first);
        put((rows.size() + i) * 4, static_cast<u32>(off));
        const std::size_t lenAt = out.size();
        out.resize(lenAt + 4);
        put(lenAt, static_cast<u32>(rows[i].second.size()));
        out.append(rows[i].second);
        off += 4 + rows[i].second.size();
    }
    return out;
}

edk::bytes VarBody(u32 type, u16 flags, std::string_view name) {
    edk::bytes b;
    AppendU32(b, type);
    AppendU16(b, flags);
    b.push_back(0);
    const std::string gbk = easyc::text::Utf8ToGbk(name);
    b.append(gbk.data(), gbk.size());
    b.push_back(0);
    b.push_back(0);
    return b;
}

easyc::program::Variable MakeVar(u32 id, u32 type, u16 flags, std::string name) {
    easyc::program::Variable v;
    v.id = id;
    v.type = type;
    v.flags = flags;
    v.name = std::move(name);
    return v;
}

edk::bytes MakeCall(u8 tag, u32 cmd, u16 lib, u16 flags, const edk::bytes& args,
                    std::string_view secondText = {}) {
    edk::bytes out{tag};
    AppendU32(out, cmd);
    AppendU16(out, lib);
    AppendU16(out, flags);
    AppendU32(out, 0);
    AppendU32(out, static_cast<u32>(secondText.size()));
    if (!secondText.empty()) out.append(secondText.data(), secondText.size());
    out.push_back(eobjparse::program::TokenByte(Tok::NoCallTarget));
    out.append(args);
    out.push_back(eobjparse::program::TokenByte(Tok::ArgumentsEnd));
    return out;
}

edk::bytes ArgVar(u32 id) {
    edk::bytes out{eobjparse::program::TokenByte(Tok::VariableReference),
                   eobjparse::program::TokenByte(Tok::ReferenceBegin)};
    AppendU32(out, id);
    out.push_back(eobjparse::program::TokenByte(Tok::ReferenceEnd));
    return out;
}

edk::bytes OffsetBlob(u32 first) {
    edk::bytes b;
    AppendU32(b, first);
    return b;
}

// 静态局部变量提升到全局表头（逆序插入）、类型与标志归一、副本隔离及错误检测
void TestStaticLocalsMigration() {
    const auto gBlob = DeclBlob({{0x28000001u, VarBody(0, 0x2F, "全局甲")}});
    const auto lBlob = DeclBlob({{0x30000001u, VarBody(0, 0x2E, "普通局部")},
                                 {0x30000002u, VarBody(0x80000401u, 0x03, "静态局部")}});
    const auto stmt = MakeCall(eobjparse::program::TokenByte(Tok::CallStatement), 5, 0, 0, ArgVar(0x30000002u));

    easyc::program::ProgramModel model;
    model.globalVariablesRaw = gBlob;
    model.globals.push_back(MakeVar(0x28000001u, 0, 0x2F, "全局甲"));
    auto& h = model.handlers.emplace_back();
    h.id = 0x04000001u;
    h.localsRaw = lBlob;
    h.localCount = 2;
    h.localVariables = {MakeVar(0x30000001u, 0, 0x2E, "普通局部"),
                        MakeVar(0x30000002u, 0x80000401u, 0x03, "静态局部")};
    h.code.statementOffsets = OffsetBlob(0);
    h.code.statements = stmt;

    auto res = easyc::program::PrepareStaticLocals(model);
    CHECK(res && res->stats.Changed() && res->stats.movedLocals == 1 && res->stats.rewrittenHandlers == 1);
    if (!res) return;

    // 静态局部插在全局最前且去高 4 位作用域；类型 0 补 SDT_INT，flags 归一
    const auto& gs = res->program.globals;
    CHECK(gs.size() == 2 && gs[0].id == 0x00000002u && gs[0].flags == 0x01 &&
          gs[1].id == 0x28000001u && gs[1].type == kIntType && gs[1].flags == 0x20);
    const auto& mh = res->program.handlers[0];
    CHECK(mh.localCount == 1 && mh.localVariables[0].type == kIntType && mh.localVariables[0].flags == 0x20);

    const auto expG = DeclBlob({{0x00000002u, VarBody(0x80000401u, 0x01, "静态局部")},
                                {0x28000001u, VarBody(kIntType, 0x20, "全局甲")}});
    const auto expL = DeclBlob({{0x30000001u, VarBody(kIntType, 0x20, "普通局部")}});
    CHECK(std::ranges::equal(res->program.globalVariablesRaw, expG));
    CHECK(std::ranges::equal(mh.localsRaw, expL));

    // 语句流引用改写为新全局 id，原模型保持不变
    auto dec = easyc::program::DecodeStatements(mh.code.statements, easyc::text::Charset::Gbk);
    CHECK(dec && dec->size() == 1 && (*dec)[0].arguments[0].id == 0x00000002u);
    CHECK(model.handlers[0].localCount == 2 && model.globals[0].type == 0);

    // 无静态局部的干净模型往返无变更；多子程序静态局部按原版 insert(begin) 逆序排列
    {
        easyc::program::ProgramModel cleanIn;
        cleanIn.globalVariablesRaw = DeclBlob({{0x28000001u, VarBody(kIntType, 0x20, "全局")}});
        cleanIn.globals = {MakeVar(0x28000001u, kIntType, 0x20, "全局")};
        auto& ch = cleanIn.handlers.emplace_back();
        ch.id = 0x04000001u;
        ch.localCount = 1;
        ch.localsRaw = DeclBlob({{0x30000001u, VarBody(kIntType, 0x20, "局部")}});
        ch.localVariables = {MakeVar(0x30000001u, kIntType, 0x20, "局部")};
        auto clean = easyc::program::PrepareStaticLocals(cleanIn);
        CHECK(clean && !clean->stats.Changed() &&
              std::ranges::equal(clean->program.globalVariablesRaw, cleanIn.globalVariablesRaw));
    }

    easyc::program::ProgramModel ord;
    ord.globalVariablesRaw = DeclBlob({});
    for (u32 i = 0; i < 2; ++i) {
        auto& oh = ord.handlers.emplace_back();
        oh.id = 0x04000001u + i;
        oh.localCount = 1;
        const char* nm = i == 0 ? "静态甲" : "静态乙";
        oh.localsRaw = DeclBlob({{0x30000001u + i, VarBody(kIntType, 0x01, nm)}});
        oh.localVariables = {MakeVar(0x30000001u + i, kIntType, 0x01, nm)};
    }
    auto ordRes = easyc::program::PrepareStaticLocals(ord);
    CHECK(ordRes && ordRes->program.globals.size() == 2 &&
          ordRes->program.globals[0].name == "静态乙" && ordRes->program.globals[1].name == "静态甲");

    // 错误路径：局部条数不一致 -> P0070；越界语句偏移 -> P0071
    easyc::program::ProgramModel badCount;
    auto& bh = badCount.handlers.emplace_back();
    bh.id = 0x04000001u;
    bh.localsRaw = lBlob;
    bh.localCount = 2;
    bh.localVariables = {MakeVar(0x30000001u, kIntType, 0, "甲")};
    auto e1 = easyc::program::PrepareStaticLocals(badCount);
    CHECK(!e1 && e1.error().code == "P0070");

    easyc::program::ProgramModel badOff;
    auto& bo = badOff.handlers.emplace_back();
    bo.id = 0x04000001u;
    bo.localCount = 1;
    bo.localsRaw = DeclBlob({{0x30000001u, VarBody(kIntType, 0x01, "静态")}});
    bo.localVariables = {MakeVar(0x30000001u, kIntType, 0x01, "静态")};
    bo.code.statementOffsets = OffsetBlob(0x00FFFFFFu);
    bo.code.statements = stmt;
    auto e2 = easyc::program::PrepareStaticLocals(badOff);
    CHECK(!e2 && e2.error().code == "P0071");

    // 兼容旧版 e.exe 变量表头写入含 4 字节总长或脏长度（DecodeVariables 与 PrepareStaticLocals 一致回退）
    {
        const auto b0 = VarBody(kIntType, 0x01, "全_甲");
        const auto b1 = VarBody(kIntType, 0x01, "全_乙");
        auto makeBlobWithLen = [](u32 id0, const edk::bytes& body0, u32 len0,
                                  u32 id1, const edk::bytes& body1, u32 len1) {
            edk::bytes out;
            AppendU32(out, id0); AppendU32(out, id1);
            AppendU32(out, 0u);  AppendU32(out, static_cast<u32>(4u + body0.size()));
            AppendU32(out, len0); out.append(body0);
            AppendU32(out, len1); out.append(body1);
            return out;
        };
        // len0 = 脏长度 0xE2DE，len1 = 含 4 字节前缀的总长 (4 + body1.size())
        const auto legacyBlob = makeBlobWithLen(
            0x05010180u, b0, 0xE2DEu,
            0x05010181u, b1, static_cast<u32>(4u + b1.size()));
        const auto decVars = eobjparse::sections::DecodeVariables(
            2u, {legacyBlob.data(), legacyBlob.size()}, easyc::text::Charset::Gbk);
        CHECK(decVars.size() == 2u && decVars[0].decoded && decVars[1].decoded &&
              decVars[0].name == "全_甲" && decVars[1].name == "全_乙" &&
              !decVars[0].suspiciousRecord && !decVars[1].suspiciousRecord);
        easyc::program::ProgramModel legModel;
        legModel.globalVariablesRaw = legacyBlob;
        legModel.globals = decVars;
        const auto legRes = easyc::program::PrepareStaticLocals(legModel);
        CHECK(legRes && legRes->program.globals.size() == 2u &&
              legRes->program.globals[0].id == 0x05010180u &&
              legRes->program.globals[1].id == 0x05010181u);
    }
}

// 调用结果占位 0x0500FFFE、超大缩略块、行偏移回退、语句间填充跳过与 ReindexHandlerCode
void TestHandlerStatementDecoding() {
    const auto callTag = eobjparse::program::TokenByte(Tok::CallStatement);

    // 1. 调用结果作引用链根：0x0500FFFE + 0x3A + 0x21 + 0x39 成员修饰
    const auto innerCall = MakeCall(eobjparse::program::TokenByte(Tok::CallExpression),
                                    0x0402B61Cu, 0xFFFEu, 0, ArgVar(0x2502B43Eu));
    edk::bytes chain{eobjparse::program::TokenByte(Tok::VariableReference),
                     eobjparse::program::TokenByte(Tok::ReferenceBegin)};
    AppendU32(chain, eobjparse::program::kCallResultReferenceId);
    chain.push_back(eobjparse::program::TokenByte(Tok::ArrayIndexBegin));
    chain.append(innerCall);
    chain.push_back(eobjparse::program::TokenByte(Tok::MemberAccess));
    AppendU32(chain, 0x3502A4A8u);
    AppendU32(chain, 0x4102A4A7u);
    chain.push_back(eobjparse::program::TokenByte(Tok::ReferenceEnd));
    edk::bytes assignArgs = ArgVar(0x2502B441u);
    assignArgs.append(chain);
    auto decRes = easyc::program::DecodeStatements(MakeCall(callTag, 52, 0, 0, assignArgs),
                                                   easyc::text::Charset::Gbk);
    CHECK(decRes && decRes->size() == 1 && (*decRes)[0].arguments[1].kind == easyc::program::Argument::Kind::Call &&
          (*decRes)[0].arguments[1].command == 0x0402B61Cu &&
          (*decRes)[0].arguments[1].accessors.size() == 1 &&
          (*decRes)[0].arguments[1].accessors[0].id == 0x3502A4A8u);

    // 2. 含 300KB 文本参数的缩略块解码，以及截断缩略块报错 D0001
    const std::string bigText(300'000, 'A');
    edk::bytes bigArgs{eobjparse::program::TokenByte(Tok::TextLiteral)};
    AppendU32(bigArgs, static_cast<u32>(bigText.size()));
    bigArgs.append(bigText.data(), bigText.size());
    bigArgs.push_back(eobjparse::program::TokenByte(Tok::EmptyArgument));
    const auto child = MakeCall(callTag, 52, 0, 0, bigArgs);
    auto folded = MakeCall(callTag, static_cast<u32>(child.size()), 0xFFFFu, 0x0008u, {}, "folded");
    const auto childOff = folded.size();
    folded.append(child);
    easyc::program::Handler fh;
    fh.code.statements = folded;
    fh.code.offsets = {0};
    auto rows = easyc::program::DecodeHandlerForEmission(fh, easyc::text::Charset::Gbk);
    CHECK(rows && rows->size() == 2 && rows->back().offset == childOff &&
          rows->back().arguments.front().text == bigText);

    easyc::program::Handler truncFh;
    truncFh.code.statements = MakeCall(callTag, 1, 0xFFFFu, 0x0008u, {}, "folded");
    truncFh.code.statements.push_back(callTag);
    truncFh.code.offsets = {0};
    auto badFold = easyc::program::DecodeHandlerForEmission(truncFh, easyc::text::Charset::Gbk);
    CHECK(!badFold && badFold.error().code == "D0001");

    // 3. 顺序解码失败时 DecodeHandlerStatements 回退到行偏移表；DecodeHandlerForEmission 跳过语句间 0x17..0x16
    easyc::program::Handler fb;
    fb.code.statements = MakeCall(callTag, 52, 0, 0, {});
    const u32 firstLen = static_cast<u32>(fb.code.statements.size());
    fb.code.statements.append({callTag, 0x01, 0x01});
    fb.code.offsets = {0, firstLen};
    auto fbRows = easyc::program::DecodeHandlerStatements(fb, easyc::text::Charset::Gbk);
    CHECK(fbRows && fbRows->size() == 1);

    easyc::program::Handler gapH;
    gapH.code.statements = MakeCall(callTag, 52, 0, 0, {});
    gapH.code.statements.push_back(0x17);
    AppendU32(gapH.code.statements, 0);
    AppendU32(gapH.code.statements, 0);
    gapH.code.statements.push_back(0x16);
    gapH.code.offsets = {0};
    CHECK(!easyc::program::DecodeHandlerForEmission(gapH, easyc::text::Charset::Gbk));
    gapH.code.statements.append(MakeCall(callTag, 53, 0, 0, {}));
    auto gapRows = easyc::program::DecodeHandlerForEmission(gapH, easyc::text::Charset::Gbk);
    CHECK(gapRows && gapRows->size() == 2 && gapRows->front().command == 52 && gapRows->back().command == 53);

    // 4. ReindexHandlerCode 同步 offsets 与 5 张表
    easyc::program::HandlerCode rc;
    edk::bytes exprArgs{0x1d, 0x38, 1, 0, 0, 0x15, 0x37, 0x1b, 2, 0, 0, 0x18};
    rc.statements = MakeCall(0x6c, 1, 0, 0, MakeCall(0x21, 3, 0xfffe, 0, exprArgs));
    rc.statements.push_back(0x52);
    const u32 end = static_cast<u32>(rc.statements.size());
    rc.statements.push_back(0x73);
    rc.statements.append(MakeCall(0x6a, 4, 0, 0, {}));
    CHECK(easyc::program::ReindexHandlerCode(rc));
    CHECK((rc.offsets == std::vector<u32>{0, end + 1}));
    CHECK(!rc.callReferences.empty() && !rc.variableReferences.empty() && !rc.constantReferences.empty());
}

}  // namespace

int main() {
    TestStaticLocalsMigration();
    TestHandlerStatementDecoding();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": " << (g_checks - g_failures) << '/'
              << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
