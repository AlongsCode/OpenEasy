#include "ide_core_selftest_common.hpp"
#include "ec_core/ec_formatter.h"
#include "../../fne_bridge/fne_prop_codec.hpp"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_debug_session.hpp"
#include "ide_core/ide_debug_values.hpp"
#include "ide_core/ide_designer_ops.hpp"
#include "ide_core/ide_productivity.hpp"
#include "ide_core/ide_settings.hpp"
#include "eobjparse/program/statement.hpp"
#include <edk/lib_package.hpp>
#include "platform/ec_platform_cpp.h"
#include <chrono>
#include <thread>

namespace easycore_ide::core_selftest {

void run_core_tests_designer_debug_build(CoreTestContext& ctx) {
    namespace fs = std::filesystem;
    using namespace easycore_ide::core;
    auto req = [&](bool cond, const char* what) { ctx.req(cond, what); };
    const fs::path& tmp = ctx.tmp;
    const SdkMetadataIndex& sdk = ctx.sdk;
    std::error_code ec;

    // 窗体设计器纯逻辑：事件筛选与代码生成、对齐算法、菜单 77 快捷键与层级校验、导航历史
    {
        SdkMetadataIndex dsdk;
        SdkLibraryInfo dli; dli.slot = 0; dli.file_stem = "krnln"; dli.name = "核心库";
        SdkTypeMeta btn; btn.type_id = 0x1000Bu; btn.name = "按钮"; btn.is_window_unit = true;
        btn.events = {SdkEventMeta{0, 0, "被单击"}};
        SdkTypeMeta lbl; lbl.type_id = 0x1000Au; lbl.name = "标签"; lbl.is_window_unit = true;
        lbl.state = edk::abi::Raw(edk::abi::DataTypeState::CannotGetFocus);
        SdkTypeMeta tmr; tmr.type_id = 0x10020u; tmr.name = "时钟"; tmr.is_window_unit = true;
        tmr.state = edk::abi::Raw(edk::abi::DataTypeState::FunctionProvider);
        tmr.events = {SdkEventMeta{0, 0, "周期事件"}};
        dsdk.replace_library_metadata(0u, {}, {btn, lbl, tmr}, {}, dli);

        const auto bevs = collect_unit_events(dsdk, btn.type_id, "登录按钮", ".子程序 _登录按钮_被单击\n");
        const auto levs = collect_unit_events(dsdk, lbl.type_id, "标签1", "");
        const auto tevs = collect_unit_events(dsdk, tmr.type_id, "时钟1", "");
        UnitEventOption def_ev, lbl_def_ev, ref_ev;
        ref_ev.name = "键被按下"; ref_ev.return_type = edk::abi::Raw(edk::abi::SystemDataType::Bool);
        ref_ev.args = {SdkEventArgMeta{edk::abi::Raw(edk::abi::SystemDataType::Int), true, "键码", ""}};
        const std::string sub_src = build_event_handler_sub_source("_启动窗口", ref_ev, dsdk);

        bool global_ret_ok = true;
        int global_cnt = 0;
        std::string wheel_src, char_src, focus_src;
        for (const auto& ev : bevs) {
            if (ev.is_separator || ev.event_index >= 0) continue;
            ++global_cnt;
            uint32_t expected_ret = 0u;
            if (ev.event_index == -11) {
                expected_ret = edk::abi::Raw(edk::abi::SystemDataType::Int);
                char_src = build_event_handler_sub_source("编辑框1", ev, dsdk);
            } else if (ev.event_index == -7 || ev.event_index == -8) {
                expected_ret = 0u;
                if (ev.event_index == -7) focus_src = build_event_handler_sub_source("编辑框1", ev, dsdk);
            } else {
                expected_ret = edk::abi::Raw(edk::abi::SystemDataType::Bool);
                if (ev.event_index == -12) wheel_src = build_event_handler_sub_source("纵向滚动条1", ev, dsdk);
            }
            if (ev.return_type != expected_ret) global_ret_ok = false;
        }
        const bool lbl_def_ok =
            find_default_unit_event(dsdk, lbl.type_id, "标签1", lbl_def_ev) &&
            lbl_def_ev.event_index == -1 &&
            lbl_def_ev.return_type == edk::abi::Raw(edk::abi::SystemDataType::Bool) &&
            build_event_handler_sub_source("标签1", lbl_def_ev, dsdk)
                .contains(".子程序 _标签1_鼠标左键被按下, 逻辑型\n.参数 横向位置, 整数型\n.参数 纵向位置, 整数型\n.参数 功能键状态, 整数型\n");
        global_ret_ok = global_ret_ok && global_cnt == 12 &&
            wheel_src.contains(".子程序 _纵向滚动条1_滚轮被滚动, 逻辑型\n.参数 滚动距离, 整数型\n.参数 功能键状态, 整数型\n") &&
            char_src.contains(".子程序 _编辑框1_字符输入, 整数型\n.参数 字符代码, 整数型\n") &&
            focus_src.contains(".子程序 _编辑框1_获得焦点\n") &&
            lbl_def_ok;

        std::vector<DesignerRect> rects = {{0, 0, 400, 300}, {20, 30, 80, 28}, {95, 110, 60, 20}, {170, 170, 50, 24}};
        const bool align_ok =
            compute_designer_alignment(DesignerAlignOp::AlignLeft, 384, 262, rects, {1, 2, 3}) && rects[2].left == 20 &&
            compute_designer_alignment(DesignerAlignOp::SameSize, 384, 262, rects, {1, 2, 3}) && rects[2].width == 80 &&
            compute_designer_alignment(DesignerAlignOp::DistributeV, 384, 262, rects, {1, 2, 3}) && rects[2].top == 100 &&
            compute_designer_alignment(DesignerAlignOp::CenterInFormH, 384, 262, rects, {1}) && rects[1].left == 152 &&
            (rects[1].left = 19, rects[1].top = 29,
             compute_designer_alignment(DesignerAlignOp::SnapToGrid, 384, 262, rects, {1}, 8, 8)) &&
            rects[1].left == 16 && rects[1].top == 32;

        eobjparse::sections::Form mf; uint32_t alloc_id = 0x010010u; std::string merr;
        const bool menu_ok = form_menu_shortcut_labels().size() == 77 &&
            !save_form_menu_rows(mf, alloc_id, {{0, 0, "文件", "m1"}, {0, 2, "跳级", "m2"}}, merr) &&
            save_form_menu_rows(mf, alloc_id, {
                {0, 0, "&F.文件", "菜单_文件", "", 0, false, true, true, 0},
                {0, 1, "&N.新建", "菜单_新建", "", 14, true, false, true, 0},
                {0, 1, "隐藏", "菜单_隐藏", "", 76, false, true, false, 0},
            }, merr) && edk::ids::IsMenuItemId(mf.menus[0].id);
        const auto rt_rows = load_form_menu_rows(mf);

        req(bevs.size() == 14 && bevs[0].handled && bevs[1].is_separator && levs.size() == 7 && tevs.size() == 1 &&
                global_ret_ok &&
                find_default_unit_event(dsdk, btn.type_id, "登录按钮", def_ev) && def_ev.name == "被单击" &&
                sub_src.contains(".子程序 __启动窗口_键被按下, 逻辑型") && sub_src.contains(".参数 键码, 整数型, 参考") &&
                align_ok && menu_ok && rt_rows.size() == 3 && rt_rows[1].checked && !rt_rows[1].enabled && !rt_rows[2].visible,
            "设计器事件筛选、对齐网格吸附与菜单层级/标志编解码");

        IdeNavHistory nav;
        IdeNavLocation a{"code:main", 0, -1, 0, 10, 0}, b{"code:globals", -1, -1, 0, 3, 0}, c{"form:0", -1, 0, 0x52010002u, -1, 0}, dst;
        nav.push_before_jump(a); nav.push_before_jump(a); nav.push_before_jump(b);
        bool nav_ok = nav.back_size() == 2 &&
            nav.go_back(c, dst) && dst.same_spot(b) &&
            nav.go_back(dst, dst) && dst.same_spot(a) && !nav.can_go_back() && nav.forward_size() == 2 &&
            nav.go_forward(a, dst) && dst.same_spot(b) && nav.go_forward(b, dst) && dst.same_spot(c) &&
            nav.go_back(c, dst) && (nav.push_before_jump(b), !nav.can_go_forward());
        nav.clear();
        for (int32_t i = 0; i < 70; ++i) nav.push_before_jump(IdeNavLocation{"code:main", 0, -1, 0, i, 0});
        int32_t popped = 0; IdeNavLocation cur{"code:main", 0, -1, 0, 999, 0}, oldest;
        while (nav.go_back(cur, dst)) { oldest = cur = dst; ++popped; }
        req(nav_ok && popped == 64 && oldest.row == 6 &&
                ec_open_in_file_manager(nullptr) == 0 && ec_open_in_file_manager("/__no_such_path__/x.e") == 0,
            "导航历史去重/分支清空/64上限淘汰与无效路径拒绝");
    }

    // 富属性编解码（光标/字体/OLE日期/二进制摘要/多选属性交集）、宿主公共属性 4..7 与 Z-order 持久化
    {
        namespace fc = easycore_ide::fne_codec;
        int32_t cid = -1;
        fc::UnitFontSpec f0{"微软雅黑", 125, 700, true, true, true}, f1{}, fdef{};
        double o2 = 0, o0 = 1, ob = 0;
        static constexpr uint8_t kPng[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        std::vector<fc::MultiPropInput> u1 = {
            {-1, edk::abi::PropertyKind::Text, "名称", "按钮1"},
            {0,  edk::abi::PropertyKind::Int,  "左边", "24"},
            {4,  edk::abi::PropertyKind::Text, "标记", "SAME"},
            {13, edk::abi::PropertyKind::Font, "字体", "宋体"},
            {14, edk::abi::PropertyKind::Customize, "定制", "", 0, true},
        };
        std::vector<fc::MultiPropInput> u2 = {
            {-1, edk::abi::PropertyKind::Text, "名称", "编辑框1"},
            {0,  edk::abi::PropertyKind::Int,  "左边", "48"},
            {4,  edk::abi::PropertyKind::Text, "标记", "SAME"},
            {18, edk::abi::PropertyKind::Font, "字体", "微软雅黑"},
            {19, edk::abi::PropertyKind::Customize, "定制", "", 0, true},
        };
        const auto inter = fc::intersect_multi_unit_properties({1u, 2u}, {u1, u2});

        IdeProjectDoc fdoc, f_re; std::string ferr;
        const std::string fp = fs_path_to_utf8(tmp / "host_props_z.e");
        bool ok = create_new_project(ProjectTemplateKind::WinForm, "宿主属性", {}, fdoc);
        const uint32_t rid = fdoc.raw.resource.forms[0].units[0].id;
        FormUnitSnapshot r{rid, 0x00020001u, 0, "_启动窗口", 0, 0, 400, 300}; r.z_order = 0;
        FormUnitSnapshot b1{0x16010002u, 0x0002000Bu, rid, "后层按钮", 20, 24, 88, 30};
        b1.tag = "BTN_TAG"; b1.visible = false; b1.disabled = true; b1.cursor_data = fc::cursor_bytes_from_id(32649u); b1.z_order = 2;
        FormUnitSnapshot b2{0x16010003u, 0x00020005u, rid, "顶层画板", 0, 0, 10, 10}; b2.z_order = 0;
        ok = ok && sync_form_units_to_project(fdoc, 0u, {r, b1, b2}, ferr) &&
            save_project_to_file(fdoc, fp, ferr) && load_project_from_file(fp, "", f_re, ferr);
        uint32_t rcid = 0;
        const auto& units = f_re.raw.resource.forms[0].units;
        if (units.size() == 3 && units[2].cursorData.size() == 4) std::memcpy(&rcid, units[2].cursorData.data(), 4);
        req(fc::find_cursor_id_by_name("手型", cid) && cid == 32649 &&
                fc::cursor_display_from_bytes(fc::cursor_bytes_from_id(32649u)) == "手型" &&
                fc::cursor_display_from_bytes(std::vector<uint8_t>(32, 0xAB)).contains("32 B") &&
                fc::decode_unit_font_spec(fc::encode_unit_font_spec(f0), f1) && f1.family == "微软雅黑" && f1.strikeout &&
                fc::decode_unit_font_spec("__DEFAULT__", fdef) && fdef.is_default() &&
                fc::parse_ole_date_utf8("2026年12月8日 10:30:45", o2) && fc::format_ole_date_utf8(o2) == "2026-12-08 10:30:45" &&
                fc::parse_ole_date_utf8("", o0) && o0 == 0.0 && !fc::parse_ole_date_utf8("2026-02-30", ob) &&
                fc::format_binary_prop_summary(kPng, sizeof(kPng), edk::abi::PropertyKind::Pic) == "(PNG 8 B)" &&
                inter.size() == 3 && inter[0].mixed && !inter[1].mixed && inter[2].targets[1].second == 18 &&
                ok && units.size() == 3 && units[1].name == "顶层画板" && units[2].name == "后层按钮" &&
                units[2].tag == "BTN_TAG" && !edk::form::HasUnitFlag(units[2].flags, edk::form::UnitFlag::Visible) &&
                edk::form::HasUnitFlag(units[2].flags, edk::form::UnitFlag::Disabled) && rcid == 32649u,
            "富属性编解码、多选交集、宿主公共属性与 Z-order 往返");
    }

    // 源码调试内核：数组分页展开/写回校验、表达式求值（遮蔽/运算符/除零）、语句行偏移与缩略块对齐
    {
        namespace dv = easyc::source_debug::values;
        struct Memory {
            enum : size_t { pointer_width = sizeof(uintptr_t) };
            bool read(uint64_t at, void* p, size_t n) { std::memcpy(p, reinterpret_cast<const void*>(static_cast<uintptr_t>(at)), n); return true; }
            bool write(uint64_t at, const void* p, size_t n) { std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(at)), p, n); return true; }
            bool read_text(uint64_t, std::string&, size_t, bool&) { return false; }
            bool replace_text(uint64_t, const std::string&) { return false; }
        } mem;
        struct Arr { int32_t rank = 1, count = 101; int16_t data[102]{}; } arr;
        arr.data[101] = 99;
        auto ptr = &arr;
        std::vector<dv::Slot> slots{{reinterpret_cast<uintptr_t>(&ptr), 7, edk::abi::sdt_short, 2, 2, dv::Array}};
        dv::Tree tree; tree.capture(mem, slots);

        double ratio = 2.5; uint64_t rbits = 0; std::memcpy(&rbits, &ratio, sizeof(rbits));
        std::vector<DebugVariableSnapshot> vars;
        auto push_v = [&](uint32_t hid, uint8_t grp, const char* nm, uint32_t tid, uint32_t lo, uint32_t hi, const char* txt) {
            DebugVariableSnapshot v; v.handler_id = hid; v.group = grp; v.name = nm; v.type_id = tid;
            v.readable = true; v.raw_lo = lo; v.raw_hi = hi; v.text_value = txt; vars.push_back(v);
        };
        push_v(0x04010001u, 2, "计数", edk::abi::sdt_int, 12, 0, "");
        push_v(0u, 4, "计数", edk::abi::sdt_int, 999, 0, "");
        push_v(0x04010001u, 1, "名称", edk::abi::sdt_text, 0, 0, "易语言");
        push_v(0x04010001u, 2, "比率", edk::abi::sdt_double, static_cast<uint32_t>(rbits), static_cast<uint32_t>(rbits >> 32), "");

        const bool arr_ok = tree.apply(mem, slots, {dv::Expand, 1, {}}) && tree.rows.size() == 3 &&
            tree.apply(mem, slots, {dv::Expand, 3, {}}) && tree.rows.size() == 4 && tree.rows.back().value.id == 101;
        auto child = vars[0]; child.name = "记录.成绩[101]"; child.type_id = edk::abi::sdt_short; child.width = 2;
        std::string enc_val;
        const bool wr_ok = !detail::parse_edit(child, "32768", enc_val) && detail::parse_edit(child, "-123", enc_val) &&
            tree.apply(mem, slots, {dv::Assign, 4, enc_val}) && arr.data[100] == -123 && arr.data[101] == 99 &&
            !tree.apply(mem, slots, {dv::Assign, 4, "bad"});
        child.raw_lo = tree.rows.back().value.lo; vars.push_back(child);

        req(arr_ok && wr_ok &&
                evaluate_debug_expression("记录.成绩 [101] ＋ 计数", vars, 0x04010001u).value_text == "-111" &&
                evaluate_debug_expression("计数 ＋ 30", vars, 0x04010001u).value_text == "42" &&
                evaluate_debug_expression("计数 ≥ 10 且 名称 ＝ \"易语言\" 且 取反 假", vars, 0x04010001u).is_truthy &&
                evaluate_debug_expression("17 \\ 5 + (17 Mod 5)", vars, 0x04010001u).value_text == "5" &&
                evaluate_debug_expression("名称 & \"_\" & 计数", vars, 0x04010001u).value_text == "\"易语言_12\"" &&
                evaluate_debug_expression("比率 * 4", vars, 0x04010001u).value_text == "10" &&
                !evaluate_debug_expression("计数 / 0", vars, 0x04010001u).ok &&
                !evaluate_debug_expression("无此变量 + 1", vars, 0x04010001u).ok &&
                format_debug_type_name(edk::abi::sdt_text) == "文本型",
            "调试数组展开写回校验与监视表达式求值");

        // 多分支/pending(0x40)/缩略块(flags&8) 语句行偏移与诊断定位对齐
        IdeProjectDoc dproj; CodeCommitResult cr;
        (void)create_new_project(ProjectTemplateKind::WinConsole, "语句映射", {}, dproj);
        bool sok = commit_assembly_source(dproj.raw, 0,
            ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 i, 整数型\ni ＝ 1\n"
            ".如果 (i ＝ 1)\n    i ＝ 2\n.否则\n    i ＝ 3\n.如果结束\n返回 (i)\n", sdk, cr);
        const auto rows5 = collect_handler_statement_rows(dproj.raw.program.handlers[0], dproj.raw.Charset());
        sok = sok && commit_assembly_source(dproj.raw, 0,
            ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n' 备注\n\n待编译 ()\n", sdk, cr, StatementPolicy::PreservePending);
        const auto prows = collect_handler_statement_rows(dproj.raw.program.handlers[0], dproj.raw.Charset());

        std::vector<uint8_t> ch = {0x6Au};
        append_le32(ch, 52u); append_le16(ch, 0u); append_le16(ch, 0u); append_le32(ch, 0u); append_le32(ch, 0u);
        ch.push_back(0x36u); ch.push_back(0x01u);
        std::vector<uint8_t> st = {0x6Au};
        append_le32(st, static_cast<uint32_t>(ch.size())); append_le16(st, 0xFFFFu); append_le16(st, 0x0008u);
        append_le32(st, 0u); append_le32(st, 6u);
        const char* note = "folded"; st.insert(st.end(), note, note + 6);
        st.push_back(0x36u); st.push_back(0x01u);
        const uint32_t ch_off = static_cast<uint32_t>(st.size());
        st.insert(st.end(), ch.begin(), ch.end());
        auto& fh = dproj.raw.program.handlers[0];
        fh.code.statements.assign(st.data(), st.size()); fh.code.offsets = {0u};
        const auto frows = collect_handler_statement_rows(fh, dproj.raw.Charset());
        BuildDiagnostic fd; std::string fclean; char hex[32]{};
        std::snprintf(hex, sizeof(hex), "0x%X +0x%X", fh.id, ch_off);
        const bool fparsed = parse_easycl_diagnostic_line(
            std::string("[E2001] 缩略块测试 (子程序 ") + fh.name + "，" + hex + ")", dproj, fd, fclean);
        req(sok && rows5.size() == 5 && rows5[1].tag == 0x6Bu &&
                prows.size() == 2 && !prows[0].executable && prows[1].executable &&
                frows.size() == 2 && frows[1].offset == ch_off && fparsed && fd.line == 2,
            "语句行偏移映射支持分支跳过、未完成语句与缩略块展开对齐");
    }

    // 构建服务：库兼容诊断、CLI 参数校验、平台守卫、真实 easycl 编译、动作链与 MD5
    {
        auto arg_val = [](const std::vector<std::string>& v, std::string_view k) -> std::string {
            for (size_t i = 0; i + 1 < v.size(); ++i) if (v[i] == k) return v[i + 1];
            return {};
        };
        IdeProjectDoc ldoc;
        (void)create_new_project(ProjectTemplateKind::WinConsole, "兼容自检", {}, ldoc);
        ldoc.raw.program.handlers[0].resultType = 0x00010034u; // ERT 第 52 号类型 JSON
        InstalledLibrarySnapshot ert;
        ert.slot = 0; ert.file_stem = "ert"; ert.name = "Easy Runtime"; ert.path_utf8 = "ert.fne";
        ert.major_ver = 1; ert.minor_ver = 0; ert.type_count = 51; ert.loaded = true;
        const auto d_short = inspect_project_library_compatibility(ldoc, {ert});
        ert.type_count = 52;
        const bool ert_ok = inspect_project_library_compatibility(ldoc, {ert}).empty();
        eobjparse::sections::LibraryDescriptor ext_d;
        ext_d.file = "iext"; ext_d.name = "扩展界面"; ext_d.major = 3; ext_d.minor = 2;
        ldoc.raw.program.libraries.push_back(ext_d);
        InstalledLibrarySnapshot old_ext;
        old_ext.slot = 2; old_ext.file_stem = "iext"; old_ext.name = "扩展界面"; old_ext.path_utf8 = "iext.fne";
        old_ext.major_ver = 2; old_ext.minor_ver = 8; old_ext.cmd_count = 100; old_ext.type_count = 20; old_ext.loaded = true;
        const auto d_ver = inspect_project_library_compatibility(ldoc, {ert, old_ext});
        req(d_short.size() == 1 && d_short[0].code == "ECL-LIB" && ert_ok &&
                d_ver.size() == 1 && d_ver[0].message.contains("3.2") && d_ver[0].message.contains("2.8"),
            "支持库类型容量与第三方版本号不匹配诊断");

        // build_easycl_compile_args + build_android_package_args 参数校验表
        BuildCompilerOptions copts; copts.manifest_mode = 1;
        const auto a_s86 = build_easycl_compile_args("s.e", "o.e", "a.exe", BuildMode::Static, BuildArch::X86, false, "/tc");
        const auto a_s64 = build_easycl_compile_args("s.e", "o.e", "a.exe", BuildMode::Static, BuildArch::X64, false, "/tc", false, &copts, "Pw1");
        const auto a_dbg86 = build_easycl_compile_args("s.e", "o.e", "a.exe", BuildMode::Debug, BuildArch::X86, false, "/tc");
        const auto a_dbg64 = build_easycl_compile_args("s.e", "o.e", "a.exe", BuildMode::Debug, BuildArch::X64, false, "/tc");
        const auto a_mod = build_easycl_compile_args("s.e", "o.e", "a.ec", BuildMode::Static, BuildArch::X64, true, "/tc");
        const auto a_lx  = build_easycl_compile_args("s.e", "o.e", "elf", BuildMode::Debug, BuildArch::LinuxX64, false, "/tc", true);
        const auto a_epk = build_easycl_compile_args("s.e", "o.e", "p.epk", BuildMode::Package, BuildArch::LinuxX64, false, "/tc", false, &copts, "LPw");
        const auto a_and = build_easycl_compile_args("s.e", "", "lib.so", BuildMode::Static, BuildArch::AndroidArm64, false, "/tc");
        const auto a_and32 = build_easycl_compile_args("s.e", "", "lib.so", BuildMode::Static, BuildArch::AndroidArmv7a, false, "/tc");

        IdeProjectDoc mob; mob.loaded = true; mob.path_utf8 = fs_path_to_utf8(tmp / "counter.e");
        mob.raw.systemInfo.target = eobjparse::sections::CompileTarget::UniversalApp;
        mob.raw.systemInfo.fileType = eobjparse::sections::FileType::Source;
        const auto apk1 = build_android_package_args(mob, "s.e", "o.apk", BuildArch::AndroidArm64, "/tc");
        const auto apk3 = build_android_package_args(mob, "s.e", "o.apk", BuildArch::AndroidArmv7a, "/tc");
        mob.path_utf8 = fs_path_to_utf8(tmp / "sub" / "counter.e");
        const auto apk2 = build_android_package_args(mob, "s.e", "o.apk", BuildArch::AndroidX64, "/tc", "emu-1");
        constexpr std::string_view kNoGuidId = "org.alongscode.openeasy.pefe899c74558f20b08bbc19bf0228c0c";
        req(has_cli_arg(a_s86, "--static") && !has_cli_arg(a_s86, "--x64") && arg_val(a_s86, "--source-origin") == "o.e" &&
                has_cli_arg(a_s64, "--static") && has_cli_arg(a_s64, "--x64") && arg_val(a_s64, "--password") == "Pw1" &&
                has_cli_arg(a_dbg86, "--debug") && !has_cli_arg(a_dbg86, "--x64") &&
                has_cli_arg(a_dbg64, "--debug") && has_cli_arg(a_dbg64, "--x64") &&
                !has_cli_arg(a_mod, "--static") && !has_cli_arg(a_mod, "--x64") && arg_val(a_mod, "--toolchain") == "/tc" &&
                has_cli_arg(a_lx, "--linux-x64") && has_cli_arg(a_lx, "--source-debug") &&
                has_cli_arg(a_epk, "--static") && has_cli_arg(a_epk, "--linux-x64") && !has_cli_arg(a_epk, "--no-manifest") &&
                arg_val(a_epk, "--password") == "LPw" &&
                has_cli_arg(a_and, "--android-arm64") && !has_cli_arg(a_and, "--x64") &&
                has_cli_arg(a_and32, "--android-armv7a") && !has_cli_arg(a_and32, "--x64") &&
                parse_build_arch_key(build_arch_key(BuildArch::AndroidArm64)) == BuildArch::AndroidArm64 &&
                parse_build_arch_key(build_arch_key(BuildArch::AndroidArmv7a)) == BuildArch::AndroidArmv7a &&
                arg_val(apk3, "--abi") == "armeabi-v7a" &&
                has_cli_arg(apk1, kNoGuidId) && has_cli_arg(apk2, kNoGuidId) &&
                arg_val(apk2, "--device") == "emu-1" && arg_val(apk2, "--source-origin") == mob.path_utf8 &&
                default_build_output_path(mob, BuildMode::Static, BuildArch::AndroidArm64) !=
                    default_build_output_path(mob, BuildMode::Dynamic, BuildArch::AndroidX64),
            "easycl 与 Android 打包命令行参数生成");

        // 平台预检阻断 + 调试暂存失败不删兄弟会话
        {
            IdeProjectDoc wf; (void)create_new_project(ProjectTemplateKind::WinForm, "守卫", {}, wf);
            wf.path_utf8 = fs_path_to_utf8(tmp / "guard.e");
            const fs::path dbg_root = tmp / "debug_out", sib = dbg_root / "session-user";
            write_test_file(sib / "keep.txt", "keep");
            BuildRequest br; br.easycl_path_utf8 = __FILE__; br.mode = BuildMode::Debug; br.arch = BuildArch::LinuxX64;
            const auto r_lx = run_easycl_build(wf, br);
            br.arch = BuildArch::AndroidArm64;
            const auto r_ad = run_easycl_build(mob, br);
            br.mode = BuildMode::Static;
            const auto r_af = run_easycl_build(wf, br);
            req(!r_lx.ok && r_lx.summary.contains("支持控制台和全平台程序") &&
                    fs::is_regular_file(sib / "keep.txt", ec) &&
                    std::distance(fs::directory_iterator(dbg_root), fs::directory_iterator{}) == 1 &&
                    r_ad.summary.contains("断点") && r_af.summary.contains("全平台程序"),
                "WinForm 禁止 Linux/Android 编译且失败不误删兄弟调试会话");
        }

        // 真实 easycl：10044 错误诊断去偏移定位 + Linux x64 ELF 交叉编译 + Win64 运行库冲突保护
        const std::string ecl = resolve_easycl_path(), tc = resolve_toolchain_root(ecl);
        const auto glibc_ert = edk::pkg::find_static_lib(utf8_to_fs_path(tc), "ert", "linux-x64-glibc", false);
        if (!ecl.empty() && !tc.empty()) {
            IdeProjectDoc bad; CodeCommitResult cc;
            (void)create_new_project(ProjectTemplateKind::WinConsole, "错位", {}, bad);
            (void)commit_assembly_source(bad.raw, 0,
                ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 s, 整数型\ns ＝ 1\ns ＝ “ABC”\n返回 (0)\n", sdk, cc);
            BuildRequest br; br.easycl_path_utf8 = ecl; br.toolchain_root_utf8 = tc;
            br.output_path_utf8 = fs_path_to_utf8(tmp / "bad10044.exe");
            br.arch = BuildArch::X64; br.mode = BuildMode::Dynamic;
            const auto res = run_easycl_build(bad, br);
            const bool loc = std::any_of(res.diagnostics.begin(), res.diagnostics.end(), [&](const auto& d) {
                return d.code == "10044" && d.target_kind == BuildDiagTargetKind::Statement && d.stmt_offset > 0;
            });
            req(!res.ok && loc && std::find(res.log_lines.begin(), res.log_lines.end(),
                    "错误(10044): 不能将“文本型”数据转换到“整数型”数据。") != res.log_lines.end(),
                "真实 easycl 编译报告 10044 语句定位并隐藏内部偏移");

            if (!glibc_ert.empty() && fs::is_regular_file(glibc_ert, ec)) {
                auto is_elf64 = [](const std::string& p) {
                    std::ifstream f(utf8_to_fs_path(p), std::ios::binary); unsigned char h[6]{};
                    return f.read(reinterpret_cast<char*>(h), 6) && h[0] == 0x7F && h[1] == 'E' && h[2] == 'L' && h[3] == 'F' && h[4] == 2;
                };
                const fs::path edir = tmp / "elf_cross"; fs::create_directories(edir, ec);
                IdeProjectDoc lc; (void)create_new_project(ProjectTemplateKind::WinConsole, "ELF", {}, lc);
                (void)commit_assembly_source(lc.raw, 0,
                    ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n标准输出 (1, \"HI\")\n返回 (0)\n", sdk, cc);
                BuildRequest lr; lr.easycl_path_utf8 = ecl; lr.toolchain_root_utf8 = tc;
                lr.mode = BuildMode::Static; lr.arch = BuildArch::LinuxX64;
                const std::string elf_p = fs_path_to_utf8(edir / "hello_elf");
                lr.output_path_utf8 = elf_p;
                bool ok = run_easycl_build(lc, lr).ok && is_elf64(elf_p);
#ifdef _WIN32
                lc.path_utf8 = fs_path_to_utf8(edir / "dual.e");
                lr.arch = BuildArch::X64; lr.mode = BuildMode::Dynamic; lr.output_path_utf8.clear();
                const auto d64 = run_easycl_build(lc, lr);
                write_test_file(edir / "ert.fne", "foreign");
                lr.output_path_utf8 = fs_path_to_utf8(edir / "explicit.exe");
                const auto col = run_easycl_build(lc, lr);
                ok = ok && d64.ok && fs::is_regular_file(edir / "win64" / "ert.fne", ec) &&
                    !col.ok && fs::file_size(edir / "ert.fne", ec) == 7 && !fs::exists(edir / "explicit.exe", ec);
#endif
                req(ok, "真实 easycl Linux x64 ELF 交叉编译与 Win64 运行库隔离防覆写");
            }
#ifdef _WIN32
            // 真实调试会话（x86 + x64 双架构）：静态局部变量 + 普通局部/参数/程序集/全局变量读写与跨帧隔离
            for (const BuildArch dbg_arch : {BuildArch::X86, BuildArch::X64}) {
                IdeProjectDoc sdoc; CodeCommitResult scc;
                (void)create_new_project(ProjectTemplateKind::WinConsole, "静态调试", {}, sdoc);
                (void)commit_globals_source(sdoc.raw, ".版本 2\n.全局变量 全局计数, 整数型\n", sdk, scc);
                (void)commit_assembly_source(sdoc.raw, 0,
                    ".程序集 程序集1\n.程序集变量 程序集计数, 整数型\n"
                    ".子程序 _启动子程序, 整数型\n.局部变量 总计, 整数型\n"
                    "总计 ＝ 累加一次 (5)\n总计 ＝ 累加一次 (5)\n返回 (总计)\n"
                    ".子程序 累加一次, 整数型\n.参数 步长, 整数型\n"
                    ".局部变量 静态计数, 整数型, 静态\n.局部变量 局部临时, 整数型\n"
                    "静态计数 ＝ 静态计数 ＋ 步长\n局部临时 ＝ 静态计数 ＋ 100\n"
                    "程序集计数 ＝ 局部临时\n全局计数 ＝ 程序集计数\n返回 (静态计数)\n",
                    sdk, scc);
                BuildRequest dreq;
                dreq.easycl_path_utf8 = ecl;
                dreq.toolchain_root_utf8 = tc;
                dreq.mode = BuildMode::Debug;
                dreq.arch = dbg_arch;
                dreq.use_saved_settings = false;
                const auto dres = run_easycl_build(sdoc, dreq);
                const auto* add_h = [&]() -> const eobjparse::sections::Handler* {
                    for (const auto& h : sdoc.raw.program.handlers)
                        if (h.name == "累加一次") return &h;
                    return nullptr;
                }();
                bool live_ok = dres.ok && !dres.debug_payload_path_utf8.empty() && add_h != nullptr;
                if (live_ok) {
                    const auto add_rows = collect_handler_statement_rows(*add_h, sdoc.raw.Charset());
                    uint32_t ret_off = 0;
                    for (const auto& r : add_rows) if (r.executable) ret_off = r.offset;
                    DebugStartOptions dopts;
                    dopts.snapshot_path_utf8 = dres.snapshot_path_utf8;
                    dopts.executable_utf8 = dres.output_path_utf8;
                    dopts.working_dir_utf8 = dres.stage_dir_utf8;
                    dopts.payload_path_utf8 = dres.debug_payload_path_utf8;
                    dopts.stage_dir_to_cleanup = dres.stage_dir_utf8;
                    dopts.initial_breakpoints.push_back({add_h->id, ret_off, {}, 0});
                    IdeDebugSession dses;
                    std::string derr;
                    live_ok = dses.start(dopts, derr) && dses.wait_for_paused(6000);
                    if (live_ok) {
                        const auto vars1 = dses.latest_variables();
                        auto find_var = [&](const std::vector<DebugVariableSnapshot>& vs, std::string_view nm) -> const DebugVariableSnapshot* {
                            for (const auto& v : vs) if (v.name == nm) return &v;
                            return nullptr;
                        };
                        const auto* vp = find_var(vars1, "步长");
                        const auto* vs = find_var(vars1, "静态计数");
                        const auto* vl = find_var(vars1, "局部临时");
                        const auto* va = find_var(vars1, "程序集计数");
                        const auto* vg = find_var(vars1, "全局计数");
                        live_ok = vp && vp->group == 1u && vp->value_text == "5" && vp->type_name == "整数型" &&
                                  vs && vs->group == 2u && vs->is_static && vs->value_text == "5" && vs->type_name == "整数型" && vs->editable &&
                                  vl && vl->group == 2u && !vl->is_static && vl->value_text == "105" && vl->type_name == "整数型" &&
                                  va && va->group == 3u && va->value_text == "105" &&
                                  vg && vg->group == 4u && vg->value_text == "105" &&
                                  dses.evaluate("静态计数 ＋ 局部临时").value_text == "110";
                        if (live_ok) {
                            // 切到调用方栈帧 _启动子程序：不应泄漏 累加一次 的静态局部变量
                            const uint64_t rev0 = vs->revision;
                            live_ok = dses.select_frame(1, derr);
                            for (int i = 0; live_ok && i < 100 && dses.selected_frame() != 1u; ++i)
                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                            const auto caller_vars = dses.latest_variables();
                            live_ok = live_ok && dses.selected_frame() == 1u &&
                                      find_var(caller_vars, "静态计数") == nullptr &&
                                      find_var(caller_vars, "总计") != nullptr;
                            // 切回 #0 并修改静态局部变量 5 -> 20，继续执行到第二次调用应累加为 25
                            live_ok = live_ok && dses.select_frame(0, derr);
                            for (int i = 0; live_ok && i < 100 && dses.selected_frame() != 0u; ++i)
                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                            const auto vars0 = dses.latest_variables();
                            const auto* vs0 = find_var(vars0, "静态计数");
                            live_ok = live_ok && vs0 && dses.set_variable(*vs0, "20", derr);
                            for (int i = 0; live_ok && i < 100; ++i) {
                                const auto cur = dses.latest_variables();
                                const auto* cv = find_var(cur, "静态计数");
                                if (cv && cv->revision != vs0->revision && cv->value_text == "20") break;
                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                            }
                            live_ok = live_ok && (rev0 != 0u || dses.evaluate("静态计数").value_text == "20") &&
                                      dses.evaluate("静态计数").value_text == "20" &&
                                      dses.resume() && dses.wait_for_paused(6000) &&
                                      dses.evaluate("静态计数").value_text == "25" &&
                                      dses.resume() && dses.wait_for_exit(6000);
                        }
                    }
                    (void)dses.stop();
                }
                req(live_ok, dbg_arch == BuildArch::X64
                    ? "真实 x64 调试会话支持静态局部/普通局部/参数/程序集/全局变量读写与跨帧隔离"
                    : "真实 x86 调试会话支持静态局部/普通局部/参数/程序集/全局变量读写与跨帧隔离");
            }

            // Windows x64 原生专项调试：参考参数/文本替换池(OET3)/类 _自身 成员/平台整数 64 位/单步进入-步过-跳出与栈帧还原
            {
                IdeProjectDoc xdoc; CodeCommitResult xcc;
                (void)create_new_project(ProjectTemplateKind::WinConsole, "X64原生调试", {}, xdoc);
                // 新增类模块：计数器类（带多局部变量确保 Win64 大栈帧 leaq 128(%rsp), %rbp 正负偏移均覆盖）
                eobjparse::sections::Assembly cls;
                cls.id = 0x49000000u | (++xdoc.raw.program.allocatedId & edk::ids::kLow24Mask);
                cls.name = "计数器类";
                xdoc.raw.program.assemblies.push_back(cls);
                const size_t cls_idx = xdoc.raw.program.assemblies.size() - 1;
                (void)commit_assembly_source(xdoc.raw, cls_idx,
                    ".程序集 计数器类\n.程序集变量 偏移值, 整数型\n"
                    ".子程序 累加, 整数型, 公开\n.参数 输入, 整数型, 参考\n.参数 标签, 文本型\n"
                    ".局部变量 临时文本, 文本型\n.局部变量 大地址, 平台整数型\n"
                    ".局部变量 占01, 长整数型\n.局部变量 占02, 长整数型\n.局部变量 占03, 长整数型\n.局部变量 占04, 长整数型\n"
                    ".局部变量 占05, 长整数型\n.局部变量 占06, 长整数型\n.局部变量 占07, 长整数型\n.局部变量 占08, 长整数型\n"
                    ".局部变量 占09, 长整数型\n.局部变量 占10, 长整数型\n.局部变量 占11, 长整数型\n.局部变量 占12, 长整数型\n"
                    ".局部变量 占13, 长整数型\n.局部变量 占14, 长整数型\n.局部变量 占15, 长整数型\n.局部变量 占16, 长整数型\n"
                    ".局部变量 占17, 长整数型\n.局部变量 占18, 长整数型\n.局部变量 占19, 长整数型\n.局部变量 占20, 长整数型\n"
                    "偏移值 ＝ 偏移值 ＋ 10\n"
                    "大地址 ＝ 5000000000\n"
                    "临时文本 ＝ 标签 ＋ “_OK”\n"
                    "输入 ＝ 输入 ＋ 偏移值\n"
                    "返回 (输入 ＋ 取文本长度 (临时文本))\n",
                    sdk, xcc);
                (void)commit_assembly_source(xdoc.raw, 0,
                    ".程序集 程序集1\n"
                    ".子程序 _启动子程序, 整数型\n"
                    ".局部变量 计数, 整数型\n.局部变量 标题, 文本型\n"
                    ".局部变量 器, 计数器类\n.局部变量 结果, 整数型\n"
                    "计数 ＝ 7\n标题 ＝ “初始”\n"
                    "结果 ＝ 器.累加 (计数, 标题)\n"
                    "返回 (结果)\n",
                    sdk, xcc);

                BuildRequest xreq;
                xreq.easycl_path_utf8 = ecl;
                xreq.toolchain_root_utf8 = tc;
                xreq.mode = BuildMode::Debug;
                xreq.arch = BuildArch::X64;
                xreq.use_saved_settings = false;
                const auto xres = run_easycl_build(xdoc, xreq);

                const eobjparse::sections::Handler* main_h = nullptr;
                const eobjparse::sections::Handler* meth_h = nullptr;
                for (const auto& h : xdoc.raw.program.handlers) {
                    if (h.name == "_启动子程序") main_h = &h;
                    else if (h.name == "累加") meth_h = &h;
                }
                bool x64_ok = xres.ok && !xres.debug_payload_path_utf8.empty() && main_h && meth_h;
                if (x64_ok) {
                    const auto main_rows = collect_handler_statement_rows(*main_h, xdoc.raw.Charset());
                    const auto meth_rows = collect_handler_statement_rows(*meth_h, xdoc.raw.Charset());
                    uint32_t call_off = 0, first_meth_off = 0;
                    int exec_idx = 0;
                    for (const auto& r : main_rows) {
                        if (!r.executable) continue;
                        if (exec_idx == 2) { call_off = r.offset; break; } // 结果 ＝ 器.累加 (计数, 标题)
                        ++exec_idx;
                    }
                    for (const auto& r : meth_rows) {
                        if (r.executable) { first_meth_off = r.offset; break; }
                    }
                    DebugStartOptions xopts;
                    xopts.snapshot_path_utf8 = xres.snapshot_path_utf8;
                    xopts.executable_utf8 = xres.output_path_utf8;
                    xopts.working_dir_utf8 = xres.stage_dir_utf8;
                    xopts.payload_path_utf8 = xres.debug_payload_path_utf8;
                    xopts.stage_dir_to_cleanup = xres.stage_dir_utf8;
                    xopts.initial_breakpoints.push_back({main_h->id, call_off, {}, 0});
                    IdeDebugSession xses;
                    std::string xerr;
                    auto find_v = [](const std::vector<DebugVariableSnapshot>& vs, std::string_view nm) -> const DebugVariableSnapshot* {
                        for (const auto& v : vs) if (v.name == nm) return &v;
                        return nullptr;
                    };
                    x64_ok = xses.start(xopts, xerr) && xses.wait_for_paused(6000);
                    if (x64_ok) {
                        // 在 _启动子程序 暂停时修改文本变量 "初始" -> "改后"，验证 OET3 64 位文本替换池
                        const auto mvars = xses.latest_variables();
                        const auto* vtitle = find_v(mvars, "标题");
                        x64_ok = vtitle && vtitle->text_value == "初始" && vtitle->editable &&
                                 xses.set_variable(*vtitle, "改后", xerr);
                        for (int i = 0; x64_ok && i < 100; ++i) {
                            const auto cur = xses.latest_variables();
                            const auto* cv = find_v(cur, "标题");
                            if (cv && cv->revision != vtitle->revision && cv->text_value == "改后") break;
                            std::this_thread::sleep_for(std::chrono::milliseconds(10));
                        }
                        // 单步进入 (Into) 类方法 计数器类.累加
                        x64_ok = x64_ok && xses.step(DebugStepMode::Into) && xses.wait_for_paused(6000) &&
                                 xses.current_handler() == meth_h->id && xses.current_source() == first_meth_off;
                        // 连续单步步过 (Over) 4 步，停在 返回 (输入 ＋ 取文本长度 (临时文本))
                        for (int s = 0; x64_ok && s < 4; ++s) {
                            x64_ok = xses.step(DebugStepMode::Over) && xses.wait_for_paused(6000);
                        }
                        if (x64_ok) {
                            const auto kvars = xses.latest_variables();
                            const auto* vin  = find_v(kvars, "输入");
                            const auto* vtag = find_v(kvars, "标签");
                            const auto* vtmp = find_v(kvars, "临时文本");
                            const auto* vbig = find_v(kvars, "大地址");
                            const auto* vslf = find_v(kvars, "_自身");
                            x64_ok = vin && vin->value_text == "17" &&
                                     vtag && vtag->text_value == "改后" &&
                                     vtmp && vtmp->text_value == "改后_OK" &&
                                     vbig && vbig->width == 8u && vbig->value_text == "5000000000" &&
                                     vslf && vslf->expandable;
                            // 展开类实例 _自身 验证 偏移值 == 10
                            if (x64_ok) {
                                x64_ok = xses.expand_variable(*vslf, true, xerr);
                                for (int i = 0; x64_ok && i < 100; ++i) {
                                    const auto cur = xses.latest_variables();
                                    const auto* vm = find_v(cur, "_自身.偏移值");
                                    if (vm && vm->value_text == "10") break;
                                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                                }
                                const auto expanded = xses.latest_variables();
                                const auto* vm = find_v(expanded, "_自身.偏移值");
                                x64_ok = x64_ok && vm && vm->value_text == "10";
                            }
                            // 跟踪返回 (Out) 回到 _启动子程序 的 返回 (结果)
                            x64_ok = x64_ok && xses.step(DebugStepMode::Out) && xses.wait_for_paused(6000) &&
                                     xses.current_handler() == main_h->id &&
                                     xses.evaluate("结果").value_text == "26" && // 17 + len("改后_OK"(UTF-8=9)) = 26
                                     xses.evaluate("计数").value_text == "17" &&
                                     xses.resume() && xses.wait_for_exit(6000) &&
                                     xses.exit_code() == 26u;
                        }
                    }
                    (void)xses.stop();
                }
                req(x64_ok, "Windows x64 原生源码调试（参考参数/OET3 文本替换/类 _自身 展开/64 位平台整数/Into-Over-Out）");
            }
#endif
        }

        // MD5 向量、宏展开、编译前后动作配置持久化/执行/@hash/失败阻断与 targetArch 规范化
        const fs::path act_dir = tmp / "build_actions";
        const fs::path sample_bin = act_dir / "sample target.exe";
        write_test_file(sample_bin, "abc");
        const std::string act_cfg = fs_path_to_utf8(tmp / "act_settings.json");
        const auto fresh = load_ide_general_settings(act_cfg);
        IdeGeneralSettings cleared = fresh; cleared.post_build_actions.clear(); cleared.build_actions_explicit = true;
        cleared.target_arch = "invalid_arch";
        std::string aerr;
        (void)save_ide_general_settings(cleared, &aerr, act_cfg);
        const auto re_empty = load_ide_general_settings(act_cfg);

        BuildActionContext actx{fs_path_to_utf8(sample_bin), fs_path_to_utf8(act_dir), "sample target", "sample target.exe", ".exe",
                                "", "", "", "x64", "static", ""};
        const std::string exp = expand_build_action_macros("tool \"$(TargetPath)\" $(arch)/$(Mode) $(UNKNOWN)", actx);
        std::vector<std::string> logs; std::string rerr;
        const bool seq_ok = run_build_action_list({
            {"跳过", "echo NO", false, false},
            {"哈希", "@hash md5,sha256 \"$(TargetPath)\"", true, false},
#ifdef _WIN32
            {"忽略错", "-cmd /c exit 7", true, false},
#else
            {"忽略错", "-false", true, false},
#endif
            {"收尾", "echo DONE_$(Arch)", true, false},
        }, true, actx, [&](const std::string& l) { logs.push_back(l); }, rerr);
        auto has_log = [&](std::string_view s) {
            return std::any_of(logs.begin(), logs.end(), [&](const std::string& l) { return l.contains(s); });
        };
        IdeProjectDoc pdoc; (void)create_new_project(ProjectTemplateKind::WinConsole, "阻断", {}, pdoc);
        BuildRequest preq; preq.mode = BuildMode::Static; preq.arch = BuildArch::X64; preq.easycl_path_utf8 = __FILE__;
        preq.output_path_utf8 = fs_path_to_utf8(act_dir / "blocked.exe"); preq.use_saved_settings = false;
#ifdef _WIN32
        preq.pre_build_actions = {{"拦截", "cmd /c exit 9", true, false}};
#else
        preq.pre_build_actions = {{"拦截", "exit 9", true, false}};
#endif
        const auto pres = run_easycl_build(pdoc, preq);
        req(ec::platform::md5_hex("") == "d41d8cd98f00b204e9800998ecf8427e" &&
                ec::platform::md5_hex("abc") == "900150983cd24fb0d6963f7d28e17f72" &&
                exp == "tool \"" + actx.target_path + "\" x64/static $(UNKNOWN)" &&
                fresh.post_build_actions.size() == 1 && re_empty.post_build_actions.empty() && re_empty.target_arch == "x86" &&
                seq_ok && !has_log("NO") && has_log("900150983cd24fb0d6963f7d28e17f72") &&
                has_log("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") && has_log("DONE_x64") &&
                !pres.ok && !pres.diagnostics.empty() && pres.diagnostics[0].code == "ECL-PRE",
            "MD5 向量、构建动作宏展开/@hash/空配置不复活与前置失败阻断");
    }

    // 生产力内核（类访问器/批量导入/整体替换防陈旧/加密滚动备份/预设/JSON/参数槽/手势）+ $模块路径 + 迁移诊断
    {
        IdeProjectDoc cdoc; CodeCommitResult cr;
        (void)create_new_project(ProjectTemplateKind::WinModule, "生产力", {}, cdoc);
        const size_t ci = insert_new_assembly(cdoc.raw, true);
        const std::string csrc = ".版本 2\n.程序集 " + cdoc.raw.program.assemblies[ci].name +
            "\n.程序集变量 用户名, 文本型\n.程序集变量 分数表, 整数型, , \"0\"\n.子程序 _初始化\n";
        (void)commit_assembly_source(cdoc.raw, ci, csrc, sdk, cr);
        ClassAccessorGenResult g1{}, g2{};
        const bool acc_ok = generate_class_accessors(cdoc.raw, ci, sdk, "", true, true, g1) &&
            g1.getters_added == 2 && g1.setters_added == 2 &&
            generate_class_accessors(cdoc.raw, ci, sdk, "", true, true, g2) && g2.skipped_existing == 4;

        const fs::path rdir = tmp / "batch_res";
        static constexpr uint8_t kPng[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        write_test_file(rdir / "a.png", {reinterpret_cast<const char*>(kPng), 8});
        write_test_file(rdir / "b.wav", {"RIFF\x24\x00\x00\x00WAVE", 12});
        write_test_file(rdir / "c.json", "{\"a\":1}");
        write_test_file(rdir / "d.dat", {"\1\2\3\4", 4});
        auto plan = plan_batch_resource_import(cdoc.raw, {fs_path_to_utf8(rdir)}, "素材_", false);
        BatchResourceImportSummary bsum{};
        const bool imp_ok = plan.size() == 4 && execute_batch_resource_import(cdoc.raw, plan, bsum) &&
            bsum.pictures_added == 4 && bsum.sounds_added == 0 && bsum.constants_added == 0;

        GlobalReplaceQuery rq{"用户名", "账号名", false, true};
        auto rhits = collect_global_replace_hits(cdoc.raw, sdk, rq);
        GlobalReplaceApplyResult rres{};
        auto bad_q = rq; bad_q.replace_text = "改了";
        auto multi = cdoc.raw;
        const size_t s2 = insert_new_assembly(multi, false);
        (void)commit_assembly_source(multi, s2, ".版本 2\n.程序集 " + multi.program.assemblies[s2].name + "\n.程序集变量 用户名, 文本型\n", sdk, cr);
        auto stale = collect_global_replace_hits(multi, sdk, rq);
        const std::string prior = ec::core::format_assembly_source(multi, ci, &sdk);
        if (!stale.empty()) stale.back().before_line += "!";
        const bool rep_ok = !rhits.empty() && !apply_global_replace_hits(cdoc.raw, sdk, bad_q, rhits, rres) &&
            !apply_global_replace_hits(multi, sdk, rq, stale, rres) &&
            ec::core::format_assembly_source(multi, ci, &sdk) == prior &&
            apply_global_replace_hits(cdoc.raw, sdk, rq, rhits, rres) && rres.occurrences_replaced >= 3;

        IdeProjectDoc hist; (void)create_new_project(ProjectTemplateKind::WinModule, "备份", {}, hist);
        hist.path_utf8 = fs_path_to_utf8(tmp / "backup_other.e");
        std::string other, bp, berr;
        bool bak_ok = create_rolling_project_backup(hist, 1, "manual", other, &berr);
        hist.path_utf8 = fs_path_to_utf8(tmp / "backup.e"); hist.source_password = "pw1"; hist.raw.wasEncrypted = true;
        bak_ok = bak_ok && create_rolling_project_backup(hist, 1, "prebuild", bp, &berr) &&
            create_rolling_project_backup(hist, 1, "prebuild", bp, &berr) &&
            list_project_backups(hist.path_utf8).size() == 1 && fs::exists(utf8_to_fs_path(other)) &&
            !eobjparse::LoadProjectFile(utf8_to_fs_path(bp)) &&
            static_cast<bool>(eobjparse::LoadProjectFile(utf8_to_fs_path(bp), "pw1"));
        hist.source_password.clear();
        bak_ok = bak_ok && !create_rolling_project_backup(hist, 1, "manual", bp, &berr);

        std::string jp, jm, je;
        int32_t fs0 = 0, fe0 = 0, a1 = 0, b1 = 0, a2 = 0, b2 = 0;
        const std::string ps = build_param_placeholder_suffix({"提示", "按钮"}, fs0, fe0);
        const std::string cl = "信息框 (“你好,世界”, 0, “标题”)";
        const int32_t po = static_cast<int32_t>(cl.find('(')) + 1;
        MouseGestureRecognizer mgr; mgr.begin(100, 100); mgr.add_point(100, 145); mgr.add_point(155, 145);
        const std::string pf = fs_path_to_utf8(tmp / "presets.json");
        auto presets = load_widget_presets(pf);
        presets.push_back(WidgetPresetItem{"c1", "自定义卡", "收藏", "container", 240, 120, "{}"});
        const bool misc_ok = save_widget_presets(presets, &je, pf) && load_widget_presets(pf).back().name == "自定义卡" &&
            format_json_text("{\"a\":1}", false, jp, je) && jp.contains('\n') &&
            format_json_text(jp, true, jm, je) && jm == "{\"a\":1}" && !format_json_text("{bad", false, jp, je) &&
            ps.substr(fs0, fe0 - fs0) == "提示" &&
            find_next_param_slot(cl, po, false, a1, b1) && cl.substr(a1, b1 - a1) == "0" &&
            find_next_param_slot(cl, a1, false, a2, b2) && cl.substr(a2, b2 - a2) == "“标题”" &&
            find_next_param_slot(cl, a2, true, a1, b1) && cl.substr(a1, b1 - a1) == "0" &&
            mgr.evaluate().action == MouseGestureAction::CloseActiveTab;

        const fs::path pdir = tmp / "qa_m", ldir = tmp / "qa_l";
        const fs::path pe = pdir / "a.e", sib_ec = pdir / utf8_to_fs_path("精易模块.ec"), ext_ec = ldir / utf8_to_fs_path("外.ec");
        write_test_file(pe, "e"); write_test_file(sib_ec, "ec"); write_test_file(ext_ec, "ec");
        const auto d_blk = parse_migration_diagnostic(R"({"issues":[{"severity":"error","message":"缺子程序"}],"restored":12,"status":"blocked"})");
        const auto d_rep = parse_migration_diagnostic("warn\n" R"({"issues":[{"severity":"repair","handler":"主","offset":45,"message":"缺命令"}],"status":"repair"})");
        const auto d_pln = parse_migration_diagnostic("行1\n行2");
        IdeProjectDoc pwd; remember_module_password(pwd, "精易模块.ec", "P1");
        req(acc_ok && imp_ok && rep_ok && bak_ok && misc_ok &&
                utf8_to_fs_path(resolve_module_reference_path("$精易模块.ec", fs_path_to_utf8(pe))) == sib_ec.lexically_normal() &&
                utf8_to_fs_path(resolve_module_reference_path("$外.ec", fs_path_to_utf8(pe), {fs_path_to_utf8(ldir)})) == ext_ec.lexically_normal() &&
                utf8_to_fs_path(resolve_module_reference_path("Z:\\old\\精易模块.ec", fs_path_to_utf8(pe))) == sib_ec.lexically_normal() &&
                lookup_module_password(pwd, "$精易模块.ec", "精易模块") == "P1" &&
                d_blk.parsed_json && d_blk.issues[0].display_line == "[错误] 缺子程序" &&
                d_rep.issues[0].display_line == "[待修复] 主 (+45)：缺命令" && !d_pln.parsed_json && d_pln.plain_lines.size() == 2,
            "生产力工具(访问器/批导入/替换回滚/加密备份/JSON/手势)、$模块解析与迁移诊断");
    }
}

} // namespace easycore_ide::core_selftest
