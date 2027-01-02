#include "test_common.hpp"

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace eobjparse_test {

// 归档格式、段帧偏移、校验与错误码
void TestArchiveAndFrameFormat() {
    using namespace eobjparse;
    using namespace eobjparse::archive;

    // 仅源码段覆盖 0x05/0x06/0x09/0x0A/0x0C/0x0E/0x0F/0x10/0x11
    for (auto k : {SectionKind::LostProgram, SectionKind::EditInfo, SectionKind::EditInfo2,
                   SectionKind::AuxInfo1, SectionKind::ModuleRecord, SectionKind::EditFilter,
                   SectionKind::ModuleRecord2, SectionKind::AuxInfo3, SectionKind::CompileCondition})
        CHECK(IsSourceOnlySection(k));
    for (auto k : {SectionKind::UserInfo, SectionKind::SystemInfo, SectionKind::Program,
                   SectionKind::ProgramResource, SectionKind::Closing, SectionKind::InitialModule,
                   SectionKind::AuxInfo2, SectionKind::PackageInfo1, SectionKind::ExtendedAttributes})
        CHECK(!IsSourceOnlySection(k));

    // Xor4 与段名解密
    CHECK(Xor4(bytes{1, 2, 3, 4}) == 0x04030201u);
    CHECK(Xor4(bytes{1, 2, 3, 4, 5}) == 0x04030204u);
    CHECK(Xor4({}) == 0u);

    // important 位于 kHeaderImportantOffset (48)，frame[40] 为段名区字节；收尾段名区全 0（e.exe:0x4595F4）
    const u8 payload[4] = {1, 2, 3, 4};
    const auto frame = BuildSectionFrame(SectionKindId(SectionKind::UserInfo),
                                         CanonicalSectionNameGbk(SectionKind::UserInfo), 1u, 1u, payload);
    CHECK(frame.size() == kHeaderSize + 4u && frame[40] == 0x73u);
    CHECK(ReadU32At(frame, kHeaderImportantOffset) == 1u && ReadU32At(frame, kHeaderSequenceOffset) == 1u);

    const auto closing = BuildSectionFrame(kClosingSectionId, {}, 2u, 0u, {});
    CHECK(closing[40] == 0x00u);
    for (std::size_t i = 0; i < kSectionNameSize; ++i)
        CHECK(closing[kPrefixSize + 4u + i] == 0u);

    // 完整归档读取、尾部冗余字节与校验损坏检测
    bytes arch = {'C', 'N', 'W', 'T', 'E', 'P', 'R', 'G'};
    arch.append(frame);
    arch.append(closing);
    arch.push_back(0xAA);
    auto parsed = ReadArchive(arch);
    CHECK(parsed && parsed->sections.size() == 2 && parsed->trailingBytes == 1);
    if (parsed) {
        CHECK(parsed->sections[0].name == "用户信息段" && parsed->sections[0].recordChecksumOk &&
              parsed->sections[0].dataChecksumOk);
        CHECK(parsed->sections[1].kind == SectionKind::Closing && parsed->sections[1].name.empty());
    }
    auto corrupted = arch;
    corrupted[8 + kHeaderSize] ^= 0xFF;
    auto badChk = ReadArchive(corrupted);
    CHECK(badChk && !badChk->sections[0].dataChecksumOk && badChk->sections[1].dataChecksumOk);

    // 归档错误码：A0003 坏文件头、A0002 加密外壳、A0004 截断记录、A0005 序号跳跃
    auto errBadHdr = ReadArchive(bytes{'N', 'O', 'P', 'E', 'N', 'O', 'P', 'E'});
    CHECK(!errBadHdr && errBadHdr.error().code == "A0003");
    auto errWtle = ReadArchive(bytes{'W', 'T', 'L', 'E', 1, 0, 0, 0});
    CHECK(!errWtle && errWtle.error().code == "A0002");
    bytes trunc = {'C', 'N', 'W', 'T', 'E', 'P', 'R', 'G'};
    ByteWriter tw;
    tw.U32(kSectionMarker);
    tw.U8(1);
    trunc.append(tw.buffer);
    auto errTrunc = ReadArchive(trunc);
    CHECK(!errTrunc && errTrunc.error().code == "A0004");
    bytes gap = {'C', 'N', 'W', 'T', 'E', 'P', 'R', 'G'};
    gap.append(BuildSectionFrame(SectionKindId(SectionKind::SystemInfo),
                                 CanonicalSectionNameGbk(SectionKind::SystemInfo), 1u, 1u, bytes(60, 0)));
    gap.append(BuildSectionFrame(SectionKindId(SectionKind::UserInfo),
                                 CanonicalSectionNameGbk(SectionKind::UserInfo), 3u, 1u, payload));
    auto errGap = ReadArchive(gap);
    CHECK(!errGap && errGap.error().code == "A0005");
}

// MD5 与 WTLE 源码/模块加密往返、篡改语义与 LoadArchiveFile
void TestCryptoAndWtle() {
    using namespace eobjparse;
    using namespace eobjparse::crypto;

    CHECK(ToHex(Md5({})) == "d41d8cd98f00b204e9800998ecf8427e");
    CHECK(ToHex(Md5(AsBytes("abc"))) == "900150983cd24fb0d6963f7d28e17f72");
    CHECK(ToHex(Md5(AsBytes("message digest"))) == "f96b697d7cb7938d525a2f31aaf161d0");

    auto digestStr = [](std::string_view pw) {
        const auto d = SourcePasswordDigest(AsBytes(pw));
        return std::string(d.begin(), d.end());
    };
    CHECK(digestStr("abc") == "727fe1287d3f96d6b04fd23c98500190");
    CHECK(digestStr("123456") == "3e880ff257e056beab59ba4939dc0ae1");
    CHECK(digestStr("\xB2\xE2\xCA\xD4\xC3\xDC\xC2\xEB") == "86419d5744072a0e36772e0e81d15176");

    // 跨 3 页（> 4096）加解密往返
    bytes plain = {'C', 'N', 'W', 'T', 'E', 'P', 'R', 'G'};
    for (std::size_t i = plain.size(); i < 10000; ++i)
        plain.push_back(static_cast<u8>((i * 37 + 11) & 0xFFu));
    const auto cipher = ProtectSource(plain, AsBytes("Test123"));
    CHECK(cipher.size() == plain.size() + 40 && IsProtectedSource(cipher) && cipher[4096 + 40] != plain[4096]);
    auto unlocked = UnlockProtectedSource(cipher, AsBytes("Test123"));
    CHECK(unlocked && BytesEqual(*unlocked, plain));
    CHECK(!UnlockProtectedSource(cipher, AsBytes("wrong")) && !UnlockProtectedSource(cipher, {}));
    CHECK(!UnlockProtectedSource(bytes{'W', 'T', 'L', 'E', 1, 0, 0, 0}, AsBytes("abc")));

    // 前 48 字节校验区篡改必拒；正文区无整包校验（原版 WTLE 语义，解密后内容受损）
    auto badPrefix = cipher;
    badPrefix[20] ^= 0x01;
    CHECK(!UnlockProtectedSource(badPrefix, AsBytes("Test123")));
    auto badBody = cipher;
    badBody[100] ^= 0x01;
    auto bodyRes = UnlockProtectedSource(badBody, AsBytes("Test123"));
    CHECK(bodyRes && !BytesEqual(*bodyRes, plain));

    // LoadArchiveFile 集成测试：加密源码与跨页加密模块（A0012 缺密码 / A0013 错密码）
    const auto srcPath = std::filesystem::temp_directory_path() / "eobjparse_wtle_src.e";
    bytes minArch = {'C', 'N', 'W', 'T', 'E', 'P', 'R', 'G'};
    minArch.append(archive::BuildSectionFrame(archive::kClosingSectionId, {}, 1u, 1u, {}));
    const auto srcCipher = ProtectSource(minArch, AsBytes("abc"));
    {
        std::ofstream os(srcPath, std::ios::binary | std::ios::trunc);
        os.write(reinterpret_cast<const char*>(srcCipher.data()), static_cast<std::streamsize>(srcCipher.size()));
    }
    auto noPw = archive::LoadArchiveFile(srcPath);
    CHECK(!noPw && noPw.error().code == "A0012");
    auto badPw = archive::LoadArchiveFile(srcPath, "nope");
    CHECK(!badPw && badPw.error().code == "A0013");
    auto okSrc = archive::LoadArchiveFile(srcPath, "abc");
    CHECK(okSrc && okSrc->archive.sections.size() == 1);
    std::error_code ec;
    std::filesystem::remove(srcPath, ec);

    // 跨页 WTLE v2.1 模块保护（段长异或 1 + 密码提示）
    bytes bigPayload(5000, 0);
    for (std::size_t i = 0; i < bigPayload.size(); ++i)
        bigPayload[i] = static_cast<u8>((i * 29 + 7) & 0xFFu);
    bytes modArch = {'C', 'N', 'W', 'T', 'E', 'P', 'R', 'G'};
    auto appendXorLen = [&](u32 id, u32 seq, const bytes& body) {
        bytes frame = archive::BuildSectionFrame(id, {}, seq, 0u, body);
        const u32 xored = static_cast<u32>(body.size()) ^ 1u;
        std::memcpy(frame.mutable_data() + archive::kPrefixSize + offsetof(archive::SectionRecord, dataSize), &xored, 4);
        modArch.append(frame);
    };
    appendXorLen(archive::SectionKindId(archive::SectionKind::UserInfo), 1u, bigPayload);
    appendXorLen(archive::kClosingSectionId, 2u, {});
    auto modWrapped = ProtectModule(modArch, AsBytes("ModSecret!"), AsBytes("hint"));
    CHECK(modWrapped && IsProtectedModule(*modWrapped));
    if (modWrapped) {
        auto modNoPw = archive::LoadArchiveBytes(*modWrapped);
        CHECK(!modNoPw && modNoPw.error().code == "A0012");
        auto modBadPw = archive::LoadArchiveBytes(*modWrapped, "wrong");
        CHECK(!modBadPw && modBadPw.error().code == "A0013");
        auto modOk = archive::LoadArchiveBytes(*modWrapped, "ModSecret!");
        CHECK(modOk && modOk->archive.protectedModule && modOk->archive.sections.size() == 2 &&
              modOk->archive.sections[0].recordChecksumOk && modOk->archive.sections[0].dataChecksumOk &&
              BytesEqual(modOk->archive.sections[0].data, bigPayload));
    }
}

}  // namespace eobjparse_test
