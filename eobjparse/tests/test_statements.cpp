#include "test_common.hpp"

#include <string>
#include <utility>
#include <vector>

namespace eobjparse_test {

// 语句流、5 张索引/引用表、JSON 下标 token 与字节码转码往返
void TestStatementsRefsAndJsonSubscripts() {
    using namespace eobjparse;
    using namespace eobjparse::program;
    const bytes noTarget{TokenByte(Token::NoCallTarget)};

    // 引用链（成员 + 常量下标）、工程常量、子程序地址、文本 + UInt64 字面量
    ByteWriter args;
    args.U8(TokenByte(Token::VariableReference));
    args.U8(TokenByte(Token::ReferenceBegin));
    args.U32(0x15000001u);
    args.U8(TokenByte(Token::MemberAccess));
    args.U32(0x35000002u);
    args.U32(0x41000003u);
    args.U8(TokenByte(Token::ArrayIndexBegin));
    args.U8(TokenByte(Token::IntegerArrayIndex));
    args.U32(7u);
    args.U8(TokenByte(Token::ReferenceEnd));
    args.U8(TokenByte(Token::ProjectConstant));
    args.U32(0x18000002u);
    args.U8(TokenByte(Token::SubprogramAddress));
    args.U32(0x04000099u);
    args.U8(TokenByte(Token::TextLiteral));
    args.Text("测试文本", text::Charset::Utf8);
    args.U8(TokenByte(Token::UInt64Literal));
    const u64 bigVal = 9876543210ull;
    args.Raw(&bigVal, sizeof(bigVal));

    const bytes nested = MakeCallStmt(TokenByte(Token::CallExpression), 0x04000010u,
                                      CallLibrary::kUserSubprogram, 0u, {}, {}, noTarget, args.buffer);
    sections::HandlerCode code;
    code.statements = MakeCallStmt(TokenByte(Token::IfTrueStatement), 1u, 0u, 0u, {}, {}, noTarget, nested);

    ByteWriter recv;
    recv.U8(TokenByte(Token::ReferenceBegin));
    recv.U32(0x25000055u);
    recv.U8(TokenByte(Token::ReferenceEnd));
    const u32 bodyOff = static_cast<u32>(code.statements.size());
    code.statements.append(MakeCallStmt(TokenByte(Token::CallStatement), 0x0A000020u,
                                        CallLibrary::kDllCommand, 0u, {}, {}, recv.buffer, {}));
    code.statements.push_back(TokenByte(Token::IfTrueBranchEnd));
    const u32 ifEndOff = static_cast<u32>(code.statements.size());
    code.statements.push_back(TokenByte(Token::IfTrueEnd));

    CHECK(ReindexHandlerBlocks(code));
    const HandlerReferences refs = DecodeHandlerReferences(code, text::Charset::Utf8);
    CHECK(refs.aligned && refs.statementOffsets == std::vector<u32>({0u, bodyOff}));
    CHECK(FindUnindexedStatements(code).empty());
    auto incomplete = code;
    incomplete.statementOffsets = EncodeStatementOffsets({0u});
    CHECK(FindUnindexedStatements(incomplete) == std::vector<u32>{bodyOff});

    // 折叠块内语句不计入未索引遗漏
    sections::HandlerCode folded;
    folded.statements = MakeCallStmt(TokenByte(Token::CallStatement), static_cast<u32>(code.statements.size()),
                                     CallLibrary::kPendingText, 0x28u, {}, {}, noTarget, {});
    folded.statements.append(code.statements);
    folded.statementOffsets = EncodeStatementOffsets({0u});
    CHECK(FindUnindexedStatements(folded).empty());

    CHECK(refs.blocks.size() == 1u && refs.blocks[0].kind == BlockKind::IfTrue && refs.blocks[0].endOffset == ifEndOff);
    CHECK(refs.calls.size() == 3u && refs.calls[0].targetId == 0x04000010u &&
          refs.calls[1].targetId == 0x04000099u && refs.calls[2].targetId == 0x0A000020u);
    CHECK(refs.variables.size() == 2u && refs.variables[0].chain.accessors.size() == 2u &&
          refs.variables[1].kind == VariableReferenceKind::CallReceiver && refs.variables[1].variableId == 0x25000055u);
    CHECK(refs.constants.size() == 1u && refs.constants[0].constantId == 0x18000002u);

    // 5 张索引表往返全等 + 块树 + UTF-8/GBK 字节码往返
    CHECK(BytesEqual(EncodeStatementOffsets(refs.statementOffsets), code.statementOffsets));
    CHECK(BytesEqual(EncodeBlockPairs(refs.blocks), code.blocks));
    CHECK(BytesEqual(EncodeCallReferences(refs.calls), code.callReferences));
    CHECK(BytesEqual(EncodeVariableReferences(refs.variables), code.variableReferences));
    CHECK(BytesEqual(EncodeConstantReferences(refs.constants), code.constantReferences));

    const auto stmts = DecodeStatementStream(code.statements, text::Charset::Utf8);
    CHECK(stmts && stmts->size() == 2u && (*stmts)[0].arguments[0].args[3].text == "测试文本" &&
          (*stmts)[0].arguments[0].args[4].integer == bigVal && (*stmts)[1].receiver.id == 0x25000055u);
    const auto emit = DecodeStatementsForEmission(code.statements, text::Charset::Utf8);
    CHECK(emit && BuildStatementTree(*emit).size() == 1u);

    HandlerBlocks<bytes> gbk = code;
    CHECK(TranscodeHandlerCode(gbk, text::Charset::Utf8, text::Charset::Gbk));
    CHECK(gbk.statements.size() != code.statements.size());
    CHECK(TranscodeHandlerCode(gbk, text::Charset::Gbk, text::Charset::Utf8));
    CHECK(BytesEqual(gbk.statements, code.statements) && BytesEqual(gbk.callReferences, code.callReferences) &&
          BytesEqual(gbk.variableReferences, code.variableReferences) &&
          BytesEqual(gbk.constantReferences, code.constantReferences));

    // JSON 下标链 j["users"][-1][#KEY_CONST]
    ByteWriter jchain;
    jchain.U8(TokenByte(Token::VariableReference));
    jchain.U8(TokenByte(Token::ReferenceBegin));
    jchain.U32(0x15000011u);
    jchain.U8(TokenByte(Token::ArrayIndexBegin));
    jchain.U8(TokenByte(Token::TextLiteral));
    jchain.Text("users", text::Charset::Utf8);
    jchain.U8(TokenByte(Token::ArrayIndexBegin));
    jchain.U8(TokenByte(Token::NumberLiteral));
    const double negOne = -1.0;
    jchain.Raw(&negOne, sizeof(negOne));
    jchain.U8(TokenByte(Token::ArrayIndexBegin));
    jchain.U8(TokenByte(Token::ProjectConstant));
    jchain.U32(0x18000077u);
    jchain.U8(TokenByte(Token::ReferenceEnd));

    sections::HandlerCode jcode;
    jcode.statements = MakeCallStmt(TokenByte(Token::CallStatement), 0x04000001u,
                                    CallLibrary::kUserSubprogram, 0u, {}, {}, noTarget, jchain.buffer);
    CHECK(ReindexHandlerBlocks(jcode));
    const auto jrefs = DecodeHandlerReferences(jcode, text::Charset::Utf8);
    CHECK(jrefs.aligned && jrefs.constants.size() == 1u && jrefs.constants[0].constantId == 0x18000077u);
    auto jdec = DecodeStatements(jcode.statements, text::Charset::Utf8);
    CHECK(jdec && jdec->size() == 1u && (*jdec)[0].arguments[0].accessors.size() == 3u &&
          (*jdec)[0].arguments[0].accessors[0].args[0].text == "users" &&
          (*jdec)[0].arguments[0].accessors[1].args[0].number == -1.0 &&
          (*jdec)[0].arguments[0].accessors[2].args[0].id == 0x18000077u);
}

// 19 字节空参数占位、缩略程序块屏蔽传播、单 NUL 备注与首行 SwitchBegin
void TestEmptyPlaceholderFlagsAndFoldedBlocks() {
    using namespace eobjparse;
    using namespace eobjparse::program;
    const bytes noTarget{TokenByte(Token::NoCallTarget)};

    // 19 字节空参数占位识别与边界拒绝
    const bytes emptyPh = MakeCallStmt(TokenByte(Token::CallExpression), 0u, CallLibrary::kPendingText,
                                       0u, {}, {}, noTarget, {});
    CHECK(emptyPh.size() == 19u && IsEmptyCallPlaceholder(emptyPh, 0u));
    CHECK(!IsEmptyCallPlaceholder({emptyPh.data(), emptyPh.size() - 1u}, 0u));
    for (std::pair<std::size_t, u8> mut : std::vector<std::pair<std::size_t, u8>>{
             {0u, TokenByte(Token::CallExpressionVariant)}, {1u, u8{1}}, {5u, u8{0xFE}}, {9u, u8{1}}, {13u, u8{1}},
             {17u, TokenByte(Token::ReferenceBegin)}, {18u, TokenByte(Token::EmptyArgument)}}) {
        bytes b = emptyPh;
        b[mut.first] = mut.second;
        CHECK(!IsEmptyCallPlaceholder(b, 0u));
    }

    // 含空参数占位的真实语句解码、Reindex 不误记为调用引用、转码往返
    ByteWriter callArgs;
    callArgs.U8(TokenByte(Token::VariableReference));
    callArgs.U8(TokenByte(Token::ReferenceBegin));
    callArgs.U32(0x25000011u);
    callArgs.U8(TokenByte(Token::ReferenceEnd));
    callArgs.U8(TokenByte(Token::TextLiteral));
    callArgs.Text("点.", text::Charset::Utf8);
    const u32 phAbsOff = 18u + static_cast<u32>(callArgs.buffer.size());
    callArgs.Raw(emptyPh);
    callArgs.U8(TokenByte(Token::BooleanLiteral));
    callArgs.U16(1u);
    const bytes stmtPh = MakeCallStmt(TokenByte(Token::CallStatement), 305u, 0u, 0u, {}, {}, noTarget, callArgs.buffer);
    auto decPh = DecodeStatements(stmtPh, text::Charset::Utf8);
    CHECK(decPh && decPh->size() == 1u && (*decPh)[0].arguments.size() == 4u &&
          (*decPh)[0].arguments[2].kind == Argument::Kind::Empty &&
          (*decPh)[0].arguments[2].callOffset == phAbsOff && (*decPh)[0].arguments[2].IsAbsent());
    {
        // 0x22 变体保持 Call 形态但 IsAbsentArgument 兼容
        bytes var = emptyPh;
        var[0] = TokenByte(Token::CallExpressionVariant);
        auto decVar = DecodeStatements(MakeCallStmt(TokenByte(Token::CallStatement), 10u, 0u, 0u, {}, {}, noTarget, var),
                                       text::Charset::Utf8);
        CHECK(decVar && (*decVar)[0].arguments[0].kind == Argument::Kind::Call && (*decVar)[0].arguments[0].IsAbsent());

        HandlerBlocks<bytes> hb;
        hb.statements = stmtPh;
        CHECK(ReindexHandlerBlocks(hb));
        const auto refs = DecodeHandlerReferences(hb, text::Charset::Utf8);
        CHECK(refs.aligned && refs.calls.empty() && refs.variables.size() == 1u);
        auto gbk = hb;
        CHECK(TranscodeHandlerCode(gbk, text::Charset::Utf8, text::Charset::Gbk) &&
              TranscodeHandlerCode(gbk, text::Charset::Gbk, text::Charset::Utf8) &&
              BytesEqual(gbk.statements, hb.statements));
    }

    // 标志位编译期断言 + 纯注释文本判定
    static_assert(IsFoldedBlockHeader(TokenByte(Token::CallStatement), CallLibrary::kPendingText, 0x0008u));
    static_assert(!IsFoldedBlockHeader(TokenByte(Token::CallStatement), 0u, 0x0008u));
    static_assert(IsMaskedFoldedBlockHeader(TokenByte(Token::CallStatement), CallLibrary::kPendingText, 0x0028u));
    static_assert(IsPendingStatementFlags(0x0060u) && !IsPendingStatementFlags(0x0020u));
    CHECK(IsPureCommentText("") && IsPureCommentText("\xEF\xBB\xBF\xE3\x80\x80\xE2\x80\x98注释") &&
          IsPureCommentText("  ' comment") && !IsPureCommentText("a = 1") && !IsPureCommentText("// c"));

    // 单 NUL 备注忽略、非 NUL 保留；非 0xFFFF bit3 不按缩略块解析
    bytes nulAndBang = MakeCallStmt(TokenByte(Token::CallStatement), 52u, 0u, 0u, {}, std::string(1, '\0'), noTarget, {});
    nulAndBang.append(MakeCallStmt(TokenByte(Token::CallStatement), 53u, 0u, 0u, {}, "!", noTarget, {}));
    auto decNb = DecodeStatements(nulAndBang, text::Charset::Utf8);
    CHECK(decNb && decNb->size() == 2u && (*decNb)[0].secondText.empty() && (*decNb)[1].secondText == "!");

    const bytes nonFoldBit3 = MakeCallStmt(TokenByte(Token::CallStatement), 52u, 0u, 0x0008u, {}, {}, noTarget, {});
    auto decNf = DecodeStatementsForEmission(nonFoldBit3, text::Charset::Utf8);
    CHECK(decNf && decNf->size() == 1u && (*decNf)[0].command == 52u);

    // 未屏蔽缩略块 (0x0008) 重定位空参数 callOffset；已屏蔽缩略块 (0x0028) 嵌套展开与屏蔽传播
    const bytes c52 = MakeCallStmt(TokenByte(Token::CallStatement), 52u, 0u, 0u, {}, {}, noTarget, {});
    const bytes c53 = MakeCallStmt(TokenByte(Token::CallStatement), 53u, 0u, 0u, {}, {}, noTarget, {});
    const bytes c54 = MakeCallStmt(TokenByte(Token::CallStatement), 54u, 0u, 0u, {}, {}, noTarget, {});
    {
        bytes inner = c52;
        const u32 rel = static_cast<u32>(inner.size());
        inner.append(stmtPh);
        bytes stream = MakeCallStmt(TokenByte(Token::CallStatement), static_cast<u32>(inner.size()),
                                    CallLibrary::kPendingText, 0x0008u, {}, "unshielded", noTarget, {});
        const u32 base = static_cast<u32>(stream.size());
        stream.append(inner);
        auto emit = DecodeStatementsForEmission(stream, text::Charset::Utf8);
        CHECK(emit && emit->size() == 3u && (*emit)[2].arguments[2].callOffset == base + rel + phAbsOff);
    }
    {
        bytes innerFold = MakeCallStmt(TokenByte(Token::CallStatement), static_cast<u32>(c53.size()),
                                       CallLibrary::kPendingText, 0x0008u, {}, "inner", noTarget, {});
        innerFold.append(c53);
        bytes body = c52;
        body.append(innerFold);
        bytes stream = MakeCallStmt(TokenByte(Token::CallStatement), static_cast<u32>(body.size()),
                                    CallLibrary::kPendingText, 0x0028u, {}, "shielded", noTarget, {});
        stream.append(body);
        const u32 liveStart = static_cast<u32>(stream.size());
        stream.append(c54);

        auto emit = DecodeStatementsForEmission(stream, text::Charset::Utf8);
        CHECK(emit && emit->size() == 1u && (*emit)[0].offset == liveStart && (*emit)[0].command == 54u);

        auto src = DecodeStatementsForSource(stream, text::Charset::Utf8);
        CHECK(src && src->size() == 5u && IsMaskedStatement((*src)[1].flags) &&
              IsMaskedStatement((*src)[3].flags) && !IsMaskedStatement((*src)[4].flags));

        auto seq = DecodeStatementStream(stream, text::Charset::Utf8);
        CHECK(seq && seq->size() == 5u);
        if (seq) {
            RemoveCommentedStatements(*seq, stream);
            CHECK(seq->size() == 1u && (*seq)[0].command == 54u);
        }
        auto bySpan = DecodeHandlerCode(stream, std::vector<u32>{0u, liveStart}, text::Charset::Utf8);
        CHECK(bySpan.failures.empty() && bySpan.statements.size() == 5u && bySpan.statements[4].command == 54u);
    }

    // 子程序以 SwitchBegin (0x6D) 开头时 offsets[0]==1，DecodeStatementsByLine 须保留字节 0 的 0x6D
    ByteWriter sw;
    sw.U8(TokenByte(Token::SwitchBegin));
    sw.Raw(MakeCallStmt(TokenByte(Token::CaseStatement), 3u, 0u, 0u, {}, {}, noTarget, {}));
    sw.U8(TokenByte(Token::DefaultSeparator));
    sw.U8(TokenByte(Token::SwitchEnd));
    const auto byLine = DecodeStatementsByLine(sw.buffer, std::vector<u32>{1u}, text::Charset::Utf8);
    CHECK(byLine.failures.empty() && byLine.statements.size() == 4u &&
          byLine.statements[0].tag == TokenByte(Token::SwitchBegin) && byLine.statements[0].offset == 0u);
}

}  // namespace eobjparse_test
