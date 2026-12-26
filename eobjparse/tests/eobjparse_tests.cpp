#include "eobjparse/eobjparse.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <type_traits>
#include <vector>

namespace {

static_assert(std::is_copy_constructible_v<eobjparse::archive::Archive>);
static_assert(std::is_move_constructible_v<eobjparse::archive::Archive>);

int g_failures = 0;

bool BytesEqual(const eobjparse::bytes& a, const eobjparse::bytes& b) noexcept {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size()) == 0);
}

std::string ToHex(std::span<const eobjparse::u8> data) {
    constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(data.size() * 2);
    for (auto b : data) {
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 15]);
    }
    return out;
}

std::span<const eobjparse::u8> AsBytes(std::string_view sv) {
    return {reinterpret_cast<const eobjparse::u8*>(sv.data()), sv.size()};
}

#define CHECK(expr)                                                                     \
    do {                                                                                \
        if (!(expr)) {                                                                  \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " -> " << #expr    \
                      << "\n";                                                          \
            ++g_failures;                                                               \
        }                                                                               \
    } while (false)

eobjparse::bytes MakeCallStmt(eobjparse::u8 tag, eobjparse::u32 cmd, eobjparse::u16 lib,
                              eobjparse::u16 flags, std::string_view firstText,
                              std::string_view secondText, const eobjparse::bytes& target,
                              const eobjparse::bytes& args) {
    using namespace eobjparse;
    using namespace eobjparse::program;
    ByteWriter w;
    w.U8(tag);
    w.U32(cmd);
    w.U16(lib);
    w.U16(flags);
    w.U32(static_cast<u32>(firstText.size()));
    if (!firstText.empty()) w.Raw(firstText.data(), firstText.size());
    w.U32(static_cast<u32>(secondText.size()));
    if (!secondText.empty()) w.Raw(secondText.data(), secondText.size());
    w.Raw(target);
    w.Raw(args);
    w.U8(TokenByte(Token::ArgumentsEnd));
    return std::move(w.buffer);
}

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

    // LoadArchiveFile 端到端：加密源码与跨页加密模块（A0012 缺密码 / A0013 错密码）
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

// 全 17 段往返、GBK/UTF-8 转码升级、编译条件与加密模块发布
void TestAll17SectionsRoundTrip() {
    using namespace eobjparse;
    using namespace eobjparse::sections;

    Project orig;
    orig.hasSystemInfo = true;
    orig.systemInfo.major = 5;
    orig.systemInfo.minor = 9;
    orig.systemInfo.charset = text::Charset::Utf8;
    orig.systemInfo.fileType = FileType::Source;
    orig.systemInfo.target = CompileTarget::WindowsForm;
    orig.systemInfo.reservedTail[31] = 0x5Au;

    orig.hasUserInfo = true;
    orig.userInfo.programName = "测试工程";
    orig.userInfo.author = "开发者";
    orig.userInfo.compilerPlugin = "plugin_v1";
    orig.userInfo.major = 2;
    orig.userInfo.minor = 3;
    orig.userInfo.writeVersionInApp = false;
    orig.userInfo.exportPublicClassMethods = true;
    orig.userInfo.reservedTail = 0x11223344u;

    orig.hasProgram = true;
    orig.program.allocatedId = 100;
    orig.program.flags = 1u;
    orig.program.hasProgramGuid = true;
    orig.program.programGuid = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
    orig.program.mainMethod = 0x04000001u;
    orig.program.libraries.push_back(ParseLibraryDescriptor("krnln\rd09f2340818511d396f6aaf844c7e325\r5\r7\r系统核心支持库"));
    orig.program.libraryRequirements.push_back({10, 5, 2});
    const auto reqs = EncodeLibraryRequirements(orig.program.libraryRequirements);
    orig.program.libMinCmdCountsRaw = reqs.commandCounts;
    orig.program.libMinTypeCountsRaw = reqs.typeCounts;
    orig.program.libMinConstCountsRaw = reqs.constantCounts;
    orig.program.debugCommand = "--debug";

    auto mkVar = [](u32 id, u32 type, const char* name, const char* remark = "",
                    u8 dims = 0, std::vector<u32> bounds = {}) {
        Variable v;
        v.id = id;
        v.type = type;
        v.dimensions = dims;
        v.arrayBounds = std::move(bounds);
        v.name = name;
        v.remark = remark;
        v.decoded = true;
        return v;
    };
    Assembly cls;
    cls.id = 0x49000001u;
    cls.name = "公开类";
    cls.classFlags = kClassFlagPublic;
    cls.members = {0x04000001u};
    cls.variableList = {mkVar(0x15000002u, 0x80000301u, "成员数组", "二维数组", 2, {3, 4})};
    cls.variableCount = 1;
    cls.variablesRaw = EncodeVariables(cls.variableList, text::Charset::Utf8);
    orig.program.assemblies.push_back(cls);

    Handler h;
    h.id = 0x04000001u;
    h.assembly = cls.id;
    h.flags = 0x08u;
    h.resultType = 0x80000301u;
    h.name = "公开方法";
    orig.program.handlers.push_back(h);

    DataType dt;
    dt.id = 0x41000003u;
    dt.flags = 1u;
    dt.name = "自定义结构";
    dt.memberList = {mkVar(0x35000004u, 0x80000301u, "字段A")};
    dt.memberCount = 1;
    dt.membersRaw = EncodeVariables(dt.memberList, text::Charset::Utf8);
    orig.program.dataTypes.push_back(dt);

    DllCommand dll;
    dll.id = 0x0A000005u;
    dll.flags = 0x08u;
    dll.returnType = 0x80000301u;
    dll.name = "SleepEx";
    dll.library = "kernel32.dll";
    dll.api = "Sleep";
    dll.parameterList = {mkVar(0x45000006u, 0x80000301u, "毫秒")};
    dll.parameterCount = 1;
    dll.parametersRaw = EncodeVariables(dll.parameterList, text::Charset::Utf8);
    orig.program.dllCommands.push_back(dll);
    orig.program.reservedTail[39] = 0xA5u;

    orig.program.globals.push_back(mkVar(edk::ids::kKindVariable | 42u, 0x80000301u, "改名前"));

    // 资源段：窗体 + 菜单 + 文本常量
    orig.resource.present = true;
    Form form;
    form.id = 0x52000007u;
    form.record.legacyUninitializedWord0 = 0xCDCDCDCDu;
    form.record.assemblyId = 0x19000008u;
    form.name = "_启动窗口";
    FormUnit win;
    win.id = 0x06000009u;
    win.dataType = 0x00010001u;
    win.name = "_启动窗口";
    win.width = 400;
    win.height = 300;
    win.flags = static_cast<u32>(edk::form::UnitFlag::Visible) | static_cast<u32>(edk::form::UnitFlag::OwnerDrawMenu);
    win.events.push_back({-1, h.id});
    win.complete = true;
    form.units.push_back(win);
    FormMenu menu;
    menu.id = 0x2600000Au;
    menu.name = "文件菜单";
    menu.level = 1;
    menu.flags = static_cast<u32>(edk::form::MenuFlag::Checked);
    menu.caption = "打开(&O)";
    menu.clickEventHandler = h.id;
    menu.complete = true;
    form.menus.push_back(menu);
    orig.resource.forms.push_back(form);

    ResourceConstant rc;
    rc.id = 0x1800000Bu;
    rc.type = kConstantPublicFlag;
    rc.kind = edk::ids::ResourceKind::Constant;
    rc.name = "常量文本";
    rc.decodedValue.kind = ConstantValue::Kind::Text;
    rc.decodedValue.text = "你好世界";
    rc.decodedValue.textHasNul = true;
    rc.rawValue = EncodeConstantValue(rc.decodedValue, text::Charset::Utf8);
    rc.complete = true;
    orig.resource.constants.push_back(rc);
    CHECK(IsConstantPublic(kConstantPublicFlag) && IsConstantPublic(0x01u) && !IsConstantPublic(0x00u));
    CHECK(!WriteConstantCollection(orig.resource.constants, text::Charset::Utf8).empty());

    // 可丢失程序段 / 编辑信息段2 / 初始模块 / 辅助1~3 / 模块记录1~2 / 易包 / 过滤 / 编译条件
    orig.lostProgram.present = true;
    orig.lostProgram.SetSavedName(h.id, "公开方法", text::Charset::Utf8);
    orig.lostProgram.hasClipboardTail = true;
    orig.lostProgram.clipboardHandlers.push_back(h);

    orig.editInfo2.present = true;
    DocumentTabRef startTab{DocumentPageKind::StartPage};
    DocumentTabRef codeTab{DocumentPageKind::Code, true, cls.id};
    codeTab.codeState = CodePageViewState{-2, 12, true, 3, 4, 10, {{{-2, 0}, {-2, 2}}}};
    DocumentTabRef tblTab{DocumentPageKind::Globals};
    tblTab.tableState = TablePageViewState{5, true, 1, 2, 6, {{3, 5}}};
    DocumentTabRef formTab{DocumentPageKind::Form, true, form.id};
    formTab.selectedFormUnitIds = {win.id, 0x16010002u};
    orig.editInfo2.documents = {startTab, codeTab, tblTab, formTab};
    orig.editInfo2.activeDocument = codeTab;

    orig.initialModules.present = true;
    orig.initialModules.names = {"modA"};
    orig.initialModules.handlerIds = {h.id};
    orig.auxInfo1.present = true;
    orig.auxInfo1.bindings.push_back({form.id, win.id, -1, h.id});
    orig.auxInfo2.present = true;
    orig.auxInfo2.records.push_back({cls.id, kClassFlagPublic});

    orig.moduleRecords.present = true;
    ModuleRecord mr;
    mr.version = 2;
    mr.fileSizeLow = 123456;
    mr.lastWriteTimeHigh = 0x01DB1234u;
    mr.flags = 1u;
    mr.hidden = true;
    mr.name = "精易模块";
    mr.path = "C:\\mods\\zy.ec";
    mr.ranges = {{0x04001000u, 10u}};
    mr.rawRanges = mr.ranges;
    orig.moduleRecords.modules.push_back(mr);

    orig.moduleRecords2.present = true;
    ModuleRecord2 mr2;
    mr2.hasCredentialRecord = 1u;
    mr2.credential.streamState[0] = 0x42u;
    orig.moduleRecords2.records.push_back(mr2);

    orig.packageInfo.present = true;
    orig.packageInfo.packageNames = {"pkg1"};
    orig.editFilter.present = true;
    orig.editFilter.groups.push_back({kFolderGroupFlagExpanded, 1u, 0u, "工具类", {cls.id}});
    orig.auxInfo3.present = true;
    orig.auxInfo3.relatedExternalFiles = {"res/icon.ico", "readme.txt"};
    orig.auxInfo3.password = "Secret123";
    orig.auxInfo3.hint = "提示信息";

    // 编译条件宏求值、矛盾检测与旧备注前缀解析
    auto macroOn = [](std::string_view name, MacroTarget t) {
        for (auto m : BuiltinCompileMacros())
            if (m.name == name) return m.enabled(t);
        return false;
    };
    const MacroTarget arm{.androidArm64 = true}, arm32{.androidArmv7a = true}, emu{.androidX64 = true};
    CHECK(macroOn("ANDROID", arm) && macroOn("ARM64", arm) && macroOn("64位", arm) && !macroOn("32位", arm) && !macroOn("X64", arm) && !macroOn("LINUX", arm));
    CHECK(macroOn("ANDROID", arm32) && macroOn("ARMV7A", arm32) && macroOn("32位", arm32) && !macroOn("64位", arm32) && !macroOn("ARM64", arm32) && !macroOn("X86", arm32));
    CHECK(macroOn("ANDROID", emu) && macroOn("X64", emu) && !macroOn("ARM64", emu) && !macroOn("ARMV7A", emu));
    CHECK(macroOn("X86", {}) && macroOn("WIN32", {}) && macroOn("WIN64", {.windowsX64 = true}) &&
          macroOn("LINUX", {.linuxX64 = true}) && !macroOn("WINDOWS", {.linuxX64 = true}));
    {
        CompileConditions ci;
        ci.target = MacroTarget{};
        CHECK(ci.IsDefined("WINDOWS") && ci.IsDefined("Windows") && ci.IsDefined("windows"));
        CHECK(ci.IsDefined("X86") && ci.IsDefined("x86") && !ci.IsDefined("x64"));
    }

    orig.compileConditions.present = true;
    orig.compileConditions.activeIndex = 0;
    orig.compileConditions.labels = {"发布版"};
    orig.compileConditions.macros = {"PRO, WIN32"};
    std::string rem;
    CHECK(orig.compileConditions.IncludesRemark("$(!FREE,PRO)正文", false, &rem) && rem == "正文");
    CHECK(!orig.compileConditions.IncludesRemark("$(_DEBUG)仅调试", false) &&
          orig.compileConditions.IncludesRemark("$(_调试)仅调试", true));
    CHECK(!CompileConditions{}.MentionsKnownLegacyMacro("$(b)非零表示成功") &&
          CompileConditions{}.MentionsKnownLegacyMacro("$(Windows) 接口") &&
          orig.compileConditions.MentionsKnownLegacyMacro("$(PRO)说明"));
    {
        using W = ConditionWarning::Kind;
        auto cc = orig.compileConditions;
        cc.macros.emplace_back("VIP,TEST");
        cc.labels.emplace_back("其他");
        cc.target = MacroTarget{.linuxX64 = true};
        auto warn = [&](std::initializer_list<std::string_view> v) { return cc.Warnings({v.begin(), v.size()}); };
        CHECK(warn({"Windows", "VIP 且 PRO", "TEST=假", "win32"}).empty());
        CHECK(warn({"Linux", "Win32"}).empty());  // Win32 被自定义宏覆盖
        const auto undef = warn({"PRO 或 MIssing 或 missing", "TEST=假"});
        CHECK(undef.size() == 1 && undef[0].kind == W::UndefinedMacro && undef[0].byteOffset == std::string_view("PRO 或 ").size());
        for (const auto& issue : {warn({"Windows", "Linux"}), warn({"PRO=真", "pro=假"}),
                                  warn({"调试版", "发布版"}), warn({"Android", "x86"})})
            CHECK(issue.size() == 1 && issue[0].kind == W::Contradiction && issue[0].expression == 1);
        CHECK(warn({"(Windows 或 Linux) 且 Android"}).size() == 1);
        CHECK(!cc.Evaluate("PRO=") && cc.Evaluate("PRO").value_or(false));

        constexpr std::string_view old = "$(PRO,VIP)$(!TEST)$(!TEST)  保留原备注";
        auto prefix = cc.ParseLegacyPrefix(old);
        CHECK(prefix && prefix->expressions.size() == 3 && old.substr(prefix->bodyOffset) == "保留原备注");
        CHECK(!cc.ParseLegacyPrefix("$(PRO)$(!TEST") && !cc.ParseLegacyPrefix("$(PRO,)"));
        if (prefix) {
            ExtendedAttributes attrs;
            for (const auto& expr : prefix->expressions)
                attrs.Add({42, 0, AttrTargetKind::Handler, 0, 0, "启用条件", expr});
            const auto ser = WriteExtendedAttributes(attrs);
            const auto rd = ReadExtendedAttributes(ser);
            CHECK(rd && rd->entries == attrs.entries);
            for (int scheme : {0, 1}) {
                cc.activeIndex = scheme;
                bool all = true;
                for (const auto& a : attrs.entries) all &= cc.Evaluate(a.value).value_or(false);
                CHECK(cc.IncludesRemark(old) == all && all == (scheme == 0));
            }
        }
    }

    // 序列化 -> 加载 -> 二次序列化字节级幂等
    const bytes serialized = WriteProjectBytes(orig);
    auto reloaded = LoadProjectBytes(serialized);
    CHECK(reloaded.has_value());
    if (!reloaded) return;
    CHECK(BytesEqual(serialized, WriteProjectBytes(*reloaded)));

    // 关键字段及结构化 EditInfo 重建、缺 Closing 槽位容错
    CHECK(reloaded->systemInfo.reservedTail[31] == 0x5Au && reloaded->userInfo.reservedTail == 0x11223344u);
    CHECK(reloaded->program.dataTypes.size() == 1 && reloaded->program.dataTypes[0].memberList[0].name == "字段A");
    CHECK(reloaded->program.dllCommands.size() == 1 && reloaded->program.dllCommands[0].parameterList[0].name == "毫秒");
    CHECK(reloaded->resource.forms[0].menus[0].caption == "打开(&O)" &&
          reloaded->resource.constants[0].decodedValue.text == "你好世界");
    CHECK(reloaded->lostProgram.hasClipboardTail && reloaded->editInfo2.documents.size() == 4 &&
          reloaded->editInfo2.documents[1].codeState->lineOffset == 12 &&
          reloaded->editInfo2.documents[2].tableState->cursorRow == 5 &&
          reloaded->editInfo2.documents[3].selectedFormUnitIds.size() == 2);
    CHECK(reloaded->auxInfo3.password == "Secret123" && reloaded->auxInfo3.hint == "提示信息");
    {
        auto edit = *reloaded;
        edit.program.globals.front().name = "改名后";
        std::erase_if(edit.sectionSlots, [](const auto& s) { return s.id == archive::kClosingSectionId; });
        const auto bytesNoClose = WriteProjectBytes(edit);
        auto reopened = LoadProjectBytes(bytesNoClose);
        CHECK(reopened && reopened->program.globals.front().name == "改名后" &&
              reopened->editFilter.groups.size() == 1);

        EditInfo ei = reloaded->editInfo2;
        ei.documents[1].codeState->lineOffset = 99;
        ei.documents[2].tableState->cursorRow = 77;
        const auto rebuiltEi = WriteEditInfo(ei, WriteEditInfoOptions{true});
        const auto parsedEi = ReadEditInfo(rebuiltEi, false);
        CHECK(parsedEi && parsedEi->documents[1].codeState->lineOffset == 99 &&
              parsedEi->documents[2].tableState->cursorRow == 77);
    }

    // UTF-8 -> GBK -> 自动升级 UTF-8 往返（验证 AuxInfo3 正确转码）
    WriteProjectOptions toGbk;
    toGbk.targetCharset = text::Charset::Gbk;
    auto gbkLoaded = LoadProjectBytes(WriteProjectBytes(*reloaded, toGbk));
    CHECK(gbkLoaded && gbkLoaded->Charset() == text::Charset::Gbk &&
          gbkLoaded->userInfo.programName == "测试工程" && gbkLoaded->auxInfo3.hint == "提示信息" &&
          gbkLoaded->resource.constants[0].decodedValue.text == "你好世界");
    if (gbkLoaded) {
        CHECK(UpgradeProjectToUtf8(*gbkLoaded) && !UpgradeProjectToUtf8(*gbkLoaded));
        auto upLoaded = LoadProjectBytes(WriteProjectBytes(*gbkLoaded));
        CHECK(upLoaded && upLoaded->Charset() == text::Charset::Utf8 &&
              upLoaded->resource.constants[0].decodedValue.text == "你好世界");
    }

    // WTLE 加密 .ec 模块发布：剥离所有仅源码段与作者，保留 AuxInfo2 与公开类
    PublishModuleOptions pubOpt;
    pubOpt.protectWithPassword = true;
    pubOpt.stripUserInfoAuthor = true;
    auto pubEc = PublishModuleArchive(*reloaded, pubOpt);
    CHECK(pubEc && crypto::IsProtectedModule(*pubEc));
    if (pubEc) {
        auto ecProj = LoadProjectBytes(*pubEc, "Secret123");
        CHECK(ecProj && ecProj->protectedModule && ecProj->modulePasswordHint == "提示信息" &&
              ecProj->systemInfo.fileType == FileType::Module && ecProj->userInfo.author.empty() &&
              !ecProj->lostProgram.present && !ecProj->legacyEditInfo.present && !ecProj->editInfo2.present &&
              !ecProj->auxInfo1.present && !ecProj->moduleRecords.present && !ecProj->moduleRecords2.present &&
              !ecProj->editFilter.present && !ecProj->auxInfo3.present && !ecProj->compileConditions.present &&
              ecProj->auxInfo2.present && ecProj->program.assemblies[0].IsPublicClass());
    }

    ModuleRecords2 m2;
    SyncModuleRecords2(m2, 3);
    CHECK(m2.records.size() == 3 && m2.countMatchesPrimary);
    SyncModuleRecords2(m2, 1);
    CHECK(m2.records.size() == 1 && m2.countMatchesPrimary);
}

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

// 扩展属性段（0x12）往返与模块发布私有类型过滤
void TestExtendedAttributesRoundTripAndPublish() {
    using namespace eobjparse;
    CHECK(archive::RoleOf(archive::SectionKind::ExtendedAttributes) == archive::SectionRole::Compile);

    Project proj;
    proj.hasSystemInfo = true;
    proj.systemInfo.major = 5;
    proj.systemInfo.minor = 9;
    proj.systemInfo.magic = sections::kSystemInfoMagic;
    proj.systemInfo.charset = text::Charset::Utf8;
    proj.hasProgram = true;

    auto addDt = [&](u32 dtId, u32 flags, u32 mId, const char* dtName, const char* mName) {
        sections::DataType dt;
        dt.id = dtId;
        dt.flags = flags;
        dt.name = dtName;
        sections::Variable mv;
        mv.id = mId;
        mv.type = 0x80000004u;
        mv.name = mName;
        mv.decoded = true;
        dt.memberList.push_back(std::move(mv));
        dt.memberCount = 1u;
        proj.program.dataTypes.push_back(std::move(dt));
    };
    addDt(0x41000001u, 1u, 0x15000001u, "用户", "姓名");
    addDt(0x41000002u, 0u, 0x15000002u, "内部配置", "密钥");

    proj.extendedAttributes.Add({0x15000001u, 0x41000001u, sections::AttrTargetKind::Member, 0, 0, "@JSON名", "user_name"});
    proj.extendedAttributes.Add({0x15000001u, 0x41000001u, sections::AttrTargetKind::Member, 0, 0, "空值省略", "真"});
    proj.extendedAttributes.Add({0x15000002u, 0x41000002u, sections::AttrTargetKind::Member, 0, 0, "忽略JSON", "真"});

    const bytes raw = WriteProjectBytes(proj);
    auto arch = archive::LoadArchiveBytes(raw);
    const auto* sec = arch ? arch->archive.Find(archive::SectionKind::ExtendedAttributes) : nullptr;
    CHECK(sec != nullptr && sec->important == 0u && sec->name == "扩展属性段");

    auto reloaded = LoadProjectBytes(raw);
    CHECK(reloaded && reloaded->extendedAttributes.entries.size() == 3u &&
          reloaded->extendedAttributes.FindFirst(0x15000001u, 0x41000001u, "JSON名")->value == "user_name");

    // 发布 .ec 仅保留公开数据类型的扩展属性
    auto ecBytes = PublishModuleArchive(proj);
    auto ecProj = ecBytes ? LoadProjectBytes(*ecBytes) : std::expected<Project, Diagnostic>{std::unexpected(Diagnostic{})};
    CHECK(ecProj && ecProj->extendedAttributes.entries.size() == 2u &&
          ecProj->extendedAttributes.FindFirst(0x15000001u, 0x41000001u, "JSON名") != nullptr &&
          ecProj->extendedAttributes.FindFirst(0x15000002u, 0x41000002u, "忽略JSON") == nullptr);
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

    // 5. ReadProgramResource 端到端：解析成功、常量值无损、rawConstantCollection 规范化为标准格式、发出 W0103 告警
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

// 可选语料批量回归入口：eobjparse_tests --corpus <dir-or-file>...
void VerifyCorpusPath(const std::filesystem::path& root, std::size_t& total, std::size_t& skipped,
                      std::size_t& exact, std::size_t& idempotent, std::size_t& fails) {
    auto testOne = [&](const std::filesystem::path& file) {
        ++total;
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        const auto sz = in ? in.tellg() : std::streampos(-1);
        if (sz <= 0) { if (!in) ++fails; return; }
        eobjparse::bytes raw(static_cast<std::size_t>(sz));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(raw.mutable_data()), sz);
        if (eobjparse::crypto::IsProtectedSource(raw) || eobjparse::crypto::IsProtectedModule(raw)) {
            ++skipped;
            return;
        }
        auto proj = eobjparse::LoadProjectBytes(raw);
        if (!proj) { std::cerr << "[PARSE-FAIL] " << file.string() << "\n"; ++fails; return; }
        for (const auto& h : proj->program.handlers) {
            const auto refs = eobjparse::program::DecodeHandlerReferences(h.code, proj->Charset());
            if (refs.aligned &&
                (!BytesEqual(eobjparse::program::EncodeStatementOffsets(refs.statementOffsets), h.code.statementOffsets) ||
                 !BytesEqual(eobjparse::program::EncodeBlockPairs(refs.blocks), h.code.blocks) ||
                 !BytesEqual(eobjparse::program::EncodeCallReferences(refs.calls), h.code.callReferences) ||
                 !BytesEqual(eobjparse::program::EncodeVariableReferences(refs.variables), h.code.variableReferences) ||
                 !BytesEqual(eobjparse::program::EncodeConstantReferences(refs.constants), h.code.constantReferences))) {
                ++fails;
            }
        }
        const auto rebuilt = eobjparse::WriteProjectBytes(*proj);
        if (BytesEqual(rebuilt, raw)) { ++exact; ++idempotent; return; }
        auto proj2 = eobjparse::LoadProjectBytes(rebuilt);
        if (!proj2 || !BytesEqual(eobjparse::WriteProjectBytes(*proj2), rebuilt)) {
            std::cerr << "[IDEMPOTENCE-FAIL] " << file.string() << "\n";
            ++fails;
            return;
        }
        ++idempotent;
    };
    if (std::filesystem::is_regular_file(root)) { testOne(root); return; }
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec || !it->is_regular_file(ec)) continue;
        auto ext = it->path().extension().string();
        for (char& ch : ext) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        if (ext == ".e" || ext == ".ec") testOne(it->path());
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "--corpus") == 0) {
        std::size_t total = 0, skipped = 0, exact = 0, idem = 0, fails = 0;
        for (int i = 2; i < argc; ++i)
            VerifyCorpusPath(argv[i], total, skipped, exact, idem, fails);
        std::cout << "Corpus: total=" << total << " skipped=" << skipped
                  << " exact=" << exact << " idempotent=" << idem << " failures=" << fails << "\n";
        return fails == 0 ? 0 : 1;
    }

    TestArchiveAndFrameFormat();
    TestCryptoAndWtle();
    TestAll17SectionsRoundTrip();
    TestStatementsRefsAndJsonSubscripts();
    TestExtendedAttributesRoundTripAndPublish();
    TestEmptyPlaceholderFlagsAndFoldedBlocks();
    TestInclusiveRecordTableCompatibility();
    if (g_failures == 0) {
        std::cout << "eobjparse_tests: ALL PASSED\n";
        return 0;
    }
    std::cerr << "eobjparse_tests: " << g_failures << " FAILED\n";
    return 1;
}
