#include "ide_selftest_internal.hpp"

#include "dialogs_assets.h"
#include "dialogs_ide.h"
#include "ide_ai_panel.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_user_hint_table.hpp"
#include "ide_diff_view.hpp"
#include "ide_git_panel.hpp"
#include "ide_hint_table.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace easycore_ide::selftest_detail {

void run_selftest_dock_and_hint_tables(IdeSelfTestContext& ctx, const alg_rect& initial_prog_rect) {
    IdeApp& app = ctx.app;
    auto& req = ctx;

    {
        alg_rect pane_r = initial_prog_rect;
        const char* baseline = algui_dock_export_layout(app.dock);
        const std::string base_json = baseline ? baseline : "";
        const bool base_ok = !base_json.empty() &&
            algui_dock_pane_rect(app.dock, app.slot_prog, &pane_r) == 1;
        const char* custom =
            "{\"version\":1,\"root\":{\"horizontal\":true,\"fraction\":0.32,"
            "\"a\":{\"tabs\":[\"prog\",\"lib\"],\"selected\":\"lib\"},"
            "\"b\":{\"horizontal\":false,\"fraction\":0.62,"
            "\"a\":{\"tabs\":[\"hint\",\"output\"],\"selected\":\"output\"},"
            "\"b\":{\"tabs\":[\"toolbox\"]}}},"
            "\"parked\":[],\"edgeTabs\":[],"
            "\"floats\":[{\"x\":180,\"y\":160,\"w\":360,\"h\":280,\"compact\":false,"
            "\"tree\":{\"tabs\":[\"ai\"]},"
            "\"return\":{\"side\":0,\"outer\":false,\"fraction\":0.5,\"index\":0,"
            "\"anchor\":\"prog\",\"siblings\":[\"prog\",\"lib\"]}}]}";
        const alg_widget slot_ai = ai_panel_slot(app);
        const bool imp_ok = algui_dock_import_layout(app.dock, custom) == 1;
        const bool floated = imp_ok && slot_ai && alg_widget_window(slot_ai) != app.window;
        alg_rect lib_r{}, prog_custom{}, hint_r{}, out_r{}, tb_custom_r{};
        const bool grouped_ok = imp_ok &&
            algui_dock_pane_rect(app.dock, app.slot_prog, &prog_custom) == 1 &&
            algui_dock_pane_rect(app.dock, app.slot_lib, &lib_r) == 1 &&
            algui_dock_pane_rect(app.dock, app.slot_hint, &hint_r) == 1 &&
            algui_dock_pane_rect(app.dock, app.slot_output, &out_r) == 1 &&
            algui_dock_pane_rect(app.dock, app.slot_toolbox, &tb_custom_r) == 1 &&
            std::fabs(lib_r.w - prog_custom.w) < 2.0f &&
            std::fabs(hint_r.w - out_r.w) < 2.0f &&
            std::fabs(hint_r.w - tb_custom_r.w) < 2.0f &&
            tb_custom_r.y > hint_r.y + 10.0f;
        const bool back_ok = !base_json.empty() &&
            algui_dock_import_layout(app.dock, base_json.c_str()) == 1;
        alg_rect prog_after{};
        const bool restored = back_ok &&
            algui_dock_pane_rect(app.dock, app.slot_prog, &prog_after) == 1 &&
            std::fabs(prog_after.w - pane_r.w) < 2.0f &&
            slot_ai && alg_widget_window(slot_ai) == app.window;
        req(base_ok && imp_ok && floated && grouped_ok && restored,
            "停靠布局快照导出/恢复（分组/分割/悬浮窗口与回归主窗口）");
    }

    // 提示面板表格化：结构化解析（命令 / 常量 / 成员 / 数据类型 / 支持库根 / 通用回退）
    {
        const auto cd = build_hint_table_doc(
            "    调用格式： 〈整数型〉 取文本长度 （文本型 文本，［整数型 起始位置］） - 系统核心支持库->文本操作\n"
            "    英文名称：Len\n"
            "    \n"
            "    返回文本长度。本命令为初级命令。\n"
            "    参数<1>的名称为“文本”，类型为“文本型”，提供参数数据时只能提供变量。要取长度的文本。\n"
            "    参数<2>的名称为“起始位置”，类型为“整数型（int）”，可以被省略。起始位置。\n"
            "\n    操作系统需求： Windows\n");
        const bool cmd_ok = cd.segs.size() == 3 &&
            cd.segs[0].weights.size() == 4 &&
            cd.segs[0].rows.size() == 2 &&
            cd.segs[0].rows[0].cells.size() == 3 &&
            cd.segs[0].rows[0].cells[0].text == "子程序名" &&
            cd.segs[0].rows[0].cells[2].span == 2 &&
            cd.segs[0].rows[1].cells[0].text == "取文本长度" &&
            cd.segs[0].rows[1].cells[1].text == "整数型" &&
            cd.segs[1].rows[1].cells[0].text == "Len" &&
            cd.segs[1].rows[1].cells[2].text == "系统核心支持库->文本操作" &&
            cd.segs[2].rows.size() == 3 &&
            cd.segs[2].rows[1].cells[0].text == "文本" &&
            cd.segs[2].rows[1].cells[2].text.empty() &&
            cd.segs[2].rows[2].cells[0].text == "起始位置" &&
            cd.segs[2].rows[2].cells[1].text == "整数型" &&
            cd.segs[2].rows[2].cells[2].text == "√" &&
            cd.segs[2].rows[2].cells[3].text == "起始位置。";

        const auto kd = build_hint_table_doc(
            "    名称：逻辑真    英文名称：LogicalTrue\n    逻辑真常量。\n    类型：逻辑型    值：真\n");
        const bool const_ok = kd.segs.size() == 1 && kd.segs[0].rows.size() == 2 &&
            kd.segs[0].rows[1].cells.size() == 5 &&
            kd.segs[0].rows[1].cells[0].text == "逻辑真" &&
            kd.segs[0].rows[1].cells[1].text == "逻辑型" &&
            kd.segs[0].rows[1].cells[2].text == "真" &&
            kd.segs[0].rows[1].cells[3].text == "LogicalTrue";

        const auto pd = build_hint_table_doc(
            "    成员属性“左边”所在数据类型为“窗口”，英文名称为“left”，类型为“整数型”。\n"
            "    本属性只可读。\n    左边位置。\n");
        const bool prop_ok = pd.segs.size() == 1 && pd.segs[0].rows.size() == 2 &&
            pd.segs[0].rows[1].cells.size() == 5 &&
            pd.segs[0].rows[1].cells[0].text == "左边" &&
            pd.segs[0].rows[1].cells[1].text == "整数型" &&
            pd.segs[0].rows[1].cells[2].text == "窗口" &&
            pd.segs[0].rows[1].cells[3].text == "left" &&
            pd.segs[0].rows[1].cells[4].text.find("只可读") != std::string::npos;

        const auto dd = build_hint_table_doc(
            "    数据类型名称：窗口    英文名称：Form\n"
            "    本数据类型为窗口组件型，共包含 3 个成员命令， 2 个成员属性， 1 个组件事件。\n"
            "    操作系统需求： Windows\n"
            "    窗口说明。\n"
            "    成员属性<1>的中文名称为“左边”，英文名称为“left”，类型为“整数型”。\n"
            "    本属性只可读。\n"
            "    左边位置。\n"
            "    组件事件列表：\n"
            "事件 1 ：\n"
            "    事件名称：_创建完毕\n"
            "    创建完毕事件。\n"
            "    此事件的用户处理子程序不需要返回数据。\n"
            "    事件参数<1>的名称为“来源”，类型为“整数型（int）”。来源标识。\n");
        const bool dt_ok = dd.segs.size() == 4 &&
            dd.segs[0].rows.size() == 2 && dd.segs[0].rows[1].kind == 3 &&
            dd.segs[0].rows[1].cells[0].text == "窗口" &&
            dd.segs[0].rows[1].cells[2].text == "Form" &&
            dd.segs[0].rows[1].cells[3].text.find("窗口组件型") != std::string::npos &&
            dd.segs[1].rows.size() == 2 &&
            dd.segs[1].rows[1].cells[0].text == "左边" &&
            dd.segs[1].rows[1].cells[1].text == "整数型" &&
            dd.segs[2].rows.size() == 2 &&
            dd.segs[2].rows[1].kind == 3 &&
            dd.segs[2].rows[1].cells[0].text == "_创建完毕" &&
            dd.segs[3].rows.size() == 2 &&
            dd.segs[3].rows[1].cells[0].text == "　　来源" &&
            dd.segs[3].rows[1].cells[1].text == "整数型";

        const auto rd = build_hint_table_doc(
            "    支持库名称及版本：系统核心支持库 （5.9版）\n"
            "    所支持语言：中文(GBK)\n"
            "    核心库说明\n"
            "    本库为易语言系统的基本库之一，需要易系统5.9版本的支持。\n"
            "    操作系统需求： Windows\n"
            "    数字签名 (GUID)： {1234}\n"
            "    支持库文件名： krnln.fne\n"
            "----- 支持库的作者信息 -----\n"
            "作者姓名：张三\n");
        const bool root_ok = rd.segs.size() == 1 && rd.segs[0].rows.size() >= 6 &&
            rd.segs[0].rows[1].cells[0].text == "支持库名称" &&
            rd.segs[0].rows[1].cells[1].text == "系统核心支持库" &&
            rd.segs[0].rows[2].cells[0].text == "版本" &&
            rd.segs[0].rows[2].cells[1].text == "5.9" &&
            rd.segs[0].rows.back().cells[0].text == "作者姓名" &&
            rd.segs[0].rows.back().cells[1].text == "张三";

        const auto gd = build_hint_table_doc("    随便一段不认识的多行文本\n    第二行\n");
        const bool gen_ok = gd.segs.size() == 1 && gd.segs[0].rows.size() == 2;

        req(cmd_ok, "提示表格化：命令提示解析为三段四列表格（子程序/所属/参数）");
        req(const_ok, "提示表格化：常量提示解析为五列表格");
        req(prop_ok, "提示表格化：成员属性提示解析为五列表格");
        req(dt_ok, "提示表格化：数据类型提示解析为摘要/成员/事件段");
        req(root_ok, "提示表格化：支持库根提示解析为两列表格");
        req(gen_ok, "提示表格化：未知文本回退整行保留");

        // 真实结构构建（SignatureHelpResult → 三段四列，参数来自结构字段，不靠文本解析）
        core::SignatureHelpResult sig;
        sig.active = true;
        sig.callee_name = "计算单向棋形和得分";
        sig.return_type = "单向棋形";
        sig.kind_tag = "子程序";
        core::SignatureParam p0;
        p0.name = "参棋形数组";
        p0.type_name = "整数型";
        p0.flags = "数组";
        p0.remark = "棋盘上的棋形数组";
        core::SignatureParam p1;
        p1.name = "左";
        p1.type_name = "整数型";
        p1.optional = true;
        sig.params.push_back(p0);
        sig.params.push_back(p1);
        const auto sd = core::build_sig_hint_table(sig, "程序集: 启动窗口程序集",
                                                   "计算棋步在棋盘上的某一方向上的得分", /*is_public=*/true);
        const bool sig_ok = sd.fixed_cols == 4 && sd.segs.size() == 3 &&
            sd.segs[0].rows.size() == 2 &&
            sd.segs[0].rows[0].cells.size() == 4 &&
            sd.segs[0].rows[0].cells[0].text == "子程序名" &&
            sd.segs[0].rows[0].cells[2].text == "公开" &&
            sd.segs[0].rows[0].cells[3].span == 2 &&
            sd.segs[0].rows[1].cells[0].text == "计算单向棋形和得分" &&
            sd.segs[0].rows[1].cells[1].text == "单向棋形" &&
            sd.segs[0].rows[1].cells[2].text == "√" &&
            sd.segs[1].rows[1].cells[0].text == "—" &&
            sd.segs[1].rows[1].cells[2].text == "程序集: 启动窗口程序集" &&
            sd.segs[1].rows[1].cells[2].span == 3 &&
            sd.segs[2].rows.size() == 3 &&
            sd.segs[2].rows[0].cells.size() == 5 &&
            sd.segs[2].rows[0].cells[2].text == "可空" &&
            sd.segs[2].rows[0].cells[3].text == "数组" &&
            sd.segs[2].rows[1].cells[0].text == "参棋形数组" &&
            sd.segs[2].rows[1].cells[1].text == "整数型" &&
            sd.segs[2].rows[1].cells[2].text.empty() &&
            sd.segs[2].rows[1].cells[3].text == "√" &&
            sd.segs[2].rows[1].cells[4].text == "棋盘上的棋形数组。" &&
            sd.segs[2].rows[2].cells[0].text == "左" &&
            sd.segs[2].rows[2].cells[2].text == "√" &&
            sd.segs[2].rows[2].cells[3].text.empty();
        req(sig_ok, "提示表格化：签名结构动态列（公开/可空/数组，无参考列）");

        sig.attr_name = "隐藏";
        sig.attr_value = "真";
        sig.params[0].attr_name = "列";
        sig.params[0].attr_value = "2";
        const auto sd2 = core::build_sig_hint_table(sig, "程序集: 启动窗口程序集", "说明", /*is_public=*/false);
        const bool attr_ok = sd2.fixed_cols == 6 && sd2.segs[0].rows[0].cells.size() == 5 &&
            sd2.segs[0].rows[0].cells[2].text == "属性名" &&
            sd2.segs[0].rows[0].cells[3].text == "属性值" &&
            sd2.segs[0].rows[0].cells[4].span == 3 &&
            sd2.segs[0].rows[1].cells[2].text == "隐藏" &&
            sd2.segs[0].rows[1].cells[3].text == "真" &&
            sd2.segs[2].rows[0].cells.size() == 7 &&
            sd2.segs[2].rows[0].cells[4].text == "属性名" &&
            sd2.segs[2].rows[0].cells[5].text == "属性值" &&
            sd2.segs[2].rows[1].cells[4].text == "列" &&
            sd2.segs[2].rows[1].cells[5].text == "2" &&
            sd2.segs[2].rows[1].cells[6].text == "棋盘上的棋形数组。" &&
            sd2.segs[2].rows[2].cells[4].text.empty();
        req(attr_ok, "提示表格化：属性名/属性值列按真实数据出现");

        sig.attr_name.clear();
        sig.attr_value.clear();
        sig.params[0].attr_name.clear();
        sig.params[0].attr_value.clear();
        const auto sd3 = core::build_sig_hint_table(sig, "程序集: 启动窗口程序集", "说明", /*is_public=*/false);
        const bool bare_ok = sd3.fixed_cols == 4 && sd3.segs[0].rows[0].cells.size() == 3 &&
            sd3.segs[0].rows[0].cells[1].text == "返回值类型" &&
            sd3.segs[0].rows[0].cells[2].text == "备注" &&
            sd3.segs[0].rows[0].cells[2].span == 3 &&
            sd3.segs[0].rows[1].cells.size() == 3 &&
            sd3.segs[0].rows[1].cells[2].span == 3;
        (void)bare_ok;

        {
            core::UserVarInfo vi;
            vi.name = "参棋形数组"; vi.type_text = "整数型"; vi.tag = "子程序参数";
            vi.owner_label = "子程序: 启动窗口程序集"; vi.is_ref = true; vi.is_array = true;
            vi.attr_name = "列"; vi.attr_value = "2"; vi.remark = "棋盘上的棋形数组。";
            const auto vd = core::build_user_var_table(vi);
            const bool var_ok = vd.fixed_cols == 6 && vd.segs.size() == 2 &&
                vd.segs[0].rows[0].cells.size() == 7 &&
                vd.segs[0].rows[0].cells[2].text == "参考" &&
                vd.segs[0].rows[0].cells[3].text == "数组" &&
                vd.segs[0].rows[0].cells[4].text == "属性名" &&
                vd.segs[0].rows[1].cells[2].text == "√" &&
                vd.segs[0].rows[1].cells[4].text == "列" &&
                vd.segs[0].rows[1].cells[6].text == "棋盘上的棋形数组。" &&
                vd.segs[1].rows.size() == 2 &&
                vd.segs[1].weights == vd.segs[0].weights &&
                vd.segs[1].rows[0].cells[0].text == "类型" &&
                vd.segs[1].rows[0].cells[1].text == "子程序参数" &&
                vd.segs[1].rows[0].cells[1].span == 6 &&
                vd.segs[1].rows[1].cells[0].text == "来源" &&
                vd.segs[1].rows[1].cells[1].text == "子程序: 启动窗口程序集" &&
                vd.segs[1].rows[1].cells[1].span == 6;
            req(var_ok, "提示表格化：工程变量/参数表格动态列");

            core::UserConstInfo ci;
            ci.name = "MAX_N"; ci.value = "100"; ci.is_public = true; ci.remark = "上限";
            ci.tag = "工程常量";
            const auto ucd = core::build_user_constant_table(ci);
            const bool uconst_ok = ucd.fixed_cols == 4 && ucd.segs.size() == 2 &&
                ucd.segs[0].rows[0].cells.size() == 5 &&
                ucd.segs[0].rows[0].cells[1].text == "类型" &&
                ucd.segs[0].rows[1].cells[1].text == "数值型" &&
                ucd.segs[0].rows[1].cells[3].text == "√" &&
                ucd.segs[0].rows[1].cells[4].text == "上限";
            req(uconst_ok, "提示表格化：工程常量表格（类型/值/公开/备注）");

            core::UserTypeInfo ti;
            ti.name = "棋步"; ti.remark = "一步棋"; ti.is_public = true; ti.tag = "自定义数据类型";
            core::UserTypeMember m1; m1.name = "横"; m1.type_text = "整数型"; m1.remark = "横坐标";
            core::UserTypeMember m2; m2.name = "纵"; m2.type_text = "整数型"; m2.is_array = true;
            ti.members = {m1, m2};
            const auto td = core::build_user_datatype_table(ti);
            const bool type_ok = td.fixed_cols == 3 && td.segs.size() == 2 &&
                td.segs[0].rows[1].cells[0].text == "棋步" &&
                td.segs[0].rows[1].cells[1].text == "√" &&
                td.segs[1].rows.size() == 3 &&
                td.segs[1].rows[1].cells[0].text == "横" &&
                td.segs[1].rows[2].cells[2].text == "√";
            req(type_ok, "提示表格化：自定义数据类型表格（摘要+成员）");

            core::HoverTipRequest hr;
            hr.decl_kind = core::HoverDeclKind::Sub;
            hr.column = 0;
            hr.row_cells = {"计算单向棋形和得分", "单向棋形", "√", "启用条件", "123",
                            "计算棋步在棋盘上的某一方向上的得分"};
            const auto hrres = core::resolve_ide_hover_tip(hr);
            bool has_attr_col = false, attr_val_ok = false;
            if (!hrres.table_doc.segs.empty() && hrres.table_doc.segs[0].rows.size() >= 2) {
                const auto& h0 = hrres.table_doc.segs[0].rows[0];
                const auto& d0 = hrres.table_doc.segs[0].rows[1];
                for (size_t idx = 0; idx + 1 < h0.cells.size(); ++idx) {
                    if (h0.cells[idx].text == "属性名" && h0.cells[idx + 1].text == "属性值") {
                        has_attr_col = true;
                        attr_val_ok = d0.cells.size() > idx + 1 && d0.cells[idx].text == "启用条件" &&
                                      d0.cells[idx + 1].text == "123";
                    }
                }
            }
            req(has_attr_col && attr_val_ok, "提示表格化：子程序声明行属性名/属性值列进入提示表格");

            core::HoverTipRequest hr2;
            hr2.decl_kind = core::HoverDeclKind::Sub;
            hr2.column = 0;
            hr2.row_cells = {"获取用户详情", "JSON", "√", "异步", "真", "获取用户详情。"};
            hr2.sub_attrs = {{"异步", "真"}, {"可错误", "真"}};
            const auto hr2res = core::resolve_ide_hover_tip(hr2);
            bool two_attrs_ok = false;
            if (!hr2res.table_doc.segs.empty() && hr2res.table_doc.segs[0].rows.size() >= 3) {
                const auto& seg = hr2res.table_doc.segs[0];
                const auto& h0 = seg.rows[0];
                int attr_col = -1;
                for (size_t idx = 0; idx + 1 < h0.cells.size(); ++idx) {
                    if (h0.cells[idx].text == "属性名" && h0.cells[idx + 1].text == "属性值") attr_col = static_cast<int>(idx);
                }
                if (attr_col >= 0) {
                    const auto& r1 = seg.rows[1];
                    const auto& r2 = seg.rows[2];
                    two_attrs_ok = r1.cells[static_cast<size_t>(attr_col)].text == "异步" &&
                                   r1.cells[static_cast<size_t>(attr_col) + 1].text == "真" &&
                                   r2.cells[static_cast<size_t>(attr_col)].text == "可错误" &&
                                   r2.cells[static_cast<size_t>(attr_col) + 1].text == "真";
                }
            }
            req(two_attrs_ok, "提示表格化：子程序多条属性（异步/可错误）逐行绘制");

            core::HoverTipRequest pr;
            pr.decl_kind = core::HoverDeclKind::Param;
            pr.column = 0;
            pr.row_cells = {"参棋步", "棋步", "", "列", "2", "棋盘上的一步棋"};
            const auto prres = core::resolve_ide_hover_tip(pr);
            bool pattr_ok = false;
            if (!prres.table_doc.segs.empty() && prres.table_doc.segs[0].rows.size() >= 2) {
                const auto& h0 = prres.table_doc.segs[0].rows[0];
                const auto& d0 = prres.table_doc.segs[0].rows[1];
                for (size_t idx = 0; idx + 1 < h0.cells.size(); ++idx) {
                    if (h0.cells[idx].text == "属性名" && h0.cells[idx + 1].text == "属性值") {
                        pattr_ok = d0.cells.size() > idx + 1 && d0.cells[idx].text == "列" &&
                                   d0.cells[idx + 1].text == "2";
                    }
                }
            }
            req(pattr_ok, "提示表格化：参数声明行属性名/属性值列进入提示表格");

            const auto compd = core::build_user_component_table("海龟画板", "图形组件", "_启动窗口", "窗口内的可视化组件。");
            const bool comp_ok = compd.fixed_cols == 3 && compd.segs.size() == 1 &&
                compd.segs[0].rows[0].cells.size() == 4 &&
                compd.segs[0].rows[1].cells[0].text == "海龟画板" &&
                compd.segs[0].rows[1].cells[2].text == "_启动窗口";
            req(comp_ok, "提示表格化：窗口组件表格（组件名/类型/所属窗口/备注）");

            core::UserVarInfo vi2;
            vi2.name = "id"; vi2.type_text = "整数型"; vi2.tag = "子程序参数"; vi2.remark = "备注";
            vi2.attrs = {{"路径参数", "id"}, {"请求头", "\"123123213\""}};
            const auto v2d = core::build_user_var_table(vi2);
            bool multi_var_attr_ok = false;
            if (!v2d.segs.empty() && v2d.segs[0].rows.size() >= 3) {
                const auto& h0 = v2d.segs[0].rows[0];
                const auto& r1 = v2d.segs[0].rows[1];
                const auto& r2 = v2d.segs[0].rows[2];
                for (size_t idx = 0; idx + 1 < h0.cells.size(); ++idx) {
                    if (h0.cells[idx].text == "属性名" && h0.cells[idx + 1].text == "属性值") {
                        multi_var_attr_ok = r1.cells[idx].text == "路径参数" && r1.cells[idx + 1].text == "id" &&
                                            r2.cells[idx].text == "请求头" && r2.cells[idx + 1].text == "\"123123213\"";
                    }
                }
            }
            req(multi_var_attr_ok, "提示表格化：参数多条属性逐行绘制（路径参数/请求头）");

            const auto atd = core::build_user_attr_table("可错误", "真");
            req(atd.fixed_cols == 1 && atd.segs.size() == 1 && atd.segs[0].rows.size() == 2 &&
                atd.segs[0].rows[0].cells[0].text == "属性名" && atd.segs[0].rows[0].cells[1].text == "属性值" &&
                atd.segs[0].rows[1].cells[0].text == "可错误" && atd.segs[0].rows[1].cells[1].text == "真",
                "提示表格化：单条属性表格（属性名|属性值）");
        }

        // 支持库树双击仅展开/折叠 + 程序树 .ec 模块公开符号子树与表格提示
        {
            namespace fs = std::filesystem;
            const fs::path real_jy = core::utf8_to_fs_path("ecom/精易模块[v11.1.5].ec");
            if (fs::is_regular_file(real_jy)) {
                IdeApp& a = app;
                const bool prev_loaded = a.has_loaded_project;
                const bool prev_empty = a.empty_workspace;
                const auto prev_doc = a.project_doc;
                core::IdeProjectDoc fresh_doc;
                (void)core::create_new_project(core::ProjectTemplateKind::WinForm, "模块树自检", {}, fresh_doc);
                a.project_doc = std::move(fresh_doc);
                a.has_loaded_project = true;
                a.empty_workspace = false;
                std::string merr;
                const bool added = core::add_module_reference(
                    a.project_doc.raw, core::fs_path_to_utf8(fs::absolute(real_jy)), "", merr);
                populate_program_tree(a);
                int32_t mod_root_id = -1;
                for (int32_t i = 0; i < static_cast<int32_t>(a.prog_model.nodes.size()); ++i) {
                    const auto& n = a.prog_model.nodes[static_cast<size_t>(i)];
                    if (n.node_kind == TreeNodeKind::ModuleRef && mod_root_id < 0) mod_root_id = i;
                }
                core::HintTableDoc d_root;
                const bool ok_root = mod_root_id >= 0 &&
                    a.prog_model.nodes[static_cast<size_t>(mod_root_id)].kids.empty() &&
                    a.prog_model.nodes[static_cast<size_t>(mod_root_id)].label.find(".ec") != std::string::npos &&
                    build_prog_module_node_doc(a, a.prog_model.nodes[static_cast<size_t>(mod_root_id)], &d_root);
                a.project_doc = prev_doc;
                a.has_loaded_project = prev_loaded;
                a.empty_workspace = prev_empty;
                populate_program_tree(a);
                req(added && ok_root,
                    "程序树 .ec 易模块仅保留模块节点、显示完整文件名与结构化表格提示");
            }
        }
    }
}

void run_selftest_context_trees_and_diff(IdeSelfTestContext& ctx) {
    IdeApp& app = ctx.app;
    auto& req = ctx;

    // 属性框（非编辑态与行内编辑态）及长文本/常量导入对话框右键复制回归
    {
        auto read_clip = [](alg_window w) -> std::string {
            if (!w) return {};
            const int32_t n = alg_clipboard_get_text(w, nullptr, 0);
            if (n <= 0) return {};
            std::string s(static_cast<size_t>(n), '\0');
            const int32_t got = alg_clipboard_get_text(w, s.data(), n + 1);
            if (got <= 0) return {};
            s.resize(static_cast<size_t>(got));
            return s;
        };

        if (app.prop_grid && algui_prop_grid_row_count(app.prop_grid) > 0) {
            select_doc_tab(app, 0);
            algui_dock_select(app.dock, app.slot_prop);
            alg_window_inject_tick(app.window, 16.0f);
            algui_prop_grid_set_selected(app.prop_grid, 0);
            alg_rect rr{};
            bool prop_ctx_ok = algui_prop_grid_row_rect(app.prop_grid, 0, &rr) != 0;
            if (prop_ctx_ok) {
                (void)alg_clipboard_set_text(app.window, "__EMPTY__");
                alg_window_inject_right_click(app.window, rr.x + 24.0f, rr.y + rr.h * 0.5f);
                const bool menu_open = algui_popup_top() != 0 && app.ctx_menu != 0 &&
                                       algui_menu_item_count(app.ctx_menu) >= 3 &&
                                       std::strcmp(algui_menu_item_text(app.ctx_menu, 0), "复制属性值") == 0;
                alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
                const std::string copied = read_clip(app.window);
                const bool copied_ok = !copied.empty() && copied != "__EMPTY__" && algui_popup_top() == 0;

                const bool began = algui_prop_grid_begin_edit(app.prop_grid, 0) != 0;
                alg_widget ed = algui_prop_grid_edit_box(app.prop_grid);
                bool inline_ok = began && ed != 0 && algui_prop_grid_editing_row(app.prop_grid) == 0;
                if (inline_ok) {
                    algui_edit_box_select_all(ed);
                    const alg_rect eb = alg_widget_get_bounds(ed);
                    alg_window_inject_right_click(app.window, eb.x + 12.0f, eb.y + eb.h * 0.5f);
                    const bool inline_open = algui_popup_top() != 0 &&
                                             algui_prop_grid_editing_row(app.prop_grid) == 0;
                    alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
                    const bool esc_restored = algui_popup_top() == 0 &&
                                              algui_prop_grid_editing_row(app.prop_grid) == 0 &&
                                              alg_window_focused_widget(app.window) == ed;
                    inline_ok = inline_open && esc_restored;
                    algui_prop_grid_cancel_edit(app.prop_grid);
                }
                prop_ctx_ok = menu_open && copied_ok && inline_ok;
            }
            req(prop_ctx_ok, "属性框右键菜单复制属性值、行内编辑保活与 Esc 归还焦点");
        }

        {
            auto sess = open_long_text_dialog(app, false, nullptr, "长文本右键复制\n第二行");
            alg_widget memo = sess ? sess->find("lt_memo") : 0;
            bool lt_ok = sess && sess->win && memo != 0;
            if (lt_ok) {
                alg_window_inject_tick(sess->win, 16.0f);
                algui_edit_box_focus(memo);
                algui_edit_box_select_all(memo);
                (void)alg_clipboard_set_text(sess->win, "__BEFORE_LT__");
                const alg_rect mb = alg_widget_get_bounds(memo);
                alg_window_inject_right_click(sess->win, mb.x + 20.0f, mb.y + 20.0f);
                alg_widget top = algui_popup_top();
                const bool in_dlg_win = top != 0 && alg_widget_window(top) == sess->win;
                auto mit = app.win_ctx_menus.find(sess->win);
                const bool has_copy_all = mit != app.win_ctx_menus.end() && mit->second.menu != 0 &&
                                          algui_menu_item_count(mit->second.menu) >= 9;
                if (in_dlg_win && has_copy_all) {
                    alg_window_inject_key_ex(sess->win, ALG_KEY_DOWN, 0, 0, 0);
                    alg_window_inject_key_ex(sess->win, ALG_KEY_ENTER, 0, 0, 0);
                }
                const std::string copied = read_clip(sess->win);
                if (algui_popup_top() != 0) algui_popup_close(algui_popup_top());
                lt_ok = in_dlg_win && has_copy_all && copied == "长文本右键复制\n第二行" &&
                        alg_window_focused_widget(sess->win) == memo;
            }
            req(lt_ok, "长文本输入对话框右键菜单归属对话框窗口并支持复制");
        }

        {
            if (app.code_editor && algui_code_editor_row_count(app.code_editor) > 0) {
                auto csess = open_enhanced_constant_editor_dialog(app, app.code_editor, 0, false);
                alg_widget ed = csess ? csess->find("ce_text") : 0;
                bool ce_ok = csess && csess->win && ed != 0;
                if (ce_ok) {
                    alg_window_inject_tick(csess->win, 16.0f);
                    alg_widget_set_text(ed, "常量右键测试文本");
                    algui_edit_box_focus(ed);
                    algui_edit_box_select_all(ed);
                    (void)alg_clipboard_set_text(csess->win, "__BEFORE_CE__");
                    const alg_rect eb = alg_widget_get_bounds(ed);
                    alg_window_inject_right_click(csess->win, eb.x + 20.0f, eb.y + 20.0f);
                    alg_widget top = algui_popup_top();
                    const bool in_dlg_win = top != 0 && alg_widget_window(top) == csess->win;
                    if (in_dlg_win) {
                        alg_window_inject_key_ex(csess->win, ALG_KEY_DOWN, 0, 0, 0);
                        alg_window_inject_key_ex(csess->win, ALG_KEY_ENTER, 0, 0, 0);
                    }
                    const std::string copied = read_clip(csess->win);
                    if (algui_popup_top() != 0) algui_popup_close(algui_popup_top());
                    ce_ok = in_dlg_win && copied == "常量右键测试文本" &&
                            alg_window_focused_widget(csess->win) == ed;
                }
                req(ce_ok, "常量长文本编辑对话框右键菜单支持复制并归还焦点");
            }
        }
    }

    // 支持库树点击子节点展开箭头不得误收起已选父节点，也不得点击自选子节点箭头后立刻回弹
    if (app.dock && app.slot_lib && app.lib_tree && app.window) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_lib, true).select(app.slot_lib);
        alg_window_inject_tick(app.window, 16.0f);
        int32_t parent_id = -1;
        int32_t child_id = -1;
        for (size_t i = 0; i < app.lib_model.nodes.size(); ++i) {
            const int32_t nid = static_cast<int32_t>(i);
            if (app.lib_model.nodes[i].parent == -1 && algui_tree_child_count(app.lib_tree, nid) > 0) {
                for (size_t j = 0; j < app.lib_model.nodes.size(); ++j) {
                    const int32_t cid = static_cast<int32_t>(j);
                    if (app.lib_model.nodes[j].parent == nid && algui_tree_child_count(app.lib_tree, cid) > 0) {
                        parent_id = nid;
                        child_id = cid;
                        break;
                    }
                }
                if (child_id >= 0) break;
            }
        }
        bool lib_chevron_ok = false;
        if (parent_id >= 0 && child_id >= 0) {
            algui_tree_collapse_all(app.lib_tree);
            algui_tree_expand(app.lib_tree, parent_id, 1);
            algui_tree_expand(app.lib_tree, child_id, 0);
            algui_tree_set_selected(app.lib_tree, parent_id);
            alg_window_inject_tick(app.window, 16.0f);
            alg_rect cb{};
            if (algui_tree_expand_rect(app.lib_tree, child_id, &cb)) {
                const float mx = cb.x + cb.w * 0.5f;
                const float my = cb.y + cb.h * 0.5f;
                alg_window_inject_mouse(app.window, 0, mx, my);
                alg_window_inject_mouse(app.window, 1, mx, my);
                alg_window_inject_mouse(app.window, 2, mx, my);
                const bool step1 = algui_tree_is_expanded(app.lib_tree, parent_id) == 1 &&
                                   algui_tree_is_expanded(app.lib_tree, child_id) == 1 &&
                                   algui_tree_selected(app.lib_tree) == parent_id;
                algui_tree_set_selected(app.lib_tree, child_id);
                alg_window_inject_tick(app.window, 16.0f);
                algui_tree_expand_rect(app.lib_tree, child_id, &cb);
                const float mx2 = cb.x + cb.w * 0.5f;
                const float my2 = cb.y + cb.h * 0.5f;
                alg_window_inject_mouse(app.window, 0, mx2, my2);
                alg_window_inject_mouse(app.window, 1, mx2, my2);
                alg_window_inject_mouse(app.window, 2, mx2, my2);
                const bool step2 = algui_tree_is_expanded(app.lib_tree, parent_id) == 1 &&
                                   algui_tree_is_expanded(app.lib_tree, child_id) == 0;
                lib_chevron_ok = step1 && step2;
            }
        }
        req(lib_chevron_ok, "支持库树点击子分类展开箭头不误折叠已选父节点且不回弹");
    }

    // 代码编辑器中修改子程序/局部变量声明名时，所有同作用域引用自动同步更新
    if (app.code_editor && app.window) {
        select_doc_tab(app, 1);
        const std::string saved_src = export_code_editor_utf8(app.code_editor);
        const char* rename_src =
            ".版本 2\n"
            ".程序集 同步测试集\n"
            ".子程序 旧辅助函数, 整数型\n"
            ".参数 入参, 整数型\n"
            ".局部变量 旧局, 整数型\n"
            "旧局 ＝ 入参 ＋ 1\n"
            "返回 (旧局)\n"
            ".子程序 主调\n"
            ".局部变量 旧局, 整数型\n"
            "旧局 ＝ 旧辅助函数 (10)\n"
            "调试输出 (“旧辅助函数”, 旧局) ' 旧辅助函数 (99)\n";
        int32_t r_err = 0;
        bool sync_rename_ok = false;
        if (algui_code_editor_load_source(app.code_editor, rename_src, &r_err)) {
            int32_t sub_row = -1;
            int32_t loc_row = -1;
            const int32_t rc = algui_code_editor_row_count(app.code_editor);
            for (int32_t r = 0; r < rc; ++r) {
                const int32_t dk = algui_code_editor_row_decl_kind(app.code_editor, r);
                const char* ct = algui_code_editor_cell_text(app.code_editor, r, 0);
                if (dk == ALGUI_CODE_DECL_SUB && ct && std::strcmp(ct, "旧辅助函数") == 0) sub_row = r;
                if (dk == ALGUI_CODE_DECL_LOCAL && loc_row < 0 && ct && std::strcmp(ct, "旧局") == 0) loc_row = r;
            }
            if (sub_row >= 0 && loc_row >= 0) {
                algui_code_editor_focus_cell(app.code_editor, sub_row, 0, 1);
                algui_code_editor_set_active_text(app.code_editor, "新辅助函数");
                alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
                const std::string after_sub = export_code_editor_utf8(app.code_editor);
                const bool sub_synced =
                    after_sub.find("旧局 ＝ 新辅助函数 (10)") != std::string::npos &&
                    after_sub.find("“旧辅助函数”") != std::string::npos &&
                    after_sub.find("' 旧辅助函数 (99)") != std::string::npos;

                algui_code_editor_focus_cell(app.code_editor, loc_row, 0, 1);
                algui_code_editor_set_active_text(app.code_editor, "临时和");
                alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
                const std::string after_loc = export_code_editor_utf8(app.code_editor);
                const bool loc_synced =
                    after_loc.find("临时和 ＝ 入参 ＋ 1") != std::string::npos &&
                    after_loc.find("返回 (临时和)") != std::string::npos &&
                    after_loc.find("旧局 ＝ 新辅助函数 (10)") != std::string::npos;
                sync_rename_ok = sub_synced && loc_synced;
            }
            if (!saved_src.empty()) {
                (void)algui_code_editor_load_source(app.code_editor, saved_src.c_str(), &r_err);
            }
        }
        req(sync_rename_ok, "代码页修改子程序/局部变量名时自动同步同作用域引用并保护字符串与注释");
    }

    // 设计器右键「查看数据类型定义」定位左侧支持库树并自动展开该数据类型节点
#ifdef _WIN32
    create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "自检窗口工程");
#else
    create_new_project_in_workspace(app, core::ProjectTemplateKind::LinuxConsole, "自检控制台工程");
#endif
    alg_window_inject_tick(app.window, 16.0f);

    if (app.dock && app.slot_lib && app.lib_tree && app.window) {
        std::string target_type = "窗口";
        if (!app.sdk_meta.find_type_by_name(target_type)) {
            for (const auto& nd : app.lib_model.nodes) {
                if (nd.hint_kind == 4 && !nd.kids.empty() && !nd.label.empty()) {
                    target_type = nd.label;
                    break;
                }
            }
        }
        algui::DockPane(app.dock).select(app.slot_prog);
        algui_tree_collapse_all(app.lib_tree);
        const bool loc_ok = locate_data_type_in_lib_tree(app, 0u, target_type);
        const int32_t sel_id = algui_tree_selected(app.lib_tree);
        const bool exp_ok = (sel_id >= 0 && algui_tree_is_expanded(app.lib_tree, sel_id) == 1);
        const bool dock_ok = (algui_dock_selected(app.dock, app.slot_lib) == app.slot_lib);
        const bool node_ok =
            loc_ok && sel_id >= 0 && static_cast<size_t>(sel_id) < app.lib_model.nodes.size() &&
            app.lib_model.nodes[static_cast<size_t>(sel_id)].label == target_type &&
            app.lib_model.nodes[static_cast<size_t>(sel_id)].hint_kind == 4 &&
            exp_ok && dock_ok;
        if (!node_ok) {
            std::printf("  [diag #27] target=%s loc_ok=%d sel_id=%d label=%s hk=%d exp=%d dock_ok=%d\n",
                        target_type.c_str(), loc_ok ? 1 : 0, sel_id,
                        (sel_id >= 0 && static_cast<size_t>(sel_id) < app.lib_model.nodes.size())
                            ? app.lib_model.nodes[static_cast<size_t>(sel_id)].label.c_str() : "<none>",
                        (sel_id >= 0 && static_cast<size_t>(sel_id) < app.lib_model.nodes.size())
                            ? app.lib_model.nodes[static_cast<size_t>(sel_id)].hint_kind : -1,
                        exp_ok ? 1 : 0, dock_ok ? 1 : 0);
        }
        req(node_ok, "设计器查看数据类型定义自动切到支持库树、选中并展开对应数据类型节点");
    }

    // 原生 Diff 差异对比页签与 Git 云端配置/发布/克隆对话框无头挂载校验
    if (app.doc_tabs && app.window) {
        const size_t before_tabs = app.doc_list.size();
        DiffTabRequest dreq;
        dreq.key = "diff:selftest:demo";
        dreq.tab_title = "差异测试 · 主程序.ez";
        dreq.left_label = "HEAD (旧版)";
        dreq.right_label = "工作区 (新版)";
        dreq.left_text = ".版本 2\n.程序集 主程序\n调试输出 (“旧”)\n";
        dreq.right_text = ".版本 2\n.程序集 主程序\n调试输出 (“新”)\n";
        dreq.side_by_side = true;
        open_or_update_diff_tab(app, dreq);
        alg_window_inject_tick(app.window, 16.0f);
        const int32_t diff_idx = algui_tab_selected(app.doc_tabs);
        const bool diff_open_ok =
            app.doc_list.size() == before_tabs + 1 && diff_idx >= 0 &&
            static_cast<size_t>(diff_idx) < app.doc_list.size() &&
            app.doc_list[static_cast<size_t>(diff_idx)].kind == DocTabInfo::Kind::Diff;
        dreq.side_by_side = false;
        open_or_update_diff_tab(app, dreq);
        const bool diff_reuse_ok = (app.doc_list.size() == before_tabs + 1);
        const bool diff_close_ok = close_doc_tab_at(app, diff_idx) && app.doc_list.size() == before_tabs;

        auto dlg_acc = open_git_accounts_dialog(app, false);
        auto dlg_pub = open_git_publish_dialog(app, false);
        auto dlg_cln = open_git_clone_dialog(app, false);
        const bool dlgs_ok =
            dlg_acc && dlg_acc->decl_doc.ok() && dlg_acc->decl_doc.warning_count() == 0 &&
            dlg_pub && dlg_pub->decl_doc.ok() && dlg_pub->decl_doc.warning_count() == 0 &&
            dlg_cln && dlg_cln->decl_doc.ok() && dlg_cln->decl_doc.warning_count() == 0;
        if (!(diff_open_ok && diff_reuse_ok && diff_close_ok && dlgs_ok)) {
            std::printf("  [diag #28] empty=%d open=%d reuse=%d close=%d diff_idx=%d tabs=%zu acc=%d(%d) pub=%d(%d) cln=%d(%d)\n",
                        app.empty_workspace ? 1 : 0, diff_open_ok ? 1 : 0, diff_reuse_ok ? 1 : 0,
                        diff_close_ok ? 1 : 0, diff_idx, app.doc_list.size(),
                        dlg_acc && dlg_acc->decl_doc.ok() ? 1 : 0, dlg_acc ? dlg_acc->decl_doc.warning_count() : -1,
                        dlg_pub && dlg_pub->decl_doc.ok() ? 1 : 0, dlg_pub ? dlg_pub->decl_doc.warning_count() : -1,
                        dlg_cln && dlg_cln->decl_doc.ok() ? 1 : 0, dlg_cln ? dlg_cln->decl_doc.warning_count() : -1);
        }
        req(diff_open_ok && diff_reuse_ok && diff_close_ok && dlgs_ok,
            "原生 Diff 对比页签开关/刷新与 GitHub/Gitee 云端对话框零诊断挂载");
    }
}

} // namespace easycore_ide::selftest_detail
