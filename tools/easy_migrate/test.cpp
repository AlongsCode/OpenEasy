#include "migration.hpp"
#include "ez_export.hpp"
#include "easy_lang/ez_compiler.hpp"
#include "easy_lang/ez_project.hpp"
#include "easy_lang/ui_dsl.hpp"
#include "easy_libmeta/meta_json_io.hpp"
#include "edk/form_layout.hpp"
#include <edk/lib_package.hpp>
#include "eobjparse/universal_controls.hpp"
#include "ide_core/ide_designer_ops.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_window_types.hpp"
#include "eobjparse/binary_io.hpp"
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

using namespace migrate;

namespace {

#define REQ(cond, msg) do { if (!(cond)) return std::unexpected(msg); } while (0)

edk::bytes make_var_ref(u32 id, const std::vector<std::pair<u32, u32>>& members = {}) {
    eobjparse::ByteWriter w;
    w.U8(prog::TokenByte(prog::Token::VariableReference));
    w.U8(prog::TokenByte(prog::Token::ReferenceBegin));
    w.U32(id);
    for (const auto& [member_id, owner] : members) {
        w.U8(prog::TokenByte(prog::Token::MemberAccess));
        w.U32(member_id);
        w.U32(owner);
    }
    w.U8(prog::TokenByte(prog::Token::ReferenceEnd));
    return w.buffer;
}

edk::bytes make_text_arg(std::string_view text) {
    eobjparse::ByteWriter w;
    w.U8(prog::TokenByte(prog::Token::TextLiteral));
    w.U32(static_cast<u32>(text.size()));
    w.Raw(text.data(), text.size());
    return w.buffer;
}

edk::bytes make_number_arg(double value) {
    eobjparse::ByteWriter w;
    w.U8(prog::TokenByte(prog::Token::NumberLiteral));
    u8 raw[sizeof(double)]{};
    std::memcpy(raw, &value, sizeof(double));
    w.Raw(raw, sizeof(raw));
    return w.buffer;
}

edk::bytes make_token_u32_arg(prog::Token tok, u32 id) {
    eobjparse::ByteWriter w;
    w.U8(prog::TokenByte(tok));
    w.U32(id);
    return w.buffer;
}

edk::bytes make_call(bool expr, u32 cmd, u16 slot, const edk::bytes& recv,
                     const std::vector<edk::bytes>& args, u16 flags = 0u) {
    eobjparse::ByteWriter w;
    w.U8(prog::TokenByte(expr ? prog::Token::CallExpression : prog::Token::CallStatement));
    w.U32(cmd);
    w.U16(slot);
    w.U16(flags);
    w.U32(0);
    w.U32(0);
    if (recv.empty()) w.U8(prog::TokenByte(prog::Token::NoCallTarget));
    else w.Raw(recv.data(), recv.size());
    for (const auto& a : args) w.Raw(a.data(), a.size());
    w.U8(prog::TokenByte(prog::Token::ArgumentsEnd));
    return w.buffer;
}

edk::bytes make_call_stmt(u32 cmd, u16 slot, const std::vector<edk::bytes>& args, u16 flags = 0u) {
    return make_call(false, cmd, slot, {}, args, flags);
}

edk::bytes make_recv_chain(u32 var_id, const std::vector<std::pair<u32, u32>>& members = {}) {
    eobjparse::ByteWriter w;
    w.U8(prog::TokenByte(prog::Token::ReferenceBegin));
    w.U32(var_id);
    for (const auto& [m, o] : members) {
        w.U8(prog::TokenByte(prog::Token::MemberAccess));
        w.U32(m);
        w.U32(o);
    }
    w.U8(prog::TokenByte(prog::Token::ReferenceEnd));
    return w.buffer;
}

edk::bytes join_stmts(const std::vector<edk::bytes>& list, std::vector<u32>* offsets_out = nullptr) {
    eobjparse::ByteWriter w;
    if (offsets_out) offsets_out->clear();
    for (const auto& s : list) {
        if (offsets_out) offsets_out->push_back(static_cast<u32>(w.buffer.size()));
        w.Raw(s.data(), s.size());
    }
    return w.buffer;
}

std::string_view first_issue_msg(const Report& rep) {
    auto* first = yyjson_mut_arr_get_first(rep.issues);
    auto* msg = first ? yyjson_mut_obj_get(first, "message") : nullptr;
    return (msg && yyjson_mut_get_str(msg)) ? std::string_view(yyjson_mut_get_str(msg)) : std::string_view{};
}

sec::Variable make_var(u32 id, u32 type, std::string name) {
    sec::Variable v{};
    v.id = id;
    v.type = type;
    v.name = std::move(name);
    v.decoded = true;
    return v;
}

sec::DllCommand make_dll(u32 id, std::string name, u32 ret_type,
                         std::vector<sec::Variable> params, u32 flags = 0u) {
    sec::DllCommand d{};
    d.id = id;
    d.flags = flags;
    d.returnType = ret_type;
    d.name = std::move(name);
    d.library = "demo.dll";
    d.api = d.name;
    d.parameterCount = static_cast<u32>(params.size());
    d.parameterList = std::move(params);
    return d;
}

sec::Handler make_handler(u32 id, u32 asm_id, std::string name, edk::bytes stmts = {},
                          std::vector<u32> offs = {}, u32 flags = 0u, u32 ret = 0u) {
    sec::Handler h{};
    h.id = id;
    h.assembly = asm_id;
    h.flags = flags;
    h.resultType = ret;
    h.name = std::move(name);
    h.code.statements = std::move(stmts);
    h.code.offsets = std::move(offs);
    return h;
}

sec::LibraryDescriptor make_lib(std::string file, std::string guid, std::string name = {},
                                bool well_formed = false, u32 major = 0, u32 minor = 0) {
    sec::LibraryDescriptor d{};
    d.file = std::move(file);
    d.guid = std::move(guid);
    d.name = std::move(name);
    d.wellFormed = well_formed;
    d.major = major;
    d.minor = minor;
    return d;
}

sec::DataType make_dt(u32 id, std::string name, std::vector<sec::Variable> members, u32 flags = 0u) {
    sec::DataType dt{};
    dt.id = id;
    dt.flags = flags;
    dt.name = std::move(name);
    dt.memberCount = static_cast<u32>(members.size());
    dt.memberList = std::move(members);
    return dt;
}

sec::Assembly make_asm(u32 id, std::string name, std::vector<u32> members = {}, u32 owner = 0u,
                       u32 base_cls = 0u, std::vector<sec::Variable> vars = {}) {
    sec::Assembly a{};
    a.id = id;
    a.owner = owner;
    a.baseClass = base_cls;
    a.name = std::move(name);
    a.members = std::move(members);
    a.variableCount = static_cast<u32>(vars.size());
    a.variableList = std::move(vars);
    return a;
}

sec::ResourceConstant make_const(u32 id, edk::ids::ResourceKind kind, u32 type, std::string name,
                                 sec::ConstantValue::Kind vkind, std::string text, edk::bytes bin = {}) {
    sec::ResourceConstant c{};
    c.id = id;
    c.kind = kind;
    c.type = type;
    c.name = std::move(name);
    c.decodedValue.kind = vkind;
    c.decodedValue.text = std::move(text);
    c.decodedValue.binary = std::move(bin);
    c.complete = true;
    return c;
}

std::pair<Environment, Environment> build_envs(u32 target_cmd_arg_type, bool include_target_cmd, bool include_ext_lib) {
    Environment old_env, target_env;
    old_env.libraries.push_back({.guid = edk::abi::kCoreLibraryGuid, .file = "krnln"});
    target_env.libraries.push_back({.guid = edk::abi::kErtLibraryGuid, .file = "ert"});
    if (include_ext_lib) {
        sec::LibraryDescriptor ext{.guid = "11111111222233334444555566667777", .file = "extlib"};
        old_env.libraries.push_back(ext);
        target_env.libraries.push_back(ext);
    }
    target_env.libraries.push_back({.guid = edk::abi::kWin32LibraryGuid, .file = "win32"});
    const u16 win32_slot = static_cast<u16>(target_env.libraries.size() - 1);
    const u32 win32_hi = static_cast<u32>(win32_slot + 1) << 16;

    core::SdkTypeMeta old_win{0x10001u, 0, 0, false, true, false, "窗口", "Window"};
    old_win.properties.push_back({0x10001u, 1u, edk::abi::sdt_text, 0,
                                  static_cast<int16_t>(edk::abi::PropertyKind::Text), false, 0, 0, "", "", {}, "标题", "Title"});
    core::SdkTypeMeta old_menu{0x10003u, 0, 0, false, true, false, "菜单", "Menu"};
    core::SdkTypeMeta old_font{0x10004u, 0, 0, false, false, false, "字体", "font"};
    core::SdkTypeMeta old_btn{0x1000Bu, 0, 0, false, true, false, "按钮", "Button"};

    core::SdkCommandMeta old_assign{.library_slot = 0, .command_id = 0, .category = 1, .name = "测试命令",
                                    .return_type = 0, .arg_count = 2,
                                    .args = {{edk::abi::sdt_all, 0, "a"}, {edk::abi::sdt_all, 0, "b"}}};
    core::SdkCommandMeta old_set_font{.library_slot = 0, .command_id = 1, .category = 1, .name = "设置字体",
                                      .return_type = 0, .arg_count = 1, .args = {{0x10004u, 0, "f"}}};
    core::SdkCommandMeta old_only{.library_slot = 0, .command_id = 2, .category = 1, .name = "已移除命令",
                                  .return_type = 0, .arg_count = 1, .args = {{edk::abi::sdt_int, 0, "x"}}};

    old_env.sdk.replace_library_metadata(0, {old_assign, old_set_font, old_only},
                                         {old_win, old_menu, old_font, old_btn}, {},
                                         {.slot = 0, .guid = edk::abi::kCoreLibraryGuid});

    core::SdkTypeMeta ert_ph{0x10004u, 0, edk::abi::Raw(edk::abi::DataTypeState::Error), false, false, true, "", ""};
    target_env.sdk.replace_library_metadata(0, {old_assign}, {ert_ph}, {},
                                            {.slot = 0, .guid = edk::abi::kErtLibraryGuid});

    core::SdkTypeMeta new_win{win32_hi | 1u, win32_slot, 0, false, true, false, "窗口", "Window"};
    new_win.properties.push_back({win32_hi | 1u, 1u, edk::abi::sdt_text, 0,
                                  static_cast<int16_t>(edk::abi::PropertyKind::Text), false, 0, 0, "", "", {}, "标题", "Title"});
    core::SdkTypeMeta new_menu{win32_hi | 3u, win32_slot, 0, false, true, false, "菜单", "Menu"};
    core::SdkTypeMeta new_font{win32_hi | 4u, win32_slot, 0, false, false, false, "字体", "font"};
    core::SdkTypeMeta new_btn{win32_hi | 0xBu, win32_slot, 0, false, true, false, "按钮", "Button"};
    std::vector<core::SdkCommandMeta> win_cmds;
    if (include_target_cmd) {
        auto c = old_set_font;
        c.library_slot = win32_slot;
        c.command_id = 10;
        c.args[0].type = target_cmd_arg_type;
        win_cmds.push_back(std::move(c));
    }
    target_env.sdk.replace_library_metadata(win32_slot, std::move(win_cmds),
                                            {new_win, new_menu, new_font, new_btn}, {},
                                            {.slot = win32_slot, .guid = edk::abi::kWin32LibraryGuid});
    return {std::move(old_env), std::move(target_env)};
}

Project build_project(const edk::bytes& stmt, bool include_ext_lib, std::vector<u32> offsets = {0}) {
    Project p;
    p.systemInfo.charset = eobjparse::text::Charset::Utf8;
    p.program.libraries.push_back({.guid = edk::abi::kCoreLibraryGuid, .file = "krnln"});
    if (include_ext_lib) p.program.libraries.push_back({.guid = "11111111222233334444555566667777", .file = "extlib"});
    auto& asm0 = p.program.assemblies.emplace_back();
    asm0.id = 0x09000001u;
    asm0.name = "程序集1";
    asm0.members = {0x04000001u};
    auto& h = p.program.handlers.emplace_back();
    h.id = 0x04000001u;
    h.assembly = asm0.id;
    h.name = "测试子程序";
    h.localVariables.push_back(make_var(0x05000001u, edk::abi::sdt_int, "x"));
    h.code.statements = stmt;
    h.code.offsets = std::move(offsets);

    auto& form2 = p.resource.forms.emplace_back();
    form2.id = 0x52000002u;
    form2.name = "窗口2";
    form2.units.push_back({.id = 0x16000001u, .dataType = 0x10001u, .name = "窗口2"});
    form2.units.push_back({.id = 0x16000002u, .dataType = 0x1000Bu, .name = "按钮1"});
    form2.menus.push_back({.id = 0x26000001u, .dataType = 0x10003u, .name = "菜单1"});
    p.lostProgram.SetSavedName(0x05009999u, "悬空变量");
    return p;
}

Result run_unit_tests() {
    // 1. same_type 回归：字体不可误绑到整数或按钮，可绑到 ERT 占位符
    {
        const auto stmt = make_call_stmt(1, 0, {make_var_ref(0x05000001u)});
        for (u32 bad_type : {edk::abi::sdt_int, 0x2000Bu}) {
            auto [old_env, target_env] = build_envs(bad_type, true, false);
            auto proj = build_project(stmt, false);
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep), "same_type 不应中断");
            REQ(rep.needs_repair && rep.pending == 1 && yyjson_mut_arr_size(rep.issues) == 1, "应降级为修复");
            REQ(first_issue_msg(rep).contains("目标命令签名已变"), "缺少签名变更诊断");
            const auto dec = prog::DecodeStatements(proj.program.handlers.front().code.statements, proj.Charset());
            REQ(dec && dec->size() == 1 && (dec->front().flags & 0x40u), "未输出待编译文本");
        }
        auto [old_env, target_env] = build_envs(0x10004u, true, false);
        auto proj = build_project(stmt, false);
        Report rep;
        REQ(restore_statements(proj, old_env, &target_env, rep) && rep.pending == 0 && !rep.needs_repair, "ERT 占位符应无损绑定");
    }

    // 2. 跨窗体子控件、菜单与属性重写
    {
        std::vector<u32> offs;
        const auto stream = join_stmts({
            make_call_stmt(0, 0, {make_var_ref(0x52000002u, {{0x16000002u, 0x52000002u}}),
                                  make_var_ref(0x52000002u, {{0x26000001u, 0x52000002u}})}),
            make_call_stmt(0, 0, {make_var_ref(0x52000002u, {{1u, 0x52000002u}}), make_var_ref(0x05000001u)}),
        }, &offs);
        auto [old_env, target_env] = build_envs(0x10004u, true, false);
        auto proj = build_project(stream, false, offs);
        Report rep;
        REQ(restore_statements(proj, old_env, &target_env, rep) && rep.pending == 0, "跨窗体成员恢复失败");
        const auto dec = prog::DecodeStatements(proj.program.handlers.front().code.statements, proj.Charset());
        REQ(dec && dec->size() == 2, "跨窗体语句解码失败");
        REQ(dec->at(0).arguments[0].accessors[0].id == 0x16000002u &&
            dec->at(0).arguments[1].accessors[0].id == 0x26000001u, "子控件/菜单 token 未保留");
        REQ(dec->at(1).arguments[0].accessors[0].owner == 0x20001u, "窗体属性未改写为 Win32 类型");
    }

    // 3. Pass 排序、double 精度、扩展库悬空变量、缺失命令不误报悬空引用
    {
        auto [old_env, target_env] = build_envs(0x10004u, false, true);
        auto ml_proj = build_project(make_call_stmt(0, 0, {make_text_arg("line1\nline2"), make_var_ref(0x05009999u)}), false);
        Report r1;
        REQ(!restore_statements(ml_proj, old_env, &target_env, r1), "多行文本在悬空变量前应失败");

        auto num_proj = build_project(make_call_stmt(0, 0, {make_number_arg(0.1234567890123456), make_var_ref(0x05009999u)}), false);
        Report r2;
        REQ(restore_statements(num_proj, old_env, &target_env, r2), "double 在悬空变量前失败");
        auto dec2 = prog::DecodeStatements(num_proj.program.handlers.front().code.statements, num_proj.Charset());
        REQ(dec2 && dec2->front().firstText.find("0.1234567890123456") != std::string::npos, "double 精度丢失");

        auto ext_proj = build_project(make_call_stmt(99, 1, {make_var_ref(0x05009999u)}), true);
        Report r3;
        REQ(restore_statements(ext_proj, old_env, &target_env, r3) && r3.needs_repair && r3.pending == 1, "扩展调用悬空变量未降级");
        auto dec3 = prog::DecodeStatements(ext_proj.program.handlers.front().code.statements, ext_proj.Charset());
        REQ(dec3 && (dec3->front().flags & 0x40u) && dec3->front().firstText.find("悬空变量") != std::string::npos, "未输出悬空变量文本");

        auto miss_proj = build_project(make_call_stmt(2, 0, {make_var_ref(0x05000001u)}), false);
        Report r4;
        REQ(restore_statements(miss_proj, old_env, &target_env, r4) && r4.pending == 1 && yyjson_mut_arr_size(r4.issues) == 1, "缺失命令降级异常");
        REQ(!first_issue_msg(r4).contains("悬空引用"), "缺失命令误报悬空引用");
    }

    // 4. 可丢失程序段（savedNames）重连、Rule 3 消歧、注释/缺失/损坏边界
    {
        constexpr u32 kOldSub = 0x04020220u, kNewSub = 0x04023A3Fu, kOldCls = 0x49020438u, kNewCls = 0x49023C10u;
        constexpr u32 kOldMethod = 0x0401FB5Eu, kNewMethod = 0x04023C11u, kOldDll = 0x0A020100u, kNewDll = 0x0A023C01u;
        constexpr u32 kOldGlobal = 0x05020100u, kNewGlobal = 0x05023C01u, kOldConst = 0x08020100u, kNewConst = 0x08023C01u;
        constexpr u32 kLocalBmp = 0x25000010u;

        std::vector<u32> offs;
        const auto stream = join_stmts({
            make_call_stmt(kOldSub, prog::CallLibrary::kUserSubprogram, {make_var_ref(kOldGlobal), make_token_u32_arg(prog::Token::ProjectConstant, kOldConst)}),
            make_call_stmt(0, 0, {make_call(true, kOldMethod, prog::CallLibrary::kUserSubprogram, make_recv_chain(kLocalBmp), {}),
                                  make_token_u32_arg(prog::Token::SubprogramAddress, kOldSub)}),
            make_call_stmt(kOldDll, prog::CallLibrary::kDllCommand, {make_var_ref(0x05000001u)}),
            make_call_stmt(0, 0, {make_var_ref(0x05009999u), make_var_ref(0x05000001u)}, 0x20u),
        }, &offs);

        auto [old_env, target_env] = build_envs(0x10004u, true, false);
        auto proj = build_project(stream, false, offs);
        proj.program.handlers.front().localVariables.push_back(make_var(kLocalBmp, kOldCls, "位图"));
        proj.program.assemblies.push_back({.id = 0x09023C60u, .name = "__HIDDEN_TEMP_MOD__", .members = {kNewSub}});
        proj.program.handlers.push_back({.id = kNewSub, .assembly = 0x09023C60u, .name = "图片_后台区域截图"});
        proj.program.assemblies.push_back({.id = kNewCls, .name = "类_位图操作", .members = {kNewMethod}});
        proj.program.handlers.push_back({.id = kNewMethod, .assembly = kNewCls, .name = "取某点颜色"});
        proj.program.dllCommands.push_back({.id = kNewDll, .name = "CloseHandle"});
        proj.program.globals.push_back(make_var(kNewGlobal, edk::abi::sdt_int, "全局状态"));
        proj.resource.constants.push_back({.id = kNewConst, .name = "常量A"});
        proj.lostProgram.SetSavedName(kOldSub, "图片_后台区域截图");
        proj.lostProgram.SetSavedName(kOldCls, "类_位图操作");
        proj.lostProgram.SetSavedName(kOldMethod, "取某点颜色");
        proj.lostProgram.SetSavedName(kOldDll, "CloseHandle");
        proj.lostProgram.SetSavedName(kOldGlobal, "全局状态");
        proj.lostProgram.SetSavedName(kOldConst, "常量A");

        Report rep;
        REQ(restore_statements(proj, old_env, &target_env, rep) && !rep.needs_repair && rep.pending == 1, "savedNames 重连失败");
        REQ(proj.program.handlers.front().localVariables.back().type == kNewCls, "类局部变量未重连");
        const auto dec = prog::DecodeStatements(proj.program.handlers.front().code.statements, proj.Charset());
        REQ(dec && dec->size() == 4 && dec->at(0).command == kNewSub && dec->at(0).arguments[0].id == kNewGlobal &&
            dec->at(0).arguments[1].id == kNewConst && dec->at(1).arguments[0].command == kNewMethod &&
            dec->at(1).arguments[1].id == kNewSub && dec->at(2).command == kNewDll && (dec->at(3).flags & 0x60u) == 0x60u,
            "重连后 ID 或注释待编译标记不符");

        // Rule 3：live ID、同程序集、全局唯一、歧义候选带 ::、显式接收者不抢自由函数
        constexpr u32 kLiveDup = 0x04020012u, kOtherDup = 0x04020011u, kStaleSame = 0x04129A48u;
        constexpr u32 kStaleUniq = 0x04129A50u, kUniq = 0x04020025u, kLocalWin = 0x04020022u;
        std::vector<u32> o3;
        const auto s3 = join_stmts({
            make_call_stmt(kLiveDup, prog::CallLibrary::kUserSubprogram, {}),
            make_call_stmt(kStaleSame, prog::CallLibrary::kUserSubprogram, {}),
            make_call_stmt(kStaleUniq, prog::CallLibrary::kUserSubprogram, {}),
        }, &o3);
        auto p3 = build_project(s3, false, o3);
        p3.lostProgram.SetSavedName(kStaleSame, "辅助");
        p3.lostProgram.SetSavedName(kStaleUniq, "uniqhelper");
        p3.program.assemblies.push_back({.id = 0x09020001u, .name = "程序集A"});
        p3.program.assemblies.push_back({.id = 0x09020002u, .name = "程序集B"});
        p3.program.handlers.push_back({.id = kOtherDup, .assembly = 0x09020001u, .flags = 8u, .name = "RGB到ARGB"});
        p3.program.handlers.push_back({.id = kLiveDup, .assembly = 0x09020002u, .name = "RGB到ARGB"});
        p3.program.handlers.push_back({.id = 0x04020021u, .assembly = 0x09020001u, .flags = 8u, .name = "辅助"});
        p3.program.handlers.push_back({.id = kLocalWin, .assembly = p3.program.assemblies.front().id, .name = "辅助"});
        p3.program.handlers.push_back({.id = kUniq, .assembly = 0x09020001u, .flags = 8u, .name = "UniqHelper"});
        Report rep3;
        REQ(restore_statements(p3, old_env, &target_env, rep3) && !rep3.needs_repair && rep3.pending == 0, "Rule 3 唯一重连失败");
        const auto dec3 = prog::DecodeStatements(p3.program.handlers.front().code.statements, p3.Charset());
        REQ(dec3 && dec3->at(0).command == kLiveDup && dec3->at(1).command == kLocalWin && dec3->at(2).command == kUniq, "Rule 3 绑定目标错");

        // 歧义候选 + (需标记公开)
        auto amb_p = build_project(make_call_stmt(0x04129A47u, prog::CallLibrary::kUserSubprogram, {}), false);
        amb_p.lostProgram.SetSavedName(0x04129A47u, "rgb到argb");
        amb_p.program.assemblies.push_back({.id = 0x09020001u, .name = "程序集A"});
        amb_p.program.assemblies.push_back({.id = 0x09020002u, .name = "程序集B"});
        amb_p.program.handlers.push_back({.id = kOtherDup, .assembly = 0x09020001u, .flags = 8u, .name = "RGB到ARGB"});
        amb_p.program.handlers.push_back({.id = kLiveDup, .assembly = 0x09020002u, .flags = 0u, .name = "RGB到ARGB"});
        Report amb_rep;
        REQ(restore_statements(amb_p, old_env, &target_env, amb_rep) && amb_rep.needs_repair && amb_rep.pending == 1, "歧义子程序应降级");
        REQ(first_issue_msg(amb_rep).contains("程序集A::RGB到ARGB") &&
            first_issue_msg(amb_rep).contains("程序集B::RGB到ARGB(需标记公开)"), "歧义候选提示缺失");

        // 显式非类接收者不可误抢自由函数
        auto meth_p = build_project(make_call(false, 0x04129A49u, prog::CallLibrary::kUserSubprogram, make_recv_chain(0x05000001u), {}), false);
        meth_p.lostProgram.SetSavedName(0x04129A49u, "Penetrate");
        meth_p.program.handlers.push_back({.id = 0x04020031u, .assembly = meth_p.program.assemblies.front().id, .name = "Penetrate"});
        Report meth_rep;
        REQ(restore_statements(meth_p, old_env, &target_env, meth_rep) && meth_rep.needs_repair && meth_rep.pending == 1, "显式接收者误抢自由函数");

        // 无 savedNames 控件降级为 原符号_<id>；缺失常量/回调保留 #name/&name；注释缺失不报 repair；损坏流 fail-closed
        auto del_p = build_project(make_call_stmt(0, 0, {make_var_ref(0x060219D4u, {{1u, 0x060219D4u}}), make_number_arg(1.0)}), false);
        Report del_r;
        REQ(restore_statements(del_p, old_env, &target_env, del_r) && del_r.needs_repair, "已删控件降级失败");
        auto del_d = prog::DecodeStatements(del_p.program.handlers.front().code.statements, del_p.Charset());
        REQ(del_d && del_d->front().firstText.find("原符号_100800980") != std::string::npos, "缺少 原符号_<id>");

        auto cs_p = build_project(make_call_stmt(0, 0, {make_token_u32_arg(prog::Token::ProjectConstant, 0x08099991u),
                                                        make_token_u32_arg(prog::Token::SubprogramAddress, 0x04099992u)}), false);
        cs_p.lostProgram.SetSavedName(0x08099991u, "缺失常量");
        cs_p.lostProgram.SetSavedName(0x04099992u, "缺失回调");
        Report cs_r;
        REQ(restore_statements(cs_p, old_env, &target_env, cs_r) && cs_r.needs_repair, "缺失常量/回调降级失败");
        auto cs_d = prog::DecodeStatements(cs_p.program.handlers.front().code.statements, cs_p.Charset());
        REQ(cs_d && cs_d->front().firstText.find("#缺失常量") != std::string::npos &&
            cs_d->front().firstText.find("&缺失回调") != std::string::npos, "缺失常量/回调名丢失");

        auto cmt_p = build_project(make_call_stmt(0x04029998u, prog::CallLibrary::kUserSubprogram, {}, 0x20u), false);
        cmt_p.lostProgram.SetSavedName(0x04029998u, "注释旧调用");
        Report cmt_r;
        REQ(restore_statements(cmt_p, old_env, &target_env, cmt_r) && !cmt_r.needs_repair && cmt_r.pending == 1, "注释缺失调用不应报 repair");

        auto bad_p = build_project({prog::TokenByte(prog::Token::CallStatement), 0x01, 0x02, 0x03}, false);
        Report bad_r;
        REQ(!restore_statements(bad_p, old_env, &target_env, bad_r), "损坏流应 fail-closed");
    }

    // 5. 4F1090/4E56F0 窗体根单元/同窗体控件隔离/跨窗体子控件/程序集变量(0x15)
    {
        auto [form_old, form_target] = build_envs(0x20004u, true, false);
        constexpr u32 kFormA = 0x52069620u, kAsmA = 0x19069644u, kRootA = 0x06069621u, kStaleRoot = 0x06009999u;
        constexpr u32 kOldCtrlA = 0x16069680u, kLiveCtrlA = 0x161375BFu, kOldCtrlOnlyB = 0x16069699u;
        constexpr u32 kFormB = 0x52069700u, kStaleFormB = 0x52060001u, kAsmB = 0x19069701u, kRootB = 0x06069702u;
        constexpr u32 kLiveOnlyB = 0x16137701u, kOldChildB = 0x16069799u, kLiveChildB = 0x16137702u;
        constexpr u32 kVarA_Obj = 0x15069610u, kVarB_Flag = 0x15069710u, kStaleVarB = 0x15060099u;
        constexpr u32 kVarB_Rec = 0x15069711u, kMissingVarB = 0x15069799u, kClsGrid = 0x49069801u;
        constexpr u32 kLiveAdd = 0x04069802u, kStaleAdd = 0x04060099u, kDtRec = 0x41069803u, kDtField = 0x35069804u;

        auto make_form_proj = [&](const edk::bytes& stmts, std::vector<u32> offsets) {
            auto p = build_project(stmts, false, std::move(offsets));
            p.program.assemblies.front().id = kAsmA;
            p.program.assemblies.front().owner = kFormA;
            p.program.assemblies.front().variableList.push_back(make_var(kVarA_Obj, kClsGrid, "集_命令表格"));
            p.program.assemblies.front().variableList.push_back(make_var(0x15069611u, edk::abi::sdt_int, "仅A集变量"));
            p.program.handlers.front().assembly = kAsmA;

            auto& fa = p.resource.forms.emplace_back();
            fa.id = kFormA; fa.name = "学员修改"; fa.record.assemblyId = kAsmA;
            fa.units.push_back({.id = kRootA, .dataType = 0x10001u, .name = ""});
            fa.units.push_back({.id = kLiveCtrlA, .dataType = 0x10001u, .name = "日期框_生日"});
            auto& fb = p.resource.forms.emplace_back();
            fb.id = kFormB; fb.name = "其他窗口"; fb.record.assemblyId = kAsmB;
            fb.units.push_back({.id = kRootB, .dataType = 0x10001u, .name = ""});
            fb.units.push_back({.id = kLiveOnlyB, .dataType = 0x10001u, .name = "仅B有控件"});
            fb.units.push_back({.id = kLiveChildB, .dataType = 0x10001u, .name = "子按钮"});

            sec::Assembly asmB{.id = kAsmB, .owner = kFormB, .name = "窗口程序集_其他窗口"};
            asmB.variableList = {make_var(kVarB_Flag, edk::abi::sdt_int, "集_全部跟随"), make_var(kVarB_Rec, kDtRec, "集_结构")};
            p.program.assemblies.push_back(std::move(asmB));
            p.program.assemblies.push_back({.id = kClsGrid, .name = "表格类", .members = {kLiveAdd}});
            p.program.handlers.push_back({.id = kLiveAdd, .assembly = kClsGrid, .name = "加入命令"});
            p.program.dataTypes.push_back({.id = kDtRec, .memberCount = 1, .memberList = {make_var(kDtField, edk::abi::sdt_int, "字段")}, .name = "示例结构"});

            p.lostProgram.SetSavedName(kOldCtrlA, "日期框_生日");
            p.lostProgram.SetSavedName(kOldCtrlOnlyB, "仅B有控件");
            p.lostProgram.SetSavedName(kStaleFormB, "其他窗口");
            p.lostProgram.SetSavedName(kOldChildB, "子按钮");
            p.lostProgram.SetSavedName(kStaleVarB, "集_全部跟随");
            p.lostProgram.SetSavedName(kStaleAdd, "加入命令");
            p.lostProgram.SetSavedName(kMissingVarB, "仅A集变量");
            return p;
        };

        std::vector<u32> offs;
        const auto stream = join_stmts({
            make_call_stmt(0, 0, {make_var_ref(kRootA, {{1u, kFormA}})}),
            make_call_stmt(0, 0, {make_var_ref(kStaleRoot, {{1u, kFormA}})}),
            make_call_stmt(0, 0, {make_var_ref(kOldCtrlA)}),
            make_call_stmt(0, 0, {make_var_ref(kStaleFormB, {{kOldChildB, kStaleFormB}})}),
            make_call_stmt(0, 0, {make_var_ref(kFormB, {{kVarB_Flag, kFormB}})}),
            make_call_stmt(0, 0, {make_var_ref(kFormB, {{kVarB_Rec, kFormB}, {kDtField, kDtRec}})}),
            make_call(false, kStaleAdd, prog::CallLibrary::kUserSubprogram, make_recv_chain(kFormA, {{kVarA_Obj, kFormA}}), {}),
            make_call_stmt(0, 0, {make_var_ref(kStaleFormB, {{kStaleVarB, kStaleFormB}})}),
        }, &offs);
        auto ok_p = make_form_proj(stream, offs);
        Report ok_r;
        REQ(restore_statements(ok_p, form_old, &form_target, ok_r) && !ok_r.needs_repair && ok_r.pending == 0, "窗体/程序集变量重连失败");
        const auto dec = prog::DecodeStatements(ok_p.program.handlers.front().code.statements, ok_p.Charset());
        REQ(dec && dec->size() == 8 && dec->at(0).arguments[0].accessors[0].owner == 0x20001u &&
            dec->at(1).arguments[0].id == kRootA && dec->at(2).arguments[0].id == kLiveCtrlA &&
            dec->at(3).arguments[0].accessors[0].id == kLiveChildB &&
            dec->at(5).arguments[0].accessors[1].id == kDtField &&
            dec->at(6).command == kLiveAdd && dec->at(7).arguments[0].accessors[0].id == kVarB_Flag,
            "窗体/程序集变量重连 ID 不符");

        // 跨窗体非限定控件与缺失程序集变量不可跨窗体偷绑
        auto scope_p = make_form_proj(make_call_stmt(0, 0, {make_var_ref(kOldCtrlOnlyB)}), {0u});
        Report sr;
        REQ(restore_statements(scope_p, form_old, &form_target, sr) && sr.needs_repair && sr.pending == 1, "跨窗体误绑控件");

        auto miss_fav = make_form_proj(make_call_stmt(0, 0, {make_var_ref(kFormB, {{kMissingVarB, kFormB}})}), {0u});
        Report mr;
        REQ(restore_statements(miss_fav, form_old, &form_target, mr) && mr.needs_repair && mr.pending == 1, "缺失程序集变量未降级");

        // 降级根属性格式应输出裸属性名（无 原符号_/变量_）
        auto deg_p = make_form_proj(make_call_stmt(0x04099999u, prog::CallLibrary::kUserSubprogram, {make_var_ref(kRootA, {{1u, kFormA}})}), {0u});
        deg_p.lostProgram.SetSavedName(0x04099999u, "缺失调用");
        Report dr;
        REQ(restore_statements(deg_p, form_old, &form_target, dr) && dr.needs_repair, "降级根属性失败");
        auto dd = prog::DecodeStatements(deg_p.program.handlers.front().code.statements, deg_p.Charset());
        REQ(dd && dd->front().firstText.find("缺失调用 (标题)") != std::string::npos, "降级根属性未格式化为裸名");
    }

    // 6. 19 字节空调用占位符 + 折叠块注释清理 + 4 级词法作用域重连
    {
        auto [old_env, target_env] = build_envs(0x10004u, true, false);
        const auto ph = make_call(true, 0u, prog::CallLibrary::kPendingText, {}, {});
        REQ(ph.size() == 19u, "占位符构造非 19 字节");
        auto ph_p = build_project(make_call_stmt(0u, 0u, {ph, make_var_ref(0x05000001u)}), false);
        Report ph_r;
        REQ(restore_statements(ph_p, old_env, &target_env, ph_r) && ph_r.pending == 0u && !ph_r.needs_repair, "占位符迁移降级");
        REQ(prog::IsEmptyCallPlaceholder(ph_p.program.handlers.front().code.statements, 18u), "19 字节占位符未原样保留");

        // 折叠块：0x0008 纯注释待编译行清理 + 0x0028 屏蔽块不报 repair；未屏蔽含真实待编译行报 repair
        auto make_pending = [](std::string_view first_utf8) {
            const std::string t = eobjparse::text::EncodeFromUtf8(first_utf8, eobjparse::text::Charset::Gbk);
            eobjparse::ByteWriter w;
            w.U8(prog::TokenByte(prog::Token::CallStatement));
            w.U32(0u); w.U16(prog::CallLibrary::kPendingText); w.U16(0x40u);
            w.U32(static_cast<u32>(t.size() + 1u)); w.ZeroTerminatedRaw(t);
            w.U32(0u); w.U8(prog::TokenByte(prog::Token::NoCallTarget)); w.U8(prog::TokenByte(prog::Token::ArgumentsEnd));
            return w.buffer;
        };
        auto make_fold = [](u16 flags, std::string_view title_utf8, const edk::bytes& body) {
            const std::string title = eobjparse::text::EncodeFromUtf8(title_utf8, eobjparse::text::Charset::Gbk);
            eobjparse::ByteWriter w;
            w.U8(prog::TokenByte(prog::Token::CallStatement));
            w.U32(static_cast<u32>(body.size())); w.U16(prog::CallLibrary::kPendingText); w.U16(flags);
            w.U32(0u); w.U32(static_cast<u32>(title.size() + 1u)); w.ZeroTerminatedRaw(title);
            w.U8(prog::TokenByte(prog::Token::NoCallTarget)); w.U8(prog::TokenByte(prog::Token::ArgumentsEnd));
            w.Raw(body.data(), body.size());
            return w.buffer;
        };
        const auto unmasked_body = join_stmts({make_pending("' push esi"), make_pending("   "),
                                               make_pending("\xE2\x80\x99 mov eax, ebx"),
                                               make_call_stmt(0u, 0u, {make_var_ref(0x05000001u), make_number_arg(1.0)})});
        const auto masked_body = join_stmts({make_pending("未编译旧语法 (1, 2)"), make_call_stmt(2u, 0u, {make_var_ref(0x05000001u)})});
        std::vector<u32> fo;
        const auto fold_stream = join_stmts({make_fold(0x0008u, "汇编块", unmasked_body), make_fold(0x0028u, "屏蔽块", masked_body)}, &fo);
        auto fold_p = build_project(fold_stream, false, fo);
        Report fold_r;
        REQ(restore_statements(fold_p, old_env, &target_env, fold_r) && !fold_r.needs_repair && fold_r.pending == 2u, "折叠块迁移失败");
        auto bad_fold = build_project(make_fold(0x0008u, "未屏蔽", make_pending("未编译旧语法 (1, 2)")), false);
        Report bad_fr;
        REQ(restore_statements(bad_fold, old_env, &target_env, bad_fr) && bad_fr.needs_repair && bad_fr.pending == 1u, "未屏蔽块未报 repair");

        // 4 级词法作用域变量重连（局部 -> 参数 -> 程序集/基类链 -> 全局）+ 重名局部拒绝
        constexpr u32 kLoc = 0x25000011u, kArg = 0x25000012u, kAsmV = 0x15000013u, kShLoc = 0x25000014u;
        constexpr u32 kBaseCls = 0x49000010u, kDerCls = 0x49000011u, kDerSub = 0x04000011u, kBaseV = 0x15000015u;
        std::vector<u32> lo;
        const auto lstream = join_stmts({make_call_stmt(0u, 0u, {make_var_ref(0x25009901u), make_var_ref(0x25009902u)}),
                                         make_call_stmt(0u, 0u, {make_var_ref(0x15009903u), make_var_ref(0x15009904u)})}, &lo);
        auto lp = build_project(lstream, false, lo);
        lp.program.handlers.front().localVariables.push_back(make_var(kLoc, edk::abi::sdt_int, "局_配色"));
        lp.program.handlers.front().localVariables.push_back(make_var(kShLoc, edk::abi::sdt_int, "同名"));
        lp.program.handlers.front().argumentVariables.push_back(make_var(kArg, edk::abi::sdt_int, "参_模式"));
        lp.program.assemblies.front().variableList.push_back(make_var(kAsmV, edk::abi::sdt_bin, "集_字节集"));
        lp.program.assemblies.front().variableList.push_back(make_var(0x15000014u, edk::abi::sdt_int, "同名"));
        lp.program.globals.push_back(make_var(0x05000014u, edk::abi::sdt_int, "同名"));
        lp.program.assemblies.push_back(make_asm(kBaseCls, "基类", {}, 0u, 0u, {make_var(kBaseV, edk::abi::sdt_int, "基类色")}));
        lp.program.assemblies.push_back(make_asm(kDerCls, "子类", {kDerSub}, 0u, kBaseCls));
        lp.program.handlers.push_back(make_handler(kDerSub, kDerCls, "取色",
                                                   make_call_stmt(0u, 0u, {make_var_ref(0x15009905u), make_number_arg(1.0)}), {0u}));
        lp.lostProgram.SetSavedName(0x25009901u, "局_配色");
        lp.lostProgram.SetSavedName(0x25009902u, "参_模式");
        lp.lostProgram.SetSavedName(0x15009903u, "集_字节集");
        lp.lostProgram.SetSavedName(0x15009904u, "同名");
        lp.lostProgram.SetSavedName(0x15009905u, "基类色");
        Report lr;
        REQ(restore_statements(lp, old_env, &target_env, lr) && lr.pending == 0u && !lr.needs_repair, "词法作用域重连失败");
        auto dm = prog::DecodeStatements(lp.program.handlers[0].code.statements, lp.Charset());
        auto dc = prog::DecodeStatements(lp.program.handlers[1].code.statements, lp.Charset());
        REQ(dm && dm->at(0).arguments[0].id == kLoc && dm->at(0).arguments[1].id == kArg &&
            dm->at(1).arguments[0].id == kAsmV && dm->at(1).arguments[1].id == kShLoc &&
            dc && dc->front().arguments[0].id == kBaseV, "词法重连目标 ID 错");

        auto amb_loc = build_project(make_call_stmt(0u, 0u, {make_var_ref(0x25009906u), make_number_arg(0.0)}), false);
        amb_loc.program.handlers.front().localVariables.push_back(make_var(0x25000021u, edk::abi::sdt_int, "重名局部"));
        amb_loc.program.handlers.front().localVariables.push_back(make_var(0x25000022u, edk::abi::sdt_int, "重名局部"));
        amb_loc.program.globals.push_back(make_var(0x05000023u, edk::abi::sdt_int, "重名局部"));
        amb_loc.lostProgram.SetSavedName(0x25009906u, "重名局部");
        Report alr;
        REQ(restore_statements(amb_loc, old_env, &target_env, alr) && alr.needs_repair &&
            first_issue_msg(alr).contains("存在多个同名候选"), "重名局部未拒绝");
    }

    // 7. 未加密旧版 .ec 模块迁移（剥离偏移/私有名称、隐式 _自身、0x12 属性保留）
    {
        auto [old_env, target_env] = build_envs(0x20004u, true, false);
        constexpr u32 kModCls = 0x49010010u, kModClsV = 0x05010080u, kModPriv = 0x04010020u, kModPub = 0x04010021u;
        auto ec = build_project(make_call_stmt(kModPriv, prog::CallLibrary::kUserSubprogram, {}), false);
        ec.hasSystemInfo = true;
        ec.systemInfo.fileType = sec::FileType::Module;
        ec.systemInfo.target = sec::CompileTarget::WindowsModule;
        ec.systemInfo.charset = eobjparse::text::Charset::Gbk;
        ec.resource.forms.clear();
        ec.program.handlers.front().name.clear();
        ec.program.handlers.front().code.offsets.clear();
        ec.program.assemblies.front().members.push_back(kModPriv);
        auto ec_h1 = make_handler(kModPriv, ec.program.assemblies.front().id, "",
                                make_call_stmt(1, 0, {make_var_ref(0x05010081u)}));
        ec_h1.localVariables.push_back(make_var(0x05010081u, 0x10004u, ""));
        ec.program.handlers.push_back(std::move(ec_h1));
        ec.program.assemblies.push_back(make_asm(kModCls, "模块类", {kModPub}, 0u, 0u, {make_var(kModClsV, edk::abi::sdt_int, "")}));
        ec.program.handlers.push_back(make_handler(kModPub, kModCls, "取数值",
                                                   make_call_stmt(kModPriv, prog::CallLibrary::kUserSubprogram,
                                                                  {make_var_ref(0x25010099u, {{kModClsV, kModCls}})}),
                                                   {}, 8u));
        ec.program.dllCommands.push_back(make_dll(0x0A010030u, "LegacyApiA", edk::abi::sdt_int, {}, 8u));
        ec.extendedAttributes.present = true;
        ec.extendedAttributes.Add({.targetId = 0x0A010030u, .targetKind = sec::AttrTargetKind::DllCommand, .name = "边界编码", .value = "GBK"});
        for (auto& h : ec.program.handlers) REQ(prog::ReindexHandlerBlocks(h.code), ".ec 重建块失败");
        Report rep;
        REQ(restore_statements(ec, old_env, &target_env, rep) && rebind_declarations(ec, old_env, target_env, rep) &&
            rep.pending == 0 && !rep.needs_repair, "旧版 .ec 迁移失败");
        std::string utf8_err;
        (void)eobjparse::UpgradeProjectToUtf8(ec, &utf8_err);
        REQ(utf8_err.empty() && ec.Charset() == eobjparse::text::Charset::Utf8 && ec.systemInfo.fileType == sec::FileType::Module, ".ec UTF-8 升级失败");
        REQ(ec.extendedAttributes.FindFirst(0x0A010030u, 0u, "边界编码")->value == "GBK", ".ec 0x12 属性丢失");
        REQ(ec.program.handlers[1].localVariables[0].type == 0x20004u, ".ec 匿名局部变量未重绑");
    }

    // 8. 扩展库搜索顺序（legacy -> target -> project，.fnl 先于 .fne，拒绝核心库/COM/越界）
    {
        std::error_code ec;
        const fs::path root = fs::temp_directory_path(ec) / ("em_ext_" + std::to_string(::GetCurrentProcessId()));
        fs::remove_all(root, ec);
        const fs::path legacy_dir = root / "legacy", target_dir = root / "target", proj_dir = root / "project";
        fs::create_directories(legacy_dir, ec);
        fs::create_directories(target_dir, ec);
        fs::create_directories(proj_dir, ec);
        auto touch = [](const fs::path& p) { std::ofstream(p, std::ios::binary) << ""; };
        const fs::path proj_file = proj_dir / "demo.e";
        for (const auto& p : {proj_file, legacy_dir / "BothLib.fne", proj_dir / "BothLib.fnl", proj_dir / "BothLib.fne",
                              target_dir / "TP.fne", proj_dir / "TP.fnl", proj_dir / "PO.fnl", proj_dir / "PO.fne"})
            touch(p);

        const auto search = build_ext_search_dirs(legacy_dir, target_dir, proj_file);
        REQ(search.dirs.size() == 3 && fs::canonical(search.dirs[0], ec) == fs::canonical(legacy_dir, ec), "搜索目录顺序错");
        REQ(build_ext_search_dirs(legacy_dir, legacy_dir, legacy_dir / "demo.e").dirs.size() == 1, "目录未去重");
        const auto both = find_extension_library_candidates("BothLib", "11111111222233334444555566667777", search.dirs);
        REQ(both.size() == 3 && both[0] == fs::canonical(legacy_dir / "BothLib.fne", ec) &&
            both[1] == fs::canonical(proj_dir / "BothLib.fnl", ec), ".fnl/.fne 优先级错");
        for (const char* bad : {"krnln", "ert.fne", "krnln_next", "Com.npk", "Com.opk", "../BothLib", "sub/BothLib", "bad*name"})
            REQ(find_extension_library_candidates(bad, "", search.dirs).empty(), "应拒绝非法/核心/COM 库名");
        REQ(extension_guid_matches("xplib.fnl", ids::mysql_guid, "XPLIB.fnl", ids::xplib_guid) &&
            !extension_guid_matches("xplib", ids::mysql_guid, "mysql.fnl", ids::mysql_guid), "共享 GUID .fnl 校验错");
        fs::remove_all(root, ec);
    }

    // 9. 旧版 DLL @边界编码=GBK 注入（GBK .e / GBK .ec / UTF-8 .e / Linux）
    {
        auto make_base = [](eobjparse::text::Charset cs, sec::FileType ft, sec::CompileTarget target) {
            Project p;
            p.hasSystemInfo = true; p.systemInfo.charset = cs; p.systemInfo.fileType = ft; p.systemInfo.target = target;
            p.hasProgram = true;
            p.program.libraries.push_back({.guid = edk::abi::kCoreLibraryGuid, .wellFormed = true, .file = "krnln", .name = "核心库"});
            p.program.libraryRequirements.push_back({1u, 1u, 1u});
            auto blobs = sec::EncodeLibraryRequirements(p.program.libraryRequirements);
            p.program.libMinCmdCountsRaw = std::move(blobs.commandCounts);
            p.program.libMinTypeCountsRaw = std::move(blobs.typeCounts);
            p.program.libMinConstCountsRaw = std::move(blobs.constantCounts);
            p.program.assemblies.push_back({.id = 0x09000001u, .name = "程序集1"});
            return p;
        };

        auto raw_gbk = make_base(eobjparse::text::Charset::Gbk, sec::FileType::Source, sec::CompileTarget::WindowsConsole);
        raw_gbk.program.dataTypes = {
            {.id = 0x41000001u, .memberCount = 1, .memberList = {make_var(0x35000002u, edk::abi::sdt_text, "名")}, .name = "内层"},
            {.id = 0x41000002u, .memberCount = 1, .memberList = {make_var(0x35000004u, 0x41000001u, "内")}, .name = "外层"},
            {.id = 0x41000003u, .memberCount = 1, .memberList = {make_var(0x35000006u, 0x41000004u, "下")}, .name = "环A"},
            {.id = 0x41000004u, .memberCount = 1, .memberList = {make_var(0x35000007u, 0x41000003u, "回")}, .name = "环B"},
            {.id = 0x41000005u, .memberCount = 2, .memberList = {make_var(0x35000008u, 0x41000005u, "自"), make_var(0x35000009u, edk::abi::sdt_text, "文")}, .name = "自引文本"},
            {.id = 0x41000006u, .memberCount = 1, .memberList = {make_var(0x3500000Au, edk::abi::sdt_int, "x")}, .name = "纯数"},
        };
        raw_gbk.program.dllCommands = {
            make_dll(0x0A000001u, "T1", edk::abi::sdt_int, {make_var(0x45000001u, edk::abi::sdt_text, "s")}),
            make_dll(0x0A000002u, "T2", edk::abi::sdt_text, {}),
            make_dll(0x0A000003u, "T3", 0u, {make_var(0x45000003u, edk::abi::sdt_all, "any")}),
            make_dll(0x0A000004u, "T4", edk::abi::sdt_int, {make_var(0x45000004u, 0x41000002u, "item")}),
            make_dll(0x0A000005u, "T5", 0u, {make_var(0x45000005u, 0x41000005u, "node")}),
            make_dll(0x0A000006u, "N1", 0u, {make_var(0x45000006u, 0x41000003u, "node")}),
            make_dll(0x0A000007u, "N2", 0u, {make_var(0x45000007u, 0x41000006u, "pt")}),
            make_dll(0x0A000008u, "K1", edk::abi::sdt_int, {make_var(0x45000008u, edk::abi::sdt_text, "w")}),
            make_dll(0x0A000009u, "K2", edk::abi::sdt_int, {make_var(0x45000009u, edk::abi::sdt_text, "u")}),
        };
        eobjparse::WriteProjectOptions wopt{.rebuildVariableTables = true};
        const auto init_b = eobjparse::WriteProjectBytes(raw_gbk, wopt);
        auto p = eobjparse::LoadProjectBytes(init_b);
        REQ(p.has_value(), "构建测试 GBK .e 失败");
        p->extendedAttributes.Add({.targetId = 0x0A000008u, .targetKind = sec::AttrTargetKind::DllCommand, .name = "边界编码", .value = "UTF-16"});
        p->extendedAttributes.Add({.targetId = 0x0A000009u, .targetKind = sec::AttrTargetKind::DllCommand, .name = "BOUNDARY_ENCODING", .value = "UTF-8"});
        Report rep;
        REQ(inject_legacy_dll_boundary_encoding(*p, p->Charset(), &rep) == 5u, "GBK DLL 注入数量错");
        REQ(inject_legacy_dll_boundary_encoding(*p, p->Charset(), &rep) == 0u, "重复注入应为幂等");
        const auto rt_b = eobjparse::WriteProjectBytes(*p, wopt);
        const auto rt = eobjparse::LoadProjectBytes(rt_b);
        REQ(rt && rt->extendedAttributes.entries == p->extendedAttributes.entries, "0x12 属性往返不一致");
        REQ(rt->extendedAttributes.FindFirst(0x0A000004u, 0u, "边界编码")->value == "GBK" &&
            !rt->extendedAttributes.FindFirst(0x0A000006u, 0u, "边界编码") &&
            rt->extendedAttributes.FindFirst(0x0A000008u, 0u, "边界编码")->value == "UTF-16", "DLL 边界编码规则错");

        // UTF-8 与非 Windows 目标不注入
        auto utf8_p = make_base(eobjparse::text::Charset::Utf8, sec::FileType::Source, sec::CompileTarget::WindowsConsole);
        utf8_p.program.dllCommands.push_back(make_dll(0x0A020001u, "U1", edk::abi::sdt_text, {}));
        auto linux_p = make_base(eobjparse::text::Charset::Gbk, sec::FileType::Source, sec::CompileTarget::LinuxConsole);
        linux_p.program.dllCommands.push_back(make_dll(0x0A030001u, "L1", edk::abi::sdt_int, {make_var(0x45030001u, edk::abi::sdt_text, "s")}));
        REQ(inject_legacy_dll_boundary_encoding(utf8_p, utf8_p.Charset()) == 0u &&
            inject_legacy_dll_boundary_encoding(linux_p, linux_p.Charset()) == 0u, "UTF-8/Linux 不应注入 GBK 编码");

        // 9b. 旧版 DLL 前导 "@" (cdecl) 迁移：剥离 "@" 并自动注入 @调用约定 = C调用（可与 @边界编码 共存；已有 @调用约定 则不破坏 @foo@8）
        auto cc_p = make_base(eobjparse::text::Charset::Gbk, sec::FileType::Source, sec::CompileTarget::WindowsConsole);
        auto d_strstr = make_dll(0x0A040001u, "API_查找文本", edk::abi::sdt_int,
                                 {make_var(0x45040001u, edk::abi::sdt_int, "原始文本"),
                                  make_var(0x45040002u, edk::abi::sdt_text, "查找内容")});
        d_strstr.library = "ntdll.dll";
        d_strstr.api = "@strstr";
        auto d_atoi = make_dll(0x0A040002u, "API_atoi", edk::abi::sdt_int,
                               {make_var(0x45040003u, edk::abi::sdt_int, "ptr")});
        d_atoi.api = "@atoi";
        auto d_fast = make_dll(0x0A040003u, "API_Fast", edk::abi::sdt_int,
                               {make_var(0x45040004u, edk::abi::sdt_int, "a"),
                                make_var(0x45040005u, edk::abi::sdt_int, "b")});
        d_fast.api = "@fast_add@8";
        auto d_std = make_dll(0x0A040004u, "API_Std", edk::abi::sdt_int, {});
        d_std.api = "GetTickCount";
        cc_p.program.dllCommands = {d_strstr, d_atoi, d_fast, d_std};
        cc_p.extendedAttributes.Add({.targetId = 0x0A040003u, .targetKind = sec::AttrTargetKind::DllCommand,
                                     .name = "调用约定", .value = "快速调用"});
        Report cc_rep;
        REQ(migrate_legacy_dll_cdecl_prefix(cc_p, &cc_rep) == 2u && cc_rep.dll_calling_convention_migrated == 2u,
            "旧版 @ cdecl 迁移数量错");
        REQ(migrate_legacy_dll_cdecl_prefix(cc_p, &cc_rep) == 0u, "旧版 @ cdecl 迁移应幂等");
        REQ(inject_legacy_dll_boundary_encoding(cc_p, cc_p.Charset(), &cc_rep) == 1u,
            "带文本参数的 @strstr 应同时注入 @边界编码");
        REQ(cc_p.program.dllCommands[0].api == "strstr" &&
            cc_p.extendedAttributes.FindFirst(0x0A040001u, 0u, "调用约定")->value == "C调用" &&
            cc_p.extendedAttributes.FindFirst(0x0A040001u, 0u, "边界编码")->value == "GBK",
            "@strstr 应同时剥离 @ 并声明 @调用约定=C调用 与 @边界编码=GBK");
        REQ(cc_p.program.dllCommands[1].api == "atoi" &&
            cc_p.extendedAttributes.FindFirst(0x0A040002u, 0u, "调用约定")->value == "C调用" &&
            !cc_p.extendedAttributes.FindFirst(0x0A040002u, 0u, "边界编码"),
            "无文本参数的 @atoi 仅应声明 @调用约定=C调用");
        REQ(cc_p.program.dllCommands[2].api == "@fast_add@8" &&
            cc_p.extendedAttributes.FindFirst(0x0A040003u, 0u, "调用约定")->value == "快速调用",
            "显式 @调用约定=快速调用 不得剥离 MSVC 修饰名 @fast_add@8");
        REQ(cc_p.program.dllCommands[3].api == "GetTickCount" &&
            !cc_p.extendedAttributes.FindFirst(0x0A040004u, 0u, "调用约定"),
            "普通 stdcall DLL 命令不应注入 @调用约定");
    }

    // 10. e26 to-ez 导出（控制台/同目录隔离、Win32 窗体+.win32.bin、AlGUI 页面/样式过滤、libs/ 离线加载）
    {
        auto read_str = [](const fs::path& p) {
            std::ifstream ifs(p, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        };
        auto read_bin = [](const fs::path& p) {
            std::ifstream ifs(p, std::ios::binary);
            return std::vector<u8>((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        };
        const fs::path tmp_base = fs::temp_directory_path() / ("em_toez_" + std::to_string(::GetCurrentProcessId()));
        std::error_code ec;
        fs::remove_all(tmp_base, ec);
        fs::create_directories(tmp_base, ec);
        struct Guard { fs::path d; ~Guard() { std::error_code e; fs::remove_all(d, e); } } g{tmp_base};

        // (a) 离线 lib.meta.json + 控制台工程独立/同目录导出往返
        const fs::path meta_dir = tmp_base / "meta";
        fs::create_directories(meta_dir, ec);
        easy_libmeta::LibraryMeta ert_m{.guid = edk::abi::kErtLibraryGuid, .name = "ERT", .file_stem = "ert", .version = {1, 2, 0}};
        ert_m.commands = {
            {.index = 0, .name = "调试输出", .category = 1, .args = {{"内容", "", 0, 0, edk::abi::sdt_all, 0u, std::nullopt}}},
            {.index = 1, .name = "返回", .category = 1, .args = {{"值", "", 0, 0, edk::abi::sdt_all, 0u, std::nullopt}}},
        };
        REQ(easy_libmeta::save_library_meta_file(meta_dir / "ert.meta.json", ert_m, true), "写 ert.meta.json 失败");

        Project proj;
        proj.hasSystemInfo = true; proj.systemInfo.charset = eobjparse::text::Charset::Utf8;
        proj.systemInfo.target = sec::CompileTarget::WindowsConsole; proj.systemInfo.fileType = sec::FileType::Source;
        core::set_ert_source_version(proj.systemInfo);
        proj.hasUserInfo = true; proj.userInfo.programName = "控制台示例";
        proj.userInfo.programDescription = "示例描述\r\n@备注:\r\n内部备注";
        proj.userInfo.major = 2; proj.userInfo.minor = 1;
        proj.hasProgram = true; proj.program.programIcon = {0x00u, 0x00u, 0x01u, 0x00u};
        proj.program.libraries.push_back(make_lib("ert", edk::abi::kErtLibraryGuid, "ERT", true, 1, 2));
        proj.compileConditions = {.present = true, .activeIndex = 1, .labels = {"默认", "专业版"}, .macros = {"", "PRO"}};
        proj.program.dataTypes.push_back(make_dt(0x41000001u, "订单信息", {make_var(0x35000001u, edk::abi::sdt_int, "编号")}, 1u));
        proj.program.globals.push_back(make_var(0x05000001u, 0x41000001u, "当前订单"));
        proj.program.assemblies.push_back(make_asm(0x09000001u, "启动程序集", {0x04000001u}));
        std::vector<u32> so;
        const auto sbody = join_stmts({make_call_stmt(0, 0, {make_text_arg("hello")}), make_call_stmt(1, 0, {make_number_arg(0.0)})}, &so);
        proj.program.handlers.push_back(make_handler(0x04000001u, 0x09000001u, "_启动子程序", sbody, so, 8u, edk::abi::sdt_int));
        proj.program.mainMethod = 0x04000001u;
        proj.program.dllCommands.push_back(make_dll(0x0A000001u, "消息框A", edk::abi::sdt_int, {make_var(0x45000001u, edk::abi::sdt_text, "内容")}, 2u));
        proj.extendedAttributes.present = true;
        proj.extendedAttributes.Add({.targetId = 0x0A000001u, .targetKind = sec::AttrTargetKind::DllCommand, .name = "边界编码", .value = "GBK"});
        proj.resource.present = true;
        const std::vector<u8> png_data = {0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au, 0x01u, 0x02u};
        proj.resource.constants = {
            make_const(0x08000002u, edk::ids::ResourceKind::Constant, 1u | sec::kConstantLongTextFlag, "长模板", sec::ConstantValue::Kind::Text, "一\n二"),
            make_const(0x28000003u, edk::ids::ResourceKind::Picture, 1u, "图标", sec::ConstantValue::Kind::Binary, "",
                       edk::bytes(png_data.data(), png_data.size())),
        };

        core::SdkMetadataIndex sdk;
        Report rep;
        REQ(load_ert_target_metadata(proj, meta_dir, sdk, rep) && sdk.resolve_command_name(0u, 0u) == "调试输出", "离线元数据加载失败");
        const fs::path out_dir = tmp_base / "console_ez";
        auto sum = export_project_to_ez(proj, out_dir, &sdk, &rep);
        REQ(sum && fs::is_regular_file(out_dir / easy_lang::utf8_to_fs_path("控制台示例.eproj")), "独立导出清单缺失");
        REQ(!export_project_to_ez(proj, out_dir, &sdk, nullptr), "不应覆盖已有目录");
        easy_lang::EzManifest lm;
        const auto skel = easy_lang::load_ez_project_skeleton(out_dir, &lm);
        REQ(skel.ok && lm.conditions.active == "专业版" && skel.project.program.dllCommands.size() == 1, "重载骨架失败");
        REQ(read_str(out_dir / easy_lang::utf8_to_fs_path("assets/长模板.txt")) == "一\n二" &&
            read_bin(out_dir / easy_lang::utf8_to_fs_path("assets/图标.png")) == png_data, "外置资源字节不符");
        {
            easy_lang::EzCompileLoadResult reloaded;
            easy_lang::EzCompileLoadOptions ropts;
            ropts.skip_statement_bodies = true;
            REQ(easy_lang::load_ez_project_for_compile(out_dir, reloaded, ropts) && reloaded.ok, "编译态重载外置资源失败");
            bool found_long = false, found_icon = false;
            for (const auto& rc : reloaded.project.resource.constants) {
                if (rc.name == "长模板") {
                    found_long = (rc.decodedValue.kind == sec::ConstantValue::Kind::Text &&
                                  rc.decodedValue.text == "一\n二" &&
                                  (rc.type & sec::kConstantLongTextFlag) != 0u);
                } else if (rc.name == "图标") {
                    found_icon = (rc.kind == edk::ids::ResourceKind::Picture &&
                                  rc.decodedValue.kind == sec::ConstantValue::Kind::Binary &&
                                  rc.decodedValue.binary.size() == png_data.size() &&
                                  std::memcmp(rc.decodedValue.binary.data(), png_data.data(), png_data.size()) == 0 &&
                                  rc.rawValue.size() == png_data.size() + 4u &&
                                  eobjparse::ReadU32At(rc.rawValue, 0u) == png_data.size());
                }
            }
            REQ(found_long && found_icon, "骨架重载后的长文本/二进制资源解码或 4 字节长度前缀不符");
        }

        // 同目录导出：不触碰同级 demo.png，且拒绝覆盖已存在 .eproj/.src
        const fs::path col_dir = tmp_base / "colocated";
        fs::create_directories(col_dir, ec);
        std::ofstream(col_dir / "demo.png", std::ios::binary) << "KEEP";
        const fs::path col_eproj = col_dir / "app.eproj";
        REQ(export_project_to_ez(proj, col_eproj, &sdk, nullptr, {"app", false}), "同目录导出失败");
        REQ(!export_project_to_ez(proj, col_eproj, &sdk, nullptr, {"app", false}), "不应覆盖已有 .eproj");
        easy_lang::EzProjectScan col_scan;
        REQ(easy_lang::load_ez_project_skeleton(col_eproj, &lm, &col_scan).ok && lm.source_dir == "app.src", "同目录重载失败");
        REQ(std::ranges::find(col_scan.asset_files, "demo.png") == col_scan.asset_files.end() && read_str(col_dir / "demo.png") == "KEEP", "误扫或改写了同级文件");

        // (b) Win32 窗体导出（.ui.ez + 菜单分隔条 + .win32.bin 旁路 + 往返）
        Project wproj;
        wproj.hasSystemInfo = true; wproj.systemInfo.charset = eobjparse::text::Charset::Utf8;
        wproj.systemInfo.target = sec::CompileTarget::WindowsForm; wproj.systemInfo.fileType = sec::FileType::Source;
        wproj.hasUserInfo = true; wproj.userInfo.programName = "Win32表单";
        wproj.hasProgram = true; wproj.resource.present = true;
        wproj.program.libraries = {{.guid = edk::abi::kErtLibraryGuid, .wellFormed = true, .file = "ert"},
                                   {.guid = edk::abi::kWin32LibraryGuid, .wellFormed = true, .file = "win32"}};
        core::SdkMetadataIndex wsdk;
        wsdk.replace_library_metadata(1, {}, {
            {0x20001u, 1, 0, false, true, false, "窗口", "Window"},
            {0x20002u, 1, 0, false, true, false, "按钮", "Button"},
        }, {}, {.slot = 1, .file_stem = "win32", .name = "Win32", .guid = edk::abi::kWin32LibraryGuid});
        wproj.program.assemblies.push_back({.id = 0x19000001u, .owner = 0x52000001u, .name = "窗口程序集_主窗口"});
        sec::FormUnit root{.id = 0x06000001u, .dataType = 0x20001u, .width = 800, .height = 600,
                           .childIds = {0x16000002u}, .properties = {0xDEu, 0xADu}, .complete = true};
        sec::FormUnit btn{.id = 0x16000002u, .dataType = 0x20002u, .parent = root.id, .left = 20, .top = 30, .width = 96, .height = 32,
                          .name = "按钮1", .properties = {1u, 2u, 3u}, .complete = true};
        wproj.resource.forms.push_back({.id = 0x52000001u, .name = "主窗口", .record = {.assemblyId = 0x19000001u},
                                        .units = {root, btn},
                                        .menus = {{.id = 0x26000001u, .name = "文件", .level = 0, .caption = "文件", .complete = true},
                                                  {.id = 0x26000002u, .level = 1, .caption = "-", .complete = true}}});
        const fs::path w_dir = tmp_base / "win32_ez";
        auto wsum = export_project_to_ez(wproj, w_dir, &wsdk);
        REQ(wsum && wsum->sidecar_blobs.size() == 2u, "Win32 旁路导出失败");
        const std::string wui = read_str(w_dir / easy_lang::utf8_to_fs_path("src/主窗口.ui.ez"));
        const auto wj1 = easy_lang::eui_to_json(wui);
        const auto wj2 = wj1.ok ? easy_lang::eui_to_json(easy_lang::json_to_eui(wj1.output).output) : easy_lang::UiConvertResult{};
        REQ(wj1.ok && wj2.ok && easy_lang::ui_json_structurally_equal(wj1.output, wj2.output), "Win32 .ui.ez 往返失败");
        REQ(read_bin(w_dir / easy_lang::utf8_to_fs_path("forms/主窗口.按钮1.win32.bin")) == std::vector<u8>({1u, 2u, 3u}), ".win32.bin 字节不符");

        // (c) AlGUI 窗体与页面（@样式 + 过滤内部布局/样式常量）
        Project aproj;
        aproj.hasSystemInfo = true; aproj.systemInfo.charset = eobjparse::text::Charset::Utf8;
        aproj.systemInfo.target = sec::CompileTarget::UniversalApp; aproj.systemInfo.fileType = sec::FileType::Source;
        aproj.hasUserInfo = true; aproj.userInfo.programName = "全平台示例";
        aproj.hasProgram = true; aproj.resource.present = true;
        aproj.program.libraries = {{.guid = edk::abi::kErtLibraryGuid, .wellFormed = true, .file = "ert"},
                                   {.guid = "12345678123456781234567812345678", .wellFormed = true, .file = "algui"}};
        aproj.resource.constants = {
            {.id = 0x08000010u, .kind = edk::ids::ResourceKind::Constant, .name = "主界面布局",
             .decodedValue = {.kind = sec::ConstantValue::Kind::Text, .text = R"({"version":1,"window":{"title":"咖啡","width":440,"height":680,"layout":"column","children":[]}})"}, .complete = true},
            {.id = 0x08000011u, .kind = edk::ids::ResourceKind::Constant, .name = "主界面样式",
             .decodedValue = {.kind = sec::ConstantValue::Kind::Text, .text = ":root { --brand: #D94819; }"}, .complete = true},
            {.id = 0x08000012u, .kind = edk::ids::ResourceKind::Constant, .name = "应用版本",
             .decodedValue = {.kind = sec::ConstantValue::Kind::Text, .text = "1.0.0"}, .complete = true},
        };
        aproj.program.assemblies.push_back({.id = 0x19000001u, .owner = 0x52000001u, .name = "窗口程序集_主界面"});
        auto& af = aproj.resource.forms.emplace_back();
        af.id = 0x52000001u; af.name = "主界面"; af.record.assemblyId = 0x19000001u;
        af.units.emplace_back().id = 0x06000001u;
        eobjparse::universal::set_resources(af, 0x08000010u, 0x08000011u, false);
        const fs::path a_dir = tmp_base / "algui_ez";
        auto asum = export_project_to_ez(aproj, a_dir, nullptr);
        REQ(asum && asum->sidecar_blobs.empty(), "AlGUI 不应生成 .win32.bin");
        const std::string aconsts = read_str(a_dir / "src/consts.const.ez");
        REQ(aconsts.find("应用版本") != std::string::npos && aconsts.find("主界面布局") == std::string::npos, "内部 AlGUI 常量泄露到 const.ez");

        // (d) 规范 libs/<name>/lib.meta.json 包布局与 path_is_within 安全边界
        const fs::path libs_root = tmp_base / "pkg" / "libs";
        const fs::path ert_fne = libs_root / "ert" / "native" / "win32" / "ert.fne";
        const fs::path ext_fne = libs_root / "demoext" / "native" / "win32" / "demoext.fne";
        const fs::path evil_fne = tmp_base / "pkg_evil" / "ert.fne";
        for (const auto& p : {ert_fne, ext_fne, evil_fne}) {
            fs::create_directories(p.parent_path(), ec);
            std::ofstream(p, std::ios::binary) << "stub";
        }
        const fs::path c_libs = fs::canonical(libs_root, ec), c_ert = fs::canonical(ert_fne, ec), c_evil = fs::canonical(evil_fne, ec);
        REQ(edk::pkg::is_package_libs_root(libs_root) && fs::canonical(edk::pkg::find_fne_in_root(c_libs, "ert.fne", "win32"), ec) == c_ert, "libs/ 布局解析错");
        REQ(path_is_within(c_libs, c_ert) && !path_is_within(c_libs, c_libs) && !path_is_within(c_libs, c_evil), "path_is_within 边界失效");

        easy_libmeta::LibraryMeta ext_m{.guid = "22223333444455556666777788889999", .name = "演示扩展库", .file_stem = "demoext", .version = {1, 1, 0}};
        ext_m.commands.push_back({.index = 0, .name = "扩展问候", .category = 1});
        REQ(easy_libmeta::save_library_meta_file(libs_root / "ert" / "lib.meta.json", ert_m, true) &&
            easy_libmeta::save_library_meta_file(libs_root / "demoext" / "lib.meta.json", ext_m, true), "写 libs/ meta 失败");
        Project pkg_p;
        pkg_p.hasProgram = true;
        pkg_p.program.libraries = {{.guid = edk::abi::kErtLibraryGuid, .file = "ert"}, {.guid = ext_m.guid, .file = "demoext"}};
        core::SdkMetadataIndex pkg_sdk;
        Report pkg_rep;
        REQ(load_ert_target_metadata(pkg_p, libs_root, pkg_sdk, pkg_rep) && pkg_sdk.find_command("扩展问候"), "离线 libs/<name>/lib.meta.json 未加载");
    }

    // 11. 同名新旧双类型（如 数据报 UDP2 隐藏 / UDP 可见）消歧 + 真歧义 fail-closed
    {
        auto [old_env, target_env] = build_envs(0x10004u, true, false);
        const u32 win_flag = edk::abi::Raw(edk::abi::DataTypeState::WindowUnit);
        const u32 hid_flag = edk::abi::Raw(edk::abi::DataTypeState::Hidden);
        auto make_udp_type = [&](u32 type_id, u16 slot, bool hidden, std::string eng) {
            core::SdkTypeMeta tm{type_id, slot, win_flag | (hidden ? hid_flag : 0u), false, true, hidden, "数据报", std::move(eng)};
            tm.properties.push_back({type_id, 9u, edk::abi::sdt_int, 0,
                                     static_cast<int16_t>(edk::abi::PropertyKind::Int), false, 0, 0, "", "", {}, "端口", "port"});
            tm.events.push_back({.name = "数据到达"});
            return tm;
        };

        auto old_types = old_env.sdk.types();
        old_types.push_back(make_udp_type(0x10023u, 0, true, "UDP2"));
        old_types.push_back(make_udp_type(0x10024u, 0, false, "UDP"));
        old_types.push_back({0x10030u, 0, 0u, false, false, false, "冲突型", "Dup"});
        old_env.sdk.replace_library_metadata(0, old_env.sdk.commands(), std::move(old_types), {},
                                             {.slot = 0, .guid = edk::abi::kCoreLibraryGuid});

        auto ert_types = std::vector<core::SdkTypeMeta>{};
        for (const auto& t : target_env.sdk.types())
            if (t.library_slot == 0) ert_types.push_back(t);
        ert_types.push_back({0x10030u, 0, 0u, false, false, false, "冲突型", "Dup"});
        auto ert_cmds = std::vector<core::SdkCommandMeta>{};
        for (const auto& c : target_env.sdk.commands())
            if (c.library_slot == 0) ert_cmds.push_back(c);
        target_env.sdk.replace_library_metadata(0, std::move(ert_cmds), std::move(ert_types), {},
                                                {.slot = 0, .guid = edk::abi::kErtLibraryGuid});

        auto win_types = std::vector<core::SdkTypeMeta>{};
        for (const auto& t : target_env.sdk.types())
            if (t.library_slot == 1) win_types.push_back(t);
        win_types.push_back(make_udp_type(0x20023u, 1, true, "UDP2"));
        win_types.push_back(make_udp_type(0x20024u, 1, false, "UDP"));
        win_types.push_back({0x20030u, 1, 0u, false, false, false, "冲突型", "Dup"});
        auto win_cmds = std::vector<core::SdkCommandMeta>{};
        for (const auto& c : target_env.sdk.commands())
            if (c.library_slot == 1) win_cmds.push_back(c);
        target_env.sdk.replace_library_metadata(1, std::move(win_cmds), std::move(win_types), {},
                                                {.slot = 1, .guid = edk::abi::kWin32LibraryGuid});

        const auto* old_udp2 = old_env.sdk.find_type_by_id(0x10023u);
        const auto* old_udp = old_env.sdk.find_type_by_id(0x10024u);
        const auto* old_dup = old_env.sdk.find_type_by_id(0x10030u);
        REQ(old_udp2 && old_udp && old_dup, "测试 UDP/冲突型元数据缺失");

        const auto r_udp = resolve_type(*old_udp, target_env);
        REQ(r_udp && (*r_udp)->type_id == 0x20024u, "可见数据报 UDP 应唯一映射到 0x20024");
        const auto r_udp2 = resolve_type(*old_udp2, target_env);
        REQ(r_udp2 && (*r_udp2)->type_id == 0x20023u, "隐藏数据报 UDP2 应唯一映射到 0x20023");

        auto no_eng_vis = *old_udp;
        no_eng_vis.english.clear();
        const auto r_vis_hidden = resolve_type(no_eng_vis, target_env);
        REQ(r_vis_hidden && (*r_vis_hidden)->type_id == 0x20024u, "无英文名可见数据报应按 Hidden 映射到 0x20024");
        auto no_eng_hid = *old_udp2;
        no_eng_hid.english.clear();
        const auto r_hid_hidden = resolve_type(no_eng_hid, target_env);
        REQ(r_hid_hidden && (*r_hid_hidden)->type_id == 0x20023u, "无英文名隐藏数据报应按 Hidden 映射到 0x20023");

        const auto r_dup = resolve_type(*old_dup, target_env);
        REQ(!r_dup && r_dup.error().contains("同名类型来源不唯一"), "跨库真实同名冲突必须 fail-closed");

        // 完整语句 + 窗体组件重绑：数据报1.端口（0x10024 -> 0x20024）与旧版 UDP2（0x10023 -> 0x20023）
        std::vector<u32> offs;
        const auto stmt = join_stmts({
            make_call_stmt(0, 0, {make_var_ref(0x16000010u, {{9u, 0x10024u}}), make_number_arg(19730.0)}),
            make_call_stmt(0, 0, {make_var_ref(0x16000011u, {{9u, 0x10023u}}), make_number_arg(19731.0)}),
        }, &offs);
        auto proj = build_project(stmt, false, offs);
        for (auto& u : proj.resource.forms.front().units) u.complete = true;
        for (auto& m : proj.resource.forms.front().menus) m.complete = true;
        proj.resource.forms.front().units.push_back({.id = 0x16000010u, .dataType = 0x10024u, .name = "数据报1",
                                                     .events = {{0, 0x04000001u}}, .complete = true});
        proj.resource.forms.front().units.push_back({.id = 0x16000011u, .dataType = 0x10023u, .name = "旧数据报",
                                                     .events = {{0, 0x04000001u}}, .complete = true});
        Report rep;
        REQ(restore_statements(proj, old_env, &target_env, rep) && !rep.needs_repair && rep.pending == 0u,
            "数据报属性语句重绑失败");
        REQ(rebind_declarations(proj, old_env, target_env, rep), "数据报窗体组件声明重绑失败");
        const auto dec = prog::DecodeStatements(proj.program.handlers.front().code.statements, proj.Charset());
        REQ(dec && dec->size() == 2 &&
            dec->at(0).arguments[0].accessors[0].owner == 0x20024u &&
            dec->at(0).arguments[0].accessors[0].id == 9u &&
            dec->at(1).arguments[0].accessors[0].owner == 0x20023u &&
            dec->at(1).arguments[0].accessors[0].id == 9u, "数据报属性 owner/id 重绑结果错");
        const auto& units = proj.resource.forms.front().units;
        REQ(units[units.size() - 2].dataType == 0x20024u && units[units.size() - 1].dataType == 0x20023u,
            "数据报窗体组件 dataType 重绑结果错");
    }

    // 12. 向后兼容尾部可选参数（如 指针到文本 新增可选编码参数）无损绑定 + 剥名 .ec 降级符号名持久化
    {
        auto [old_env, target_env] = build_envs(0x10004u, true, false);
        auto old_cmds = old_env.sdk.commands();
        auto old_types = old_env.sdk.types();
        core::SdkCommandMeta old_pstr{.library_slot = 0, .command_id = 50, .return_type = edk::abi::sdt_text,
                                      .arg_count = 1, .category = 1, .name = "指针到文本",
                                      .args = {{edk::abi::sdt_int_ptr, 0, "内存文本指针"}}};
        core::SdkCommandMeta old_vararg{.library_slot = 0, .command_id = 51,
                                        .state = edk::abi::Raw(edk::abi::CommandState::AllowAppendNewArg),
                                        .return_type = edk::abi::sdt_text, .arg_count = 1, .category = 1,
                                        .name = "变参命令",
                                        .args = {{edk::abi::sdt_int, 0, "a"}}};
        old_cmds.push_back(old_pstr);
        old_cmds.push_back(old_vararg);
        old_env.sdk.replace_library_metadata(0, std::move(old_cmds), std::move(old_types), {},
                                             {.slot = 0, .guid = edk::abi::kCoreLibraryGuid});

        auto replace_ert_cmds = [&](std::vector<core::SdkCommandMeta> extra) {
            std::vector<core::SdkCommandMeta> ert_cmds;
            std::vector<core::SdkTypeMeta> ert_types;
            for (const auto& c : target_env.sdk.commands())
                if (c.library_slot == 0 && c.command_id < 50) ert_cmds.push_back(c);
            for (const auto& t : target_env.sdk.types())
                if (t.library_slot == 0) ert_types.push_back(t);
            for (auto& c : extra) ert_cmds.push_back(std::move(c));
            target_env.sdk.replace_library_metadata(0, std::move(ert_cmds), std::move(ert_types), {},
                                                    {.slot = 0, .guid = edk::abi::kErtLibraryGuid});
        };

        // (a) ERT 新增尾部 DefaultValueEmpty 可选参数 -> 必须无损直连，不降级待预编译文本
        auto new_pstr = old_pstr;
        new_pstr.command_id = 579;
        new_pstr.arg_count = 2;
        new_pstr.args.push_back({edk::abi::sdt_int, edk::abi::Raw(edk::abi::ArgState::DefaultValueEmpty), "文本编码"});
        replace_ert_cmds({new_pstr});
        {
            auto proj = build_project(make_call_stmt(50, 0, {make_var_ref(0x05000001u)}), false);
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep) && !rep.needs_repair && rep.pending == 0u,
                "尾部 DefaultValueEmpty 可选参数不应降级");
            const auto dec = prog::DecodeStatements(proj.program.handlers.front().code.statements, proj.Charset());
            REQ(dec && dec->size() == 1 && !(dec->front().flags & 0x40u) && dec->front().command == 579u,
                "指针到文本应直接重绑到 579");
        }

        // (b) 尾部新增必填参数或 HasDefaultValue（非纯 DefaultValueEmpty）参数 -> 必须降级
        for (u32 bad_state : {0u, edk::abi::Raw(edk::abi::ArgState::HasDefaultValue)}) {
            auto bad_pstr = old_pstr;
            bad_pstr.command_id = 579;
            bad_pstr.arg_count = 2;
            bad_pstr.args.push_back({edk::abi::sdt_int, bad_state, "新参数"});
            replace_ert_cmds({bad_pstr});
            auto proj = build_project(make_call_stmt(50, 0, {make_var_ref(0x05000001u)}), false);
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep) && rep.needs_repair && rep.pending == 1u &&
                first_issue_msg(rep).contains("目标命令签名已变"),
                "新增必填或默认实参不应跳过签名检查");
        }

        // (c) 旧命令带 AllowAppendNewArg 变参标志时，新增尾部参数会错位 -> 必须降级
        auto new_vararg = old_vararg;
        new_vararg.command_id = 580;
        new_vararg.arg_count = 2;
        new_vararg.args.push_back({edk::abi::sdt_int, edk::abi::Raw(edk::abi::ArgState::DefaultValueEmpty), "追加可选"});
        replace_ert_cmds({new_vararg});
        {
            auto proj = build_project(make_call_stmt(51, 0, {make_var_ref(0x05000001u)}), false);
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep) && rep.needs_repair && rep.pending == 1u &&
                first_issue_msg(rep).contains("目标命令签名已变"),
                "变参命令新增尾部参数必须降级");
        }

        // (d) 剥名 .ec 真正降级为待预编译文本时，被引用的无名局部变量/结构成员持久化合成名，未引用者保持空名
        {
            constexpr u32 kTypeId = 0x10000010u;
            constexpr u32 kMemUsed = 0x35000011u;
            constexpr u32 kMemUnused = 0x35000012u;
            constexpr u32 kLocUsed = 0x25000021u;
            constexpr u32 kLocUnused = 0x25000022u;
            auto stmt = make_call_stmt(2, 0, {make_var_ref(kLocUsed, {{kMemUsed, kTypeId}})});
            auto proj = build_project(stmt, false);
            proj.systemInfo.fileType = sec::FileType::Module;
            proj.systemInfo.target = sec::CompileTarget::WindowsModule;
            proj.program.dataTypes.push_back({.id = kTypeId, .name = "测试结构",
                                              .memberList = {make_var(kMemUsed, edk::abi::sdt_int, ""),
                                                             make_var(kMemUnused, edk::abi::sdt_int, "")}});
            auto& h = proj.program.handlers.front();
            h.localVariables.clear();
            h.localVariables.push_back(make_var(kLocUsed, kTypeId, ""));
            h.localVariables.push_back(make_var(kLocUnused, edk::abi::sdt_int, ""));
            Report rep;
            REQ(restore_statements(proj, old_env, &target_env, rep) && rep.needs_repair && rep.pending == 1u,
                "剥名 .ec 缺失命令应降级为待预编译文本");
            const auto dec = prog::DecodeStatements(h.code.statements, proj.Charset());
            REQ(dec && dec->size() == 1 && (dec->front().flags & 0x40u) &&
                dec->front().firstText.contains("_loc_25000021._mem_35000011"),
                "剥名 .ec 待预编译文本缺少合成符号名");
            REQ(h.localVariables[0].name == "_loc_25000021" && h.localVariables[1].name.empty(),
                "剥名 .ec 仅应持久化被引用的无名局部变量合成名");
            REQ(proj.program.dataTypes.front().memberList[0].name == "_mem_35000011" &&
                proj.program.dataTypes.front().memberList[1].name.empty(),
                "剥名 .ec 仅应持久化被引用的无名结构成员合成名");
        }
        // 12. 导出/格式化同名冲突自动补 :: 限定（如 用户子程序 全部关闭 与 ert::全部关闭 撞名）
        {
            Project cproj;
            cproj.hasSystemInfo = true;
            cproj.systemInfo.charset = eobjparse::text::Charset::Utf8;
            cproj.systemInfo.target = sec::CompileTarget::WindowsForm;
            cproj.systemInfo.fileType = sec::FileType::Source;
            cproj.hasProgram = true;
            cproj.program.libraries = {{.guid = edk::abi::kErtLibraryGuid, .wellFormed = true, .file = "ert"}};

            core::SdkMetadataIndex csdk;
            const u16 win_os = edk::abi::cmd_os(edk::abi::os_win);
            core::SdkCommandMeta sdk_close;
            sdk_close.library_slot = 0u;
            sdk_close.command_id = 311u;
            sdk_close.state = win_os;
            sdk_close.category = 8;
            sdk_close.name = "全部关闭";
            sdk_close.english = "CloseAll";
            core::SdkCommandMeta sdk_unique;
            sdk_unique.library_slot = 0u;
            sdk_unique.command_id = 312u;
            sdk_unique.state = win_os;
            sdk_unique.category = 8;
            sdk_unique.name = "唯一库命令";
            sdk_unique.english = "UniqueSdkCmd";
            csdk.replace_library_metadata(
                0u, {sdk_close, sdk_unique}, {}, {},
                {.slot = 0u, .file_stem = "ert", .name = "Easy Runtime", .guid = edk::abi::kErtLibraryGuid,
                 .state = static_cast<u32>(win_os) << 16});

            cproj.program.assemblies.push_back({.id = 0x09000001u, .name = "系统常规程序集", .members = {0x04000001u, 0x04000002u}});
            cproj.program.assemblies.push_back({.id = 0x19000002u, .owner = 0x52000001u, .name = "窗口程序集1", .members = {0x04000003u}});
            cproj.program.assemblies.push_back({.id = 0x49000003u, .name = "工具类", .members = {0x04000004u}});

            cproj.program.handlers.push_back({.id = 0x04000001u, .assembly = 0x09000001u, .flags = 8u, .name = "全部关闭"});
            cproj.program.handlers.push_back({.id = 0x04000002u, .assembly = 0x09000001u, .flags = 8u, .name = "普通子程序"});
            cproj.program.handlers.push_back({.id = 0x04000004u, .assembly = 0x49000003u, .flags = 8u, .name = "全部关闭"});

            auto& caller = cproj.program.handlers.emplace_back(
                sec::Handler{.id = 0x04000003u, .assembly = 0x19000002u, .name = "_全部关闭_被选择"});
            auto s1 = make_call_stmt(0x04000001u, eobjparse::program::CallLibrary::kUserSubprogram, {});
            auto s2 = make_call_stmt(311u, 0u, {});
            auto s3 = make_call_stmt(0x04000002u, eobjparse::program::CallLibrary::kUserSubprogram, {});
            auto s4 = make_call_stmt(312u, 0u, {});
            caller.code.statements.insert(caller.code.statements.end(), s1.begin(), s1.end());
            caller.code.statements.insert(caller.code.statements.end(), s2.begin(), s2.end());
            caller.code.statements.insert(caller.code.statements.end(), s3.begin(), s3.end());
            caller.code.statements.insert(caller.code.statements.end(), s4.begin(), s4.end());

            const std::string formatted = ec::core::format_assembly_source(cproj, 1u, &csdk);
            REQ(formatted.contains("系统常规程序集::全部关闭 ()"), "与库命令撞名的用户子程序未补程序集限定前缀");
            REQ(formatted.contains("ert::全部关闭 ()"), "与用户子程序撞名的库命令未补支持库限定前缀");
            REQ(formatted.contains("\n普通子程序 ()") && !formatted.contains("系统常规程序集::普通子程序"),
                "无冲突的用户子程序不应冗余加前缀");
            REQ(formatted.contains("\n唯一库命令 ()") && !formatted.contains("ert::唯一库命令"),
                "无冲突的库命令不应冗余加前缀");
            core::CodeCommitResult cr;
            REQ(core::commit_assembly_source(cproj, 1u, formatted, csdk, cr) && cr.ok,
                "格式化后的冲突消歧源码应能通过 IDE 语句编译回写");
        }
    }
    return {};
}

Result verify_designer(const fs::path& path, const fs::path& libraries) {
    std::string why;
    core::IdeProjectDoc doc;
    if (!core::load_project_from_file(utf8(path), {}, doc, why)) return std::unexpected(why);
    Environment target;
    Report report;
    app::EdkFneHost host;
    if (auto r = read_environment(doc.raw, libraries, false, target, report, &host); !r) return r;
    const auto root = core::window_root_type(doc.raw);
    if (!root || root != core::window_root_type(&target.sdk) || doc.raw.resource.forms.empty())
        return std::unexpected("窗口根类型没有关联到 Win32 库。");
    const auto* button = target.sdk.find_type_by_name("按钮");
    const auto* menu = target.sdk.find_type_by_id(core::window_menu_type(root));
    if (!button || !menu || menu->name != "菜单" || (button->type_id >> 16) != (root >> 16))
        return std::unexpected("按钮或菜单的实际类型不符。");
    {
        // 验证与合法 2 字节 UTF-8 撞码的 GBK 标题（如“停止”=CD A3 D6 B9、“全选”=C8 AB D1 A1）
        // 通过 ConvertUnitProperties 严格按 CP936 解码并写出 UTF-8，不再被误判成零宽组合符或乱码。
        auto make_btn_props = [](std::span<const u8> cap) {
            eobjparse::bytes b;
            auto put_u32 = [&](u32 v) {
                for (int k = 0; k < 4; ++k) b.push_back(static_cast<u8>((v >> (k * 8)) & 0xFFu));
            };
            put_u32(1u); // version
            put_u32(0u); // picture_mode
            put_u32(1u); // horizontal
            put_u32(1u); // vertical
            put_u32(0u); // picture blob
            put_u32(0u); // font blob
            put_u32(static_cast<u32>(cap.size()));
            for (u8 c : cap) b.push_back(c);
            return b;
        };
        const u8 gbk_stop[] = {0xCDu, 0xA3u, 0xD6u, 0xB9u}; // GBK "停止"
        const u8 utf8_stop[] = {0xE5u, 0x81u, 0x9Cu, 0xE6u, 0xADu, 0xA2u};
        eobjparse::bytes props = make_btn_props(gbk_stop);
        const eobjparse::bytes expected = make_btn_props(utf8_stop);
        if (!host.convert_unit_properties(button->type_id, props, /*to_gbk=*/false) ||
            props.size() != expected.size() ||
            std::memcmp(props.data(), expected.data(), props.size()) != 0)
            return std::unexpected("GBK 按钮“停止”私有属性转码 UTF-8 失败。");
    }
    std::vector<u32> added_unit_ids;
    for (size_t i = 0; i < doc.raw.resource.forms.size(); ++i) {
        auto& form = doc.raw.resource.forms[i];
        if (form.units.empty() || form.units.front().dataType != root) return std::unexpected("存档窗口根类型不符。");
        if (!host.load_form_from_project({}, form, why)) return std::unexpected(why);
        const size_t old_size = host.live_units().size();
        if (old_size != form.units.size()) return std::unexpected("窗口加载时遗漏了组件。");
        if (!host.add_unit_by_type(button->type_id, 13, 14, 80, 30, why)) return std::unexpected(why);
        if (!host.move_unit(old_size, 31, 37, 84, 36)) return std::unexpected("移动新组件失败。");
        std::vector<core::FormUnitSnapshot> snapshot;
        if (!host.export_form_snapshot(snapshot) || snapshot.size() != old_size + 1 ||
            snapshot.back().left != 31 || snapshot.back().top != 37 || snapshot.back().data_type != button->type_id)
            return std::unexpected("新组件快照不符。");
        added_unit_ids.push_back(snapshot.back().id);
        if (!core::sync_form_units_to_project(doc, i, snapshot, why)) return std::unexpected(why);
        const auto it = std::ranges::find(doc.raw.program.assemblies, form.id, &sec::Assembly::owner);
        if (it == doc.raw.program.assemblies.end()) return std::unexpected("缺少窗口程序集。");
        const auto assembly = static_cast<size_t>(it - doc.raw.program.assemblies.begin());
        const auto name = snapshot.back().name;
        const auto events = core::collect_unit_events(target.sdk, button->type_id, name);
        const auto click = std::ranges::find(events, "被单击", &core::UnitEventOption::name);
        if (click == events.end()) return std::unexpected("找不到按钮事件。");
        auto source = ec::core::format_assembly_source(doc.raw, assembly, &target.sdk) +
                      core::build_event_handler_sub_source(name, *click, target.sdk);
        core::CodeCommitResult commit;
        if (!core::commit_assembly_source(doc.raw, assembly, source, target.sdk, commit))
            return std::unexpected(commit.diagnostics.empty() ? "事件源码未提交" : commit.diagnostics.front().message);
        const auto h = std::ranges::find(doc.raw.program.handlers, core::event_handler_name(name, click->name), &sec::Handler::name);
        if (h == doc.raw.program.handlers.end()) return std::unexpected("找不到新事件处理子程序。");
        auto& updated = doc.raw.resource.forms[i];
        const auto added_it = std::ranges::find(updated.units, added_unit_ids.back(), &sec::FormUnit::id);
        if (added_it == updated.units.end()) return std::unexpected("同步后找不到新组件。");
        added_it->events = {{click->event_index, h->id}};
        if (!core::save_form_menu_rows(updated, doc.raw.program.allocatedId, {{.name = "testMenu", .caption = "测试"}}, why))
            return std::unexpected(why);
    }
    host.destroy_all_forms();
    const auto reopened = eobjparse::LoadProjectBytes(eobjparse::WriteProjectBytes(doc.raw));
    if (!reopened) return std::unexpected(reopened.error().ToString());
    for (size_t i = 0; i < reopened->resource.forms.size(); ++i) {
        const auto& form = reopened->resource.forms[i];
        const auto added_it = std::ranges::find(form.units, added_unit_ids[i], &sec::FormUnit::id);
        if (form.menus.size() != 1 || form.menus.front().dataType != menu->type_id ||
            added_it == form.units.end() || added_it->left != 31 || added_it->top != 37 ||
            added_it->events.size() != 1 || !reopened->program.FindHandler(added_it->events.front().handlerId))
            return std::unexpected("重开工程时菜单或新组件未保留。");
        if (!host.load_form_from_project({}, form, why)) return std::unexpected(why);
    }
    return {};
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--unit-test") {
        if (const auto result = run_unit_tests(); !result) {
            std::fprintf(stderr, "easy_migrate unit-test FAIL: %s\n", result.error().c_str());
            return 1;
        }
        std::puts("easy_migrate unit-test PASS");
        return 0;
    }
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--pipe") {
        ::Sleep(30000); // 专用于测试宿主启动超时
        return 1;
    }
    if (argc == 5 && std::wstring_view(argv[1]) == L"--make-legacy-ec") {
        auto loaded = eobjparse::LoadProjectFile(argv[2]);
        if (!loaded) {
            std::fprintf(stderr, "load failed: %s\n", loaded.error().ToString().c_str());
            return 1;
        }
        auto& p = *loaded;
        p.systemInfo.target = sec::CompileTarget::WindowsModule;
        for (auto& h : p.program.handlers) {
            h.flags |= 8u;
            for (auto& v : h.localVariables) v.name.clear();
            h.code.statementOffsets.clear();
            h.code.offsets.clear();
            h.code.blocks.clear();
        }
        auto write_out = [](const wchar_t* path, const eobjparse::bytes& raw) -> bool {
            HANDLE f = ::CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (f == INVALID_HANDLE_VALUE) return false;
            DWORD n = 0;
            const bool ok = ::WriteFile(f, raw.data(), static_cast<DWORD>(raw.size()), &n, nullptr) && n == raw.size();
            ::CloseHandle(f);
            return ok;
        };
        auto plain = eobjparse::PublishModuleArchive(p, {});
        eobjparse::PublishModuleOptions enc_opt{.protectWithPassword = true, .passwordUtf8 = "secret", .hintUtf8 = "hint"};
        auto enc = eobjparse::PublishModuleArchive(p, enc_opt);
        if (!plain || !write_out(argv[3], *plain) || !enc || !write_out(argv[4], *enc)) {
            std::fprintf(stderr, "publish .ec failed\n");
            return 1;
        }
        return 0;
    }
    if (argc != 3) return 1;
    if (const auto result = verify_designer(argv[1], argv[2]); !result) {
        std::fprintf(stderr, "%s\n", result.error().c_str());
        return 1;
    }
    std::puts("designer round-trip OK");
    return 0;
}
