#include "test_common.hpp"

#include "edk/abi.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace eobjparse_test {

void TestInclusiveRecordTableCompatibility() {
    using namespace eobjparse;
    using namespace eobjparse::sections;
    auto buildInclusiveTable = [](const std::vector<RecordEntry>& entries) {
        ByteWriter ids, offsets, records;
        for (const auto& entry : entries) {
            ids.U32(entry.id);
            offsets.U32(static_cast<u32>(records.buffer.size()));
            records.U32(static_cast<u32>(entry.body.size() + 4u));
            records.Raw(entry.body);
        }
        ids.Raw(offsets.buffer);
        ids.Raw(records.buffer);
        return std::move(ids.buffer);
    };

    const bytes bodyA{'A', 'L', 'P', 'H', 'A'};
    const bytes bodyB{'B', 'E', 'T', 'A', '_', '1', '2', '3', '4', '5'};
    const std::vector<RecordEntry> twoEntries{{0x18000001u, bodyA}, {0x18000002u, bodyB}};

    // 1. 标准表不触发兼容归一化
    const bytes stdBlock = WriteRecordTable(twoEntries);
    bool normalized = true;
    auto stdParsed = ReadRecordTable(stdBlock, 2u, "测试标准表", &normalized);
    CHECK(stdParsed && !normalized && stdParsed->size() == 2u &&
          BytesEqual((*stdParsed)[0].body, bodyA) && BytesEqual((*stdParsed)[1].body, bodyB));

    // 2. 多记录含自身 4 字节头（常见于第三方混淆/重打包 .ec）
    const bytes inclTwo = buildInclusiveTable(twoEntries);
    normalized = false;
    auto inclParsed = ReadRecordTable(inclTwo, 2u, "测试含头表", &normalized);
    CHECK(inclParsed && normalized && inclParsed->size() == 2u &&
          BytesEqual((*inclParsed)[0].body, bodyA) && BytesEqual((*inclParsed)[1].body, bodyB));

    // 3. 单记录含自身 4 字节头
    const bytes inclOne = buildInclusiveTable({{0x18000003u, bodyB}});
    normalized = false;
    auto inclOneParsed = ReadRecordTable(inclOne, 1u, "测试单条含头表", &normalized);
    CHECK(inclOneParsed && normalized && inclOneParsed->size() == 1u &&
          BytesEqual((*inclOneParsed)[0].body, bodyB));

    // 4. 真正截断/长度越界的损坏表仍必须报 E0103
    bytes corrupt = stdBlock;
    const std::size_t lastRecAt = 2u * 8u + 4u + bodyA.size();
    const u32 badLen = static_cast<u32>(bodyB.size() + 8u);
    corrupt.mutable_data()[lastRecAt + 0] = static_cast<u8>(badLen & 0xFFu);
    corrupt.mutable_data()[lastRecAt + 1] = static_cast<u8>((badLen >> 8) & 0xFFu);
    corrupt.mutable_data()[lastRecAt + 2] = static_cast<u8>((badLen >> 16) & 0xFFu);
    corrupt.mutable_data()[lastRecAt + 3] = static_cast<u8>((badLen >> 24) & 0xFFu);
    auto corruptParsed = ReadRecordTable(corrupt, 2u, "测试损坏表", &normalized);
    CHECK(!corruptParsed && corruptParsed.error().code == "E0103");

    // 5. ReadProgramResource 集成测试：解析成功、常量值无损、rawConstantCollection 规范化为标准格式、发出 W0103 告警
    ResourceConstant c1;
    c1.id = 0x18000010u;
    c1.type = kConstantPublicFlag;
    c1.kind = edk::ids::ResourceKind::Constant;
    c1.name = "C1";
    c1.decodedValue.kind = ConstantValue::Kind::Number;
    c1.decodedValue.number = 42.0;
    c1.rawValue = EncodeConstantValue(c1.decodedValue, text::Charset::Utf8);
    c1.complete = true;

    ResourceConstant c2;
    c2.id = 0x18000011u;
    c2.type = kConstantPublicFlag;
    c2.kind = edk::ids::ResourceKind::Constant;
    c2.name = "C2";
    c2.decodedValue.kind = ConstantValue::Kind::Text;
    c2.decodedValue.text = "hello";
    c2.decodedValue.textHasNul = true;
    c2.rawValue = EncodeConstantValue(c2.decodedValue, text::Charset::Utf8);
    c2.complete = true;

    auto packConstBody = [](const ResourceConstant& c) {
        ByteWriter bw;
        bw.U16(c.type);
        bw.ZeroTerminatedText(c.name, text::Charset::Utf8);
        bw.ZeroTerminatedText(c.remark, text::Charset::Utf8);
        bw.Raw(c.rawValue);
        return std::move(bw.buffer);
    };
    const bytes inclConstBlock = buildInclusiveTable({{c1.id, packConstBody(c1)}, {c2.id, packConstBody(c2)}});
    ByteWriter resSec;
    WritePointerFrame(resSec, {}); // 0 forms
    resSec.U32(2u);
    resSec.Blob(inclConstBlock);
    WritePointerFrame(resSec, {}); // 0 temp entries

    auto parsedRes = ReadProgramResource(resSec.buffer, text::Charset::Utf8);
    CHECK(parsedRes && parsedRes->constants.size() == 2u &&
          parsedRes->constants[0].name == "C1" && parsedRes->constants[0].decodedValue.number == 42.0 &&
          parsedRes->constants[1].name == "C2" && parsedRes->constants[1].decodedValue.text == "hello");
    CHECK(parsedRes && parsedRes->warnings.size() == 1u && parsedRes->warnings[0].code == "W0103");
    if (parsedRes && parsedRes->rawConstantCollection.size() >= 8u) {
        const u32 nCount = ReadU32At(parsedRes->rawConstantCollection, 0u);
        const u32 nBytes = ReadU32At(parsedRes->rawConstantCollection, 4u);
        CHECK(nCount == 2u && nBytes == parsedRes->rawConstantCollection.size() - 8u);
        bool normAgain = true;
        const std::span<const u8> normSpan(parsedRes->rawConstantCollection.data() + 8u, nBytes);
        auto checkNorm = ReadRecordTable(normSpan, nCount, "规范化复检", &normAgain);
        CHECK(checkNorm && !normAgain && checkNorm->size() == 2u);
    }
}

void TestBindFormEventsReturnTypeAndValidation() {
    using namespace eobjparse;
    using namespace eobjparse::program;
    using namespace eobjparse::sections;

    constexpr u32 kBool = edk::abi::Raw(edk::abi::SystemDataType::Bool);
    constexpr u32 kInt = edk::abi::Raw(edk::abi::SystemDataType::Int);
    constexpr u32 kText = edk::abi::Raw(edk::abi::SystemDataType::Text);
    constexpr u32 kAsmId = 0x19000001u;
    constexpr u32 kScrollBarType = 0x00020017u;

    auto makeForm = [&]() {
        FormUnit win;
        win.id = 0x06000001u;
        win.dataType = 0x00020001u;
        win.name = "_启动窗口";
        win.width = 400;
        win.height = 300;
        win.flags = static_cast<u32>(edk::form::UnitFlag::Visible);
        win.complete = true;

        FormUnit sb;
        sb.id = 0x16010002u;
        sb.dataType = kScrollBarType;
        sb.name = "纵向滚动条1";
        sb.parent = win.id;
        sb.width = 20;
        sb.height = 180;
        sb.flags = static_cast<u32>(edk::form::UnitFlag::Visible);
        sb.complete = true;

        FormSource form;
        form.id = 0x52000001u;
        form.record.assemblyId = kAsmId;
        form.name = "_启动窗口";
        form.units.push_back({win.id, win.name, WriteFormUnit(win, text::Charset::Utf8)});
        form.units.push_back({sb.id, sb.name, WriteFormUnit(sb, text::Charset::Utf8)});
        return std::vector<FormSource>{std::move(form)};
    };

    const std::vector<FormTypeEvents> types = {
        {kScrollBarType, true, {FormEventDesc{0, "位置被改变", 0u, {}}}},
    };
    const std::vector<FormEventDesc> builtins = {
        {-11, "字符输入", kInt, {{kInt, 0u, false}}},
        {-12, "滚轮被滚动", kBool, {{kInt, 0u, false}, {kInt, 0u, false}}},
    };

    auto readBindings = [](const bytes& payload) {
        std::vector<std::pair<i32, u32>> out;
        edk::form::UnitRecordSpans us{};
        CHECK(edk::form::ParseUnitRecordSpans(payload.data(), payload.size(), us));
        const std::size_t eventsAt = us.afterTagOffset + edk::form::kUnitAfterTagEventsOffset;
        for (u32 i = 0; i < us.eventCount; ++i) {
            const i32 idx = static_cast<i32>(ReadU32At(payload, eventsAt + static_cast<std::size_t>(i) * 8u));
            const u32 hid = ReadU32At(payload, eventsAt + 4u + static_cast<std::size_t>(i) * 8u);
            out.emplace_back(idx, hid);
        }
        return out;
    };

    // 1. 声明了精确返回类型（逻辑型）时绑定事件 -12，并与组件专有事件 0 共存
    {
        auto forms = makeForm();
        std::vector<FormHandlerDesc> handlers = {
            {0x04000010u, kAsmId, 0u, 0u, "_纵向滚动条1_位置被改变", {}},
            {0x04000011u, kAsmId, kBool, 0u, "_纵向滚动条1_滚轮被滚动", {{kInt, 0u, false}, {kInt, 0u, false}}},
        };
        CHECK(BindFormEvents(forms, handlers, types, builtins));
        const auto bound = readBindings(forms[0].units[1].payload);
        CHECK(bound.size() == 2u);
        CHECK(bound[0] == std::make_pair(0, 0x04000010u));
        CHECK(bound[1] == std::make_pair(-12, 0x04000011u));
        CHECK((handlers[0].flags & 4u) != 0u && (handlers[1].flags & 4u) != 0u);
    }

    // 2. 省略返回类型（resultType == 0）时同样应兼容绑定事件 -12
    {
        auto forms = makeForm();
        std::vector<FormHandlerDesc> handlers = {
            {0x04000020u, kAsmId, 0u, 0u, "_纵向滚动条1_位置被改变", {}},
            {0x04000021u, kAsmId, 0u, 0u, "_纵向滚动条1_滚轮被滚动", {{kInt, 0u, false}, {kInt, 0u, false}}},
        };
        CHECK(BindFormEvents(forms, handlers, types, builtins));
        const auto bound = readBindings(forms[0].units[1].payload);
        CHECK(bound.size() == 2u);
        CHECK(bound[0] == std::make_pair(0, 0x04000020u));
        CHECK(bound[1] == std::make_pair(-12, 0x04000021u));
        CHECK((handlers[0].flags & 4u) != 0u && (handlers[1].flags & 4u) != 0u);
    }

    // 3. 错误的非零返回类型（如文本型/整数型用于逻辑型事件，或逻辑型用于无返回事件）仍必须拒绝
    {
        auto forms = makeForm();
        std::vector<FormHandlerDesc> handlers = {
            {0x04000030u, kAsmId, kText, 0u, "_纵向滚动条1_滚轮被滚动", {{kInt, 0u, false}, {kInt, 0u, false}}},
            {0x04000031u, kAsmId, kInt, 0u, "_纵向滚动条1_滚轮被滚动", {{kInt, 0u, false}, {kInt, 0u, false}}},
            {0x04000032u, kAsmId, kBool, 0u, "_纵向滚动条1_位置被改变", {}},
        };
        CHECK(BindFormEvents(forms, handlers, types, builtins));
        const auto bound = readBindings(forms[0].units[1].payload);
        CHECK(bound.empty());
        CHECK((handlers[0].flags & 4u) == 0u && (handlers[1].flags & 4u) == 0u && (handlers[2].flags & 4u) == 0u);
    }

    // 4. 参数个数或参数类型不匹配（即使省略了返回类型）仍必须拒绝
    {
        auto forms = makeForm();
        std::vector<FormHandlerDesc> handlers = {
            {0x04000040u, kAsmId, 0u, 0u, "_纵向滚动条1_滚轮被滚动", {{kInt, 0u, false}}},
            {0x04000041u, kAsmId, kBool, 0u, "_纵向滚动条1_滚轮被滚动", {{kInt, 0u, false}, {kInt, 0u, false}, {kInt, 0u, false}}},
            {0x04000042u, kAsmId, 0u, 0u, "_纵向滚动条1_滚轮被滚动", {{kInt, 0u, false}, {kText, 0u, false}}},
        };
        CHECK(BindFormEvents(forms, handlers, types, builtins));
        const auto bound = readBindings(forms[0].units[1].payload);
        CHECK(bound.empty());
        CHECK((handlers[0].flags & 4u) == 0u && (handlers[1].flags & 4u) == 0u && (handlers[2].flags & 4u) == 0u);
    }
}

// 截断文件、损坏段头、非法串长、超大分配防护与往返边界测试（绝不崩溃或 OOM）
void TestMalformedAndBoundaryInputs() {
    using namespace eobjparse;
    using namespace eobjparse::archive;
    using namespace eobjparse::sections;
    using namespace eobjparse::program;

    // 1. 短文件与空文件（A0001 / A0007）
    CHECK(!ReadArchive(std::span<const u8>{}).has_value());
    CHECK(ReadArchive(std::span<const u8>{}).error().code == "A0001");
    for (std::size_t n = 1; n < kSignatureSize; ++n) {
        bytes tiny(n, static_cast<u8>('C'));
        auto r = ReadArchive(tiny);
        CHECK(!r && r.error().code == "A0001");
    }
    const bytes onlySig{'C', 'N', 'W', 'T', 'E', 'P', 'R', 'G'};
    auto errEmpty = ReadArchive(onlySig);
    CHECK(!errEmpty && errEmpty.error().code == "A0007");
    bytes badMarker = onlySig;
    badMarker.append(bytes{0x00, 0x00, 0x00, 0x00});
    auto errNoSec = ReadArchive(badMarker);
    CHECK(!errNoSec && errNoSec.error().code == "A0007");

    // 2. 全前缀截断扫描（valid 工程任意字节截断均不得崩溃/OOM）
    {
        Project p;
        p.hasSystemInfo = true;
        p.systemInfo.major = 5;
        p.systemInfo.minor = 9;
        p.systemInfo.charset = text::Charset::Utf8;
        p.hasUserInfo = true;
        p.userInfo.programName = "边界工程";
        p.hasProgram = true;
        p.extendedAttributes.Add({0x04000001u, 0u, AttrTargetKind::Handler, 0, 0, "异步", "真"});
        const bytes full = WriteProjectBytes(p);
        CHECK(full.size() > 100u);

        for (std::size_t cut = 0; cut < full.size(); ++cut) {
            const std::span<const u8> slice(full.data(), cut);
            auto ar = ReadArchive(slice);
            (void)ar;
            auto lp = LoadProjectBytes(slice);
            (void)lp;
        }

        // 明确校验段头截断（A0004）与段体截断（A0006）
        auto truncHdr = ReadArchive(std::span<const u8>(full.data(), kSignatureSize + 12u));
        CHECK(!truncHdr && truncHdr.error().code == "A0004");
        auto truncBody = ReadArchive(std::span<const u8>(full.data(), kSignatureSize + kHeaderSize + 4u));
        CHECK(!truncBody && truncBody.error().code == "A0006");

        // 加密壳截断不得崩溃（<48 字节校验头不足必拒解密；>=48 字节可解密前缀但归档解析必拒截断）
        const bytes enc = crypto::ProtectSource(full, AsBytes("pw"));
        for (std::size_t cut : {std::size_t{4}, std::size_t{8}, std::size_t{20}, std::size_t{47}, std::size_t{48}, std::size_t{64}}) {
            if (cut < enc.size()) {
                const std::span<const u8> es(enc.data(), cut);
                if (cut < 48u) {
                    CHECK(!crypto::UnlockProtectedSource(es, AsBytes("pw")).has_value());
                } else {
                    CHECK(crypto::UnlockProtectedSource(es, AsBytes("pw")).has_value());
                }
                CHECK(!LoadArchiveBytes(es, "pw").has_value());
            }
        }
    }

    // 3. 损坏段头：4 GiB / 2 GiB 段体尺寸、0 序号、损坏记录校验和
    {
        for (u32 hugeSize : {0xFFFFFFFFu, 0x7FFFFFFFu, 0x40000000u}) {
            bytes frame = BuildSectionFrame(SectionKindId(SectionKind::UserInfo),
                                            CanonicalSectionNameGbk(SectionKind::UserInfo),
                                            1u, 1u, bytes{1, 2, 3, 4});
            WriteU32At(frame, kPrefixSize + offsetof(SectionRecord, dataSize), hugeSize);
            bytes arch = onlySig;
            arch.append(frame);
            auto r = ReadArchive(arch);
            CHECK(!r && r.error().code == "A0006");
        }

        // 序号为 0 必须报 A0005
        bytes seq0 = onlySig;
        seq0.append(BuildSectionFrame(SectionKindId(SectionKind::UserInfo),
                                      CanonicalSectionNameGbk(SectionKind::UserInfo),
                                      0u, 1u, bytes{1, 2, 3, 4}));
        auto errSeq0 = ReadArchive(seq0);
        CHECK(!errSeq0 && errSeq0.error().code == "A0005");

        // 篡改记录头校验和：能解析但 recordChecksumOk == false
        bytes badRecArch = onlySig;
        bytes f = BuildSectionFrame(SectionKindId(SectionKind::UserInfo),
                                    CanonicalSectionNameGbk(SectionKind::UserInfo),
                                    1u, 1u, bytes{1, 2, 3, 4});
        f.mutable_data()[kHeaderRecordChecksumOffset] ^= 0xAAu;
        badRecArch.append(f);
        auto parsedBadRec = ReadArchive(badRecArch);
        CHECK(parsedBadRec && !parsedBadRec->sections[0].recordChecksumOk && parsedBadRec->sections[0].dataChecksumOk);
    }

    // 4. 非法串长与超大分配防护（ByteReader / RecordTable / PointerFrame / 各段解析器）
    {
        // RawString / Text / Blob 声明 0xFFFFFFFF / 0x80000000 长度
        for (u32 badLen : {0xFFFFFFFFu, 0x80000000u, 1024u}) {
            ByteWriter bw;
            bw.U32(badLen);
            bw.Raw("abc", 3);
            ByteReader r1(bw.buffer);
            std::string s;
            CHECK(!r1.RawString(s));
            ByteReader r2(bw.buffer);
            CHECK(!r2.Text(s, text::Charset::Utf8));
            ByteReader r3(bw.buffer);
            bytes b;
            CHECK(!r3.Blob(b));
        }

        // StringArray 使用 0xFFFF 转义声明 0xFFFFFFFF 个元素，必须立刻拒绝且不分配
        {
            ByteWriter bw;
            bw.U16(0xFFFFu);
            bw.U32(0xFFFFFFFFu);
            bw.U32(0u);
            ByteReader r(bw.buffer);
            std::vector<std::string> items;
            CHECK(!r.StringArray(items, text::Charset::Utf8));
        }

        // ZeroTerminatedRaw 缺少 NUL 终止符
        {
            const bytes noNul{'A', 'B', 'C', 'D'};
            ByteReader r(noNul);
            std::string s;
            CHECK(!r.ZeroTerminatedRaw(s));
        }

        // PointerFrame：非 8 字节对齐长度 & 超大 8 字节对齐长度（必须报 E0110，零 OOM）
        for (u32 badFrameBytes : {7u, 0xFFFFFFFFu, 0x7FFFFFF8u, 8000u}) {
            ByteWriter bw;
            bw.U32(badFrameBytes);
            bw.Zeros(16);
            ByteReader r(bw.buffer);
            auto pf = ReadPointerFrame(r, "bad_frame");
            CHECK(!pf && pf.error().code == "E0110");
        }

        // RecordTable：巨大 count -> E0101；偏移越界 -> E0102；记录长 0xFFFFFFFF -> E0103
        {
            const bytes small(16, 0);
            auto rCount = ReadRecordTable(small, 0xFFFFFFFFu, "huge_count");
            CHECK(!rCount && rCount.error().code == "E0101");

            ByteWriter badOff;
            badOff.U32(1u);          // id
            badOff.U32(0x00100000u); // offset out of range
            badOff.U32(0u);
            auto rOff = ReadRecordTable(badOff.buffer, 1u, "bad_off");
            CHECK(!rOff && rOff.error().code == "E0102");

            ByteWriter badRecLen;
            badRecLen.U32(1u);          // id
            badRecLen.U32(0u);          // offset 0
            badRecLen.U32(0xFFFFFFFFu); // huge recBytes
            auto rLen = ReadRecordTable(badRecLen.buffer, 1u, "huge_reclen");
            CHECK(!rLen && rLen.error().code == "E0103");
        }

        // ExtendedAttributes：坏魔数(X0002)、非法版本(X0004)、超大条数(X0006)、非法串长(X0007)
        {
            ByteWriter badMagic;
            badMagic.U32(0xDEADBEEFu);
            badMagic.U16(1u);
            badMagic.U16(0u);
            badMagic.U32(0u);
            CHECK(ReadExtendedAttributes(badMagic.buffer).error().code == "X0002");

            for (u16 badVer : {u16{0}, u16{99}}) {
                ByteWriter bw;
                bw.U32(kExtendedAttributesMagic);
                bw.U16(badVer);
                bw.U16(0u);
                bw.U32(0u);
                CHECK(ReadExtendedAttributes(bw.buffer).error().code == "X0004");
            }

            ByteWriter hugeCnt;
            hugeCnt.U32(kExtendedAttributesMagic);
            hugeCnt.U16(kExtendedAttributesVersion);
            hugeCnt.U16(0u);
            hugeCnt.U32(0xFFFFFFFFu);
            CHECK(ReadExtendedAttributes(hugeCnt.buffer).error().code == "X0006");

            ByteWriter badAttrStr;
            badAttrStr.U32(kExtendedAttributesMagic);
            badAttrStr.U16(kExtendedAttributesVersion);
            badAttrStr.U16(0u);
            badAttrStr.U32(1u);         // count = 1
            badAttrStr.U32(1u);         // targetId
            badAttrStr.U32(0u);         // ownerId
            badAttrStr.U8(1u);          // kind
            badAttrStr.U8(0u);          // flags
            badAttrStr.U16(0u);         // reserved
            badAttrStr.U32(0xFFFFFFFFu);// huge name length
            badAttrStr.U32(0u);         // value length
            CHECK(ReadExtendedAttributes(badAttrStr.buffer).error().code == "X0007");
        }

        // UserInfo：非法串长(U0002)与尾部定长区截断(U0003)
        {
            ByteWriter badUi;
            badUi.U32(0xFFFFFFFFu);
            CHECK(ReadUserInfo(badUi.buffer, text::Charset::Utf8).error().code == "U0002");

            ByteWriter shortTail;
            for (int i = 0; i < 10; ++i) shortTail.U32(0u);
            shortTail.Zeros(8); // < kUserInfoFixedTailBytes
            CHECK(ReadUserInfo(shortTail.buffer, text::Charset::Utf8).error().code == "U0003");
        }

        // CompileConditions：超大条数防护(Q0002)
        {
            ByteWriter badCc;
            badCc.I32(0);
            badCc.U16(0xFFFFu);
            badCc.U32(0xFFFFFFFFu);
            auto ccRes = ReadCompileConditions(badCc.buffer, text::Charset::Utf8);
            CHECK(!ccRes && ccRes.error().code == "Q0002");
        }

        // Statement 字节码流：超大 TextLiteral 长度与损坏 CallStatement 首串长度不得崩溃/OOM
        {
            ByteWriter badStmt;
            badStmt.U8(TokenByte(Token::CallStatement));
            badStmt.U32(1u);
            badStmt.U16(0u);
            badStmt.U16(0u);
            badStmt.U32(0xFFFFFFFFu); // huge firstText length
            auto dec = DecodeStatementStream(badStmt.buffer, text::Charset::Utf8);
            CHECK(!dec.has_value());

            ByteWriter badArg;
            badArg.U8(TokenByte(Token::TextLiteral));
            badArg.U32(0xFFFFFFFFu); // huge literal length
            const bytes stmtWithBadArg = MakeCallStmt(TokenByte(Token::CallStatement), 1u, 0u, 0u, {}, {},
                                                      bytes{TokenByte(Token::NoCallTarget)}, badArg.buffer);
            auto dec2 = DecodeStatements(stmtWithBadArg, text::Charset::Utf8);
            CHECK(!dec2.has_value());
        }
    }

    // 5. 往返边界测试：空工程、Count 16/32 位临界值、空表/空体记录、扩展属性边界
    {
        Project minimal;
        minimal.hasSystemInfo = true;
        minimal.systemInfo.major = 5;
        minimal.systemInfo.minor = 9;
        minimal.systemInfo.charset = text::Charset::Utf8;
        minimal.hasProgram = true;
        const bytes mBytes = WriteProjectBytes(minimal);
        auto mReload = LoadProjectBytes(mBytes);
        CHECK(mReload && BytesEqual(mBytes, WriteProjectBytes(*mReload)));

        // ByteWriter/ByteReader Count 边界：0, 1, 0xFFFE, 0xFFFF, 0x10000, 0x123456
        ByteWriter cw;
        const std::vector<u32> countVals = {0u, 1u, 0xFFFEu, 0xFFFFu, 0x10000u, 0x123456u};
        for (u32 v : countVals) cw.Count(v);
        ByteReader cr(cw.buffer);
        for (u32 expected : countVals) {
            u32 got = 0xBADu;
            CHECK(cr.Count(got) && got == expected);
        }
        CHECK(cr.AtEnd());

        // 空 RecordTable 与空体记录往返
        const bytes emptyTbl = WriteRecordTable({});
        auto rt0 = ReadRecordTable(emptyTbl, 0u, "empty_tbl");
        CHECK(rt0 && rt0->empty());

        const std::vector<RecordEntry> emptyBodies{{1u, {}}, {2u, {}}};
        const bytes ebBytes = WriteRecordTable(emptyBodies);
        auto rt2 = ReadRecordTable(ebBytes, 2u, "empty_bodies");
        CHECK(rt2 && rt2->size() == 2u && (*rt2)[0].body.empty() && (*rt2)[1].body.empty());

        // ExtendedAttributes 0 条目 + 尾部保留字节往返
        ExtendedAttributes ea;
        ea.present = true;
        ea.extraTrailing = bytes{0xDE, 0xAD, 0xBE, 0xEF};
        const bytes eaRaw = WriteExtendedAttributes(ea);
        auto eaBack = ReadExtendedAttributes(eaRaw);
        CHECK(eaBack && eaBack->entries.empty() && BytesEqual(eaBack->extraTrailing, ea.extraTrailing));
    }

    // 6. 确定性伪随机损坏归档压力测试（100 组输入不得崩溃/OOM）
    {
        u64 rng = 0xD1B54A32D192ED03ull;
        auto nextByte = [&]() -> u8 {
            rng ^= rng << 13;
            rng ^= rng >> 7;
            rng ^= rng << 17;
            return static_cast<u8>(rng & 0xFFu);
        };
        for (int iter = 0; iter < 100; ++iter) {
            bytes fuzz = onlySig;
            const std::size_t extraLen = static_cast<std::size_t>(nextByte() % 180u);
            if (iter % 2 == 0) {
                ByteWriter mw;
                mw.U32(kSectionMarker);
                fuzz.append(mw.buffer);
            }
            for (std::size_t i = 0; i < extraLen; ++i) fuzz.push_back(nextByte());
            auto ar = ReadArchive(fuzz);
            (void)ar;
            auto lp = LoadProjectBytes(fuzz);
            (void)lp;
        }
    }
}

}  // namespace eobjparse_test
