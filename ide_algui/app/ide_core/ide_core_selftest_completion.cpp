#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_designer_ops.hpp"
#include "ide_core/ide_lib_usage.hpp"
#include "ide_core/ide_pinyin.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include "eobjparse/program/statement.hpp"

#include <future>
#include <unordered_set>

namespace easycore_ide::core_selftest {

void run_core_tests_completion(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    const CoreLibGuard& core_lib = ctx.core_lib;

    // 实时未保存符号补全、零字符触发(#/./&/类型列)、抑制规则、精准展开、签名提示、运算符/关键字去重、悬停提示
    {
        const std::string live_asm =
            ".版本 2\n.程序集 程序集_自检\n.程序集变量 缓存标志, 逻辑型\n\n"
            ".子程序 _启动子程序, 整数型\n.参数 输入序号, 整数型, 参考\n"
            ".局部变量 临时结果, 系统时间结构\n.局部变量 主按钮, 按钮\n返回 (0)\n\n"
            ".子程序 辅助计算, 文本型, 公开\n.参数 数值, 整数型\n.参数 状态标记, 逻辑型, 参考\n.参数 说明文本, 文本型, 可空\n返回 (\"\")\n";
        const std::string live_globals = ".版本 2\n.全局变量 远程超时, 整数型, 公开\n";
        const std::string live_consts  = ".版本 2\n.常量 实时版本号, \"2.6.0\", 公开\n";
        const std::string live_types   = ".版本 2\n.数据类型 系统时间结构, 公开\n    .成员 年, 短整数型\n    .成员 毫秒, 短整数型\n";
        const std::string live_dll     = ".版本 2\n.DLL命令 取系统本地时间, , 公开\n.DLL库 kernel32.dll\n.DLL入口 GetLocalTime\n.DLL参数 时间包, 系统时间结构, 传址\n";
        const std::string live_cls     = ".版本 2\n.类 校验器基类, , 公开\n.子程序 执行校验, 逻辑型, 公开\n返回 (真)\n";

        auto make_req = [&](std::string_view line, CompletionCellRole role = CompletionCellRole::Statement, bool manual = false) {
            CompletionRequest q;
            q.sdk = &sdk; q.live_active_source = live_asm; q.live_active_sub = "_启动子程序";
            q.live_extra_sources = {live_globals, live_consts, live_types, live_dll, live_cls};
            q.line_utf8 = line; q.caret_byte = line.size(); q.role = role; q.manual_trigger = manual;
            return q;
        };

        const auto r_loc = collect_ide_completions(make_req("lsjg"));
        const auto r_par = collect_ide_completions(make_req("srxh"));
        const auto r_asv = collect_ide_completions(make_req("hcbz"));
        const auto r_glb = collect_ide_completions(make_req("yccs"));
        const auto r_sub = collect_ide_completions(make_req("fzjs"));
        const auto r_dll = collect_ide_completions(make_req("GetLocal"));
        const auto r_hsh = collect_ide_completions(make_req("#"));
        const auto r_dot = collect_ide_completions(make_req("临时结果."));
        const auto r_fwd = collect_ide_completions(make_req("临时结果．hm"));
        const auto r_btn = collect_ide_completions(make_req("主按钮."));
        const auto r_amp = collect_ide_completions(make_req("&"));
        const auto r_typ = collect_ide_completions(make_req("", CompletionCellRole::TypeDecl));
        const auto r_bas = collect_ide_completions(make_req("", CompletionCellRole::BaseClassDecl));
        CompletionRequest mid = make_req("xx信息"); mid.caret_byte = 2;
        const bool mid_auto_off = collect_ide_completions(mid).items.empty();
        mid.manual_trigger = true;
        req(!r_loc.items.empty() && r_loc.items[0].kind == CompletionKind::LocalVar && r_loc.items[0].label == "临时结果" &&
                !r_par.items.empty() && r_par.items[0].kind == CompletionKind::Param &&
                !r_asv.items.empty() && r_asv.items[0].kind == CompletionKind::AssemblyVar &&
                !r_glb.items.empty() && r_glb.items[0].kind == CompletionKind::GlobalVar &&
                !r_sub.items.empty() && r_sub.items[0].is_callable && has_completion_label(r_dll, "取系统本地时间") &&
                !r_hsh.items.empty() && r_hsh.items[0].label == "#实时版本号" && has_completion_label(r_hsh, "#换行符") &&
                r_dot.items.size() == 2 && !r_fwd.items.empty() && r_fwd.items[0].label == "毫秒" &&
                has_completion_label(r_btn, "标题") && has_completion_label(r_btn, "移动") &&
                has_completion_label(r_amp, "&辅助计算") && has_completion_label(r_typ, "系统时间结构") &&
                has_completion_label(r_bas, "校验器基类") &&
                collect_ide_completions(make_req("信息框 (\"#")).items.empty() &&
                collect_ide_completions(make_req("信息框 (“xxk")).items.empty() &&
                collect_ide_completions(make_req("' xxk")).items.empty() &&
                collect_ide_completions(make_req("42")).items.empty() &&
                collect_ide_completions(make_req("临时结果")).items.empty() &&
                !collect_ide_completions(make_req("临时结果", CompletionCellRole::Statement, true)).items.empty() &&
                !match_symbol_utf8("信息框", "MsgBox", "框") && mid_auto_off && !collect_ide_completions(mid).items.empty(),
            "实时符号补全、零字符触发(#/./&/类型/基类)与字符串/注释/词中抑制");

        // 精准自动展开：前缀/单字母/字面量/已带括号拒绝，精准拼音/混拼/嵌套/and-or/ASCII碰撞放行
        bool exp_ok = true;
        for (const char* no : {"xx", "xinxi", "信息", "Msg", "#huan", "j", "42", "信息ku", "信x", "临时结果", "' xxk"}) {
            if (resolve_exact_auto_expand(make_req(no)).active) exp_ok = false;
        }
        CompletionRequest has_p = make_req("信息框 ()"); has_p.caret_byte = std::string_view("信息框").size();
        CompletionRequest nested = make_req("调试输出 (取文本zb  （字符串, 2）)");
        nested.caret_byte = std::string_view("调试输出 (取文本zb").size();
        const auto ex_nested = resolve_exact_auto_expand(nested);
        const auto ex_xxk = resolve_exact_auto_expand(make_req("xxk"));
        const auto ex_mix = resolve_exact_auto_expand(make_req("信息k"));
        const auto ex_and = resolve_exact_auto_expand(make_req("and"));
        const auto ex_or  = resolve_exact_auto_expand(make_req("or"));
        CompletionRequest q_ascii;
        q_ascii.live_active_source = ".程序集 演示\n.子程序 ab\n.子程序 按步\n";
        q_ascii.line_utf8 = "ab"; q_ascii.caret_byte = 2; q_ascii.manual_trigger = true;
        req(exp_ok && !resolve_exact_auto_expand(has_p).active &&
                !resolve_exact_auto_expand(make_req("zs", CompletionCellRole::TypeDecl)).active &&
                resolve_exact_auto_expand(make_req(";z")).insert_text == "真" &&
                ex_xxk.active && ex_xxk.insert_text == "信息框" && ex_xxk.is_callable &&
                ex_mix.active && ex_mix.match_kind == SymbolMatchKind::PinyinMixedExact &&
                resolve_exact_auto_expand(make_req("xinxikuang")).insert_text == "信息框" &&
                resolve_exact_auto_expand(make_req("MsgBox")).insert_text == "信息框" &&
                resolve_exact_auto_expand(make_req("zsx", CompletionCellRole::TypeDecl)).insert_text == "整数型" &&
                resolve_exact_auto_expand(make_req("#hhf")).insert_text == "#换行符" &&
                resolve_exact_auto_expand(make_req("主按钮.bt")).insert_text == "标题" &&
                resolve_exact_auto_expand(make_req("rgz")).is_block_keyword &&
                ex_nested.active && ex_nested.insert_text == "取文本左边" && ex_nested.suffix_has_paren &&
                ex_and.active && ex_and.insert_text == "且" && ex_or.active && ex_or.insert_text == "或" &&
                resolve_exact_auto_expand(q_ascii).insert_text == "ab",
            "精准自动展开(前缀拒绝/混拼/嵌套/and-or/ASCII 精确匹配保护)");

        // 实时参数签名提示、变参/定参判定、运算符映射、流程关键字去重
        const auto s0 = resolve_signature_help(make_req("信息框 (\"hi\""));
        const auto s1 = resolve_signature_help(make_req("信息框 (\"hi, comma\", 0"));
        const auto s2 = resolve_signature_help(make_req("信息框 (\"hi\", 到文本 (1, 2), "));
        const auto si = resolve_signature_help(make_req("信息框 (\"hi\", 到文本 ("));
        const auto sf = resolve_signature_help(make_req("信息框 （\"hi\"， 0， "));
        const auto sl = resolve_signature_help(make_req("辅助计算 (42, "));
        const auto sd = resolve_signature_help(make_req("取系统本地时间 ("));
        const auto sm = resolve_signature_help(make_req("主按钮.移动 (10, 20, "));
        CompletionRequest vreq; vreq.sdk = &sdk;
        const auto r_lt = collect_ide_completions(make_req("xy"));
        const auto r_le = collect_ide_completions(make_req("小于"));
        const auto r_ch = collect_ide_completions(make_req("连续赋值"));
        const auto* c_lt = find_completion_candidate(r_lt, "小于");
        const auto* c_le = find_completion_candidate(r_le, "小于或等于");
        const auto* c_ch = find_completion_candidate(r_ch, "连续赋值");
        const auto r_sw = collect_ide_completions(make_req("switch"));
        bool dedup_ok = true;
        for (const char* pfx : {"pd", "rg", "jc", "fh"}) {
            const auto r = collect_ide_completions(make_req(pfx));
            std::unordered_set<std::string_view> seen;
            for (const auto& it : r.items) if (!seen.insert(it.label).second) dedup_ok = false;
        }
        req(s0.active && s0.active_param == 0 && s1.active_param == 1 && s2.active_param == 2 &&
                si.callee_name == "到文本" && sf.active_param == 2 &&
                sl.active && sl.active_param == 1 && sl.params[1].flags.contains("参考") &&
                sd.active && sm.active && sm.params[2].name == "宽度" &&
                !resolve_signature_help(make_req("信息框 (\"hi\", 0)")).active &&
                resolve_call_signature(vreq, "标准输出").variadic &&
                resolve_call_signature(vreq, "调试输出").variadic &&
                !resolve_call_signature(vreq, "信息框").variadic &&
                !resolve_call_signature(vreq, "不存在的命令名").active &&
                c_lt && c_lt->insert_text == "＜" && !c_lt->is_callable &&
                c_le && c_le->insert_text == "≤" && (!c_ch || c_ch->is_callable) &&
                dedup_ok && has_completion_label(r_sw, "判断") && !has_completion_label(r_sw, "判断开始"),
            "签名提示(嵌套/全角/变参/定参)、运算符映射与流程关键字去重");

        // 悬停提示(10 类符号 + 表头指南 + 声明单元格)与扩展基本类型(正整数型/平台整数型)往返
        auto hover = [&](std::string_view line, std::string_view needle) {
            const auto b = make_req(line);
            HoverTipRequest h;
            h.sdk = b.sdk; h.live_active_source = b.live_active_source; h.live_active_sub = b.live_active_sub;
            h.live_extra_sources = b.live_extra_sources; h.line_utf8 = line;
            const size_t pos = line.find(needle);
            h.hover_byte = (pos == std::string_view::npos) ? 0u : pos;
            return resolve_ide_hover_tip(h);
        };
        HoverTipRequest hh; hh.on_heading = true; hh.heading_utf8 = "在库中对应命令名:";
        const auto h_hdr = resolve_ide_hover_tip(hh);
        HoverTipRequest hd; hd.sdk = &sdk; hd.live_extra_sources = {live_types};
        hd.decl_kind = HoverDeclKind::Local; hd.row_cells = {"临时结果", "系统时间结构", "静态", "", "备注"};
        hd.column = 1; const auto h_dt = resolve_ide_hover_tip(hd);
        hd.column = 2; const auto h_fl = resolve_ide_hover_tip(hd);
        CompletionRequest pt_req; pt_req.sdk = &sdk; pt_req.role = CompletionCellRole::TypeDecl;
        pt_req.line_utf8 = "pt"; pt_req.caret_byte = 2;
        const auto pt_res = collect_ide_completions(pt_req);
        IdeProjectDoc u32d; CodeCommitResult u32cr;
        (void)create_new_project(ProjectTemplateKind::WinConsole, "无符号", {}, u32d);
        const bool u32ok = commit_assembly_source(u32d.raw, 0,
            ".版本 2\n.程序集 集1\n.子程序 校验, 正整数型\n.局部变量 a, 正整数型\n.局部变量 h, 平台整数型\n返回 (a)\n",
            sdk, u32cr);
        const std::string u32fmt = ec::core::format_assembly_source(u32d.raw, 0, &sdk);
        req(hover("临时结果.毫秒 ＝ 12", "临时结果").expr_matched == "临时结果" &&
                hover("临时结果.毫秒 ＝ 12", "毫秒").title == "系统时间结构.毫秒" &&
                hover("主按钮.标题 ＝ \"x\"", "标题").return_type == "文本型" &&
                hover("主按钮.移动 (1, 2)", "移动").signature.contains("左边") &&
                hover("信息框 (#实时版本号 ＋ #换行符)", "#实时版本号").kind == CompletionKind::Constant &&
                hover("信息框 (#实时版本号 ＋ #换行符)", "换行符").description.contains("回车符") &&
                hover("指针 ＝ &辅助计算", "辅助计算").return_type == "子程序指针" &&
                hover("取系统本地时间 (临时结果)", "取系统本地时间").meta_line.contains("GetLocalTime") &&
                hover("信息框 (\"内部\", 42) ' 注释", "信息框").return_type == "整数型" &&
                !hover("信息框 (\"内部\", 42) ' 注释", "内部").active &&
                !hover("信息框 (\"内部\", 42) ' 注释", "注释").active &&
                h_hdr.active && h_hdr.is_header_guide && h_dt.description.contains("毫秒") && h_fl.is_header_guide &&
                has_completion_label(pt_res, "平台整数型") && has_completion_label(pt_res, "平台正整数型") &&
                u32ok && u32fmt.contains(".局部变量 a, 正整数型") && u32fmt.contains(".局部变量 h, 平台整数型"),
            "10 类悬停提示、声明表指南与扩展基本类型(正整数型/平台整数型)往返");
    }

    // ERT/UniversalApp 模板、目标切换守卫、UiKind 视图切换、Page 生命周期与全量 :: 重名消歧
    {
        using Target = eobjparse::sections::CompileTarget;
        CoreLibraryMeta runtime{edk::abi::kErtLibraryGuid, "ERT", 1, 0};
        CoreLibraryMeta legacy{edk::abi::kCoreLibraryGuid, "krnln", 5, 0};
        IdeProjectDoc con, uni, uni_re, win;
        std::string uerr;
        const std::string uni_p = fs_path_to_utf8(tmp / "uni_blank.e");
        ec::core::TrustRegistry tr;
        bool ok = edk::runtime::matches("ert", edk::abi::kErtLibraryGuid) &&
            !edk::runtime::matches("ert", edk::abi::kCoreLibraryGuid) &&
            !create_new_project(ProjectTemplateKind::WinForm, "旧", legacy, uni) &&
            create_new_project(ProjectTemplateKind::WinConsole, "控", runtime, con) &&
            con.raw.program.libraries.size() == 2 && con.raw.program.libraries.back().guid == edk::abi::kWin32LibraryGuid &&
            tr.is_builtin_safe(con.raw.program.libraries.front()) &&
            create_new_project(ProjectTemplateKind::WinForm, "窗", runtime, win) &&
            win.raw.resource.forms[0].units[0].dataType == 0x00020001u &&
            create_new_project(ProjectTemplateKind::UniversalApp, "全平台", runtime, uni) &&
            save_project_to_file(uni, uni_p, uerr) && load_project_from_file(uni_p, "", uni_re, uerr) &&
            uni_re.raw.program.libraries.back().guid == edk::abi::kAlGuiLibraryGuid &&
            uni_re.raw.program.handlers[0].name == "_主界面_创建完毕" &&
            project_target_change_error(win.raw, Target::LinuxConsole).empty() &&
            !project_target_change_error(con.raw, Target::UniversalApp).empty();

        // 混入 Win32 窗体的 UniversalApp 构建前报 10202
        auto malformed = uni; malformed.raw.resource.forms.push_back(win.raw.resource.forms[0]);
        const auto blk = run_easycl_build(malformed, BuildRequest{.arch = BuildArch::LinuxX64}, {});
        ok = ok && !blk.ok && !blk.diagnostics.empty() && blk.diagnostics[0].code == "10202";

        // UiKind(Win32/AlGui/None) 过滤第三方 UniversalUnit + krnln 0x04000000 控件不被误判为 UniversalUnit
        SdkMetadataIndex view;
        SdkTypeMeta old_b, new_b, hid_b, chart;
        old_b.type_id = 0x20001u; old_b.library_slot = 1; old_b.is_window_unit = true; old_b.name = "按钮";
        hid_b = old_b; hid_b.type_id = 0x20002u; hid_b.name = "隐藏"; hid_b.hidden = true;
        SdkCommandMeta img_c; img_c.library_slot = 1; img_c.command_id = 1; img_c.category = 1; img_c.name = "图片缩放";
        SdkCommandMeta btn_c = img_c; btn_c.command_id = 2; btn_c.name = "取得按钮"; btn_c.return_type = old_b.type_id;
        view.replace_library_metadata(1, {img_c, btn_c}, {old_b, hid_b}, {});
        new_b = old_b; new_b.library_slot = 2; new_b.type_id = 0x30001u; new_b.state |= edk::abi::ldt_universal_unit;
        SdkLibraryInfo li_algui; li_algui.file_stem = "algui"; li_algui.guid = edk::abi::kAlGuiLibraryGuid;
        view.replace_library_metadata(2, {}, {new_b}, {}, li_algui);
        chart = new_b; chart.library_slot = 3; chart.type_id = 0x40001u; chart.name = "全平台图表"; chart.english = "custom_chart";
        SdkEventMeta ch_ev; ch_ev.name = "选中点改变";
        ch_ev.explain = edk::universal::event_description("change", "返回假保持原值");
        ch_ev.return_type = edk::abi::sdt_bool;
        ch_ev.args = {SdkEventArgMeta{edk::abi::sdt_int, false, "序号", ""}};
        ch_ev.decode_universal_description();
        chart.events = {ch_ev};
        SdkLibraryInfo li_cui; li_cui.file_stem = "custom_ui";
        view.replace_library_metadata(3, {}, {chart}, {}, li_cui);

        ok = ok && view.find_type_by_name("按钮")->type_id == old_b.type_id && !view.find_type_by_name("全平台图表");
        view.set_ui_kind(edk::runtime::UiKind::AlGui);
        auto utypes = universal_types(view);
        const auto cevs = collect_unit_events(view, utypes.resolve("custom_chart"), "图表1");
        utypes.add(0x50001u, "custom_chart", "同名图表");
        bool amb = false;
        const auto* klbl = sdk.find_type_by_name("标签");
        ok = ok && view.find_type_by_name("按钮")->type_id == new_b.type_id && view.find_type_by_name("全平台图表") &&
            !view.find_command("取得按钮", true) && cevs.size() == 1 && cevs[0].explain == "返回假保持原值" &&
            !utypes.resolve("custom_chart", &amb) && amb &&
            klbl && !klbl->ui_unavailable && !edk::runtime::is_universal_unit(klbl->state);

        // UniversalApp 页面插入/重命名同步 initialPage/保存重载/删除清理
        size_t fi = 0, ai = 0; std::string fname; CodeCommitResult pcr;
        ok = ok && !insert_new_form(con.raw, fname, fi, ai, true) &&
            insert_new_form(uni.raw, fname, fi, ai, true) && fname == "页面1";
        auto* home = eobjparse::universal::layout(uni.raw.resource, uni.raw.resource.forms[0]);
        if (home) home->decodedValue.text = R"({"window":{"title":"页面1","initialPage":"页面1","children":[{"type":"page_host","initialPage":"页面1"}]}})";
        IdeProjectDoc page_re;
        const std::string pg_p = fs_path_to_utf8(tmp / "pages.e");
        ok = ok && home && commit_assembly_source(uni.raw, ai,
                ".程序集 页面程序集_页面1\n.子程序 _页面1_可否离开, 逻辑型\n返回 (真)\n", view, pcr, StatementPolicy::PreservePending) &&
            rename_form(uni.raw, fi, "目录页", uerr) && home->decodedValue.text.contains("目录页") &&
            save_project_to_file(uni, pg_p, uerr) && load_project_from_file(pg_p, "", page_re, uerr) &&
            page_re.raw.program.assemblies[ai].name == "页面程序集_目录页" &&
            delete_form(page_re.raw, fi, uerr) &&
            !eobjparse::universal::layout(page_re.raw.resource, page_re.raw.resource.forms[0])->decodedValue.text.contains("initialPage");

        // Linux 目标隐藏 Windows 窗体符号但保存重载保留其 ID，切回 WindowsDll 恢复
        {
            auto raw = win.raw; size_t ow = 0; SdkMetadataIndex nat;
            auto b = old_b; b.state = edk::abi::Raw(edk::abi::OsFlag::All);
            nat.replace_library_metadata(1, {}, {b}, {});
            raw.systemInfo.target = Target::WindowsConsole;
            raw.compileConditions.target = eobjparse::sections::MacroTarget{.linuxX64 = true};
            CompletionRequest q; q.project = &raw; q.sdk = &nat; q.manual_trigger = true; q.line_utf8 = "_启动窗口";
            const uint32_t fid = raw.resource.forms[0].id;
            ok = ok && ensure_form_assembly(raw, 0, ow) &&
                commit_assembly_source(raw, ow, ".程序集 窗口程序集_启动窗口\n.子程序 窗口服务, , 公开\n.局部变量 c, 按钮\n", nat, pcr) &&
                !has_completion_label(collect_ide_completions(q), "_启动窗口") && !resolve_type_name(raw, nat, "按钮");
            raw.compileConditions.target.reset(); raw.systemInfo.target = Target::LinuxModule;
            IdeProjectDoc st = win, re; st.raw = raw;
            const std::string lp = fs_path_to_utf8(tmp / "linux_win.e");
            ok = ok && save_project_to_file(st, lp, uerr) && load_project_from_file(lp, "", re, uerr) &&
                re.raw.resource.forms[0].id == fid;
            re.raw.systemInfo.target = Target::WindowsDll; q.project = &re.raw;
            ok = ok && has_completion_label(collect_ide_completions(q), "_启动窗口") && resolve_type_name(re.raw, nat, "按钮") == b.type_id;
        }
        req(ok, "ERT/UniversalApp 模板、UiKind 视图、页面生命周期与跨平台窗体 ID 保留");

        // :: 命名空间限定、四方重名消歧、普通程序集可见性与 __HIDDEN_TEMP_MOD__ 模块桩零泄漏
        SdkMetadataIndex amb_sdk;
        auto add_prov = [&](uint16_t slot, const char* stem, const char* guid, uint16_t os) {
            SdkLibraryInfo li; li.slot = slot; li.file_stem = stem; li.name = stem; li.guid = guid; li.state = static_cast<uint32_t>(os) << 16;
            SdkCommandMeta c0; c0.library_slot = slot; c0.command_id = 0; c0.state = os; c0.category = 1; c0.name = "显示详情"; c0.english = "ShowDetail";
            SdkCommandMeta c1; c1.library_slot = slot; c1.command_id = 1; c1.state = os; c1.category = 1; c1.name = "载入"; c1.english = "Load";
            amb_sdk.replace_library_metadata(slot, {c0, c1}, {}, {}, li);
        };
        add_prov(1, "win32", edk::abi::kWin32LibraryGuid, 0x8000u);
        add_prov(2, "algui", edk::abi::kAlGuiLibraryGuid, 0xd000u);
        add_prov(3, "mobile", "103402aa29514055859ebeb2858196e3", edk::abi::cmd_os(edk::abi::os_android));
        amb_sdk.set_ui_kind(edk::runtime::UiKind::Win32);
        {
            std::promise<SdkMetadataIndex::ModuleIndex> mp;
            mp.set_value({{"模块A", "显示详情", "()", ""}, {"模块A", "取配置", "()", ""}, {"模块B", "取配置", "()", ""}, {"模块A", "独占工具", "()", ""}});
            amb_sdk.set_module_index("qual-mod", mp.get_future().share());
        }
        IdeProjectDoc md; (void)create_new_project(ProjectTemplateKind::WinConsole, "消歧", {}, md);
        md.raw.moduleRecords.present = true;
        md.raw.moduleRecords.modules.push_back(eobjparse::sections::ModuleRecord{.name = "模块A", .path = "$modA.ec"});
        const size_t at = insert_new_assembly(md.raw, false, "工具集");
        const size_t aa = insert_new_assembly(md.raw, false, "程序集A");
        const size_t ab = insert_new_assembly(md.raw, false, "程序集B");
        CodeCommitResult cr;
        (void)commit_assembly_source(md.raw, 0, ".程序集 示例\n.子程序 _启动子程序\n", amb_sdk, cr);
        (void)commit_assembly_source(md.raw, at, ".程序集 工具集\n.子程序 显示详情, , 公开\n.子程序 载入, , 公开\n", amb_sdk, cr);
        (void)commit_assembly_source(md.raw, aa, ".程序集 程序集A\n.子程序 RGB到ARGB, 整数型, 公开\n.子程序 内部助手\n", amb_sdk, cr);
        CodeCommitResult cr_w1013;
        const bool w1013_ok =
            commit_assembly_source(md.raw, ab, ".程序集 程序集B\n.子程序 RGB到ARGB, 整数型, 公开\n.子程序 B私有\n", amb_sdk, cr_w1013) &&
            cr_w1013.ok && !has_commit_error_code(cr_w1013, "E1013") &&
            std::any_of(cr_w1013.diagnostics.begin(), cr_w1013.diagnostics.end(),
                        [](const CodeCompileDiagnostic& d) {
                            return d.kind == 1 && d.code == "W1013" && d.message.contains("::");
                        });

        CompletionRequest q; q.sdk = &amb_sdk; q.project = &md.raw; q.assembly = &md.raw.program.assemblies[0];
        q.line_utf8 = "显示详情"; q.caret_byte = q.line_utf8.size();
        const auto r4 = collect_ide_completions(q);
        q.line_utf8 = "程序集A::"; q.caret_byte = q.line_utf8.size();
        const auto ra_ext = collect_ide_completions(q);
        CompletionRequest q_in_a = q; q_in_a.assembly = &md.raw.program.assemblies[aa];
        const auto ra_self = collect_ide_completions(q_in_a);
        CodeCommitResult c_amb, c_ok;
        const bool qual_ok =
            w1013_ok &&
            !amb_sdk.find_global_command("mobile::显示详情", edk::abi::OsFlag::Windows) &&
            amb_sdk.find_global_command("mobile::显示详情", edk::abi::OsFlag::Android) != nullptr &&
            has_completion_label(r4, "工具集::显示详情") && has_completion_label(r4, "模块A::显示详情") &&
            has_completion_label(r4, "win32::显示详情") && has_completion_label(r4, "algui::显示详情") &&
            !resolve_exact_auto_expand(CompletionRequest{.project = &md.raw, .assembly = q.assembly, .sdk = &amb_sdk, .line_utf8 = "显示详情", .caret_byte = 12}).active &&
            has_completion_label(ra_ext, "RGB到ARGB") && has_completion_label(ra_ext, "内部助手") &&
            has_completion_label(ra_self, "内部助手") &&
            resolve_call_signature(q, "程序集A::内部助手").active &&
            resolve_call_signature(q, "modA::显示详情").active &&
            !commit_assembly_source(md.raw, 0, ".程序集 示例\n.子程序 _启动子程序\n显示详情 ()\n", amb_sdk, c_amb) &&
            commit_assembly_source(md.raw, 0,
                ".程序集 示例\n.子程序 _启动子程序\n工具集::显示详情 ()\n模块A::显示详情 ()\nmodA::显示详情 ()\nwin32::显示详情 ()\n程序集A::RGB到ARGB ()\n程序集A::内部助手 ()\n程序集B::B私有 ()\n",
                amb_sdk, c_ok);

        // 离线 __HIDDEN_TEMP_MOD__ 双模块碰撞桩：零泄漏内部名、同模块重复桩去重、module:: 消歧
        IdeProjectDoc off; (void)create_new_project(ProjectTemplateKind::WinConsole, "离线桩", {}, off);
        auto add_stub = [&](uint32_t base, uint32_t aid, const char* mn, std::initializer_list<std::pair<uint32_t, const char*>> subs) {
            eobjparse::sections::Assembly a{.id = aid, .name = "__HIDDEN_TEMP_MOD__"};
            for (auto [hid, nm] : subs) {
                a.members.push_back(hid);
                off.raw.program.handlers.push_back(eobjparse::sections::Handler{.id = hid, .assembly = aid, .flags = 0x80u, .name = nm});
            }
            off.raw.program.assemblies.push_back(a);
            off.raw.moduleRecords.present = true;
            off.raw.moduleRecords.modules.push_back(eobjparse::sections::ModuleRecord{.name = mn, .path = std::string("$") + mn + ".ec", .ranges = {{base, 16u}}});
        };
        add_stub(0x09060000u, 0x09060001u, "ExuiApi", {{0x04060002u, "RGB到ARGB"}, {0x04060003u, "ATU"}, {0x04060004u, "ATU"}});
        add_stub(0x09070000u, 0x09070001u, "ExuiFunc", {{0x04070002u, "RGB到ARGB"}});
        SdkMetadataIndex esdk;
        CompletionRequest q2{.project = &off.raw, .assembly = &off.raw.program.assemblies[0], .sdk = &esdk, .line_utf8 = "RGB到ARGB", .caret_byte = 12};
        const auto ro = collect_ide_completions(q2);
        q2.line_utf8 = "ATU"; q2.caret_byte = 3; q2.manual_trigger = true;
        const auto ratu = collect_ide_completions(q2);
        q2.line_utf8 = "__HIDDEN_TEMP_MOD__::"; q2.caret_byte = q2.line_utf8.size(); q2.manual_trigger = false;
        CodeCommitResult ob, oh, oq;
        req(qual_ok && has_completion_label(ro, "ExuiApi::RGB到ARGB") && has_completion_label(ro, "ExuiFunc::RGB到ARGB") &&
                ratu.items.size() == 1 && ratu.items[0].label == "ATU" &&
                collect_ide_completions(q2).items.empty() &&
                resolve_call_signature(q2, "ExuiApi::RGB到ARGB").active &&
                !resolve_call_signature(q2, "__HIDDEN_TEMP_MOD__::RGB到ARGB").active &&
                !commit_assembly_source(off.raw, 0, ".程序集 程序集1\n.子程序 _启动子程序\nRGB到ARGB ()\n", esdk, ob) &&
                !commit_assembly_source(off.raw, 0, ".程序集 程序集1\n.子程序 _启动子程序\n__HIDDEN_TEMP_MOD__::RGB到ARGB ()\n", esdk, oh) &&
                commit_assembly_source(off.raw, 0, ".程序集 程序集1\n.子程序 _启动子程序\nExuiApi::RGB到ARGB ()\n", esdk, oq),
            "四方重名 :: 消歧、普通程序集可见性与 __HIDDEN_TEMP_MOD__ 模块桩零泄漏");

        // 冲突前缀完整流程：窗口程序集::（非公开）、模块别名/stem::、核心库别名(ert/krnln/系统核心支持库/核心支持库)、
        // 含空格支持库去空格显示名、#前缀::常量、&前缀::子程序、0x40 待编译语句库占用统计与 scoped_batch
        {
            SdkMetadataIndex pfx_sdk;
            {
                auto batch = pfx_sdk.scoped_batch();
                pfx_sdk.add_library_metadata(0u, core_lib.info, eobjparse::text::Charset::Utf8, core_lib.path_utf8);
                auto add_pfx_lib = [&](uint16_t slot, const char* stem, const char* disp_name, const char* guid) {
                    SdkLibraryInfo li;
                    li.slot = slot;
                    li.file_stem = stem;
                    li.name = disp_name;
                    li.guid = guid;
                    li.state = static_cast<uint32_t>(edk::abi::cmd_os(edk::abi::os_win)) << 16;
                    SdkCommandMeta c0;
                    c0.library_slot = slot;
                    c0.command_id = 0;
                    c0.state = edk::abi::cmd_os(edk::abi::os_win);
                    c0.category = 1;
                    c0.return_type = edk::abi::sdt_int;
                    c0.name = "重名库命令";
                    c0.english = "DupLibCmd";
                    SdkConstMeta k0;
                    k0.library_slot = slot;
                    k0.encoded_id = (1u << 16u) | static_cast<uint32_t>(slot + 1u);
                    k0.const_type = static_cast<int16_t>(edk::abi::ConstType::Text);
                    k0.text_value = stem;
                    k0.name = "重名库常量";
                    k0.english = "DupLibConst";
                    pfx_sdk.replace_library_metadata(slot, {c0}, {}, {k0}, std::move(li));
                };
                add_pfx_lib(1u, "win32", "Win32 基础支持库", edk::abi::kWin32LibraryGuid);
                add_pfx_lib(2u, "spec", "特殊功能 支持库", "a512548e76954b6e92c21055517615b0");
            }

            IdeProjectDoc pdoc;
            bool pfx_ok = create_new_project(ProjectTemplateKind::WinForm, "冲突前缀全量", {}, pdoc);
            if (pdoc.raw.program.libraries.size() < 3u) {
                pdoc.raw.program.libraries.push_back(eobjparse::sections::LibraryDescriptor{
                    .file = "spec", .guid = "a512548e76954b6e92c21055517615b0", .name = "特殊功能 支持库", .major = 1, .minor = 0
                });
            }
            size_t win_ai = 0;
            pfx_ok = pfx_ok && ensure_form_assembly(pdoc.raw, 0, win_ai);
            const size_t caller_ai = insert_new_assembly(pdoc.raw, false, "调用程序集");
            const size_t cls_ai = insert_new_assembly(pdoc.raw, true, "禁止裸调类");

            // 注入带别名与独立文件名 stem 的导入易模块桩（含隐藏模块常量）
            {
                eobjparse::sections::Assembly ma{.id = 0x09080001u, .name = "__HIDDEN_TEMP_MOD__"};
                ma.members.push_back(0x04080002u);
                pdoc.raw.program.assemblies.push_back(std::move(ma));
                pdoc.raw.program.handlers.push_back(eobjparse::sections::Handler{
                    .id = 0x04080002u, .assembly = 0x09080001u, .flags = 0x80u, .name = "模块助手"
                });
                eobjparse::sections::ResourceConstant mc;
                mc.id = 0x18080003u;
                mc.type = eobjparse::sections::kConstantPublicFlag | eobjparse::sections::kConstantHiddenFlag;
                mc.hidden = true;
                mc.kind = edk::ids::ResourceKind::Constant;
                mc.name = "模块常值";
                mc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
                mc.decodedValue.text = "mod_val";
                pdoc.raw.resource.constants.push_back(std::move(mc));
                pdoc.raw.moduleRecords.present = true;
                pdoc.raw.moduleRecords.modules.push_back(eobjparse::sections::ModuleRecord{
                    .name = "模块别名", .path = "$mod_stem_demo.ec", .ranges = {{0x09080000u, 16u}}
                });
            }

            CodeCommitResult wcr, ccr, okcr, bad_cls1, bad_cls2;
            const std::string win_asm_name = pdoc.raw.program.assemblies[win_ai].name;
            pfx_ok = pfx_ok &&
                commit_assembly_source(pdoc.raw, win_ai,
                    ".程序集 " + win_asm_name + "\n.子程序 窗内私有, 整数型\n返回 (1)\n", pfx_sdk, wcr) &&
                commit_assembly_source(pdoc.raw, cls_ai,
                    ".类 禁止裸调类\n.子程序 _初始化\n.子程序 _销毁\n.子程序 类方法, 整数型, 公开\n返回 (2)\n", pfx_sdk, ccr);

            const std::string caller_src =
                ".程序集 调用程序集\n"
                ".子程序 测试全前缀, 整数型\n"
                ".局部变量 文本, 文本型\n"
                ".局部变量 指针, 子程序指针\n"
                "文本 ＝ ert::到文本 (1) ＋ 系统核心支持库::到文本 (2) ＋ 核心支持库::到文本 (3) ＋ krnln::到文本 (4)\n"
                "文本 ＝ #ert::换行符 ＋ #系统核心支持库::换行符 ＋ #核心支持库::换行符 ＋ #krnln::换行符\n"
                "文本 ＝ #Win32基础支持库::重名库常量 ＋ #spec::重名库常量\n"
                "文本 ＝ #模块别名::模块常值 ＋ #mod_stem_demo::模块常值\n"
                "Win32基础支持库::重名库命令 ()\n"
                "spec::重名库命令 ()\n" +
                win_asm_name + "::窗内私有 ()\n"
                "模块别名::模块助手 ()\n"
                "mod_stem_demo::模块助手 ()\n"
                "指针 ＝ &" + win_asm_name + "::窗内私有\n"
                "指针 ＝ &模块别名::模块助手\n"
                "指针 ＝ &mod_stem_demo::模块助手\n"
                "返回 (0)\n";
            pfx_ok = pfx_ok &&
                commit_assembly_source(pdoc.raw, caller_ai, caller_src, pfx_sdk, okcr) && okcr.ok;
            {
                auto bad_raw1 = pdoc.raw;
                auto bad_raw2 = pdoc.raw;
                pfx_ok = pfx_ok &&
                    !commit_assembly_source(bad_raw1, caller_ai,
                        ".程序集 调用程序集\n.子程序 错类\n禁止裸调类::类方法 ()\n", pfx_sdk, bad_cls1) &&
                    !commit_assembly_source(bad_raw2, caller_ai,
                        ".程序集 调用程序集\n.子程序 错类指针\n.局部变量 p, 子程序指针\np ＝ &禁止裸调类::类方法\n", pfx_sdk, bad_cls2);
            }

            const auto used_slots = compute_used_library_slots(pdoc.raw, pfx_sdk);
            const auto spec_hits = find_library_usages(pdoc.raw, pfx_sdk, 2u);
            const bool has_spec_cmd = std::any_of(spec_hits.begin(), spec_hits.end(), [](const LibraryUsageHit& h) {
                return h.kind == "函数" && h.symbol_name == "重名库命令";
            });
            const bool has_spec_const = std::any_of(spec_hits.begin(), spec_hits.end(), [](const LibraryUsageHit& h) {
                return h.kind == "常量" && h.symbol_name == "重名库常量";
            });
            auto pq = [&](std::string_view line) {
                CompletionRequest r;
                r.sdk = &pfx_sdk;
                r.project = &pdoc.raw;
                r.assembly = &pdoc.raw.program.assemblies[caller_ai];
                r.line_utf8 = line;
                r.caret_byte = line.size();
                return r;
            };
            pfx_ok = pfx_ok &&
                pfx_sdk.find_global_command("ert::到文本", edk::abi::OsFlag::Windows) != nullptr &&
                pfx_sdk.find_global_command("krnln::到文本", edk::abi::OsFlag::Windows) != nullptr &&
                pfx_sdk.find_global_command("系统核心支持库::到文本", edk::abi::OsFlag::Windows) != nullptr &&
                pfx_sdk.find_global_command("核心支持库::到文本", edk::abi::OsFlag::Windows) != nullptr &&
                pfx_sdk.find_global_command("Win32基础支持库::重名库命令", edk::abi::OsFlag::Windows) != nullptr &&
                pfx_sdk.find_global_command("特殊功能支持库::重名库命令", edk::abi::OsFlag::Windows) != nullptr &&
                pfx_sdk.find_const("ert::换行符") != nullptr &&
                pfx_sdk.find_const("系统核心支持库::换行符") != nullptr &&
                pfx_sdk.find_const("Win32基础支持库::重名库常量") != nullptr &&
                pfx_sdk.find_const("spec::重名库常量") != nullptr &&
                used_slots.contains(0u) && used_slots.contains(1u) && used_slots.contains(2u) &&
                has_spec_cmd && has_spec_const &&
                has_completion_label(collect_ide_completions(pq(win_asm_name + "::")), "窗内私有") &&
                has_completion_label(collect_ide_completions(pq("&" + win_asm_name + "::")), "窗内私有") &&
                has_completion_label(collect_ide_completions(pq("mod_stem_demo::")), "模块助手") &&
                has_completion_label(collect_ide_completions(pq("&mod_stem_demo::")), "模块助手") &&
                has_completion_label(collect_ide_completions(pq("#mod_stem_demo::")), "模块常值") &&
                has_completion_label(collect_ide_completions(pq("#ert::")), "换行符") &&
                has_completion_label(collect_ide_completions(pq("#Win32基础支持库::")), "重名库常量") &&
                has_completion_label(collect_ide_completions(pq("Win32基础支持库::")), "重名库命令") &&
                resolve_call_signature(pq(""), win_asm_name + "::窗内私有").active &&
                resolve_call_signature(pq(""), "mod_stem_demo::模块助手").active &&
                resolve_call_signature(pq(""), "mod_stem_demo：：模块助手").active &&
                resolve_call_signature(pq(""), "ert::到文本").active &&
                resolve_call_signature(pq(""), "系统核心支持库::到文本").active &&
                resolve_call_signature(pq(""), "Win32基础支持库::重名库命令").active &&
                resolve_call_signature(pq(""), "spec::重名库命令").active &&
                !resolve_call_signature(pq(""), "禁止裸调类::类方法").active;
            req(pfx_ok, "冲突前缀完整流程(窗口程序集/模块stem/核心库别名/去空格库名/#::/&::/0x40库占用/scoped_batch)");
        }
    }

    // 目标平台(Windows/Linux)命令、类型与成员方法过滤（补全/签名/编译期拒绝）
    {
        SdkMetadataIndex osdk;
        osdk.add_library_metadata(0u, core_lib.info, eobjparse::text::Charset::Gbk, core_lib.path_utf8);
        const uint16_t cW = edk::abi::cmd_os(edk::abi::os_win), cL = edk::abi::cmd_os(edk::abi::os_linux), cB = cW | cL;
        const uint32_t dW = edk::abi::dt_os(edk::abi::os_win), dL = edk::abi::dt_os(edk::abi::os_linux), dB = dW | dL;
        auto mk_cmd = [](uint32_t id, uint16_t st, int16_t cat, const char* name) {
            SdkCommandMeta c; c.library_slot = 1; c.command_id = id; c.state = st; c.category = cat;
            c.return_type = edk::abi::sdt_int; c.name = name;
            return c;
        };
        auto mk_tp = [](uint32_t id, uint32_t st, const char* name, std::vector<uint32_t> mids = {}) {
            SdkTypeMeta t; t.type_id = id; t.library_slot = 1; t.state = st; t.name = name; t.method_cmd_ids = std::move(mids);
            return t;
        };
        std::vector<SdkCommandMeta> cmds = {
            mk_cmd(0, cW, 1, "窗口弹窗"), mk_cmd(1, cL, 1, "读取系统信号"), mk_cmd(2, cB, 1, "跨平台打印"),
            mk_cmd(3, cW, -1, "映射Win内存"), mk_cmd(4, cL, -1, "映射Posix内存"),
        };
        std::vector<SdkTypeMeta> types = {
            mk_tp((2u << 16) | 1u, dW, "Win句柄"), mk_tp((2u << 16) | 2u, dL, "Linux描述符"),
            mk_tp((2u << 16) | 3u, dB, "跨平台缓冲", {3u, 4u}),
        };
        SdkLibraryInfo li_os; li_os.slot = 1; li_os.file_stem = "osf"; li_os.name = "平台过滤库"; li_os.state = dB;
        osdk.replace_library_metadata(1u, cmds, types, {}, li_os);

        IdeProjectDoc ldoc, wdoc;
        (void)create_new_project(ProjectTemplateKind::LinuxConsole, "Lin", {}, ldoc);
        (void)create_new_project(ProjectTemplateKind::WinConsole, "Win", {}, wdoc);
        auto check_os = [&](IdeProjectDoc& d, const char* ok_cmd, const char* bad_cmd, const char* ok_tp, const char* bad_tp, const char* bad_m, const char* err_kw) {
            CompletionRequest q; q.project = &d.raw; q.sdk = &osdk; q.line_utf8 = ok_cmd; q.caret_byte = std::strlen(ok_cmd); q.manual_trigger = true;
            CompletionRequest qb = q; qb.line_utf8 = bad_cmd; qb.caret_byte = std::strlen(bad_cmd);
            CompletionRequest qt; qt.project = &d.raw; qt.sdk = &osdk; qt.role = CompletionCellRole::TypeDecl; qt.line_utf8 = bad_tp; qt.caret_byte = std::strlen(bad_tp); qt.manual_trigger = true;
            CodeCommitResult r1, r2, r3, r4;
            return has_completion_label(collect_ide_completions(q), ok_cmd) &&
                   !has_completion_label(collect_ide_completions(qb), bad_cmd) &&
                   !has_completion_label(collect_ide_completions(qt), bad_tp) &&
                   commit_assembly_source(d.raw, 0, std::string(".程序集 集1\n.子程序 _启动子程序, 整数型\n.局部变量 x, ") + ok_tp + "\n" + ok_cmd + " ()\n跨平台打印 ()\n返回 (0)\n", osdk, r1) &&
                   !commit_assembly_source(d.raw, 0, std::string(".程序集 集1\n.子程序 _启动子程序, 整数型\n") + bad_cmd + " ()\n", osdk, r2) && !r2.diagnostics.empty() && r2.diagnostics[0].message.contains(err_kw) &&
                   !commit_assembly_source(d.raw, 0, std::string(".程序集 集1\n.子程序 _启动子程序, 整数型\n.局部变量 x, ") + bad_tp + "\n", osdk, r3) &&
                   !commit_assembly_source(d.raw, 0, std::string(".程序集 集1\n.子程序 _启动子程序, 整数型\n.局部变量 b, 跨平台缓冲\nb.") + bad_m + " ()\n", osdk, r4);
        };
        req(check_os(ldoc, "读取系统信号", "窗口弹窗", "Linux描述符", "Win句柄", "映射Win内存", "不支持当前 Linux 目标平台") &&
                check_os(wdoc, "窗口弹窗", "读取系统信号", "Win句柄", "Linux描述符", "映射Posix内存", "不支持当前 Windows 目标平台"),
            "Windows/Linux 目标平台命令、类型与成员方法过滤及编译期拒绝");
    }

    // 置入代码叶子子程序 @边界编码 补全与 10244-10249 编译检查（表驱动）
    {
        CompletionRequest qa{.sdk = &sdk, .line_utf8 = "@边界", .caret_byte = 7, .role = CompletionCellRole::AttrName, .attr_target = edk::attrs::TargetMask::Handler};
        CompletionRequest qv{.sdk = &sdk, .role = CompletionCellRole::AttrValue, .manual_trigger = true, .attr_target = edk::attrs::TargetMask::Handler, .attr_name = "边界编码"};
        const auto rv = collect_ide_completions(qv);
        bool ok = find_completion_candidate(collect_ide_completions(qa), "边界编码") != nullptr &&
            find_completion_candidate(rv, "UTF-8") && find_completion_candidate(rv, "GBK") && find_completion_candidate(rv, "UTF-16");

        IdeProjectDoc gdoc, ldoc; CodeCommitResult cr;
        (void)create_new_project(ProjectTemplateKind::WinConsole, "Gate", {}, gdoc);
        (void)create_new_project(ProjectTemplateKind::LinuxConsole, "LGate", {}, ldoc);
        (void)commit_datatypes_source(gdoc.raw, ".版本 2\n.数据类型 内文\n    .成员 s, 文本型\n.数据类型 外文\n    .成员 c, 内文\n.数据类型 纯数\n    .成员 n, 整数型\n", sdk, cr);
        (void)commit_globals_source(gdoc.raw, ".版本 2\n.全局变量 全局文, 文本型\n.全局变量 全局数, 整数型\n.全局变量 全局外文, 外文\n.全局变量 全局纯数, 纯数\n.全局变量 全局字体, 字体\n.全局变量 全局JSON, JSON\n", sdk, cr);
        (void)commit_dll_commands_source(gdoc.raw, ".版本 2\n.DLL命令 外测长, 整数型\n.DLL库 kernel32.dll\n.DLL入口 lstrlenA\n.DLL参数 s, 文本型\n", sdk, cr);

        // 合法放行：UTF-8 无限制 + GBK 纯置入代码叶子 + UTF-16 标量文本/纯数结构拷贝
        ok = ok && commit_assembly_source(gdoc.raw, 0,
            ".版本 2\n.程序集 集1\n.子程序 _启动子程序, 整数型\n.属性 边界编码, UTF-8\n.参数 a, 通用型\n全局文 ＝ “t”\n返回 (取文本长度 (全局文) ＋ 外测长 (全局文))\n"
            ".子程序 合法GBK, 整数型\n.属性 边界编码, GBK\n.参数 s, 文本型\n.参数 p, 通用型, 参考\n.局部变量 n, 整数型\nn ＝ 取地址 (s) ＋ 全局数 ＋ 全局纯数.n\n置入代码 ({ 144 })\n返回 (n)\n"
            ".子程序 合法UTF16, 文本型\n.属性 边界编码, UTF-16\n.参数 s, 文本型\n.局部变量 a, 纯数\n.局部变量 b, 纯数\nb ＝ a\n置入代码 ({ 144 })\n返回 (s)\n", sdk, cr);

        // 10244 (Linux 拒绝；被 @启用条件 Windows 禁用则不误报)
        IdeProjectDoc udoc; (void)create_new_project(ProjectTemplateKind::WinConsole, "LTarget", {}, udoc);
        udoc.raw.compileConditions.target = eobjparse::sections::MacroTarget{.linuxX64 = true};
        ok = ok && !commit_assembly_source(ldoc.raw, 0, ".版本 2\n.程序集 集1\n.子程序 f, 整数型\n.属性 边界编码, GBK\n置入代码 ({ 144 })\n返回 (0)\n", sdk, cr) && has_commit_error_code(cr, "10244") &&
            commit_assembly_source(udoc.raw, 0, ".版本 2\n.程序集 集1\n.子程序 f, 整数型\n.属性 启用条件, Windows\n.属性 边界编码, GBK\n置入代码 ({ 144 })\n返回 (0)\n", sdk, cr);

        struct GateCase { const char* code; const char* body; };
        const GateCase cases[] = {
            {"10245", ".属性 异步, 真\n.属性 边界编码, GBK\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10245", ".属性 可错误, 真\n.属性 边界编码, GBK\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10246", ".属性 边界编码, GBK\n' 置入代码 ({ 144 })\n返回 (0)\n"},
            {"10247", ".属性 边界编码, GBK\n.参数 s, 文本型\n置入代码 ({ 144 })\n返回 (取文本长度 (s))\n"},
            {"10247", ".属性 边界编码, GBK\n.参数 s, 文本型\n置入代码 ({ 144 })\n返回 (外测长 (s))\n"},
            {"10247", ".属性 边界编码, GBK\n.参数 j, JSON\n.局部变量 s, 文本型\ns ＝ j [“k”]\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10248", ".属性 边界编码, GBK\n.局部变量 s, 文本型, 静态\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10248", ".属性 边界编码, GBK\n.局部变量 s, 文本型\ns ＝ 全局外文.c.s\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10248", ".属性 边界编码, GBK\n.局部变量 s, 文本型\ns ＝ 全局字体.字体名称\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10248", ".属性 边界编码, GBK\n.局部变量 j, JSON\nj ＝ 全局JSON\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10249", ".属性 边界编码, GBK\n.参数 x, 通用型\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10249", ".属性 边界编码, GBK\n.参数 x, 通用型, 参考 数组\n置入代码 ({ 144 })\n返回 (0)\n"},
            {"10247", ".属性 边界编码, UTF-16\n.参数 s, 文本型\n置入代码 ({ 144 })\n返回 (s ＋ “B”)\n"},
            {"10247", ".属性 边界编码, UTF-16\n.参数 s, 文本型\n置入代码 ({ 144 })\n返回 (s ＝ “B”)\n"},
            {"10247", ".属性 边界编码, UTF-16\n.局部变量 a, 外文\n.局部变量 b, 外文\nb ＝ a\n置入代码 ({ 144 })\n返回 (0)\n"},
        };
        for (const auto& c : cases) {
            CodeCommitResult r;
            const std::string src = std::string(".版本 2\n.程序集 集1\n.子程序 测, 整数型\n") + c.body;
            if (commit_assembly_source(gdoc.raw, 0, src, sdk, r) || !has_commit_error_code(r, c.code)) ok = false;
        }
        req(ok, "@边界编码 补全、合法叶子放行与 10244-10249 非法用法拦截");
    }

    // SDK 调用参数槽规范化(normalize_statement_call_args) + 格式化往返 + 实时非阻塞语句校验
    {
        IdeProjectDoc md; size_t ai = 0; CodeCommitResult cr;
        (void)create_new_project(ProjectTemplateKind::WinForm, "规范化", {}, md);
        (void)ensure_form_assembly(md.raw, 0, ai, nullptr);
        const std::string live =
            ".程序集 窗口程序集_启动窗口\n.子程序 _测试\n.局部变量 甲, 整数型\n"
            ".尝试\n    信息框 (\"ok\", 0, , )\n.出错 (错误)\n    信息框 (错误.信息, 0, , )\n.尝试结束\n"
            ".子程序 我的助手\n.参数 值, 整数型, 可空\n返回 ()\n";
        auto nreq = [&](std::string_view ln) {
            return CompletionRequest{.project = &md.raw, .assembly = &md.raw.program.assemblies[ai], .sdk = &sdk,
                                     .line_utf8 = std::string(ln), .caret_byte = ln.size(), .live_active_source = live, .live_active_sub = "_测试"};
        };
        struct NormCase { const char* in; const char* out; bool changed; bool pad; };
        const NormCase ncases[] = {
            {"信息框()", "信息框 (, 0, , )", true, true},
            {"信息框 (\"你好\", , \"标题\")", "信息框 (\"你好\", 0, \"标题\", )", true, true},
            {"甲 ＝ 信息框() ' 备注", "甲 ＝ 信息框 (, 0, , ) ' 备注", true, true},
            {"如果真 (信息框 () ＝ 0)", "如果真 (信息框 (, 0, , ) ＝ 0)", true, true},
            {"信息框 (\"未闭合", "信息框 (\"未闭合", false, true},
            {"我的助手 ()", "我的助手 ()", false, true},
            {"多项选择 (1, \"A\", \"B\")", "多项选择 (1, \"A\", \"B\")", false, true},
            {"信息框 (\"你好\", , , )", "信息框 (\"你好\", 0, , )", true, false},
            {"信息框 (\"你好\")", "信息框 (\"你好\")", false, false},
        };
        bool ok = true;
        for (const auto& c : ncases) {
            const auto r = normalize_statement_call_args(nreq(c.in), c.in, c.pad);
            if (r.changed != c.changed || r.text != c.out) ok = false;
        }
        ok = ok && commit_assembly_source(md.raw, ai, ".程序集 窗口程序集_启动窗口\n.子程序 _测试\n信息框 ()\n信息框 (\"你好\")\n", sdk, cr) &&
            ec::core::format_assembly_source(md.raw, ai, &sdk).contains("信息框 (, 0, , )");

        const std::vector<std::string_view> ex_glob = {".全局变量 实时全局值, 整数型"};
        auto val = [&](const char* stmt) {
            return validate_live_statement(md.raw, &md.raw.program.assemblies[ai], sdk, live, "_测试", stmt, ex_glob);
        };
        req(ok && val("信息框 (\"你好\", 0, , )").ok && !val("信息框 (\"你好\", 0, , )").is_warning &&
                val("信息框 (, 0, , )").is_warning && val("信息框 (, 0, , )").code == "W1005" &&
                val("信息框 (\"a\", 0, \"t\", 0, 999)").code == "E1004" &&
                val("不存在命令 ()").code == "E1002" && val("信息框 (\"未闭合").code == "E1001" &&
                val("未定义变量 ＝ 1").code == "E1002" && val("甲 ＝ 1").ok &&
                val("信息框 (错误.信息, 0, , )").ok && val("实时全局值 ＝ 1").ok,
            "SDK 参数槽规范化、格式化往返与实时语句校验(W1005/E1001/E1002/E1004)");

        // 经典窗口程序集内根窗口方法（如 销毁 / 移动）补全、签名、悬停，且普通程序集不泄漏、提交仍保 W2001 警告
        {
            auto wreq = [&](std::string_view ln, bool manual = false) {
                CompletionRequest r;
                r.project = &md.raw;
                r.assembly = &md.raw.program.assemblies[ai];
                r.sdk = &sdk;
                r.line_utf8 = ln;
                r.caret_byte = ln.size();
                r.live_active_source = live;
                r.live_active_sub = "_测试";
                r.manual_trigger = manual;
                return r;
            };
            const auto win_c_prefix = collect_ide_completions(wreq("销"));
            const auto win_c_manual = collect_ide_completions(wreq("销毁", true));
            const auto win_c_py = collect_ide_completions(wreq("xh"));
            const auto win_expand = resolve_exact_auto_expand(wreq("销毁"));
            const auto win_sig = resolve_signature_help(wreq("移动 ("));
            HoverTipRequest hreq;
            hreq.project = &md.raw;
            hreq.assembly = &md.raw.program.assemblies[ai];
            hreq.sdk = &sdk;
            hreq.line_utf8 = "销毁 ()";
            hreq.hover_byte = 1;
            const auto win_hover = resolve_ide_hover_tip(hreq);

            IdeProjectDoc ord_doc;
            (void)create_new_project(ProjectTemplateKind::WinConsole, "普通程序集", {}, ord_doc);
            CompletionRequest oreq;
            oreq.project = &ord_doc.raw;
            oreq.assembly = &ord_doc.raw.program.assemblies[0];
            oreq.sdk = &sdk;
            oreq.line_utf8 = "销毁";
            oreq.caret_byte = oreq.line_utf8.size();
            oreq.manual_trigger = true;
            const auto ord_c_destroy = collect_ide_completions(oreq);

            CodeCommitResult wcr;
            const bool w_ok = commit_assembly_source(
                md.raw, ai, ".程序集 窗口程序集_启动窗口\n.子程序 _测试\n销毁 ()\n", sdk, wcr);
            const bool has_w2001 = std::any_of(wcr.diagnostics.begin(), wcr.diagnostics.end(), [](const auto& d) {
                return d.kind == 1 && d.code == "W2001" && d.message.find("销毁") != std::string::npos;
            });
            req(has_completion_label(win_c_prefix, "销毁") &&
                    has_completion_label(win_c_manual, "销毁") &&
                    has_completion_label(win_c_py, "销毁") &&
                    win_expand.active && win_expand.label == "销毁" && win_expand.is_callable &&
                    win_sig.active && win_sig.callee_name == "移动" &&
                    win_hover.active && win_hover.title == "销毁" &&
                    !has_completion_label(ord_c_destroy, "销毁") &&
                    w_ok && wcr.ok && has_w2001,
                "窗口程序集根窗口方法补全/签名/悬停(含 销毁)且保留 W2001 隐式调用警告");
        }
    }

    // 导入易模块公开 DLL 命令（如 精易模块::WriteFile）与核心库英文别名（写到文件 eg="WriteFile"）优先级对齐 easycl
    {
        auto make_dll_param = [](uint32_t id, const char* name, uint32_t type) {
            eobjparse::sections::Variable v;
            v.id = id;
            v.name = name;
            v.type = type;
            return v;
        };
        auto make_writefile_stub = [&](uint32_t dll_id, const char* lib_name, const char* remark) {
            eobjparse::sections::DllCommand d;
            d.id = dll_id;
            d.flags = eobjparse::sections::kDllCommandPublicFlag | eobjparse::sections::kDllCommandHiddenFlag;
            d.returnType = edk::abi::sdt_bool;
            d.name = "WriteFile";
            d.library = lib_name;
            d.api = "WriteFile";
            d.remark = remark;
            d.parameterList = {
                make_dll_param(dll_id + 1u, "hFile", edk::abi::sdt_int),
                make_dll_param(dll_id + 2u, "lpBuffer", edk::abi::sdt_int),
                make_dll_param(dll_id + 3u, "nNumberOfBytesToWrite", edk::abi::sdt_int),
                make_dll_param(dll_id + 4u, "lpNumberOfBytesWritten", edk::abi::sdt_int),
                make_dll_param(dll_id + 5u, "lpOverlapped", edk::abi::sdt_int),
            };
            d.parameterCount = static_cast<uint32_t>(d.parameterList.size());
            return d;
        };

        // 确认真实加载的 ERT 确实包含 写到文件 (eg="WriteFile")
        const auto* core_wf = sdk.find_global_command("WriteFile", edk::abi::OsFlag::Windows);
        const auto* ert_wf = sdk.find_global_command("ert::WriteFile", edk::abi::OsFlag::Windows);
        bool wf_ok = (core_wf != nullptr && core_wf->name == "写到文件" && ert_wf == core_wf);

        // 复制一套带 module_commands()（用文件名 stem "jy_mod" 登记，模拟 refresh_module_symbols）的 SDK 视图
        SdkMetadataIndex wf_sdk;
        wf_sdk.add_library_metadata(0u, core_lib.info, eobjparse::text::Charset::Utf8, core_lib.path_utf8);
        {
            std::promise<SdkMetadataIndex::ModuleIndex> mp;
            mp.set_value({{"jy_mod", "WriteFile", "(hFile, lpBuffer, nNumberOfBytesToWrite, lpNumberOfBytesWritten, lpOverlapped)", ""}});
            wf_sdk.set_module_index("wf-mod", mp.get_future().share());
        }

        // 1) 单模块导出公开 DLL `WriteFile`：裸调优先命中模块 DLL（不报 E2001），显式 ert:: / 模块名:: / stem:: 各归其位
        IdeProjectDoc doc1;
        wf_ok = wf_ok && create_new_project(ProjectTemplateKind::WinConsole, "模块DLL优先", {}, doc1);
        doc1.raw.program.dllCommands.push_back(
            make_writefile_stub(0x0A090001u, "kernel32.dll", "精易模块写入文件API"));
        // 同一模块内重复桩去重不误报歧义
        doc1.raw.program.dllCommands.push_back(
            make_writefile_stub(0x0A090002u, "kernel32.dll", "精易模块写入文件API"));
        doc1.raw.moduleRecords.present = true;
        doc1.raw.moduleRecords.modules.push_back(eobjparse::sections::ModuleRecord{
            .name = "精易模块", .path = "$jy_mod.ec", .ranges = {{0x0A090000u, 16u}}
        });

        const std::string asm_single =
            ".程序集 程序集1\n"
            ".子程序 _启动子程序, 整数型\n"
            "WriteFile (1, 2, 3, 4, 5)\n"
            "精易模块::WriteFile (1, 2, 3, 4, 5)\n"
            "jy_mod::WriteFile (1, 2, 3, 4, 5)\n"
            "ert::WriteFile (“a.bin”, { 1 })\n"
            "返回 (0)\n";
        CodeCommitResult cr1;
        wf_ok = wf_ok && commit_assembly_source(doc1.raw, 0, asm_single, wf_sdk, cr1) &&
                cr1.ok && !has_commit_error_code(cr1, "E2001");

        auto val1 = [&](std::string_view stmt) {
            return validate_live_statement(doc1.raw, &doc1.raw.program.assemblies[0], wf_sdk,
                                           asm_single, "_启动子程序", stmt);
        };
        const auto lv_bare = val1("WriteFile (1, 2, 3, 4, 5)");
        const auto lv_bare_extra = val1("WriteFile (1, 2, 3, 4, 5, 6)");
        const auto lv_mod = val1("精易模块::WriteFile (1, 2, 3, 4, 5)");
        const auto lv_mod_extra = val1("精易模块::WriteFile (1, 2, 3, 4, 5, 6)");
        const auto lv_stem = val1("jy_mod::WriteFile (1, 2, 3, 4, 5)");
        const auto lv_ert_ok = val1("ert::WriteFile (“a.bin”, { 1 }, { 2 }, { 3 }, { 4 }, { 5 })");
        const auto lv_ert_missing = val1("ert::WriteFile (“a.bin”)");
        req(wf_ok && lv_bare.ok && !lv_bare.is_warning &&
                !lv_bare_extra.ok && lv_bare_extra.code == "E1004" && lv_bare_extra.message.contains("DLL 命令「WriteFile」") &&
                lv_mod.ok && !lv_mod_extra.ok && lv_mod_extra.code == "E1004" && lv_mod_extra.message.contains("DLL 命令「WriteFile」") &&
                lv_stem.ok && lv_ert_ok.ok && !lv_ert_ok.is_warning &&
                lv_ert_missing.is_warning && lv_ert_missing.code == "W1005" && lv_ert_missing.message.contains("命令「写到文件」"),
            "导入模块公开 DLL(WriteFile) 优先于核心库英文别名(写到文件)且显式 ert::/模块名::/stem:: 绑定准确");

        auto mk_req1 = [&](std::string_view line, bool manual = false) {
            CompletionRequest r;
            r.project = &doc1.raw;
            r.assembly = &doc1.raw.program.assemblies[0];
            r.sdk = &wf_sdk;
            r.line_utf8 = line;
            r.caret_byte = line.size();
            r.manual_trigger = manual;
            return r;
        };
        auto hover1 = [&](std::string_view line, std::string_view needle) {
            HoverTipRequest hr;
            hr.project = &doc1.raw;
            hr.assembly = &doc1.raw.program.assemblies[0];
            hr.sdk = &wf_sdk;
            hr.line_utf8 = line;
            const size_t pos = line.find(needle);
            hr.hover_byte = (pos == std::string_view::npos) ? 0u : pos;
            return resolve_ide_hover_tip(hr);
        };

        const auto sig_bare = resolve_signature_help(mk_req1("WriteFile (1, "));
        const auto sig_mod = resolve_signature_help(mk_req1("精易模块::WriteFile ("));
        const auto sig_stem = resolve_signature_help(mk_req1("jy_mod::WriteFile ("));
        const auto sig_ert = resolve_signature_help(mk_req1("ert::WriteFile ("));
        const auto hov_bare = hover1("WriteFile (1, 2, 3, 4, 5)", "WriteFile");
        const auto hov_mod = hover1("精易模块::WriteFile (1, 2, 3, 4, 5)", "WriteFile");
        const auto hov_stem = hover1("jy_mod::WriteFile (1, 2, 3, 4, 5)", "WriteFile");
        const auto hov_ert = hover1("ert::WriteFile (“a.bin”, { 1 })", "WriteFile");
        const auto comp_bare = collect_ide_completions(mk_req1("WriteFile", true));
        const auto comp_mod = collect_ide_completions(mk_req1("精易模块::WriteFile", true));
        const auto comp_stem = collect_ide_completions(mk_req1("jy_mod::WriteFile", true));
        const auto comp_ert = collect_ide_completions(mk_req1("ert::WriteFile", true));
        const auto exp_bare = resolve_exact_auto_expand(mk_req1("WriteFile"));
        const auto norm_bare = normalize_statement_call_args(mk_req1("WriteFile (1, 2, 3, 4, 5)"), "WriteFile (1, 2, 3, 4, 5)");

        req(sig_bare.active && !sig_bare.is_sdk && !sig_bare.variadic && sig_bare.kind_tag == "易模块" &&
                sig_bare.library_name == "精易模块" && sig_bare.params.size() == 5 && sig_bare.active_param == 1 &&
                sig_mod.active && !sig_mod.is_sdk && sig_mod.library_name == "精易模块" && sig_mod.params.size() == 5 &&
                sig_stem.active && !sig_stem.is_sdk && sig_stem.library_name == "精易模块" && sig_stem.params.size() == 5 &&
                sig_ert.active && sig_ert.is_sdk && sig_ert.variadic && sig_ert.kind_tag == "核心命令" && sig_ert.params.size() == 2 &&
                hov_bare.active && hov_bare.kind_tag == "模块动态库命令" &&
                hov_bare.meta_line.contains("kernel32.dll") && hov_bare.meta_line.contains("精易模块") &&
                hov_bare.description.contains("精易模块写入文件API") &&
                hov_mod.active && hov_mod.kind_tag == "模块动态库命令" && hov_mod.meta_line.contains("精易模块") &&
                hov_stem.active && hov_stem.kind_tag == "模块动态库命令" && hov_stem.meta_line.contains("精易模块") &&
                hov_ert.active && hov_ert.kind_tag == "核心命令" && hov_ert.meta_line.contains("WriteFile") &&
                !hov_ert.meta_line.contains("kernel32.dll") && !hov_ert.meta_line.contains("精易模块") &&
                !comp_bare.items.empty() && comp_bare.items[0].label == "WriteFile" &&
                comp_bare.items[0].kind_tag == "易模块 · 精易模块" &&
                !has_completion_label(comp_bare, "精易模块::WriteFile") &&
                has_completion_label(comp_mod, "WriteFile") &&
                has_completion_label(comp_stem, "WriteFile") &&
                has_completion_label(comp_ert, "写到文件") &&
                exp_bare.active && exp_bare.insert_text == "WriteFile" &&
                !norm_bare.changed,
            "导入模块公开 DLL(WriteFile) 签名提示/悬停/补全/精准展开与 ert::WriteFile 互不串扰");

        // 2) 两个不同导入模块均导出公开 DLL `WriteFile`：裸调仍报 E2001 歧义，显式限定消歧可用
        IdeProjectDoc doc2;
        bool wf2_ok = create_new_project(ProjectTemplateKind::WinConsole, "双模块DLL歧义", {}, doc2);
        doc2.raw.program.dllCommands.push_back(
            make_writefile_stub(0x0A090001u, "kernel32.dll", "精易模块写入文件API"));
        doc2.raw.program.dllCommands.push_back(
            make_writefile_stub(0x0A0A0001u, "other.dll", "另一模块写入文件API"));
        doc2.raw.moduleRecords.present = true;
        doc2.raw.moduleRecords.modules.push_back(eobjparse::sections::ModuleRecord{
            .name = "精易模块", .path = "$jy_mod.ec", .ranges = {{0x0A090000u, 16u}}
        });
        doc2.raw.moduleRecords.modules.push_back(eobjparse::sections::ModuleRecord{
            .name = "另一模块", .path = "$other_mod.ec", .ranges = {{0x0A0A0000u, 16u}}
        });

        CodeCommitResult cr2_amb, cr2_ok;
        const bool bare2_rejected =
            !commit_assembly_source(doc2.raw, 0,
                ".程序集 程序集1\n.子程序 _启动子程序, 整数型\nWriteFile (1, 2, 3, 4, 5)\n返回 (0)\n",
                sdk, cr2_amb) &&
            has_commit_error_code(cr2_amb, "E2001") &&
            std::any_of(cr2_amb.diagnostics.begin(), cr2_amb.diagnostics.end(), [](const auto& d) {
                return d.code == "E2001" && d.message.contains("有多个定义");
            });
        const bool qual2_ok =
            commit_assembly_source(doc2.raw, 0,
                ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                "精易模块::WriteFile (1, 2, 3, 4, 5)\n"
                "另一模块::WriteFile (1, 2, 3, 4, 5)\n"
                "ert::WriteFile (“a.bin”, { 1 })\n"
                "返回 (0)\n",
                sdk, cr2_ok) && cr2_ok.ok;

        const auto lv2_amb = validate_live_statement(
            doc2.raw, &doc2.raw.program.assemblies[0], sdk,
            ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n返回 (0)\n", "_启动子程序",
            "WriteFile (1, 2, 3, 4, 5)");

        auto mk_req2 = [&](std::string_view line, bool manual = false) {
            CompletionRequest r;
            r.project = &doc2.raw;
            r.assembly = &doc2.raw.program.assemblies[0];
            r.sdk = &sdk;
            r.line_utf8 = line;
            r.caret_byte = line.size();
            r.manual_trigger = manual;
            return r;
        };
        HoverTipRequest h2_bare;
        h2_bare.project = &doc2.raw;
        h2_bare.assembly = &doc2.raw.program.assemblies[0];
        h2_bare.sdk = &sdk;
        h2_bare.line_utf8 = "WriteFile (1, 2, 3, 4, 5)";
        h2_bare.hover_byte = 0;
        HoverTipRequest h2_other = h2_bare;
        h2_other.line_utf8 = "另一模块::WriteFile (1, 2, 3, 4, 5)";
        h2_other.hover_byte = h2_other.line_utf8.find("WriteFile");

        const auto comp2_bare = collect_ide_completions(mk_req2("WriteFile", true));
        req(wf2_ok && bare2_rejected && qual2_ok &&
                !lv2_amb.ok && lv2_amb.message.contains("有多个定义") &&
                !resolve_signature_help(mk_req2("WriteFile (")).active &&
                resolve_signature_help(mk_req2("另一模块::WriteFile (")).library_name == "另一模块" &&
                resolve_signature_help(mk_req2("ert::WriteFile (")).is_sdk &&
                !resolve_ide_hover_tip(h2_bare).active &&
                resolve_ide_hover_tip(h2_other).meta_line.contains("other.dll") &&
                has_completion_label(comp2_bare, "精易模块::WriteFile") &&
                has_completion_label(comp2_bare, "另一模块::WriteFile") &&
                !resolve_exact_auto_expand(mk_req2("WriteFile")).active,
            "双模块导出同名公开 DLL(WriteFile) 裸调报 E2001 歧义且显式限定可消歧");
    }
}

} // namespace easycore_ide::core_selftest
