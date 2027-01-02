#include "test_common.hpp"

#include <string>
#include <vector>

namespace eobjparse_test {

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

        // 统一条件编译逻辑非：半角 '!'、全角 '！'、中文 '非' 与旧式 '=假' 互通，且不误切含“非”前缀的宏名
        CHECK(cc.Evaluate("!PRO").has_value() && !*cc.Evaluate("!PRO"));
        CHECK(cc.Evaluate("！PRO").has_value() && !*cc.Evaluate("！PRO"));
        CHECK(cc.Evaluate("非 PRO").has_value() && !*cc.Evaluate("非 PRO"));
        CHECK(cc.Evaluate("非　PRO").has_value() && !*cc.Evaluate("非　PRO"));
        CHECK(cc.Evaluate("非(PRO)").has_value() && !*cc.Evaluate("非(PRO)"));
        CHECK(cc.Evaluate("非（PRO）").has_value() && !*cc.Evaluate("非（PRO）"));
        CHECK(cc.Evaluate("!!PRO").value_or(false));
        CHECK(cc.Evaluate("非 !PRO").value_or(false));
        CHECK(cc.Evaluate("!VIP").value_or(false));
        CHECK(cc.Evaluate("非 VIP").value_or(false));
        CHECK(cc.Evaluate("VIP=假").value_or(false));
        CHECK(cc.Evaluate("!VIP 且 PRO").value_or(false));
        CHECK(cc.Evaluate("非 VIP 且 PRO").value_or(false));
        CHECK(cc.Evaluate("!(PRO 且 VIP)").value_or(false));
        CHECK(cc.Evaluate("非 (Windows 或 Android)").value_or(false));
        CHECK(cc.Evaluate("!Android 且 Linux").value_or(false));
        CHECK(cc.Evaluate("!VIP = 真").value_or(false));
        CHECK(cc.Evaluate("PRO != !真").value_or(false));
        CHECK(!cc.Evaluate("!").has_value() && !cc.Evaluate("！").has_value() &&
              !cc.Evaluate("非").has_value() && !cc.Evaluate("!()").has_value() &&
              !cc.Evaluate("!= PRO").has_value() && !cc.Evaluate("PRO ! VIP").has_value());

        // 标识符边界保护：宏名“非常量”/“非PRO”不得被切分为逻辑非 + 剩余名称
        {
            CompileConditions boundaryCc = cc;
            boundaryCc.macros[0] = "PRO, 非常量";
            CHECK(boundaryCc.Evaluate("非常量").value_or(false));
            CHECK(boundaryCc.Evaluate("!非常量").has_value() && !*boundaryCc.Evaluate("!非常量"));
            CHECK(boundaryCc.Evaluate("非 非常量").has_value() && !*boundaryCc.Evaluate("非 非常量"));
            CHECK(boundaryCc.Evaluate("非PRO").has_value() && !*boundaryCc.Evaluate("非PRO"));
            CHECK(boundaryCc.Evaluate("!非PRO").value_or(false));
        }

        // Warnings 矛盾检测与未定义宏偏移支持前缀 ! / ！ / 非
        for (const auto& issue : {warn({"PRO", "!PRO"}), warn({"PRO", "！PRO"}),
                                  warn({"Windows", "非 Windows"}),
                                  warn({"!(Windows 或 Linux)", "Windows"}),
                                  warn({"!Android", "Android"})}) {
            CHECK(issue.size() == 1 && issue[0].kind == W::Contradiction && issue[0].expression == 1);
        }
        {
            const auto u1 = warn({"!MissingNeg"});
            CHECK(u1.size() == 1 && u1[0].kind == W::UndefinedMacro && u1[0].name == "MissingNeg" && u1[0].byteOffset == 1u);
            const auto u2 = warn({"非 MissingZh"});
            CHECK(u2.size() == 1 && u2[0].kind == W::UndefinedMacro && u2[0].name == "MissingZh" &&
                  u2[0].byteOffset == std::string_view("非 ").size());
        }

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

}  // namespace eobjparse_test
