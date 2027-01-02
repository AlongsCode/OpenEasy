// 待编译语句恢复、命名空间限定、全平台页面事件与 Win32 隐式窗体/字体解析测试

#include "driver/library_metadata.hpp"
#include "driver/restore_statements.hpp"
#include "driver/saved_statement.hpp"
#include "driver/universal_events.hpp"
#include "easyc/util/reader.hpp"
#include <iostream>
#include <stdexcept>

int main() {
    using namespace easyc;
    namespace abi = edk::abi;

    // 1. 库槽位限定、Win32/AlGUI 歧义消解、模块/程序集限定与隐藏命令拒绝
    program::ProgramModel model;
    model.libraries.resize(4);
    model.libraries[2].file = "alpha.fne";
    model.libraries[3].file = "beta";
    abi::cmd_info cmd{};
    cmd.m_szName = "载入"; cmd.m_shtCategory = 1;
    abi::lib_info lib{};
    lib.m_nLanguage = abi::lang::utf8; lib.m_nCmdCount = 1; lib.m_pBeginCmdInfo = &cmd;
    std::vector<const abi::lib_info*> libs{nullptr, nullptr, &lib, &lib};
    const program::Handler entry{};
    project::TargetAvailability target;
    eobjparse::universal::Scope scope;
    auto compile = [&](std::string_view src) {
        return codegen::CompileSavedStatement(model, entry, {}, libs, src, text::Charset::Utf8,
                                              0x6a, 0x40, {{0x04000002, "文档模块"}}, target, scope.locals);
    };
    auto rejected = [&](std::string_view src) {
        try { compile(src); } catch (const std::runtime_error&) { return true; } return false;
    };
    if (!rejected("载入 ()") || !rejected("missing::载入 ()")) return 1;
    if (ReadU16At(compile("alpha::载入 ()"), 5) != 2 || ReadU16At(compile("BETA::载入 ()"), 5) != 3) return 2;

    auto win = lib; win.m_szGuid = abi::kWin32LibraryGuid; libs[2] = &win;
    lib.m_szGuid = abi::kAlGuiLibraryGuid;
    if (ReadU16At(compile("载入 ()"), 5) != 2) return 3;
    target.universal = true;
    if (ReadU16At(compile("载入 ()"), 5) != 3) return 4;
    cmd.m_szName = "提示";
    if (!rejected("提示 ()") || ReadU16At(compile("alpha::提示 ()"), 5) != 2) return 5;
    abi::lib_data_type_info ctrl{}; ctrl.m_dwState = abi::DataTypeState::WindowUnit;
    win.m_nDataTypeCount = 1; win.m_pDataType = &ctrl;
    auto typed = cmd; typed.m_dtRetValType = 1; win.m_pBeginCmdInfo = &typed;
    if (ReadU16At(compile("提示 ()"), 5) != 3) return 6;

    cmd.m_szName = "载入"; lib.m_szGuid = nullptr; target.universal = false; libs[2] = nullptr;
    auto& modAsm = model.assemblies.emplace_back(); modAsm.id = 0x09000001; modAsm.name = "工具集";
    auto& handler = model.handlers.emplace_back();
    handler.name = "载入"; handler.assembly = modAsm.id; handler.id = 0x04000002; handler.flags = 8;
    const auto qualified = compile("文档模块::载入 ()");
    if (!rejected("载入 ()") || ReadU16At(qualified, 5) != 0xfffe || ReadU32At(qualified, 1) != handler.id) return 7;
    if (!rejected("工具集::载入 ()")) return 8;
    handler.id = 0x04000003;
    if (ReadU32At(compile("工具集::载入 ()"), 1) != handler.id) return 9;
    handler.flags = 0;
    // 同工程普通程序集的非公开子程序允许使用 程序集名::子程序 限定调用；导入模块的非公开子程序必须拒绝。
    if (ReadU32At(compile("工具集::载入 ()"), 1) != handler.id) return 10;
    handler.id = 0x04000002;
    if (!rejected("文档模块::载入 ()")) return 10;
    // 同程序集内非导入子程序调用优先于同名支持库命令（与 IDE 语句环境一致）。
    {
        program::Handler sameAsmCaller{};
        sameAsmCaller.assembly = modAsm.id;
        handler.id = 0x04000003;
        const auto sameCall = codegen::CompileSavedStatement(
            model, sameAsmCaller, {}, libs, "载入 ()", text::Charset::Utf8,
            0x6a, 0x40, {}, target, scope.locals);
        if (ReadU16At(sameCall, 5) != 0xfffe || ReadU32At(sameCall, 1) != handler.id) return 10;
    }
    handler.flags = 8; handler.id = 0x04000002;
    cmd.m_wState = abi::CommandState::Hidden;
    if (!rejected("beta::载入 ()")) return 11;

    // 2. RestoreSavedStatements 保持非顺序调用表与 SourceIndex 映射
    auto& code = handler.code;
    code.statements = qualified;
    const u32 sz = static_cast<u32>(qualified.size());
    constexpr char srcRow[] = "文档模块::载入 ()";
    const u16 pending = 0x40; const u32 len = sizeof(srcRow);
    code.statements.append(qualified.data(), 7);
    code.statements.append(&pending, 2);
    code.statements.append(&len, 4);
    code.statements.append(srcRow, len);
    code.statements.append(qualified.data() + 13, sz - 13);
    const u32 third = static_cast<u32>(code.statements.size());
    code.statements.append(qualified.data(), sz);
    code.offsets = {0, sz, third};
    const u32 refs[] = {third, 0};
    code.callReferences.append(refs, sizeof(refs));
    program::SourceIndex sources;
    sources.handlers[handler.id].passes = {{{0, 37}}, {{sz, 0}}};
    codegen::RestoreSavedStatements(model, {}, libs, text::Charset::Utf8, {{handler.id, "文档模块"}}, {}, &sources);
    const auto& offs = sources.handlers[handler.id];
    if (offs.original(0) || offs.original(sz) != 37 || offs.original(2 * sz) != 37 + third - sz) return 12;
    if (code.callReferences.size() != 12 || ReadU32At(code.callReferences, 0) != 2 * sz ||
        ReadU32At(code.callReferences, 4) != 0 || ReadU32At(code.callReferences, 8) != sz) return 13;

    // 3. Win32 槽位迁移：eGrid 的字体/打印机绝对类型号仅在副本中重映射，不修改原元数据
    model.libraries[3].guid = abi::kWin32LibraryGuid;
    if (codegen::Win32Slot(model)) return 14;
    model.libraries[0].guid = abi::kErtLibraryGuid;
    lib.m_szGuid = "0B4337DA651B4b619ACF61334A7E8B47";
    abi::arg_info args[2]{}; args[0].m_dtType = 0x20010004u; args[1].m_dtType = 0x00010003u;
    cmd.m_wState = abi::CommandState::None;
    cmd.m_nArgCount = 2; cmd.m_pBeginArgInfo = args; cmd.m_dtRetValType = 0x00010021u;
    auto copy = codegen::LibraryMetadata::forWin32(lib, codegen::Win32Slot(model));
    if (!copy || copy->info.m_pBeginCmdInfo->m_dtRetValType != 0x00040021u ||
        copy->info.m_pBeginCmdInfo->m_pBeginArgInfo[0].m_dtType != 0x20040004u ||
        cmd.m_dtRetValType != 0x00010021u) return 15;
    lib.m_szGuid = abi::kWin32LibraryGuid;
    if (codegen::LibraryMetadata::forWin32(lib, 3)) return 16;

    // 4. 全平台页面与窗口校验、prepareUniversalEvents 与初始页面循环检测
    target.universal = true; lib.m_szGuid = abi::kAlGuiLibraryGuid;
    abi::cmd_info nav[5]{};
    const std::pair<const char*, const char*> navNames[] = {
        {"进入页面", "PushPage"}, {"载入", "LoadWin"}, {nullptr, "RegisterDesign"},
        {nullptr, "BindTypedEvent"}, {nullptr, "RunUi"}};
    args[0].m_dtType = abi::sdt_text;
    for (std::size_t i = 0; i < 5; ++i) {
        nav[i].m_szName = navNames[i].first; nav[i].m_szEgName = navNames[i].second;
        nav[i].m_shtCategory = 1; nav[i].m_nArgCount = 1; nav[i].m_pBeginArgInfo = args; nav[i].m_dtRetValType = abi::sdt_bool;
    }
    lib.m_nCmdCount = 5; lib.m_pBeginCmdInfo = nav;
    scope = {{}, {{"窗口1", 0x52000001}, {"详情页", 0x52000002, 0, 0, 0, true}}, 0};
    if (ReadU32At(compile("进入页面 (详情页)"), 1) != 0 || ReadU32At(compile("beta::载入 (窗口1)"), 1) != 1 ||
        !rejected("进入页面 (窗口1)") || !rejected("beta::载入 (详情页)")) return 17;

    program::ProgramModel app;
    eobjparse::sections::ProgramResource resource;
    resource.constants.emplace_back().id = 0x18000000;
    resource.constants.back().decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
    for (u32 i = 0; i < 2; ++i) {
        auto& owner = app.assemblies.emplace_back();
        auto& form = resource.forms.emplace_back();
        owner.owner = form.id = 0x52000001 + i;
        owner.id = form.record.assemblyId = 0x19000001 + i;
        form.name = i ? "详情页" : "窗口1";
        form.units.emplace_back().id = 0x16000001 + i;
        auto& layout = resource.constants.emplace_back();
        layout.id = 0x18000001 + i;
        layout.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
        layout.decodedValue.text = i ? R"({"window":{}})" : R"({"window":{"initialPage":"详情页"}})";
        eobjparse::universal::set_resources(form, layout.id, 0x18000000, i != 0);
    }
    auto& veto = app.handlers.emplace_back();
    veto.id = 0x04000001; veto.assembly = app.assemblies.back().id; veto.name = "_详情页_可否离开";
    auto fails = [&](u32 root, std::string_view reason) {
        try { codegen::prepareUniversalEvents(app, resource, root, text::Charset::Utf8, libs); }
        catch (const std::runtime_error& e) { return std::string_view(e.what()).contains(reason); }
        return false;
    };
    const u32 mainForm = resource.forms.front().id;
    if (!fails(resource.forms.back().id, "是页面") || !fails(mainForm, "返回逻辑型")) return 18;
    veto.resultType = abi::sdt_bool;
    resource.constants[1].decodedValue.text = R"({"window":{"initialPage":"窗口1"}})";
    if (!fails(mainForm, "初始页面")) return 19;
    resource.constants[1].decodedValue.text = R"({"window":{"initialPage":"详情页"}})";
    codegen::prepareUniversalEvents(app, resource, mainForm, text::Charset::Utf8, libs);
    const auto rows = program::DecodeStatementStream(app.handlers.back().code.statements, text::Charset::Utf8);
    if (!resource.constants.back().decodedValue.text.contains(R"("page":true)") ||
        !rows || rows->size() != 3 || rows->at(1).arguments[1].text != std::string("can-leave") + '\0') return 20;

    eobjparse::universal::InitialPages initial;
    initial.link("目录", "列表"); initial.link("列表", "详情");
    if (initial.cycle("详情", "目录") != "初始页面循环引用：详情 → 目录 → 列表 → 详情" ||
        !initial.cycle("推荐", "详情").empty()) return 21;

    // 5. 经典 Win32 隐式窗体接收者、菜单链与第三方控件字体子成员解析
    program::ProgramModel wm;
    wm.libraries.resize(3);
    wm.libraries[0].guid = abi::kErtLibraryGuid;
    wm.libraries[1].guid = abi::kWin32LibraryGuid;
    wm.libraries[2].guid = "0b4337da651b4b619acf61334a7e8b47";
    abi::arg_info aArgs[2]{}; aArgs[0].m_dtType = aArgs[1].m_dtType = abi::sdt_all;
    abi::cmd_info ertAssign{}; ertAssign.m_szName = "赋值"; ertAssign.m_wReserved = u16(command::ReservedCode::Assign);
    ertAssign.m_nArgCount = 2; ertAssign.m_pBeginArgInfo = aArgs;
    abi::lib_data_type_info ertPh[5]{}; for (auto& t : ertPh) t.m_dwState = abi::DataTypeState::Error;
    abi::lib_info ertLib{}; ertLib.m_szGuid = abi::kErtLibraryGuid; ertLib.m_nLanguage = abi::lang::utf8;
    ertLib.m_nCmdCount = 1; ertLib.m_pBeginCmdInfo = &ertAssign; ertLib.m_nDataTypeCount = 5; ertLib.m_pDataType = ertPh;

    int mIdx = 0;
    abi::cmd_info wMethod{}; wMethod.m_szName = "取窗口句柄"; wMethod.m_shtCategory = -1; wMethod.m_dtRetValType = abi::sdt_int_ptr;
    abi::unit_property titleProp{}; titleProp.m_szName = "标题"; titleProp.m_shtType = abi::PropertyKind::Text;
    abi::lib_data_type_element fontEls[2]{};
    fontEls[0].m_szName = "字体名称"; fontEls[0].m_dtType = abi::sdt_text;
    fontEls[1].m_szName = "字体大小"; fontEls[1].m_dtType = abi::sdt_int;
    abi::lib_data_type_info wTypes[4]{};
    wTypes[0].m_szName = "窗口"; wTypes[0].m_nCmdCount = 1; wTypes[0].m_pnCmdsIndex = &mIdx;
    wTypes[0].m_dwState = abi::DataTypeState::WindowUnit; wTypes[0].m_nPropertyCount = 1; wTypes[0].m_pPropertyBegin = &titleProp;
    wTypes[2].m_szName = "菜单"; wTypes[2].m_dwState = abi::DataTypeState::WindowUnit;
    wTypes[2].m_nPropertyCount = 1; wTypes[2].m_pPropertyBegin = &titleProp;
    wTypes[3].m_szName = "字体"; wTypes[3].m_szEgName = "font"; wTypes[3].m_nElementCount = 2; wTypes[3].m_pElementBegin = fontEls;
    abi::lib_info wLib{}; wLib.m_szGuid = abi::kWin32LibraryGuid; wLib.m_nLanguage = abi::lang::utf8;
    wLib.m_nCmdCount = 1; wLib.m_pBeginCmdInfo = &wMethod; wLib.m_nDataTypeCount = 4; wLib.m_pDataType = wTypes;

    abi::unit_property gridProp{}; gridProp.m_szName = "字体"; gridProp.m_shtType = abi::PropertyKind::Font;
    abi::lib_data_type_info gridType{}; gridType.m_szName = "高级表格"; gridType.m_dwState = abi::DataTypeState::WindowUnit;
    gridType.m_nPropertyCount = 1; gridType.m_pPropertyBegin = &gridProp;
    abi::lib_info gridLib{}; gridLib.m_szGuid = wm.libraries[2].guid.c_str(); gridLib.m_nLanguage = abi::lang::utf8;
    gridLib.m_nDataTypeCount = 1; gridLib.m_pDataType = &gridType;

    auto& wa = wm.assemblies.emplace_back(); wa.id = 0x19000001u; wa.owner = 0x52000001u;
    auto& wh = wm.handlers.emplace_back(); wh.id = 0x04000010u; wh.assembly = wa.id;
    wh.localVariables.push_back({.id = 0x05000001u, .type = abi::sdt_text, .name = "s"});
    eobjparse::sections::ProgramResource wr;
    auto& wf = wr.forms.emplace_back(); wf.id = 0x52000001u; wf.name = "_启动窗口"; wf.record.assemblyId = wa.id;
    wf.units.push_back({.id = 0x06000001u, .dataType = 0x00020001u, .name = "_启动窗口"});
    wf.units.push_back({.id = 0x16000002u, .dataType = 0x00030001u, .name = "表格1"});
    auto& fm = wf.menus.emplace_back(); fm.id = 0x26000001u; fm.name = "菜单1"; fm.dataType = 0x00020003u;

    std::vector<const abi::lib_info*> wLibs{&ertLib, &wLib, &gridLib};
    project::TargetAvailability wt;
    auto cw = [&](std::string_view src) {
        return codegen::CompileSavedStatement(wm, wm.handlers.front(), wr, wLibs, src, text::Charset::Utf8, 0x6a, 0x40, {}, wt, {});
    };
    const auto imp = cw("取窗口句柄 ()");
    if (ReadU16At(imp, 5) != 1 || ReadU32At(imp, 1) != 0 || imp[17] != 0x36) return 22;
    const auto exp = cw("_启动窗口.取窗口句柄 ()");
    if (ReadU16At(exp, 5) != 1 || ReadU32At(exp, 1) != 0) return 23;
    auto decT = program::DecodeStatementStream(cw("s ＝ _启动窗口.标题"), text::Charset::Utf8);
    auto decM = program::DecodeStatementStream(cw("s ＝ _启动窗口.菜单1.标题"), text::Charset::Utf8);
    auto decF = program::DecodeStatementStream(cw("s ＝ 表格1.字体.字体名称"), text::Charset::Utf8);
    if (!decT || decT->front().arguments[1].accessors.front().owner != 0x00020001u) return 24;
    if (!decM || decM->front().arguments[1].accessors.size() != 2 ||
        decM->front().arguments[1].accessors[0].id != fm.id) return 25;
    if (!decF || decF->front().arguments[1].accessors.size() != 2 ||
        decF->front().arguments[1].accessors[1].owner != 0x00020004u) return 26;

    // 6. 跨窗口程序集取子程序地址 (&DownCallback)、spec 隐藏兼容命令 (spec::延迟) 与中文错误提示
    {
        auto& wa2 = wm.assemblies.emplace_back(); wa2.id = 0x19000002u; wa2.owner = 0x52000002u; wa2.name = "窗口程序集_下载";
        auto& cb = wm.handlers.emplace_back(); cb.id = 0x04000020u; cb.assembly = wa2.id; cb.name = "DownCallback";
        const u32 cbId = cb.id;
        auto& passAddr = wm.handlers.emplace_back(); passAddr.id = 0x04000021u; passAddr.assembly = wa2.id; passAddr.name = "下载文件";
        passAddr.argumentVariables.push_back({.id = 0x05000010u, .type = abi::sdt_sub_ptr, .name = "回调"});
        auto decAddr = program::DecodeStatementStream(cw("下载文件 (&DownCallback)"), text::Charset::Utf8);
        if (!decAddr || decAddr->empty() || decAddr->front().arguments.empty() ||
            decAddr->front().arguments[0].id != cbId) return 27;

        // spec 的隐藏兼容命令在显式写 spec::延迟 时允许解析，不带限定时不参与未限定解析
        abi::cmd_info specWait{}; specWait.m_szName = "延迟"; specWait.m_shtCategory = 1;
        specWait.m_wState = abi::CommandState::Hidden;
        abi::lib_info specLib{}; specLib.m_szGuid = "A512548E76954B6E92C21055517615B0";
        specLib.m_nLanguage = abi::lang::utf8; specLib.m_nCmdCount = 1; specLib.m_pBeginCmdInfo = &specWait;
        wm.libraries.push_back({.file = "spec", .guid = "A512548E76954B6E92C21055517615B0"});
        wLibs.push_back(&specLib);
        const auto sp = cw("spec::延迟 ()");
        if (ReadU16At(sp, 5) != 3 || ReadU32At(sp, 1) != 0) return 28;
        bool unqualifiedRejected = false;
        try { (void)cw("延迟 ()"); } catch (const std::runtime_error& e) {
            const std::string_view msg(e.what());
            unqualifiedRejected = msg.contains("找不到") && !msg.contains("cannot compile saved statement");
        }
        if (!unqualifiedRejected) return 29;
        bool missingAddrCn = false;
        try { (void)cw("下载文件 (&不存在的回调)"); } catch (const std::runtime_error& e) {
            const std::string_view msg(e.what());
            missingAddrCn = msg.contains("找不到子程序") && msg.contains("不存在的回调") && msg.contains("错误 27");
        }
        if (!missingAddrCn) return 30;
    }

    std::cout << "saved_statement_tests PASS\n";
}
