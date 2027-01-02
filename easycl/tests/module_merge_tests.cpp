// 模块声明绑定、id 重映射、模型/资源/扩展属性合并与共享 GUID 支持库测试

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include <edk/bytes.hpp>
#include <eobjparse/library_identity.hpp>
#include "easyc/program/declarations.hpp"
#include "easyc/program/decode.hpp"
#include "easyc/program/model.hpp"
#include "easyc/program/remap.hpp"
#include "easyc/program/static_locals.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "easyc/project/module_merge.hpp"
#include "easyc/semantics/checker.hpp"
#include "eobjparse/sections/module_record.hpp"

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

using easyc::program::Assembly;
using easyc::program::DataType;
using easyc::program::DllCommand;
using easyc::program::GlobalVariable;
using easyc::program::Handler;
using easyc::program::ProgramModel;
using easyc::program::Variable;
using easyc::u16;
using easyc::u32;
using easyc::u8;
using Tok = eobjparse::program::Token;

constexpr u32 kInt = 0x80000301u;
constexpr u32 kHostCls = 0x49010001u, kHostHidden = 0x09010002u, kHostWin = 0x19010003u;
constexpr u32 kHostM1 = 0x04010001u, kHostM2 = 0x04010002u, kHostInh = 0x04010003u, kHostProc = 0x04010004u, kHostLocal = 0x04010010u;
constexpr u32 kHostTNamed = 0x41010001u, kHostTAnon = 0x41010002u, kHostGlob = 0x05010001u, kHostDll = 0x0A010001u;
constexpr u32 kModCtr = 0x09010000u, kModClsA = 0x49011896u, kModClsB = 0x49011AAAu;
constexpr u32 kModM1 = 0x04018BB9u, kModM2 = 0x04018BBAu, kModInh = 0x04018BBBu, kModProc = 0x04018BBCu, kModPriv = 0x04018BBDu;
constexpr u32 kModTNamed = 0x41010AAAu, kModTAnon = 0x41010AABu, kModGlob = 0x05011AAAu, kModDll = 0x0A010BEBu;

void AppendU16(edk::bytes& o, u16 v) { o.push_back(u8(v)); o.push_back(u8(v >> 8)); }
void AppendU32(edk::bytes& o, u32 v) { for (int i = 0; i < 4; ++i) o.push_back(u8(v >> (8 * i))); }
u8 Byte(Tok t) { return eobjparse::program::TokenByte(t); }

edk::bytes CallStmt(u32 cmd, u16 lib, const std::vector<edk::bytes>& args = {}, u32 recv = 0) {
    edk::bytes o{Byte(Tok::CallStatement)};
    AppendU32(o, cmd); AppendU16(o, lib); AppendU16(o, 0); AppendU32(o, 0); AppendU32(o, 0);
    if (recv) { o.push_back(Byte(Tok::ReferenceBegin)); AppendU32(o, recv); o.push_back(Byte(Tok::ReferenceEnd)); }
    else o.push_back(Byte(Tok::NoCallTarget));
    for (const auto& a : args) o.append(a);
    o.push_back(Byte(Tok::ArgumentsEnd));
    return o;
}
edk::bytes ArgVar(u32 id) {
    edk::bytes o{Byte(Tok::VariableReference), Byte(Tok::ReferenceBegin)};
    AppendU32(o, id); o.push_back(Byte(Tok::ReferenceEnd)); return o;
}
edk::bytes ArgConst(u32 id) { edk::bytes o{Byte(Tok::ProjectConstant)}; AppendU32(o, id); return o; }

Handler MakeH(u32 id, u32 asmId, const char* name, bool pub, u32 ret = kInt) {
    Handler h; h.id = id; h.assembly = asmId; h.name = name; h.resultType = ret; if (pub) h.flags = 8; return h;
}
Variable MakeVar(u32 id, const char* name, u32 type) {
    Variable v; v.id = id; v.name = name; v.type = type; v.decoded = true; return v;
}

ProgramModel MakeHost(bool withLocal = false) {
    ProgramModel m;
    Assembly c; c.id = kHostCls; c.name = "类A"; c.members = {kHostM1, kHostM2, kHostInh};
    Assembly hid; hid.id = kHostHidden; hid.name = "__HIDDEN_TEMP_MOD__"; hid.members = {kHostProc};
    m.assemblies = {c, hid};
    auto m1 = MakeH(kHostM1, kHostCls, "方法1", true);
    m1.argumentVariables.push_back(MakeVar(0x25010001u, "参数", kHostTNamed));
    m.handlers = {m1, MakeH(kHostM2, kHostCls, "方法2", true), MakeH(kHostInh, kHostCls, "继承方法", true),
                  MakeH(kHostProc, kHostHidden, "过程1", true)};
    DataType t1; t1.id = kHostTNamed; t1.name = "类型1";
    DataType t2; t2.id = kHostTAnon;
    m.dataTypes = {t1, t2};
    GlobalVariable g = MakeVar(kHostGlob, "全局1", kInt);
    m.globalVariablesRaw = easyc::program::BuildDeclarationBlob({{g.id, edk::bytes{1,3,0,128,0,0,0,'g',0,0}}});
    m.globals = {g};
    DllCommand d; d.id = kHostDll; d.name = "API1"; d.returnType = kInt;
    m.dllCommands = {d};
    if (withLocal) {
        Assembly w; w.id = kHostWin; w.name = "窗口程序集"; w.members = {kHostLocal};
        m.assemblies.push_back(w);
        auto loc = MakeH(kHostLocal, kHostWin, "本地子程序", false);
        loc.code.statements = CallStmt(kHostProc, 0xFFFEu, {ArgVar(kHostGlob)});
        m.handlers.push_back(std::move(loc));
    }
    return m;
}

ProgramModel MakeModule() {
    ProgramModel m;
    Assembly ctr; ctr.id = kModCtr; ctr.name = "模块集"; ctr.members = {kModProc, kModPriv};
    Assembly cb; cb.id = kModClsB; cb.name = "类B"; cb.members = {kModInh};
    Assembly ca; ca.id = kModClsA; ca.name = "类A"; ca.baseClass = kModClsB; ca.members = {kModM1, kModM2};
    m.assemblies = {ctr, cb, ca};
    auto m1 = MakeH(kModM1, kModClsA, "方法1", true);
    m1.argumentVariables.push_back(MakeVar(0x25019001u, "参数", kModTNamed));
    // 接收者引用未声明的 0x25030010（_自身.方法2）以验证合并补齐隐式 _自身 参数
    m1.code.statements = CallStmt(kModM2, 0xFFFEu, {}, 0x25030010u);
    auto proc = MakeH(kModProc, kModCtr, "过程1", true);
    proc.code.statements = CallStmt(kModM1, 0xFFFEu);
    m.handlers = {m1, MakeH(kModM2, kModClsA, "方法2", true), MakeH(kModInh, kModClsB, "继承方法", true),
                  proc, MakeH(kModPriv, kModCtr, "内部", false)};
    const auto fields = easyc::program::BuildDeclarationBlob({{0x21010001u, edk::bytes{1,3,0,128,0,0,0,'m',0,0}}});
    DataType t1; t1.id = kModTNamed; t1.name = "类型1"; t1.memberCount = 1; t1.membersRaw = fields;
    DataType t2; t2.id = kModTAnon; t2.memberCount = 1; t2.membersRaw = fields;
    m.dataTypes = {t1, t2};
    GlobalVariable g = MakeVar(kModGlob, "全局1", kInt);
    m.globalVariablesRaw = easyc::program::BuildDeclarationBlob({{g.id, edk::bytes{1,3,0,128,0,0,0,'g',0,0}}});
    m.globals = {g};
    DllCommand d; d.id = kModDll; d.name = "API1"; d.returnType = kInt;
    m.dllCommands = {d};
    return m;
}

eobjparse::sections::ModuleRecords MakeRecords(u32 constSigId = 0) {
    eobjparse::sections::ModuleRecords recs;
    auto& r = recs.modules.emplace_back();
    r.version = 2; r.name = "测试模块"; r.path = "$测试模块.ec";
    r.ranges = {{kHostTNamed, 2}, {kHostM1, 4}, {kHostGlob, 1}, {kHostCls, 2}, {kHostDll, 1}};
    if (constSigId) r.ranges.push_back({constSigId, 1});
    return recs;
}

easyc::project::ModuleLoadResult WrapMod(ProgramModel mod,
    std::optional<eobjparse::sections::ProgramResource> res = std::nullopt) {
    easyc::project::ModuleLoadResult r;
    auto& lm = r.modules.emplace_back();
    lm.name = "测试模块"; lm.loaded = true; lm.model = std::move(mod); lm.resource = std::move(res);
    return r;
}

// 1. 签名绑定（含继承方法、匿名类型、签名冲突、歧义、缺模块）与过滤保留模块桩
void TestSignatureAnalysis() {
    const auto host = MakeHost();
    const auto recs = MakeRecords();
    const auto mods = WrapMod(MakeModule());
    const auto rep = easyc::project::AnalyzeModuleMerge(host, nullptr, recs, mods, easyc::text::Charset::Gbk);
    CHECK(rep.modules.size() == 1 && rep.modules[0].Matched() == 9 && rep.modules[0].Unmatched() == 0 &&
          rep.modules[0].Ambiguous() == 0 && rep.modules[0].SignatureMismatches() == 0 &&
          rep.modules[0].Containers() == 1);

    // 签名不匹配与同名歧义
    auto badSig = host;
    badSig.handlers[1].resultType = 0x80000004u;
    CHECK(easyc::project::AnalyzeModuleMerge(badSig, nullptr, recs, mods, easyc::text::Charset::Gbk)
              .modules[0].SignatureMismatches() == 1);
    auto ambMod = MakeModule();
    ambMod.handlers.push_back(MakeH(0x04018BBEu, kModClsA, "方法2", true));
    CHECK(easyc::project::AnalyzeModuleMerge(host, nullptr, recs, WrapMod(std::move(ambMod)), easyc::text::Charset::Gbk)
              .modules[0].Ambiguous() == 1);

    // 重复公开过程（如 ExuiFunction.ec 中的两份同名 UTA）：宿主与模块等量时按顺序 1-to-1 配对；
    // 若仍残留未绑定宿主子程序，其容器程序集不得被误删（避免后端报 missing method owner）。
    {
        auto hDup = MakeHost(false);
        constexpr u32 kHostProc2 = 0x04010005u;
        hDup.assemblies[1].members.push_back(kHostProc2);
        hDup.handlers.push_back(MakeH(kHostProc2, kHostHidden, "过程1", true));
        auto mDup = MakeModule();
        mDup.handlers.push_back(MakeH(0x04018BBFu, kModCtr, "过程1", true));
        auto rDup = MakeRecords();
        rDup.modules[0].ranges[1] = {kHostM1, 5}; // kHostM1..kHostProc2
        auto ldDup = WrapMod(std::move(mDup));
        const auto repDup = easyc::project::AnalyzeModuleMerge(hDup, nullptr, rDup, ldDup, easyc::text::Charset::Gbk);
        CHECK(repDup.modules[0].Ambiguous() == 0 && repDup.modules[0].Matched() == 10);
        const auto mgDup = easyc::project::MergeModules(hDup, rDup, std::move(ldDup), nullptr, easyc::text::Charset::Gbk, repDup);
        CHECK(mgDup.model.FindAssembly(kHostHidden) == nullptr);

        // 真歧义（宿主 1 份 vs 模块 2 份同签名）保留宿主过程时，同步保留其容器程序集
        auto mAmbProc = MakeModule();
        mAmbProc.handlers.push_back(MakeH(0x04018BBFu, kModCtr, "过程1", true));
        auto ldAmb = WrapMod(std::move(mAmbProc));
        const auto repAmb = easyc::project::AnalyzeModuleMerge(host, nullptr, recs, ldAmb, easyc::text::Charset::Gbk);
        CHECK(repAmb.modules[0].Ambiguous() == 1);
        const auto mgAmb = easyc::project::MergeModules(host, recs, std::move(ldAmb), nullptr, easyc::text::Charset::Gbk, repAmb);
        const auto* keptProc = mgAmb.model.FindHandler(kHostProc);
        CHECK(keptProc != nullptr && mgAmb.model.FindAssembly(keptProc->assembly) != nullptr);
    }

    // 缺失模块：保留宿主声明且标记 unclaimed
    const easyc::project::ModuleLoadResult empty;
    const auto missRep = easyc::project::AnalyzeModuleMerge(host, nullptr, recs, empty, easyc::text::Charset::Gbk);
    CHECK(!missRep.modules[0].loaded && missRep.unclaimed == 10);
    const auto keep = easyc::project::MergeModules(host, recs, {}, nullptr, easyc::text::Charset::Gbk, missRep);
    CHECK(keep.removedSignatures == 0 && keep.model.handlers.size() == host.handlers.size());

    // 宿主 DLL 带 $(b) 备注时，条件过滤不得删除模块签名桩
    auto hDoc = host;
    hDoc.dllCommands[0].remark = "$(b)非零表示成功";
    eobjparse::sections::ProgramResource res; eobjparse::sections::PackageInfo pkg;
    pkg.packageNames.resize(hDoc.handlers.size());
    eobjparse::sections::LostProgram saved; eobjparse::sections::CompileConditions cc;
    CHECK(easyc::project::FilterConditionalMethods(hDoc, res, pkg, saved, cc, nullptr,
          eobjparse::text::Charset::Gbk, false, nullptr, &recs).has_value());
    CHECK(hDoc.dllCommands.size() == 1);
}

// 2. IdMap 解码期重映射与 MaterializeHandlerReferences 字节重定位
void TestIdMapAndMaterialize() {
    easyc::program::IdMap map;
    map.AddLibrary(2, 3);
    CHECK(map.Type(0x00030001u) == 0x00040001u && map.Type(0x80000301u) == 0x80000301u);
    map.Add(0x04010001u, 0x04020099u);
    map.Add(0x25010001u, 0x25020099u);
    map.Add(0x0A010001u, 0x0A020002u);

    easyc::program::Statement dllS;
    dllS.hasCall = true; dllS.library = 0xFFFD; dllS.command = 0x0A010001u;
    easyc::program::ApplyIdMap(dllS, map);
    CHECK(dllS.command == 0x0A020002u);

    Handler h;
    h.id = 0x04010009u;
    h.code.statements = CallStmt(0x04010001u, 0xFFFEu, {ArgVar(0x25010001u)});
    auto hMap = std::make_shared<const easyc::program::IdMap>(map);
    auto dec = easyc::program::DecodeHandlerStatements(h, easyc::text::Charset::Gbk, hMap.get());
    CHECK(dec && (*dec)[0].command == 0x04020099u && (*dec)[0].arguments[0].id == 0x25020099u);

    auto proj = h; auto pMap = hMap;
    CHECK(easyc::program::MaterializeHandlerReferences(proj, pMap, true).has_value() && !pMap);
    auto mat = easyc::program::DecodeHandlerStatements(proj, easyc::text::Charset::Gbk);
    CHECK(mat && (*mat)[0].command == 0x04020099u && (*mat)[0].arguments[0].id == 0x25020099u);

    auto trunc = h; auto tMap = hMap;
    trunc.code.statements.resize(h.code.statements.size() - 1);
    CHECK(!easyc::program::MaterializeHandlerReferences(trunc, tMap, true) && tMap);
}

// 3. 共享 GUID 冲突库（mysql / xplib）、隐式 _自身 注入、陈旧保存名恢复、资源与扩展属性合并
void TestFullMergeAndSemantics() {
    // 共享历史 GUID：mysql 与 xplib 不应被误合并到同一槽
    for (bool modern : {false, true}) {
        auto h = MakeHost(); auto m = MakeModule();
        auto addLib = [](ProgramModel& pm, const char* nm, std::string_view guid) {
            auto& d = pm.libraries.emplace_back(); d.file = nm; d.guid = std::string(guid);
        };
        const char* shared = "7F54B9CE8887428dBA9CEEB94CEF4C72";
        addLib(h, "xplib", modern ? eobjparse::library_identity::xplib_guid : shared);
        addLib(m, "MYSQL.fne", shared);
        addLib(m, "XPLIB", shared);
        const auto recs = MakeRecords();
        auto mods = WrapMod(std::move(m));
        const auto rep = easyc::project::AnalyzeModuleMerge(h, nullptr, recs, mods, easyc::text::Charset::Gbk);
        const auto merged = easyc::project::MergeModules(h, recs, std::move(mods), nullptr, easyc::text::Charset::Gbk, rep);
        CHECK(merged.model.libraries.size() == 2 && merged.model.libraries[1].file == "MYSQL.fne");
    }

    // 完整合并：程序声明 + 隐式 _自身 + 陈旧 savedNames + 窗体/组件/菜单/常量资源 + 扩展属性重映射
    constexpr u32 kHostForm = 0x52020001u, kHostConst = 0x18020001u;
    constexpr u32 kModForm = 0x52030001u, kModWinUnit = 0x06030000u, kModBtn = 0x16030001u, kModMenu = 0x26030001u, kModConst = 0x18030001u;

    auto host = MakeHost(true);
    const u32 oldMember = 0x350100FEu;
    host.dataTypes[0].memberCount = 1;
    host.dataTypes[0].membersRaw = easyc::program::BuildDeclarationBlob({{oldMember, edk::bytes{1,3,0,128,0,0,0,'m',0,0}}});
    host.dllCommands[0].parameterList = {MakeVar(0x05010500u, "hp", 0x80000004u)};
    host.dllCommands[0].parameterCount = 1;
    host.dllCommands[0].parametersRaw = eobjparse::sections::EncodeVariables(host.dllCommands[0].parameterList, easyc::text::Charset::Gbk);
    // 宿主本地子程序同时引用模块过程、模块全局变量、模块常量签名、以及陈旧 id
    auto& local = host.handlers.back();
    local.code.statements = CallStmt(kHostProc, 0xFFFEu);
    local.code.statements.append(CallStmt(52u, 0, {ArgVar(kHostGlob), ArgConst(kHostConst)}));
    local.code.statements.append(CallStmt(0x04011001u, 0xFFFEu));

    eobjparse::sections::LostProgram saved;
    saved.savedNames = {{oldMember, 0, "stale"}, {0x04011001u, 0, "过程1"}};

    eobjparse::sections::ProgramResource hostRes;
    auto& hf = hostRes.forms.emplace_back();
    hf.id = kHostForm; hf.record.assemblyId = kHostWin; hf.name = "_启动窗口";
    hf.units.emplace_back().id = 0x06020000u; hf.units[0].name = "_启动窗口";
    auto& hc = hostRes.constants.emplace_back();
    hc.id = kHostConst; hc.name = "常量1"; hc.kind = edk::ids::ResourceKind::Constant;

    auto mod = MakeModule();
    Assembly mwin; mwin.id = 0x19030001u; mwin.name = "模块窗口集";
    mod.assemblies.push_back(mwin);
    for (auto& h : mod.handlers)
        if (h.id == kModProc) h.code.statements = CallStmt(52u, 0, {ArgVar(kModBtn), ArgVar(kModWinUnit)});
    auto dllParam = MakeVar(0x05010099u, "in_s", 0x80000004u);
    mod.dllCommands[0].parameterList = {dllParam};
    mod.dllCommands[0].parameterCount = 1;
    mod.dllCommands[0].parametersRaw = eobjparse::sections::EncodeVariables(mod.dllCommands[0].parameterList, easyc::text::Charset::Gbk);
    DllCommand privDll; privDll.id = 0x0A010077u; privDll.name = "PrivGbkApi"; privDll.returnType = 0x80000004u;
    mod.dllCommands.push_back(privDll);

    eobjparse::sections::ProgramResource modRes;
    auto& mf = modRes.forms.emplace_back();
    mf.id = kModForm; mf.record.assemblyId = mwin.id; mf.name = "模块窗口";
    mf.units.emplace_back().id = kModWinUnit; mf.units[0].name = "模块窗口";
    auto& mbtn = mf.units.emplace_back();
    mbtn.id = kModBtn; mbtn.name = "按钮X"; mbtn.complete = true; mbtn.parent = kModWinUnit;
    mf.menus.emplace_back().id = kModMenu;
    auto& mc = modRes.constants.emplace_back();
    mc.id = kModConst; mc.name = "常量1"; mc.kind = edk::ids::ResourceKind::Constant;

    auto loaded = WrapMod(std::move(mod), std::move(modRes));
    loaded.modules[0].extendedAttributes.present = true;
    loaded.modules[0].extendedAttributes.Add({kModDll, 0, eobjparse::sections::AttrTargetKind::DllCommand, 0, 0, "边界编码", "GBK"});
    loaded.modules[0].extendedAttributes.Add({dllParam.id, kModDll, eobjparse::sections::AttrTargetKind::DllParam, 0, 0, "边界编码", "UTF-16"});
    loaded.modules[0].extendedAttributes.Add({privDll.id, 0, eobjparse::sections::AttrTargetKind::DllCommand, 0, 0, "边界编码", "GBK"});

    eobjparse::sections::ExtendedAttributes hostAttrs;
    hostAttrs.present = true;
    hostAttrs.Add({kHostLocal, 0, eobjparse::sections::AttrTargetKind::Handler, 0, 0, "异步", "真"});
    hostAttrs.Add({kHostDll, 0, eobjparse::sections::AttrTargetKind::DllCommand, 0, 0, "废弃", "old"});

    const auto recs = MakeRecords(kHostConst);
    const auto rep = easyc::project::AnalyzeModuleMerge(host, &hostRes, recs, loaded, easyc::text::Charset::Gbk);
    auto merged = easyc::project::MergeModules(host, recs, std::move(loaded), &hostRes,
                                               easyc::text::Charset::Gbk, rep, &saved, &hostAttrs);
    CHECK(merged.diagnostics.empty() && merged.injectedThis == 1 &&
          merged.importedForms == 1 && merged.mergedConstants == 1 && merged.resource.forms.size() == 2);
    CHECK(merged.savedNames.FindSavedName(oldMember)->name == "m" && saved.FindSavedName(oldMember)->name == "stale");

    // 合并后：模块组件父子关系重映射、窗体组件/菜单库槽位重映射、宿主陈旧 id 与常量引用已重定位、语义检查 0 未解析
    const auto* mfOut = &merged.resource.forms[1];
    CHECK(mfOut->id != kModForm && mfOut->units[1].parent == mfOut->units[0].id);

    // 额外校验：宿主与模块的支持库槽位顺序不同时，合并窗体组件与菜单的 dataType 必须同步重映射到宿主槽位
    {
        auto h2 = MakeHost(false);
        auto addL = [](ProgramModel& pm, const char* file, const char* guid) {
            auto& d = pm.libraries.emplace_back();
            d.file = file; d.guid = guid;
        };
        addL(h2, "ert", "87258059a3ac402492c639ed2c6c1fa3");
        addL(h2, "iext", "11111111111111111111111111111111");
        addL(h2, "win32", "207b557719734aceb6554da832b44d7e"); // 宿主槽 2 -> 0x0003xxxx

        auto m2 = MakeModule();
        addL(m2, "ert", "87258059a3ac402492c639ed2c6c1fa3");
        addL(m2, "win32", "207b557719734aceb6554da832b44d7e"); // 模块槽 1 -> 0x0002xxxx

        eobjparse::sections::ProgramResource hr2, mr2;
        auto& mf2 = mr2.forms.emplace_back();
        mf2.id = kModForm; mf2.name = "模块窗";
        auto& u0 = mf2.units.emplace_back(); u0.id = kModWinUnit; u0.dataType = 0x00020001u;
        auto& u1 = mf2.units.emplace_back(); u1.id = kModBtn; u1.dataType = 0x0002000Bu;
        auto& mn = mf2.menus.emplace_back(); mn.id = kModMenu; mn.dataType = 0x00020003u;

        auto ld2 = WrapMod(std::move(m2), std::move(mr2));
        const auto recs2 = MakeRecords();
        const auto rep2 = easyc::project::AnalyzeModuleMerge(h2, &hr2, recs2, ld2, easyc::text::Charset::Gbk);
        const auto mg2 = easyc::project::MergeModules(h2, recs2, std::move(ld2), &hr2, easyc::text::Charset::Gbk, rep2);
        CHECK(mg2.resource.forms.size() == 1 &&
              mg2.resource.forms[0].units[0].dataType == 0x00030001u &&
              mg2.resource.forms[0].units[1].dataType == 0x0003000Bu &&
              mg2.resource.forms[0].menus[0].dataType == 0x00030003u);
    }
    const auto* locOut = merged.model.FindHandler(kHostLocal);
    auto locDec = locOut ? easyc::program::DecodeHandlerStatements(
                               *locOut, easyc::text::Charset::Gbk, merged.model.FindHandlerIdMap(locOut->id))
                         : std::expected<std::vector<easyc::program::Statement>, easyc::Diagnostic>{std::unexpected(easyc::Diagnostic{})};
    CHECK(locDec && locDec->size() == 3 && (*locDec)[0].command == (*locDec)[2].command &&
          (*locDec)[1].arguments[1].id == merged.resource.constants[0].id);

    const auto semaOk = easyc::semantics::CheckProgram(
        merged.model, easyc::text::Charset::Gbk, {.resource = &merged.resource});
    const auto semaNoRes = easyc::semantics::CheckProgram(merged.model, easyc::text::Charset::Gbk);
    CHECK(semaOk.ok() && semaOk.unresolvedReferences == 0 && semaNoRes.unresolvedReferences >= 2);

    // 扩展属性：模块公开/私有 DLL 及参数重映射生效，宿主自身保留，已替换的旧桩属性被清理
    CHECK(merged.model.dllCommands.size() == 2);
    const auto& d0 = merged.model.dllCommands[0];
    const auto& d1 = merged.model.dllCommands[1];
    CHECK(merged.extendedAttributes.FindFirst(d0.id, 0, "边界编码")->value == "GBK");
    CHECK(merged.extendedAttributes.FindFirst(d0.parameterList[0].id, d0.id, "边界编码")->value == "UTF-16");
    CHECK(merged.extendedAttributes.FindFirst(d1.id, 0, "边界编码")->value == "GBK");
    CHECK(merged.extendedAttributes.FindFirst(kHostLocal, 0, "异步")->value == "真");
    CHECK(merged.extendedAttributes.FindFirst(kHostDll, 0, "废弃") == nullptr);
}

// 4. 嵌套 .ec 清空类名但保留 _-@M<类名> 备注的回退绑定，以及屏蔽语句(0x20)残留 0x25 ID 不误注入 _自身
void TestStrippedClassRemarkAndMaskedImplicitThis() {
    auto callWithFlags = [](u32 cmd, u16 lib, u16 flags, const std::vector<edk::bytes>& args) {
        edk::bytes o{Byte(Tok::CallStatement)};
        AppendU32(o, cmd); AppendU16(o, lib); AppendU16(o, flags); AppendU32(o, 0); AppendU32(o, 0);
        o.push_back(Byte(Tok::NoCallTarget));
        for (const auto& a : args) o.append(a);
        o.push_back(Byte(Tok::ArgumentsEnd));
        return o;
    };

    ProgramModel host;
    Assembly hostCls; hostCls.id = kHostCls; hostCls.name = "json对象"; hostCls.members = {kHostM1};
    host.assemblies = {hostCls};
    host.handlers = {MakeH(kHostM1, kHostCls, "取文本", true)};

    ProgramModel mod;
    Assembly modCls; modCls.id = kModClsA; modCls.name = ""; modCls.remark = "_-@M<json对象>";
    modCls.members = {kModM1};
    Assembly epkCls; epkCls.id = kModClsB; epkCls.name = ""; epkCls.remark = "_-@M<EPK_忽略>";
    mod.assemblies = {modCls, epkCls};
    auto m1 = MakeH(kModM1, kModClsA, "取文本", true);
    m1.argumentVariables.push_back(MakeVar(0x25019001u, "键", kInt));
    // 两条被屏蔽(0x20)语句引用已删参数的悬空 0x25 ID，不得被当作隐式 _自身 注入
    m1.code.statements.append(callWithFlags(0u, 0u, 0x0020u, {ArgVar(0x25011162u)}));
    m1.code.statements.append(callWithFlags(0u, 0u, 0x0020u, {ArgVar(0x25011163u)}));
    mod.handlers = {m1};

    eobjparse::sections::ModuleRecords recs;
    auto& r = recs.modules.emplace_back();
    r.version = 2; r.name = "嵌套模块"; r.path = "$嵌套模块.ec";
    r.ranges = {{kHostCls, 1}, {kHostM1, 1}};

    auto loaded = WrapMod(mod);
    const auto rep = easyc::project::AnalyzeModuleMerge(host, nullptr, recs, loaded, easyc::text::Charset::Utf8);
    CHECK(rep.modules.size() == 1 && rep.modules[0].Matched() == 2 && rep.modules[0].Unmatched() == 0);

    const auto merged = easyc::project::MergeModules(host, recs, std::move(loaded), nullptr,
                                                     easyc::text::Charset::Utf8, rep);
    CHECK(merged.injectedThis == 0);
    const auto* mergedM1 = merged.model.FindHandler(merged.moduleMaps[0]->Apply(kModM1));
    CHECK(mergedM1 != nullptr && mergedM1->argumentVariables.size() == 1);
    const auto sema = easyc::semantics::CheckProgram(merged.model, easyc::text::Charset::Utf8);
    CHECK(sema.ok());

    // 跨字符集模块合并：GBK 宿主引用 UTF-8 易模块时，导入子程序的文本字面量保持 UTF-8 不二次乱码
    {
        auto h2 = host;
        auto m2 = WrapMod(mod);
        m2.modules[0].charset = easyc::text::Charset::Utf8;
        // 构造一条含 UTF-8 文本字面量 "警告！！！" 的调用语句
        eobjparse::ByteWriter argLit;
        argLit.U8(Byte(Tok::TextLiteral));
        argLit.Text("警告！！！", eobjparse::text::Charset::Utf8);
        m2.modules[0].model.handlers[0].code.statements =
            callWithFlags(0u, 0u, 0u, {argLit.buffer});

        const auto rep2 = easyc::project::AnalyzeModuleMerge(h2, nullptr, recs, m2, easyc::text::Charset::Gbk);
        const auto mg2 = easyc::project::MergeModules(h2, recs, std::move(m2), nullptr,
                                                      easyc::text::Charset::Gbk, rep2);
        const auto* mh = mg2.model.FindHandler(mg2.moduleMaps[0]->Apply(kModM1));
        CHECK(mh != nullptr && mh->sourceCharset == easyc::text::Charset::Utf8);
        const auto decoded = easyc::program::DecodeHandlerForEmission(
            *mh, easyc::text::Charset::Gbk, mg2.model.FindHandlerIdMap(mh->id));
        CHECK(decoded && !decoded->empty() && !decoded->front().arguments.empty() &&
              decoded->front().arguments[0].text == "警告！！！");
    }

    // 继承类方法调用基类同名方法时，MaterializeHandlerReferences 必须保留 0x10 (CF_CALL_BASE_CLASS)
    // 标志，防止虚派发回落到派生类导致无限递归；普通子程序的 0x10 标志仍正常剥离。
    {
        ProgramModel clsProg;
        Assembly baseCls; baseCls.id = 0x49010001u; baseCls.name = "基类"; baseCls.members = {0x04010001u};
        Assembly subCls; subCls.id = 0x49010002u; subCls.name = "子类"; subCls.baseClass = baseCls.id; subCls.members = {0x04010002u};
        Assembly ordAsm; ordAsm.id = 0x09010003u; ordAsm.name = "普通集"; ordAsm.members = {0x04010003u};
        clsProg.assemblies = {baseCls, subCls, ordAsm};
        auto baseM = MakeH(0x04010001u, baseCls.id, "算", true);
        auto subM = MakeH(0x04010002u, subCls.id, "算", true);
        subM.code.statements = callWithFlags(0x04010001u, 0xFFFEu, 0x0010u, {});
        auto ordH = MakeH(0x04010003u, ordAsm.id, "调", true);
        ordH.code.statements = callWithFlags(0x04010001u, 0xFFFEu, 0x0010u, {});
        clsProg.handlers = {baseM, subM, ordH};

        auto idMap = std::make_shared<easyc::program::IdMap>();
        idMap->Add(0x04010001u, 0x04010001u);
        clsProg.handlerIdMaps.emplace(subM.id, idMap);
        clsProg.handlerIdMaps.emplace(ordH.id, idMap);

        const auto matSub = easyc::program::MaterializeHandlerReferences(clsProg, clsProg.handlers[1], /*imported=*/true);
        const auto matOrd = easyc::program::MaterializeHandlerReferences(clsProg, clsProg.handlers[2], /*imported=*/true);
        CHECK(matSub.has_value() && matOrd.has_value());
        if (matSub && matOrd) {
            const auto* outSub = clsProg.FindHandler(subM.id);
            const auto* outOrd = clsProg.FindHandler(ordH.id);
            CHECK(outSub != nullptr && outSub->code.statements.size() >= 9u);
            CHECK(outOrd != nullptr && outOrd->code.statements.size() >= 9u);
            if (outSub && outSub->code.statements.size() >= 9u) {
                const uint16_t subFlags = static_cast<uint16_t>(outSub->code.statements[7]) |
                                          (static_cast<uint16_t>(outSub->code.statements[8]) << 8u);
                CHECK((subFlags & 0x0010u) != 0u);
            }
            if (outOrd && outOrd->code.statements.size() >= 9u) {
                const uint16_t ordFlags = static_cast<uint16_t>(outOrd->code.statements[7]) |
                                          (static_cast<uint16_t>(outOrd->code.statements[8]) << 8u);
                CHECK((ordFlags & 0x0010u) == 0u);
            }
        }
    }
}

}  // namespace

int main() {
    TestSignatureAnalysis();
    TestIdMapAndMaterialize();
    TestFullMergeAndSemantics();
    TestStrippedClassRemarkAndMaskedImplicitThis();
    std::cout << (g_failures == 0 ? "PASS" : "FAIL") << ": " << (g_checks - g_failures) << '/'
              << g_checks << " checks\n";
    return g_failures == 0 ? 0 : 1;
}
