#include "ide_hover_tip_internal.hpp"
#include "ide_lib_hint_table.hpp"
#include "ide_user_hint_table.hpp"

#include "../ec_core/ec_formatter.h"
#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <algorithm>

namespace easycore_ide::core {

using namespace hover_tip_detail;

namespace {

using namespace completion_detail;

bool resolve_decl_cell_hover(const HoverTipRequest& req,
                             const CompletionRequest& creq,
                             const LiveSymbolIndex& live,
                             HoverTipResult& out) {
    auto cell_sv = [&](int idx) -> std::string_view {
        if (idx < 0 || static_cast<size_t>(idx) >= req.row_cells.size()) return {};
        return trim_easy_ws_sv(req.row_cells[static_cast<size_t>(idx)]);
    };
    const std::string_view c0 = cell_sv(0);
    const std::string_view c1 = cell_sv(1);
    const std::string_view c2 = cell_sv(2);
    const std::string_view c3 = cell_sv(3);
    const int col = req.column;

    auto show_attr_info = [&](std::string_view aname, std::string_view aval) -> bool {
        if (aname.empty()) return false;
        const std::string norm_name = eobjparse::sections::NormalizeAttributeName(aname);
        if (norm_name.empty()) return false;
        SdkAttrSchemaMeta fallback_schema;
        const SdkAttrSchemaMeta* schema = req.sdk ? req.sdk->find_attr_schema(norm_name) : nullptr;
        if (!schema) {
            if (const auto* b = edk::attrs::find_builtin_attr_schema(norm_name)) {
                fallback_schema = make_sdk_attr_schema(*b);
                schema = &fallback_schema;
            }
        }
        out.active = true;
        out.kind = CompletionKind::Constant;
        out.kind_tag = (schema && schema->origin == static_cast<uint8_t>(edk::attrs::Origin::SystemBuiltin))
            ? "系统内置属性" : "扩展属性";
        out.title = "@" + norm_name;
        if (!aval.empty()) out.signature = "= " + std::string(aval);
        if (schema) {
            out.return_type = schema->group;
            std::string meta = schema->namespace_name;
            if (!schema->alias.empty()) {
                if (!meta.empty()) meta += " · ";
                meta += schema->alias;
            }
            const std::string type_hint = format_attr_value_kind_hint(*schema, true);
            if (!type_hint.empty()) {
                if (!meta.empty()) meta += " · ";
                meta += type_hint;
            }
            if (schema->hook_cmd_slot >= 0) {
                if (!meta.empty()) meta += " · ";
                meta += "启动期自动注册 (槽位 #" + std::to_string(schema->hook_cmd_slot) + ")";
            }
            out.meta_line = std::move(meta);
            edk::attrs::AttrSchemaView view{
                schema->name, schema->alias, schema->default_value, schema->enum_options,
                schema->target_mask, schema->value_kind, schema->flags};
            const auto vr = edk::attrs::validate_attr_value(view, aval);
            if (!vr.ok) {
                out.description = "⚠ " + vr.message + (schema->doc.empty() ? "" : ("\n" + schema->doc));
            } else {
                out.description = schema->doc;
            }
        } else {
            out.description = "⚠ 未知扩展属性（未在内置或已加载支持库属性表中登记，请检查拼写；自定义属性仍保存于工程 0x12 段）。";
        }
        return true;
    };

    auto show_remark = [&](std::string_view rem) -> bool {
        if (rem.empty()) return false;
        out.active = true;
        out.is_header_guide = true;
        out.kind = CompletionKind::Keyword;
        out.kind_tag = "完整备注";
        out.title = c0.empty() ? "备注" : std::string(c0);
        out.description = std::string(rem);
        return true;
    };

    auto show_flag_guide = [&](std::string_view cell_val, std::string_view flag_label) -> bool {
        if (cell_val.empty()) return false;
        std::string title;
        if (const char* guide = lookup_table_header_guide(flag_label, title)) {
            out.active = true;
            out.is_header_guide = true;
            out.kind = CompletionKind::Keyword;
            out.kind_tag = "修饰属性";
            out.title = std::string(cell_val);
            out.description = guide;
            return true;
        }
        return false;
    };

    auto show_array_info = [&](std::string_view arr_spec) -> bool {
        if (arr_spec.empty()) return false;
        out.active = true;
        out.kind = CompletionKind::Type;
        out.kind_tag = "数组维度";
        out.title = c0.empty() ? "数组" : (std::string(c0) + "[" + std::string(arr_spec) + "]");
        out.description = (arr_spec == "0")
            ? "动态空数组（初始成员数为 0，运行时可通过“加入成员”或“重定义数组”扩充）。"
            : ("固定维界数组：维度定义 [" + std::string(arr_spec) + "]。");
        return true;
    };

    // 声明行尾部的可选 [属性名, 属性值] + 备注 列：base_rem_col 为无属性列时的备注列索引。
    auto tail_remark = [&](int base_rem_col) -> std::string_view {
        const size_t min_with_attrs = static_cast<size_t>(base_rem_col + 3);
        return req.row_cells.size() >= min_with_attrs
            ? cell_sv(base_rem_col + 2)
            : cell_sv(base_rem_col);
    };

    // 属性名/属性值点击：先取属性说明，再挂上「属性名 | 属性值」真实表格
    auto show_attr_table = [&](std::string_view aname, std::string_view aval) -> bool {
        if (aname.empty() && aval.empty()) return false;
        if (!show_attr_info(aname, aval)) {
            out.active = true;
            out.kind = CompletionKind::Constant;
            out.kind_tag = "属性";
            out.title = aname.empty() ? "属性" : ("@" + std::string(aname));
            if (!aval.empty()) out.signature = "= " + std::string(aval);
        }
        out.table_doc = build_user_attr_table(std::string(aname), std::string(aval));
        return true;
    };
    auto try_show_tail_attr_or_remark = [&](int base_rem_col) -> bool {
        const size_t min_with_attrs = static_cast<size_t>(base_rem_col + 3);
        if (req.row_cells.size() >= min_with_attrs) {
            if (col == base_rem_col || col == base_rem_col + 1) {
                return show_attr_table(cell_sv(base_rem_col), cell_sv(base_rem_col + 1));
            }
            if (col == base_rem_col + 2) {
                return show_remark(cell_sv(base_rem_col + 2));
            }
            return false;
        }
        if (col == base_rem_col) {
            return show_remark(cell_sv(base_rem_col));
        }
        return false;
    };

    switch (req.decl_kind) {
        case HoverDeclKind::Assembly: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Type;
                out.kind_tag = c0.starts_with("窗口程序集") ? "窗口程序集" : "程序集";
                out.title = std::string(c0);
                out.meta_line = "程序集变量: " + std::to_string(live.active_asm_vars.size()) +
                                "  ·  子程序: " + std::to_string(live.subs.size());
                out.description = rem.empty() ? "代码程序集模块，组织同组程序集变量与子程序。" : std::string(rem);
                return true;
            }
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::Class: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                if (build_type_hover_tip(creq, live, c0, out)) return true;
                out.active = true;
                out.kind = CompletionKind::Type;
                out.kind_tag = "类模块";
                out.title = std::string(c0);
                if (!c1.empty()) out.meta_line = "基类: " + std::string(c1);
                out.description = std::string(rem);
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) return show_flag_guide(c2, "公开");
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::Sub: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                const std::string sub_attr_n = (req.row_cells.size() >= 6) ? std::string(cell_sv(3)) : std::string();
                const std::string sub_attr_v = (req.row_cells.size() >= 6) ? std::string(cell_sv(4)) : std::string();
                if (build_callable_hover_tip(creq, live, c0, false, out, sub_attr_n, sub_attr_v,
                                             req.param_attr_names, req.param_attr_values,
                                             req.sub_attrs, req.param_attrs_list)) return true;
                out.active = true;
                out.kind = CompletionKind::Command;
                out.kind_tag = "子程序";
                out.title = std::string(c0);
                out.return_type = std::string(c1);
                out.meta_line = std::string(c2);
                out.description = std::string(rem);
                {
                    // 回退：未命中实时/工程签名时，仍按声明行真实单元格（含属性名/属性值）生成表格
                    SignatureHelpResult sig;
                    sig.active = true;
                    sig.callee_name = std::string(c0);
                    sig.return_type = std::string(c1);
                    sig.attr_name = sub_attr_n;
                    sig.attr_value = sub_attr_v;
                    for (const auto& pr : req.sub_attrs) {
                        if (!pr.first.empty() || !pr.second.empty()) sig.attrs.push_back(pr);
                    }
                    if (sig.attrs.empty() && (!sig.attr_name.empty() || !sig.attr_value.empty())) {
                        sig.attrs.push_back({sig.attr_name, sig.attr_value});
                    }
                    const std::string remark_s = std::string(rem);
                    // 从已保存工程子程序补参数（按顺序附带参数属性列）
                    if (creq.project) {
                        for (const auto& h : creq.project->program.handlers) {
                            if (h.name != c0) continue;
                            for (size_t i = 0; i < h.argumentVariables.size(); ++i) {
                                const auto& v = h.argumentVariables[i];
                                SignatureParam sp;
                                sp.name = v.name;
                                sp.type_name = describe_type(creq.project, creq.sdk, v.type);
                                const std::string dims = ec::core::array_dims_text(v);
                                if (!dims.empty()) sp.type_name = append_array_suffix(sp.type_name, dims);
                                if ((v.flags & 0x0002u) != 0) sp.flags += "参考";
                                if ((v.flags & 0x0004u) != 0) { sp.optional = true; sp.flags += "可空"; }
                                if ((v.flags & 0x0008u) != 0 || !dims.empty()) sp.flags += "数组";
                                sp.remark = v.remark;
                                if (i < req.param_attr_names.size()) sp.attr_name = req.param_attr_names[i];
                                if (i < req.param_attr_values.size()) sp.attr_value = req.param_attr_values[i];
                                if (i < req.param_attrs_list.size()) {
                                    for (const auto& pr : req.param_attrs_list[i]) {
                                        if (!pr.first.empty() || !pr.second.empty()) sp.attrs.push_back(pr);
                                    }
                                    if (!sp.attrs.empty()) {
                                        sp.attr_name = sp.attrs[0].first;
                                        sp.attr_value = sp.attrs[0].second;
                                    }
                                }
                                if (sp.attrs.empty() && (!sp.attr_name.empty() || !sp.attr_value.empty())) {
                                    sp.attrs.push_back({sp.attr_name, sp.attr_value});
                                }
                                sig.params.push_back(std::move(sp));
                            }
                            break;
                        }
                    }
                    std::string owner = c2.empty() || c2 == "—" ? std::string() : ("公开");
                    if (creq.assembly) {
                        std::string a = (creq.assembly->IsClass() ? "所属类: " : "所属程序集: ") + creq.assembly->name;
                        owner = owner.empty() ? a : (a + "（" + owner + "）");
                    }
                    out.table_doc = build_sig_hint_table(sig, owner, remark_s, !c2.empty() && c2 != "—", req.compact_table);
                }
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) return show_flag_guide(c2, "公开");
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::Param: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Param;
                out.kind_tag = "子程序参数";
                out.title = std::string(c0);
                out.return_type = std::string(c1);
                out.meta_line = std::string(c2);
                out.description = std::string(rem);
                {
                    UserVarInfo vi;
                    vi.name = std::string(c0);
                    vi.type_text = std::string(c1);
                    vi.tag = "子程序参数";
                    if (!creq.live_active_sub.empty()) vi.owner_label = "子程序: " + std::string(creq.live_active_sub);
                    else if (creq.handler) vi.owner_label = "子程序: " + creq.handler->name;
                    vi.is_ref = ut::flags_has(c2, "参考") || ut::flags_has(c2, "传址");
                    vi.is_optional = ut::flags_has(c2, "可空");
                    vi.is_array = ut::flags_has(c2, "数组");
                    vi.remark = std::string(rem);
                    if (req.row_cells.size() >= 6) {
                        vi.attr_name = std::string(cell_sv(3));
                        vi.attr_value = std::string(cell_sv(4));
                    }
                    if (!req.param_attrs_list.empty()) {
                        for (const auto& pr : req.param_attrs_list[0]) {
                            if (!pr.first.empty() || !pr.second.empty()) vi.attrs.push_back(pr);
                        }
                        if (!vi.attrs.empty()) {
                            vi.attr_name = vi.attrs[0].first;
                            vi.attr_value = vi.attrs[0].second;
                        }
                    }
                    out.table_doc = build_user_var_table(vi);
                }
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2 && !c2.empty()) {
                out.active = true;
                out.is_header_guide = true;
                out.kind = CompletionKind::Keyword;
                out.kind_tag = "参数修饰符";
                out.title = std::string(c2);
                std::string desc;
                if (c2.find("参考") != std::string_view::npos || c2.find("传址") != std::string_view::npos)
                    desc += "• 参考：按引用传递，子程序内修改会写回调用方变量。\n";
                if (c2.find("可空") != std::string_view::npos)
                    desc += "• 可空：调用时允许省略该参数。\n";
                if (c2.find("数组") != std::string_view::npos)
                    desc += "• 数组：接收同类型的数组实参。";
                while (!desc.empty() && desc.back() == '\n') desc.pop_back();
                out.description = std::move(desc);
                return !out.description.empty();
            }
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::Local:
        case HoverDeclKind::AssemblyVar:
        case HoverDeclKind::Global:
        case HoverDeclKind::Member: {
            const std::string_view rem = tail_remark(4);
            if (col == 0 && !c0.empty()) {
                out.active = true;
                out.kind = req.decl_kind == HoverDeclKind::Local ? CompletionKind::LocalVar
                         : req.decl_kind == HoverDeclKind::AssemblyVar ? CompletionKind::AssemblyVar
                         : req.decl_kind == HoverDeclKind::Global ? CompletionKind::GlobalVar
                         : CompletionKind::Member;
                out.kind_tag = req.decl_kind == HoverDeclKind::Local ? "局部变量"
                             : req.decl_kind == HoverDeclKind::AssemblyVar ? (live.active_is_class ? "类私有成员" : "程序集变量")
                             : req.decl_kind == HoverDeclKind::Global ? "全局变量"
                             : "数据类型成员";
                out.title = std::string(c0);
                out.return_type = append_array_suffix(std::string(c1), c3);
                out.meta_line = std::string(c2);
                out.description = std::string(rem);
                {
                    UserVarInfo vi;
                    vi.name = std::string(c0);
                    vi.type_text = std::string(c1);
                    vi.tag = out.kind_tag;
                    if (req.decl_kind == HoverDeclKind::Local) {
                        if (!creq.live_active_sub.empty()) vi.owner_label = "子程序: " + std::string(creq.live_active_sub);
                        else if (creq.handler) vi.owner_label = "子程序: " + creq.handler->name;
                    } else if (req.decl_kind == HoverDeclKind::AssemblyVar) {
                        if (!live.active_asm_name.empty())
                            vi.owner_label = (live.active_is_class ? "所属类: " : "所属程序集: ") + live.active_asm_name;
                        else if (creq.assembly)
                            vi.owner_label = (creq.assembly->IsClass() ? "所属类: " : "所属程序集: ") + creq.assembly->name;
                    } else if (req.decl_kind == HoverDeclKind::Global) {
                        vi.owner_label = "工程全局作用域";
                    } else {
                        vi.owner_label = "数据类型成员";
                    }
                    vi.is_static = ut::flags_has(c2, "静态");
                    vi.is_public = ut::flags_has(c2, "公开");
                    vi.is_byref = ut::flags_has(c2, "传址") || ut::flags_has(c2, "参考");
                    vi.is_array = !c3.empty() && c3 != "—" && c3 != "0";
                    vi.remark = std::string(rem);
                    if (req.row_cells.size() >= 7) {
                        vi.attr_name = std::string(cell_sv(4));
                        vi.attr_value = std::string(cell_sv(5));
                        if (!req.param_attrs_list.empty()) vi.attrs = req.param_attrs_list.front();
                    }
                    out.table_doc = build_user_var_table(vi);
                }
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) {
                const char* flag_name = req.decl_kind == HoverDeclKind::Local ? "静态"
                                      : req.decl_kind == HoverDeclKind::Member ? "传址" : "公开";
                return show_flag_guide(c2, flag_name);
            }
            if (col == 3) return show_array_info(c3);
            return try_show_tail_attr_or_remark(4);
        }
        case HoverDeclKind::DataType: {
            if (col == 0 && !c0.empty()) {
                const bool ok = build_type_hover_tip(creq, live, c0, out);
                if (ok && !out.table_doc.segs.empty()) {
                    auto& seg0 = out.table_doc.segs[0];
                    if (seg0.rows.size() >= 2 && seg0.rows[1].cells.size() >= 3) {
                        seg0.rows[1].cells[1].text = c1.empty() ? std::string() : std::string("√");
                    }
                }
                return ok;
            }
            if (col == 1) return show_flag_guide(c1, "公开");
            return try_show_tail_attr_or_remark(2);
        }
        case HoverDeclKind::DllCmd: {
            const std::string_view rem = tail_remark(3);
            if (col == 0 && !c0.empty()) {
                if (build_callable_hover_tip(creq, live, c0, false, out)) return true;
                out.active = true;
                out.kind = CompletionKind::Command;
                out.kind_tag = "动态库命令";
                out.title = std::string(c0);
                out.return_type = std::string(c1);
                out.meta_line = std::string(c2);
                out.description = std::string(rem);
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) return show_flag_guide(c2, "公开");
            return try_show_tail_attr_or_remark(3);
        }
        case HoverDeclKind::DllLib: {
            if (!c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Command;
                out.kind_tag = "动态库文件";
                out.title = std::string(c0);
                out.description = "运行时由此动态库加载对应的外部导出函数。";
                return true;
            }
            return false;
        }
        case HoverDeclKind::DllApi: {
            if (!c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Command;
                out.kind_tag = "动态库导出函数";
                out.title = std::string(c0);
                out.description = "目标动态库中的原生导出符号名（区分大小写）。";
                return true;
            }
            return false;
        }
        case HoverDeclKind::DllParam: {
            const std::string_view rem = tail_remark(4);
            if (col == 0 && !c0.empty()) {
                out.active = true;
                out.kind = CompletionKind::Param;
                out.kind_tag = "动态库参数";
                out.title = std::string(c0);
                out.return_type = std::string(c1);
                out.meta_line = join_meta(c2, c3);
                out.description = std::string(rem);
                return true;
            }
            if (col == 1 && !c1.empty()) return build_type_hover_tip(creq, live, c1, out);
            if (col == 2) return show_flag_guide(c2, "传址");
            if (col == 3) return show_flag_guide(c3, "数组");
            return try_show_tail_attr_or_remark(4);
        }
        case HoverDeclKind::Constant:
        case HoverDeclKind::Resource: {
            if (col == 0 && !c0.empty()) {
                if (build_constant_hover_tip(creq, live, c0, out)) return true;
                out.active = true;
                out.kind = CompletionKind::Constant;
                out.kind_tag = req.decl_kind == HoverDeclKind::Resource ? "资源文件" : "工程常量";
                out.title = "#" + std::string(c0);
                const bool decl_long_text = is_constant_length_placeholder(c1);
                if (!decl_long_text && !c1.empty()) out.signature = "= " + std::string(c1);
                out.description = std::string(c3);
                {
                    UserConstInfo ci;
                    ci.name = std::string(c0);
                    ci.value = decl_long_text ? std::string{} : std::string(c1);
                    ci.tag = out.kind_tag;
                    ci.is_public = !c2.empty() && c2 != "—";
                    ci.is_long_text = decl_long_text;
                    ci.remark = std::string(tail_remark(3));
                    out.table_doc = build_user_constant_table(ci);
                }
                return true;
            }
            if (col == 1 && !c1.empty()) {
                out.active = true;
                out.kind = CompletionKind::Constant;
                out.kind_tag = req.decl_kind == HoverDeclKind::Resource ? "资源文件" : "常量值";
                out.title = c0.empty() ? (req.decl_kind == HoverDeclKind::Resource ? "资源" : "常量")
                                       : ("#" + std::string(c0));
                if (req.decl_kind == HoverDeclKind::Resource) {
                    out.signature = "= " + std::string(c1);
                    out.meta_line = "二进制资源  ·  双击或按 Enter 打开资源属性（可预览/替换/导出）";
                    out.description = std::string(c3);
                    UserConstInfo ci;
                    ci.name = std::string(c0);
                    ci.type_name = "字节集";
                    ci.value = std::string(c1);
                    ci.remark = std::string(tail_remark(3));
                    ci.tag = "资源文件";
                    ci.is_public = !c2.empty() && c2 != "—";
                    out.table_doc = build_user_constant_table(ci);
                    return true;
                }
                size_t value_len = 0;
                const bool value_long_text = is_constant_length_placeholder(c1, &value_len);
                const std::string len_text =
                    value_long_text ? (std::to_string(value_len) + " 字节") : std::string{};
                if (value_long_text && req.project && !c0.empty()) {
                    for (const auto& rc : req.project->resource.constants) {
                        if (!rc.hidden && rc.kind == edk::ids::ResourceKind::Constant &&
                            rc.name == c0) {
                            out.description = std::string(c3);
                            UserConstInfo ci;
                            ci.name = rc.name;
                            ci.type_name = "文本型";
                            ci.remark = rc.remark;
                            ci.tag = out.kind_tag;
                            ci.is_public = eobjparse::sections::IsConstantPublic(rc.type);
                            ci.is_long_text = true;
                            ci.length_text = len_text;
                            out.table_doc = build_user_constant_table(ci);
                            return true;
                        }
                    }
                }
                if (value_long_text) {
                    out.description = std::string(c3);
                    UserConstInfo ci;
                    ci.name = std::string(c0);
                    ci.type_name = "文本型";
                    ci.remark = std::string(tail_remark(3));
                    ci.tag = out.kind_tag;
                    ci.is_public = !c2.empty() && c2 != "—";
                    ci.is_long_text = true;
                    ci.length_text = len_text;
                    out.table_doc = build_user_constant_table(ci);
                    return true;
                }
                // 普通常量值：同样绘制结构化表格（含值/长度/公开/备注）
                const eobjparse::sections::ResourceConstant* rc_match = nullptr;
                if (req.project && !c0.empty()) {
                    for (const auto& rc : req.project->resource.constants) {
                        if (!rc.hidden && rc.kind == edk::ids::ResourceKind::Constant &&
                            rc.name == c0) {
                            rc_match = &rc;
                            break;
                        }
                    }
                }
                UserConstInfo ci;
                ci.name = std::string(c0);
                ci.value = std::string(c1);
                ci.remark = std::string(tail_remark(3));
                ci.tag = out.kind_tag;
                ci.is_public = rc_match ? eobjparse::sections::IsConstantPublic(rc_match->type)
                                        : (!c2.empty() && c2 != "—");
                std::string normal_len_text;
                if (rc_match) {
                    using Kind = eobjparse::sections::ConstantValue::Kind;
                    switch (rc_match->decodedValue.kind) {
                        case Kind::Number:   ci.type_name = "数值型"; break;
                        case Kind::Boolean:  ci.type_name = "逻辑型"; break;
                        case Kind::DateTime: ci.type_name = "日期时间型"; break;
                        case Kind::Text:
                            ci.type_name = "文本型";
                            normal_len_text = std::to_string(rc_match->decodedValue.text.size()) + " 字节";
                            break;
                        default: break;
                    }
                }
                if (normal_len_text.empty()) {
                    std::string_view raw_val(c1);
                    const bool quoted = raw_val.size() >= 2 &&
                        ((raw_val.starts_with("“") && raw_val.find("”") != std::string_view::npos) ||
                         (raw_val.front() == '"' && raw_val.back() == '"'));
                    if (quoted) {
                        if (raw_val.front() == '"') raw_val = raw_val.substr(1, raw_val.size() - 2);
                        else {
                            raw_val.remove_prefix(3); // “ 3 bytes
                            raw_val.remove_suffix(3); // ” 3 bytes
                        }
                        ci.type_name = "文本型";
                        normal_len_text = std::to_string(raw_val.size()) + " 字节";
                    }
                }
                ci.length_text = normal_len_text;
                out.signature.clear();
                out.meta_line.clear();
                out.description = std::string(c3);
                out.table_doc = build_user_constant_table(ci);
                return true;
            }
            if (col == 2) return show_flag_guide(c2, "公开");
            if (col == 3) return show_remark(c3);
            return false;
        }
        case HoverDeclKind::Attribute: {
            if (req.row_cells.size() >= 5) {
                const int an_idx = static_cast<int>(req.row_cells.size()) - 3;
                const int av_idx = an_idx + 1;
                if (col == an_idx || col == av_idx) {
                    return show_attr_table(cell_sv(an_idx), cell_sv(av_idx));
                }
                return false;
            }
            return show_attr_table(c0, c1);
        }
        default:
            return false;
    }
}

} // namespace

HoverTipResult resolve_ide_hover_tip(const HoverTipRequest& req) {
    HoverTipResult out;

    // A) 声明表表头说明
    if (req.on_heading) {
        std::string title;
        if (const char* guide = lookup_table_header_guide(req.heading_utf8, title)) {
            out.active = true;
            out.is_header_guide = true;
            out.kind = CompletionKind::Keyword;
            out.kind_tag = "表头说明";
            out.title = std::move(title);
            out.description = guide;
        }
        return out;
    }

    CompletionRequest creq;
    creq.project = req.project;
    creq.assembly = req.assembly;
    creq.handler = req.handler;
    creq.sdk = req.sdk;
    creq.live_active_source = req.live_active_source;
    creq.live_active_sub = req.live_active_sub;
    creq.live_extra_sources = req.live_extra_sources;
    creq.compact_table = req.compact_table;
    const LiveSymbolIndex live = build_live_index(creq);

    // B) 声明表数据单元格悬停（程序集/类/子程序/参数/变量/数据类型/DLL/常量/资源）
    if (req.decl_kind != HoverDeclKind::None) {
        (void)resolve_decl_cell_hover(req, creq, live, out);
        return out;
    }

    // C) 代码语句行表达式悬停
    std::string expr;
    bool followed_by_paren = false;
    if (!extract_hover_expr_utf8(req.line_utf8, req.hover_byte, expr, followed_by_paren)) {
        return out;
    }
    out.expr_matched = expr;

    // C1) `#常量` / `#枚举.成员` / `#资源`
    if (expr.front() == '#') {
        if (build_constant_hover_tip(creq, live, std::string_view(expr).substr(1), out)) {
            return out;
        }
        out.expr_matched.clear();
        return out;
    }

    // 流控命令也优先使用 SDK 的结构化参数，找不到才用关键字说明。
    if (req.compact_table && followed_by_paren && find_flow_keyword_doc(expr) &&
        build_callable_hover_tip(creq, live, expr, false, out)) return out;

    // C2) `&子程序` 子程序指针
    if (expr.front() == '&') {
        if (build_callable_hover_tip(creq, live, std::string_view(expr).substr(1), true, out)) {
            return out;
        }
        out.expr_matched.clear();
        return out;
    }

    // C3) 点成员链 `接收者.成员` / `窗口.组件.属性` / `对象.方法`
    size_t dot_pos = 0, dot_len = 0;
    if (completion_detail::find_last_dot_utf8(expr, dot_pos, dot_len) && dot_pos > 0) {
        const std::string_view recv_expr(expr.data(), dot_pos);
        const std::string_view member_name(expr.data() + dot_pos + dot_len,
                                           expr.size() - dot_pos - dot_len);
        if (build_member_hover_tip(creq, live, expr, recv_expr, member_name, followed_by_paren, out)) {
            return out;
        }
        out.expr_matched.clear();
        return out;
    }

    // C4) 简单标识符：
    //   - 若后接括号 `foo(...)`：优先按命令/子程序/DLL/流程关键字解析，失败再回退变量/类型
    //   - 若无括号 `x`：优先按局部/参数/程序集/组件/全局变量解析，再查流程/逻辑常量、无参命令、数据类型
    if (followed_by_paren) {
        if (const auto* kw = find_flow_keyword_doc(expr)) {
            out.active = true;
            out.kind = CompletionKind::Keyword;
            out.kind_tag = kw->tag;
            out.title = kw->name;
            out.signature = kw->sig;
            out.meta_line = std::string("英文名: ") + kw->english;
            out.description = kw->desc;
            return out;
        }
        if (build_callable_hover_tip(creq, live, expr, false, out, {}, {}, req.param_attr_names, req.param_attr_values, req.sub_attrs, req.param_attrs_list)) return out;
        if (build_simple_var_hover_tip(creq, live, expr, out)) return out;
        if (build_type_hover_tip(creq, live, expr, out)) return out;
    } else {
        if (build_simple_var_hover_tip(creq, live, expr, out)) return out;
        if (const auto* kw = find_flow_keyword_doc(expr)) {
            out.active = true;
            out.kind = CompletionKind::Keyword;
            out.kind_tag = kw->tag;
            out.title = kw->name;
            out.signature = kw->sig;
            out.meta_line = std::string("英文名: ") + kw->english;
            out.description = kw->desc;
            return out;
        }
        if (build_callable_hover_tip(creq, live, expr, false, out, {}, {}, req.param_attr_names, req.param_attr_values, req.sub_attrs, req.param_attrs_list)) return out;
        if (build_type_hover_tip(creq, live, expr, out)) return out;
    }

    out.expr_matched.clear();
    return out;
}

} // namespace easycore_ide::core
