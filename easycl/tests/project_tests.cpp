// 工程层单元测试：字符集转换、名字索引、模块加载、入口/事件解析、编译条件过滤与支持库校验

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include <edk/bytes.hpp>
#include "easyc/program/model.hpp"
#include "easyc/program/names.hpp"
#include "easyc/program/types.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/project/entry.hpp"
#include "easyc/project/events.hpp"
#include "easyc/project/module_loader.hpp"
#include "easyc/project/package_functions.hpp"
#include "easyc/project/support_library.hpp"
#include "easyc/util/text.hpp"
#include "eobjparse/sections/module_record.hpp"
#include "eobjparse/sections/resource.hpp"
#include "eobjparse/sections/system_info.hpp"

#if defined(_WIN32)
#define EASYC_HAS_CHARSET_CONVERSION 1
#elif defined(__has_include)
#if __has_include(<iconv.h>)
#define EASYC_HAS_CHARSET_CONVERSION 1
#endif
#endif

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

using easyc::u32;

void AppendU32(edk::bytes& out, u32 v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<easyc::u8>((v >> (8 * i)) & 0xFFu));
}

eobjparse::sections::Form MakeForm(u32 id, u32 asmId, std::string name) {
    eobjparse::sections::Form f;
    f.id = id; f.record.assemblyId = asmId; f.name = std::move(name);
    return f;
}

easyc::program::Handler MakeHandler(u32 id, u32 asmId, std::string name) {
    easyc::program::Handler h;
    h.id = id; h.assembly = asmId; h.name = std::move(name);
    return h;
}

eobjparse::sections::FormUnit MakeUnit(u32 id, std::string name, u32 dt = 0) {
    eobjparse::sections::FormUnit u;
    u.id = id; u.name = std::move(name); u.dataType = dt;
    return u;
}

// 1. 字符集编解码、扩展内置类型与低 24 位名字索引
void TestTextTypesAndNameIndex() {
    CHECK(easyc::text::DecodeToUtf8("abc", easyc::text::Charset::Ascii) == "abc");
    CHECK(easyc::text::DecodeToUtf8("文本", easyc::text::Charset::Utf8) == "文本");
#if defined(EASYC_HAS_CHARSET_CONVERSION)
    CHECK(easyc::text::DecodeToUtf8("\xCF\xB5\xCD\xB3", easyc::text::Charset::Gbk) == "系统");
    CHECK(easyc::text::DecodeToUtf8("\xB4\xFA\xB8\xD5", easyc::text::Charset::Big5) == "測試");
    CHECK(easyc::text::EncodeFromUtf8("測試", easyc::text::Charset::Big5) == "\xB4\xFA\xB8\xD5");
    CHECK(easyc::text::DecodeToUtf8("\x83\x65\x83\x58\x83\x67", easyc::text::Charset::Sjis) == "テスト");
    CHECK(easyc::text::EncodeFromUtf8("テスト", easyc::text::Charset::Sjis) == "\x83\x65\x83\x58\x83\x67");
#endif

    // 扩展无符号与平台整数类型尺寸和槽位（含 64 位指针宽度校验）
    CHECK(easyc::program::BuiltinTypeSize(0x80000901u) == 2 &&
          easyc::program::BuiltinTypeSize(0x80000701u) == 4 &&
          easyc::program::BuiltinTypeSize(0x80000801u) == 8 &&
          easyc::program::BuiltinSlotDwords(0x80000A01u) == 1 &&
          easyc::program::BuiltinSlotDwords(0x80000B01u) == 1 &&
          easyc::program::BuiltinSlotDwords(0x80000A01u, true) == 2 &&
          easyc::program::BuiltinSlotDwords(0x80000B01u, true) == 2 &&
          easyc::program::BuiltinSlotDwords(easyc::program::TypeId(easyc::program::BuiltinType::Text), true) == 2 &&
          easyc::program::BuiltinSlotDwords(easyc::program::TypeId(easyc::program::BuiltinType::Bin), true) == 2 &&
          easyc::program::BuiltinSlotDwords(easyc::program::TypeId(easyc::program::BuiltinType::SubPtr), true) == 2 &&
          easyc::program::BuiltinSlotDwords(easyc::program::TypeId(easyc::program::BuiltinType::Int), true) == 1 &&
          !easyc::program::IsBuiltinType(0x12345678u));

    easyc::program::NameIndex index;
    index.Add(0x250130E8u, "i");
    CHECK(index.Find(0x250130E8u) && *index.Find(0x250130E8u) == "i");
    CHECK(index.Find(0x000130E8u) && *index.Find(0x000130E8u) == "i");  // 低 24 位回退
    CHECK(index.Find(0x12345678u) == nullptr);
}

// 2. 缺失模块加载错误码与易包函数重映射
void TestModuleLoaderAndPackageRemap() {
    eobjparse::sections::ModuleRecords recs;
    auto& r = recs.modules.emplace_back();
    r.name = "不存在的模块"; r.path = "X:/definitely-missing.ec";
    const auto loaded = easyc::project::LoadModules(recs, ".", easyc::text::Charset::Gbk, {});
    CHECK(loaded.Missing() == 1 && loaded.Loaded() == 0 && loaded.modules[0].error.code == "L0001");

    easyc::program::ProgramModel host, merged;
    host.handlers.resize(3);
    host.handlers[0].id = 10; host.handlers[1].id = 11; host.handlers[2].id = 12;
    merged.handlers = {MakeHandler(22, 0, ""), host.handlers[2], host.handlers[0]};
    eobjparse::sections::PackageInfo pkgs;
    pkgs.packageNames = {"first", "removed", "last"};
    easyc::project::RemapHostPackageNames(pkgs, host, merged);
    CHECK((pkgs.packageNames == std::vector<std::string>{"", "last", "first"}));
}

// 3. 入口解析：窗口/控制台/模块/英文默认名/改名回退/显式 mainMethod/跳过导入模块入口
void TestResolveEntry() {
    using namespace easyc::project;
    using eobjparse::sections::CompileTarget;

    easyc::program::ProgramModel model;
    auto& wa = model.assemblies.emplace_back();
    wa.id = 0x190130E7u; wa.name = "启动窗口窗口程序集";
    model.handlers.push_back(MakeHandler(0x04010001u, 0x09010000u, "_启动子程序"));

    eobjparse::sections::SystemInfo sys;
    sys.target = CompileTarget::WindowsForm;
    eobjparse::sections::ProgramResource res;
    res.forms.push_back(MakeForm(0x52010001u, wa.id, "_启动窗口"));

    // 窗口目标优先窗体（缺 SystemInfo 时同样按窗口处理）
    auto e = ResolveEntry(model, &sys, &res);
    CHECK(e && e->kind == EntryKind::Window && e->id == 0x52010001u && e->assembly == wa.id);
    e = ResolveEntry(model, nullptr, &res);
    CHECK(e && e->kind == EntryKind::Window && e->id == 0x52010001u);

    // 控制台走子程序；模块无入口；显式 mainMethod 优先
    sys.target = CompileTarget::WindowsConsole;
    e = ResolveEntry(model, &sys, nullptr);
    CHECK(e && e->kind == EntryKind::Procedure && e->id == 0x04010001u);
    sys.target = CompileTarget::WindowsModule;
    easyc::program::ProgramModel modModel;
    e = ResolveEntry(modModel, &sys, nullptr);
    CHECK(e && e->kind == EntryKind::None);

    model.mainMethod = 0x52010001u;
    CHECK(ResolveEntry(model, nullptr, &res)->kind == EntryKind::Window);
    model.mainMethod = 0x04010001u;
    CHECK(ResolveEntry(model, nullptr, &res)->kind == EntryKind::Procedure);
    model.mainMethod = 0;

    // 启动窗体改名回退到 _启动子程序，无子程序则报 E0001
    sys.target = CompileTarget::WindowsForm;
    res.forms[0].name = "窗口1";
    CHECK(ResolveEntry(model, &sys, &res)->kind == EntryKind::Procedure);
    easyc::program::ProgramModel emptyModel;
    auto err = ResolveEntry(emptyModel, &sys, &res);
    CHECK(!err && err.error().code == "E0001");

    // 英文工程默认名与 entryPreference
    auto enModel = model;
    enModel.handlers[0].name = "_MainFunction";
    sys.charset = easyc::text::Charset::Ascii;
    res.forms[0].name = "_MainForm";
    CHECK(ResolveEntry(enModel, &sys, &res)->id == res.forms[0].id);
    CHECK(ResolveEntry(enModel, &sys, &res, 2)->id == enModel.handlers[0].id);
    res.forms[0].name = "_mainform";
    CHECK(ResolveEntry(enModel, &sys, &res)->id == enModel.handlers[0].id);
    sys.charset = easyc::text::Charset::Gbk;
    CHECK(!ResolveEntry(enModel, &sys, &res));

    // 导入模块的 _启动子程序 / _启动窗口 / 全平台窗体不得劫持宿主入口
    easyc::program::ProgramModel imp;
    imp.importedHandlerIds.insert(0x04020001u);
    imp.importedAssemblyIds.insert(0x09020001u);
    imp.importedAssemblyIds.insert(0x19020001u);
    imp.handlers = {MakeHandler(0x04020001u, 0x09020001u, "_启动子程序"),
                    MakeHandler(0x04010001u, 0x09010001u, "_启动子程序")};
    sys.target = CompileTarget::WindowsConsole;
    CHECK(ResolveEntry(imp, &sys, nullptr)->id == 0x04010001u);
    eobjparse::sections::ProgramResource impRes;
    impRes.forms = {MakeForm(0x52020001u, 0x19020001u, "_启动窗口")};
    sys.target = CompileTarget::WindowsForm;
    CHECK(ResolveEntry(imp, &sys, &impRes, 1u)->id == 0x04010001u);
    impRes.forms.push_back(MakeForm(0x52010001u, 0x19010001u, "主窗口"));
    sys.target = CompileTarget::UniversalApp;
    CHECK(ResolveEntry(imp, &sys, &impRes, 1u)->id == 0x52010001u);
    imp.handlers.pop_back();
    sys.target = CompileTarget::WindowsConsole;
    CHECK(!ResolveEntry(imp, &sys, nullptr));
}

// 4. 事件拆分、窗体/组件/菜单绑定、内置事件负索引与源事件名恢复
void TestEvents() {
    using namespace easyc::project;
    auto sp = SplitEventHandlerName("__启动窗口_创建完毕");
    CHECK(sp && sp->first == "_启动窗口" && sp->second == "创建完毕");
    CHECK(!SplitEventHandlerName("_临时子程序") && !SplitEventHandlerName("_按钮1_"));

    easyc::program::ProgramModel model;
    model.handlers = {
        MakeHandler(0x04010001u, 0x19010003u, "_按钮1_被单击"),
        MakeHandler(0x04010002u, 0x19010003u, "__启动窗口_鼠标左键被按下"),
        MakeHandler(0x04010003u, 0x19010003u, "_菜单A_被选择"),
        MakeHandler(0x04010004u, 0x19010003u, "_无此组件_被单击"),
        MakeHandler(0x04010005u, 0x19010003u, "普通辅助"),
    };
    eobjparse::sections::ProgramResource res;
    auto form = MakeForm(0x52010001u, 0x19010003u, "_启动窗口");
    form.units = {MakeUnit(0x06010000u, ""), MakeUnit(0x16010028u, "按钮1")};
    auto& menu = form.menus.emplace_back();
    menu.id = 0x26000001u; menu.name = "菜单A";
    res.forms.push_back(form);

    const auto ev = ResolveEventHandlers(model, res);
    CHECK(ev.bindings.size() == 3 && ev.unresolved == std::vector<u32>{0x04010004u});
    if (ev.bindings.size() == 3) {
        CHECK(ev.bindings[0].owner == EventOwner::Unit && ev.bindings[0].builtinEventIndex == 0);
        CHECK(ev.bindings[1].owner == EventOwner::Form && ev.bindings[1].builtinEventIndex == -1);
        CHECK(ev.bindings[2].owner == EventOwner::Menu);
    }
    CHECK(FindBuiltinWindowEvent("被双击")->index == -3 && FindBuiltinWindowEvent("被单击") == nullptr);

    // 英文/改名事件依据 0x0A 记录恢复标准中文事件名
    easyc::program::ProgramModel m2;
    m2.handlers = {MakeHandler(10, 2, "__MainForm_Size"), MakeHandler(11, 2, "renamed"),
                   MakeHandler(12, 2, "_ok_Click")};
    eobjparse::sections::ProgramResource r2;
    auto f2 = MakeForm(1, 2, "_MainForm");
    f2.units = {MakeUnit(3, "", 0x10001), MakeUnit(4, "ok", 0x1000B)};
    r2.forms.push_back(f2);
    const std::vector<LibraryUnitEvent> winEv{{"创建完毕"}, {}, {}, {}, {"尺寸被改变"}};
    const std::vector<LibraryUnitEvent> btnEv{{"被单击"}};
    const UnitEventLookup lookup = [&](auto, auto type) -> std::span<const LibraryUnitEvent> {
        return type == 1 ? winEv : btnEv;
    };
    edk::bytes recs;
    for (u32 w : {1u, 3u, 4u, 10u, 1u, 4u, 0u, 11u}) AppendU32(recs, w);
    RestoreSourceEventNames(m2, r2, recs, lookup, {});
    CHECK(m2.handlers[0].name == "__MainForm_尺寸被改变" &&
          m2.handlers[1].name == "_ok_被单击" &&
          ResolveEventHandlers(m2, r2, lookup).bindings.size() == 2);
}

// 5. FilterConditionalMethods：备注条件、隐式 Win32 窗体排除、启用条件属性、旧 API 文档备注与模块桩保护
void TestConditionalFiltering() {
    using namespace eobjparse::sections;
    CompileConditions cc;
    cc.activeIndex = 0;
    cc.macros = {"base, PWD"};

    // 备注条件过滤与包名/savedNames 同步
    {
        easyc::program::ProgramModel m;
        ProgramResource res; PackageInfo pkg; LostProgram saved;
        m.assemblies.resize(2);
        m.assemblies[0].id = 10; m.assemblies[0].remark = "$(absent)";
        m.assemblies[1].id = 20; m.assemblies[1].members = {31, 32};
        for (u32 i = 0; i < 3; ++i)
            m.handlers.push_back(MakeHandler(30 + i, i ? 20 : 10, "h" + std::to_string(i)));
        m.handlers[1].remark = "$(!pwd)";
        m.handlers[2].remark = "$(pwd) body";
        pkg.packageNames = {"", "", "package"};
        CHECK(easyc::project::FilterConditionalMethods(m, res, pkg, saved, cc).has_value());
        CHECK(m.handlers.size() == 1 && m.handlers[0].id == 32 && m.handlers[0].remark == "body");
        CHECK(pkg.packageNames == std::vector<std::string>{"package"});
        CHECK(saved.FindSavedName(31) && saved.FindSavedName(31)->name == "h1");
    }

    // Linux 普通工程隐式排除 Win32 窗体及事件，全平台工程保留给类型诊断
    {
        CompileConditions lx;
        lx.target = MacroTarget{.linuxX64 = true};
        easyc::program::ProgramModel m;
        m.mainMethod = 31;
        auto& a = m.assemblies.emplace_back();
        a.id = 10; a.owner = 0x52000001; a.members = {31};
        m.handlers = {MakeHandler(31, 10, "ev"), MakeHandler(32, 0, "ok")};
        ProgramResource res;
        auto f = MakeForm(a.owner, a.id, "窗口1");
        f.units.push_back(MakeUnit(0x16000002, "按钮1"));
        res.forms.push_back(f);
        PackageInfo pkg; pkg.packageNames = {"", "common"};
        LostProgram saved;
        CHECK(easyc::project::FilterConditionalMethods(m, res, pkg, saved, lx, nullptr, easyc::text::Charset::Utf8, true).has_value());
        CHECK(res.forms.size() == 1 && m.handlers.size() == 2);
        CHECK(easyc::project::FilterConditionalMethods(m, res, pkg, saved, lx).has_value());
        CHECK(res.forms.empty() && m.assemblies.empty() && !m.mainMethod && m.handlers.size() == 1 &&
              saved.FindSavedName(0x16000002)->name == "按钮1");
    }

    // 启用条件属性：多同名实现冲突报错、单匹配保留并重定向 mainMethod
    {
        CompileConditions lx;
        lx.target = MacroTarget{.linuxX64 = true, .staticLink = true};
        lx.activeIndex = 0; lx.macros = {"PRO"};
        easyc::program::ProgramModel m;
        ProgramResource res; PackageInfo pkg; LostProgram saved;
        m.mainMethod = 31;
        auto& a = m.assemblies.emplace_back(); a.id = 20; a.members = {31, 32};
        m.handlers = {MakeHandler(31, 20, "入口"), MakeHandler(32, 20, "入口")};
        ExtendedAttributes attrs;
        attrs.entries = {
            {.targetId = 31, .targetKind = AttrTargetKind::Handler, .name = "启用条件", .value = "PRO"},
            {.targetId = 31, .targetKind = AttrTargetKind::Handler, .name = "启用条件", .value = "Windows"},
            {.targetId = 32, .targetKind = AttrTargetKind::Handler, .name = "启用条件", .value = "Linux"},
        };
        auto conflict = attrs; conflict.entries[1].value = "x64";
        auto copy = m;
        CHECK(!easyc::project::FilterConditionalMethods(copy, res, pkg, saved, lx, &conflict));
        CHECK(easyc::project::FilterConditionalMethods(m, res, pkg, saved, lx, &attrs).has_value());
        CHECK(m.mainMethod == 32 && m.handlers.size() == 1 && attrs.entries.size() == 1);
    }

    // 精易模块 DLL 文档备注 $(b) 不误删；0x0C 模块签名桩在合并前永不剪枝
    {
        CompileConditions win;
        easyc::program::ProgramModel m;
        ProgramResource res; PackageInfo pkg; LostProgram saved;
        easyc::program::DllCommand d1, d2, dStub;
        d1.id = 0x0A023C7Fu; d1.name = "关闭"; d1.remark = "$(b)非零表示成功";
        d2.id = 0x0A023C80u; d2.name = "lx_api"; d2.remark = "$(Linux) 仅Linux";
        dStub.id = 0x0A023C61u; dStub.name = "模块桩"; dStub.remark = "$(Linux) 模块签名";
        m.dllCommands = {d1, d2, dStub};
        ModuleRecords recs;
        recs.modules.emplace_back().ranges.push_back({dStub.id, 1u});
        ExtendedAttributes attrs;
        attrs.entries.push_back({.targetId = dStub.id, .targetKind = AttrTargetKind::DllCommand,
                                 .name = "启用条件", .value = "b=真"});
        CHECK(easyc::project::FilterConditionalMethods(
            m, res, pkg, saved, win, &attrs, easyc::text::Charset::Utf8, false, nullptr, &recs).has_value());
        CHECK(m.dllCommands.size() == 2 && m.dllCommands[0].id == d1.id && m.dllCommands[1].id == dStub.id);
    }
}

// 6. 支持库候选路径、已安装版本/GUID/兼容清单校验与 InspectSupportLibraries
void TestSupportLibraries() {
    namespace project = easyc::project;
    auto makeDesc = [](const char* file, const char* guid, u32 maj = 5, u32 min = 7) {
        easyc::program::LibraryDescriptor d;
        d.file = file; d.guid = guid; d.name = "库"; d.major = maj; d.minor = min; d.wellFormed = true;
        return d;
    };
    project::InstalledLibraryInfo core;
    core.path = "ert.fne"; core.guid = edk::abi::kErtLibraryGuid; core.name = "ERT";
    core.formatVersion = project::kLibraryFormatVersion; core.major = 1; core.minor = 0;
    core.language = 1; core.commandCount = 688; core.dataTypeCount = 51; core.constantCount = 335;
    core.requiredSystemMajor = 3; core.requiredSystemMinor = 7; core.requiredCoreMajor = 1;
    core.notifyPresent = true;

    // 候选路径：旧 krnln / COM .NPK / 无目录均不返回候选
    CHECK(project::SupportLibraryCandidates(makeDesc("krnl.fne", project::kCoreLibraryGuid), "D:\\lib", "").empty());
    CHECK(project::SupportLibraryCandidates(makeDesc("ert", edk::abi::kErtLibraryGuid), "D:\\lib", "") ==
          std::vector<std::string>{"D:\\lib\\ert.fne"});
    const auto com = makeDesc("foo.NPK", "x");
    CHECK(project::SupportLibraryUsesComWrapper(com) && project::SupportLibraryFileName(com) == "foo.NPK" &&
          project::SupportLibraryCandidates(com, "D:\\lib", "").empty());

    // 版本、格式、语言、核心依赖与兼容白名单校验
    const auto ert = makeDesc("ert", edk::abi::kErtLibraryGuid, 1, 0);
    auto legacy = core; legacy.guid = edk::abi::kCoreLibraryGuid; legacy.major = 5;
    CHECK(project::ValidateInstalledLibrary(ert, core, nullptr).empty());
    CHECK(!project::ValidateInstalledLibrary(ert, legacy, nullptr).empty());
    CHECK(!project::ValidateInstalledLibrary(makeDesc("krnl", project::kCoreLibraryGuid), core, nullptr).empty());
    auto badVer = core; badVer.major = 2;
    CHECK(!project::ValidateInstalledLibrary(ert, badVer, nullptr).empty());
    auto badLang = core; badLang.language = 6;
    CHECK(!project::ValidateInstalledLibrary(ert, badLang, nullptr).empty());
    auto badState = core; badState.state = 8;
    CHECK(!project::ValidateInstalledLibrary(ert, badState, nullptr).empty());

    // 兼容清单内第三方库（internet 3.x）与经典易语言 2.x-5.x 第三方库（如 ExuiKrnln/e2ee）放行，未知 6.x GUID 仍拦截
    const auto inet = makeDesc("internet", "707ca37322474f6ca841f0e224f4b620");
    auto inetInfo = core; inetInfo.guid = inet.guid; inetInfo.major = 3; inetInfo.requiredCoreMajor = 6;
    CHECK(project::ValidateInstalledLibrary(inet, inetInfo, &core).empty());
    auto thirdParty5 = inet; auto thirdParty5Info = inetInfo;
    thirdParty5.guid = thirdParty5Info.guid = "5014d8fa6dca40b68fa626d8186666eb";
    thirdParty5Info.requiredCoreMajor = 3;
    CHECK(project::ValidateInstalledLibrary(thirdParty5, thirdParty5Info, &core).empty());
    auto unk = inet; auto unkInfo = inetInfo;
    unk.guid = unkInfo.guid = "1111111122474f6ca841f0e224f4b620";
    CHECK(!project::ValidateInstalledLibrary(unk, unkInfo, &core).empty());

    // 用量检查与 InspectSupportLibraries 集成测试
    std::string detail;
    CHECK(!project::LibraryRequirementSatisfied(core, {700, 60, 400}, detail) && !detail.empty());
    CHECK(project::LibraryRequirementSatisfied(core, {600, 40, 300}, detail) && detail.empty());

    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() /
        ("easyc-sup-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ofstream(dir / "ert.fne") << "";
    std::ofstream(dir / "json.fne") << "";

    easyc::program::ProgramModel model;
    model.libraries = {ert, makeDesc("json", "abc"), makeDesc("gone", "def")};
    model.libraryRequirements = {{0, 0, 0}, {700, 0, 0}, {1, 0, 0}};
    model.libraryRequirementsValid = true;
    auto probe = [core](const std::string& p, std::string& err) -> std::optional<project::InstalledLibraryInfo> {
        if (p.find("ert.fne") != std::string::npos) return core;
        if (p.find("json.fne") != std::string::npos) { auto i = core; i.guid = "abc"; i.name = "json"; return i; }
        err = "unexpected"; return std::nullopt;
    };
    const auto rep = project::InspectSupportLibraries(model, easyc::text::WideToUtf8(dir.wstring()), "", probe);
    CHECK(rep.probed && rep.Loaded() == 1 && rep.MissingFiles() == 1 && rep.Failed() == 1 &&
          rep.libraries[1].state == project::SupportLibraryState::TooOld);
    model.libraries.push_back(makeDesc("krnln", project::kCoreLibraryGuid));
    const auto mixed = project::InspectSupportLibraries(model, easyc::text::WideToUtf8(dir.wstring()), "", probe);
    CHECK(!mixed.probed && mixed.libraries[0].detail.find("easy_migrate") != std::string::npos);
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    TestTextTypesAndNameIndex();
    TestModuleLoaderAndPackageRemap();
    TestResolveEntry();
    TestEvents();
    TestConditionalFiltering();
    TestSupportLibraries();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": " << (g_checks - g_failures) << '/'
              << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
