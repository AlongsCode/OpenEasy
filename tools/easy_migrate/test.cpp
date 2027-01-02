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

#include "test_helpers.hpp"

using namespace migrate;
using namespace migrate::test_detail;
#define REQ EM_TEST_REQ

namespace migrate::test_detail {

edk::bytes make_var_ref(u32 id, const std::vector<std::pair<u32, u32>>& members) {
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
                     const std::vector<edk::bytes>& args, u16 flags) {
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

edk::bytes make_call_stmt(u32 cmd, u16 slot, const std::vector<edk::bytes>& args, u16 flags) {
    return make_call(false, cmd, slot, {}, args, flags);
}

edk::bytes make_recv_chain(u32 var_id, const std::vector<std::pair<u32, u32>>& members) {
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

edk::bytes join_stmts(const std::vector<edk::bytes>& list, std::vector<u32>* offsets_out) {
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
                         std::vector<sec::Variable> params, u32 flags) {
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

sec::Handler make_handler(u32 id, u32 asm_id, std::string name, edk::bytes stmts,
                          std::vector<u32> offs, u32 flags, u32 ret) {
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

sec::LibraryDescriptor make_lib(std::string file, std::string guid, std::string name,
                                bool well_formed, u32 major, u32 minor) {
    sec::LibraryDescriptor d{};
    d.file = std::move(file);
    d.guid = std::move(guid);
    d.name = std::move(name);
    d.wellFormed = well_formed;
    d.major = major;
    d.minor = minor;
    return d;
}

sec::DataType make_dt(u32 id, std::string name, std::vector<sec::Variable> members, u32 flags) {
    sec::DataType dt{};
    dt.id = id;
    dt.flags = flags;
    dt.name = std::move(name);
    dt.memberCount = static_cast<u32>(members.size());
    dt.memberList = std::move(members);
    return dt;
}

sec::Assembly make_asm(u32 id, std::string name, std::vector<u32> members, u32 owner,
                       u32 base_cls, std::vector<sec::Variable> vars) {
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
                                 sec::ConstantValue::Kind vkind, std::string text, edk::bytes bin) {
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

Project build_project(const edk::bytes& stmt, bool include_ext_lib, std::vector<u32> offsets) {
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

} // namespace migrate::test_detail

namespace {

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

    return run_extended_unit_tests();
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
