#include "ide_hover_tip_internal.hpp"
#include "ide_lib_hint_table.hpp"
#include "ide_user_hint_table.hpp"
#include "ide_window_types.hpp"

#include "../ec_core/ec_formatter.h"
#include "edk/ids.hpp"

#include <algorithm>

namespace easycore_ide::core::hover_tip_detail {

using namespace completion_detail;

bool build_type_hover_tip(const CompletionRequest& creq,
                          const LiveSymbolIndex& live,
                          std::string_view type_name,
                          HoverTipResult& out) {
    type_name = trim_easy_ws_sv(type_name);
    if (type_name.empty()) return false;

    // 1) 基本数据类型
    if (const auto* bt = find_basic_type_doc(type_name)) {
        out.active = true;
        out.kind = CompletionKind::Type;
        out.kind_tag = "基本数据类型";
        out.title = bt->name;
        out.meta_line = join_meta(std::string("英文名: ") + bt->english, bt->size_hint);
        out.description = bt->desc;
        return true;
    }

    // 2) 实时自定义数据类型
    for (const auto& st : live.structs) {
        if (st.name != type_name) continue;
        out.active = true;
        out.kind = CompletionKind::Type;
        out.kind_tag = "自定义数据类型";
        out.title = st.name;
        out.meta_line = "成员数: " + std::to_string(st.members.size());
        std::string desc = st.remark;
        if (!st.members.empty()) {
            if (!desc.empty()) desc.push_back('\n');
            desc += "成员：";
            const size_t n = std::min<size_t>(st.members.size(), 5);
            for (size_t i = 0; i < n; ++i) {
                if (i > 0) desc += "，";
                desc += st.members[i].name;
                if (!st.members[i].type_name.empty()) {
                    desc += " (";
                    desc += append_array_suffix(st.members[i].type_name, st.members[i].array_spec);
                    desc += ")";
                }
            }
            if (st.members.size() > n) desc += " 等";
        }
        out.description = std::move(desc);
        {
            UserTypeInfo ti;
            ti.name = st.name;
            ti.remark = st.remark;
            ti.tag = "自定义数据类型";
            for (const auto& m : st.members) {
                UserTypeMember um;
                um.name = m.name;
                um.type_text = m.type_name.empty() ? std::string("—") : append_array_suffix(m.type_name, m.array_spec);
                um.remark = m.remark;
                um.is_array = !m.array_spec.empty() || ut::flags_has(m.flags, "数组");
                ti.members.push_back(std::move(um));
            }
            out.table_doc = build_user_datatype_table(ti);
        }
        return true;
    }

    // 3) 实时类模块
    for (const auto& cls : live.classes) {
        if (cls.name != type_name) continue;
        out.active = true;
        out.kind = CompletionKind::Type;
        out.kind_tag = "类模块";
        out.title = cls.name;
        std::string m1 = cls.base_class.empty() ? std::string{} : ("基类: " + cls.base_class);
        std::string m2 = "方法数: " + std::to_string(cls.methods.size());
        out.meta_line = join_meta(m1, m2);
        out.description = cls.remark.empty() ? "自定义类模块类型，可通过“对象.方法()”访问公开成员。" : cls.remark;
        return true;
    }

    // 4) 已保存工程自定义数据类型 / 类模块 / 窗体
    if (creq.project) {
        for (const auto& dt : creq.project->program.dataTypes) {
            if (dt.name != type_name) continue;
            const std::string_view mod_name = (dt.flags & 0x02u)
                ? find_module_name_for_id(*creq.project, dt.id) : std::string_view{};
            out.active = true;
            out.kind = CompletionKind::Type;
            out.kind_tag = !mod_name.empty() ? "模块数据类型" : "自定义数据类型";
            out.title = dt.name;
            out.meta_line = join_meta(
                !mod_name.empty() ? ("所属易模块: " + std::string(mod_name)) : std::string{},
                "成员数: " + std::to_string(dt.memberList.size()));
            std::string desc = dt.remark;
            if (!dt.memberList.empty()) {
                if (!desc.empty()) desc.push_back('\n');
                desc += "成员：";
                const size_t n = std::min<size_t>(dt.memberList.size(), 5);
                for (size_t i = 0; i < n; ++i) {
                    if (i > 0) desc += "，";
                    desc += dt.memberList[i].name;
                    const std::string mt = describe_type(creq.project, creq.sdk, dt.memberList[i].type);
                    if (!mt.empty()) {
                        desc += " (" + mt + ")";
                    }
                }
                if (dt.memberList.size() > n) desc += " 等";
            }
            out.description = std::move(desc);
            {
                UserTypeInfo ti;
                ti.name = dt.name;
                ti.remark = dt.remark;
                ti.tag = "自定义数据类型";
                ti.is_public = (dt.flags & 0x0001u) != 0;
                for (const auto& m : dt.memberList) {
                    UserTypeMember um;
                    um.name = m.name;
                    um.type_text = describe_type(creq.project, creq.sdk, m.type);
                    um.remark = m.remark;
                    um.is_array = !ec::core::array_dims_text(m).empty();
                    ti.members.push_back(std::move(um));
                }
                out.table_doc = build_user_datatype_table(ti);
            }
            return true;
        }
        for (const auto& a : creq.project->program.assemblies) {
            if (!a.IsClass() || a.name != type_name) continue;
            std::string_view mod_name;
            const bool is_mod_cls = is_imported_module_assembly(*creq.project, a, &mod_name);
            out.active = true;
            out.kind = CompletionKind::Type;
            out.kind_tag = (is_mod_cls && !mod_name.empty()) ? "模块类" : "类模块";
            out.title = a.name;
            size_t mcnt = 0;
            for (const auto& h : creq.project->program.handlers) {
                if (h.assembly == a.id) ++mcnt;
            }
            std::string base_str;
            if (a.baseClass != 0u && a.baseClass != 0xFFFFFFFFu) {
                const std::string bn = describe_type(creq.project, creq.sdk, a.baseClass);
                if (!bn.empty()) base_str = "基类: " + bn;
            }
            std::string mod_str = (is_mod_cls && !mod_name.empty())
                ? ("所属易模块: " + std::string(mod_name)) : std::string{};
            out.meta_line = join_meta(
                join_meta(mod_str, base_str),
                "成员: " + std::to_string(a.variableList.size()) + "  ·  方法: " + std::to_string(mcnt));
            out.description = a.remark.empty()
                ? (is_mod_cls ? "易模块公开类模块。" : "工程内定义的类模块。") : a.remark;
            return true;
        }
        for (const auto& f : visible_forms(*creq.project)) {
            if (f.name != type_name) continue;
            out.active = true;
            out.kind = CompletionKind::Member;
            out.kind_tag = "窗口对象";
            out.title = f.name;
            size_t ucnt = 0;
            for (const auto& u : f.units) {
                if (u.parent != 0u) ++ucnt;
            }
            out.meta_line = "子组件数: " + std::to_string(ucnt);
            out.description = "工程窗体对象，可通过“" + f.name + ".组件名”访问窗口内各控件。";
            return true;
        }
    }

    // 5) 支持库数据类型 / 窗口组件类型 / 枚举类型
    if (creq.sdk) {
        if (const auto* tm = find_sdk_type_for_req(creq, type_name)) {
            out.active = true;
            out.kind = CompletionKind::Type;
            out.kind_tag = tm->is_window_unit ? "窗口组件类型" : (tm->is_enum ? "枚举数据类型" : "支持库数据类型");
            out.title = tm->name;
            std::string eng = tm->english.empty() ? std::string{} : ("英文名: " + tm->english);
            std::string src = resolve_sdk_lib_display_name(creq.sdk, tm->library_slot);
            out.meta_line = join_meta(eng, src);
            std::string desc = tm->explain;
            if (desc.empty()) {
                if (tm->is_window_unit) {
                    desc = "支持库窗口组件对象类型";
                    if (!tm->properties.empty()) {
                        desc += "，包含 " + std::to_string(tm->properties.size()) + " 个属性";
                    }
                    if (!tm->method_cmd_ids.empty()) {
                        desc += "、" + std::to_string(tm->method_cmd_ids.size()) + " 个方法";
                    }
                    desc += "。";
                } else if (tm->is_enum) {
                    desc = "枚举常量集合，可通过“#" + tm->name + ".成员”引用。";
                } else {
                    desc = "支持库复合数据类型。";
                }
            }
            out.description = std::move(desc);
            return true;
        }
    }

    return false;
}

bool build_constant_hover_tip(const CompletionRequest& creq,
                              const LiveSymbolIndex& live,
                              std::string_view name_no_hash,
                              HoverTipResult& out) {
    name_no_hash = trim_easy_ws_sv(name_no_hash);
    if (name_no_hash.empty()) return false;

    // 0) 枚举常量 `#类型.成员`
    size_t dot_pos = 0, dot_len = 0;
    if (find_last_dot_utf8(name_no_hash, dot_pos, dot_len) && dot_pos > 0 && creq.sdk) {
        const std::string_view tq = name_no_hash.substr(0, dot_pos);
        const std::string_view eq = name_no_hash.substr(dot_pos + dot_len);
        if (const auto* tm = find_sdk_type_for_req(creq, tq)) {
            for (const auto& el : tm->properties) {
                if (el.name == eq || (!el.english.empty() && ascii_iequal(el.english, eq))) {
                    out.active = true;
                    out.kind = CompletionKind::Constant;
                    out.kind_tag = "枚举成员";
                    out.title = "#" + tm->name + "." + el.name;
                    out.return_type = tm->name;
                    if (!el.english.empty()) out.meta_line = "英文名: " + el.english;
                    out.description = "支持库枚举类型“" + tm->name + "”的常量成员。";
                    return true;
                }
            }
        }
    }

    // 1) 实时未保存常量/图片/声音资源
    for (const auto& c : live.constants) {
        if (c.name != name_no_hash) continue;
        out.active = true;
        out.kind = CompletionKind::Constant;
        out.kind_tag = (c.res_kind == 1u || c.res_kind == 2u) ? "资源文件" : "工程常量";
        out.title = "#" + c.name;
        const bool live_long_text = (c.res_kind == 0u) && is_constant_length_placeholder(c.value);
        if (!live_long_text && !c.value.empty()) out.signature = "= " + c.value;
        out.description = c.remark.empty()
            ? (c.res_kind == 1u ? "工程内嵌图片资源，运行时以字节集形式读取。"
                                : (c.res_kind == 2u ? "工程内嵌声音资源，运行时以字节集形式读取。"
                                                    : (live_long_text ? "" : "当前工程中定义的常量。")))
            : c.remark;
        {
            UserConstInfo ci;
            ci.name = c.name;
            ci.value = live_long_text ? std::string{} : c.value;
            ci.remark = c.remark;
            ci.tag = out.kind_tag;
            ci.is_public = c.is_public;
            ci.is_long_text = live_long_text;
            if (c.res_kind == 1u || c.res_kind == 2u) {
                ci.type_name = "字节集";
                if (c.value.ends_with("字节")) ci.length_text = c.value;
                ci.value.clear();
            }
            out.table_doc = build_user_constant_table(ci);
        }
        return true;
    }

    // 2) 已保存工程常量/资源（含已引用易模块公开常量桩）
    if (creq.project) {
        for (const auto& c : creq.project->resource.constants) {
            if (c.name != name_no_hash) continue;
            const std::string_view mod_name = c.hidden
                ? find_module_name_for_id(*creq.project, c.id) : std::string_view{};
            if (c.hidden && mod_name.empty()) continue;
            out.active = true;
            out.kind = CompletionKind::Constant;
            const bool is_pic = (c.kind == edk::ids::ResourceKind::Picture);
            const bool is_snd = (c.kind == edk::ids::ResourceKind::Sound);
            if (!mod_name.empty()) {
                out.kind_tag = (is_pic || is_snd) ? "模块资源文件" : "模块常量";
            } else {
                out.kind_tag = (is_pic || is_snd) ? "资源文件" : "工程常量";
            }
            out.title = "#" + c.name;
            const std::string val = ec::core::format_constant_display(c);
            const bool saved_long_text =
                (c.kind == edk::ids::ResourceKind::Constant) &&
                ((c.type & eobjparse::sections::kConstantLongTextFlag) != 0u ||
                 constant_text_uses_length_placeholder(c.decodedValue.text));
            if (!saved_long_text && !val.empty()) out.signature = "= " + val;
            std::string mod_meta = !mod_name.empty() ? ("所属易模块: " + std::string(mod_name)) : std::string{};
            if (is_pic || is_snd) {
                out.return_type = "字节集";
                const size_t payload_bytes = ec::core::binary_payload_size(c);
                std::string sz_meta = "资源大小: " + std::to_string(payload_bytes) + " 字节";
                out.meta_line = join_meta(mod_meta, sz_meta);
            } else {
                out.meta_line = std::move(mod_meta);
                using Kind = eobjparse::sections::ConstantValue::Kind;
                switch (c.decodedValue.kind) {
                    case Kind::Number:   out.return_type = "双精度小数型"; break;
                    case Kind::Boolean:  out.return_type = "逻辑型"; break;
                    case Kind::DateTime: out.return_type = "日期时间型"; break;
                    case Kind::Text:     out.return_type = "文本型"; break;
                    default: break;
                }
            }
            out.description = c.remark;
            {
                UserConstInfo ci;
                ci.name = c.name;
                ci.value = saved_long_text ? std::string{} : val;
                ci.remark = c.remark;
                ci.tag = out.kind_tag;
                ci.is_public = !mod_name.empty() || eobjparse::sections::IsConstantPublic(c.type);
                ci.is_long_text = saved_long_text;
                if (is_pic || is_snd) {
                    ci.type_name = "字节集";
                    ci.length_text = std::to_string(ec::core::binary_payload_size(c)) + " 字节";
                    ci.value.clear();
                }
                else if (saved_long_text) ci.type_name = "文本型";
                else if (!out.return_type.empty()) {
                    if (out.return_type == "双精度小数型" || out.return_type == "整数型") ci.type_name = "数值型";
                    else ci.type_name = out.return_type;
                }
                out.table_doc = build_user_constant_table(ci);
            }
            return true;
        }
    }

    // 3) 实载支持库常量
    if (creq.sdk) {
        if (const auto* lc = creq.sdk->find_const(name_no_hash)) {
            out.active = true;
            out.kind = CompletionKind::Constant;
            out.kind_tag = lc->library_slot == 0u ? "核心库常量" : "支持库常量";
            out.title = "#" + lc->name;
            std::string eng = lc->english.empty() ? std::string{} : ("英文名: " + lc->english);
            std::string src = resolve_sdk_lib_display_name(creq.sdk, lc->library_slot);
            out.meta_line = join_meta(eng, src);
            if (!lc->explain.empty()) {
                out.description = lc->explain;
            }
            out.table_doc = build_lib_constant_table(*lc);
            return true;
        }
    }

    // 4) 枚举类型名 `#枚举名`
    if (creq.sdk) {
        if (const auto* tm = find_sdk_type_for_req(creq, name_no_hash); tm && tm->is_enum) {
            out.active = true;
            out.kind = CompletionKind::Constant;
            out.kind_tag = "枚举类型";
            out.title = "#" + tm->name;
            if (!tm->english.empty()) out.meta_line = "英文名: " + tm->english;
            out.description = "支持库枚举常量集合，共 " + std::to_string(tm->properties.size()) + " 个枚举值。";
            return true;
        }
    }

    return false;
}

bool build_simple_var_hover_tip(const CompletionRequest& creq,
                                const LiveSymbolIndex& live,
                                std::string_view name,
                                HoverTipResult& out) {
    auto fill_live_var = [&](const LiveVarDecl& v, const char* tag, CompletionKind ck,
                             std::string_view scope_extra) {
        out.active = true;
        out.kind = ck;
        out.kind_tag = tag;
        out.title = v.name;
        out.return_type = append_array_suffix(v.type_name, v.array_spec);
        out.meta_line = join_meta(v.flags, scope_extra);
        out.description = v.remark;
        UserVarInfo vi;
        vi.name = v.name;
        vi.type_text = out.return_type;
        vi.remark = v.remark;
        vi.attrs = v.attrs;
        vi.tag = tag;
        vi.owner_label = std::string(scope_extra);
        vi.is_static = ut::flags_has(v.flags, "静态");
        vi.is_public = ut::flags_has(v.flags, "公开");
        vi.is_ref = ut::flags_has(v.flags, "参考");
        vi.is_optional = ut::flags_has(v.flags, "可空");
        vi.is_array = ut::flags_has(v.flags, "数组") || !v.array_spec.empty();
        vi.is_byref = ut::flags_has(v.flags, "传址");
        out.table_doc = build_user_var_table(vi);
    };

    // 1) 实时局部 / 参数 / 程序集变量
    if (live.has_active_sub) {
        for (const auto& v : live.active_locals) {
            if (v.name == name) {
                fill_live_var(v, "局部变量", CompletionKind::LocalVar,
                              creq.live_active_sub.empty() ? std::string{} : ("子程序: " + std::string(creq.live_active_sub)));
                return true;
            }
        }
        for (const auto& v : live.active_params) {
            if (v.name == name) {
                fill_live_var(v, "参数", CompletionKind::Param,
                              creq.live_active_sub.empty() ? std::string{} : ("子程序: " + std::string(creq.live_active_sub)));
                return true;
            }
        }
    }
    if (live.has_active_asm) {
        for (const auto& v : live.active_asm_vars) {
            if (v.name == name) {
                const char* tag = live.active_is_class ? "类私有成员" : "程序集变量";
                const std::string owner = live.active_asm_name.empty()
                    ? std::string{} : ((live.active_is_class ? "所属类: " : "所属程序集: ") + live.active_asm_name);
                fill_live_var(v, tag, CompletionKind::AssemblyVar, owner);
                return true;
            }
        }
    }

    // 2) 已保存工程局部 / 参数 / 程序集变量 / 当前窗口组件
    auto fill_saved_var = [&](const eobjparse::sections::Variable& v, const char* tag,
                              CompletionKind ck, std::string_view owner_label) {
        out.active = true;
        out.kind = ck;
        out.kind_tag = tag;
        out.title = v.name;
        const std::string t = describe_type(creq.project, creq.sdk, v.type);
        const std::string dims = ec::core::array_dims_text(v);
        out.return_type = append_array_suffix(t, dims);
        std::string fl;
        if (ck == CompletionKind::LocalVar && (v.flags & 0x0001u)) fl = "静态";
        if (ck == CompletionKind::Param) {
            if (v.flags & 0x0002u) fl += "参考";
            if (v.flags & 0x0004u) { if (!fl.empty()) fl += " "; fl += "可空"; }
            if (v.flags & 0x0008u) { if (!fl.empty()) fl += " "; fl += "数组"; }
        }
        if ((ck == CompletionKind::GlobalVar || ck == CompletionKind::AssemblyVar) && (v.flags & 0x0100u)) {
            fl = "公开";
        }
        out.meta_line = join_meta(fl, owner_label);
        out.description = v.remark;
        UserVarInfo vi;
        vi.name = v.name;
        vi.type_text = out.return_type;
        vi.remark = v.remark;
        vi.tag = tag;
        vi.owner_label = std::string(owner_label);
        vi.is_static = (ck == CompletionKind::LocalVar && (v.flags & 0x0001u) != 0);
        vi.is_public = ((ck == CompletionKind::GlobalVar || ck == CompletionKind::AssemblyVar) && (v.flags & 0x0100u) != 0);
        vi.is_ref = (ck == CompletionKind::Param && (v.flags & 0x0002u) != 0);
        vi.is_optional = (ck == CompletionKind::Param && (v.flags & 0x0004u) != 0);
        vi.is_array = (ck == CompletionKind::Param && (v.flags & 0x0008u) != 0) || !dims.empty();
        vi.is_byref = (ck == CompletionKind::Member && (v.flags & 0x0002u) != 0);
        out.table_doc = build_user_var_table(vi);
    };

    if (creq.handler && !live.has_active_sub) {
        for (const auto& v : creq.handler->localVariables) {
            if (v.name == name) {
                fill_saved_var(v, "局部变量", CompletionKind::LocalVar, "子程序: " + creq.handler->name);
                return true;
            }
        }
        for (const auto& v : creq.handler->argumentVariables) {
            if (v.name == name) {
                fill_saved_var(v, "参数", CompletionKind::Param, "子程序: " + creq.handler->name);
                return true;
            }
        }
    }
    if (creq.assembly && !live.has_active_asm) {
        for (const auto& v : creq.assembly->variableList) {
            if (v.name == name) {
                fill_saved_var(v, creq.assembly->IsClass() ? "类私有成员" : "程序集变量",
                               CompletionKind::AssemblyVar,
                               (creq.assembly->IsClass() ? "所属类: " : "所属程序集: ") + creq.assembly->name);
                return true;
            }
        }
    }
    if (creq.project && creq.assembly && creq.assembly->owner != 0u) {
        for (const auto& f : visible_forms(*creq.project)) {
            if (f.id != creq.assembly->owner) continue;
            for (const auto& u : f.units) {
                if (u.name == name) {
                    out.active = true;
                    out.kind = CompletionKind::Member;
                    out.kind_tag = "窗口组件";
                    out.title = u.name;
                    out.return_type = describe_type(creq.project, creq.sdk, u.dataType);
                    out.meta_line = "所属窗口: " + f.name;
                    out.description = "窗口内的可视化组件，可通过“" + u.name + ".属性名”或“" + u.name + ".方法()”操作。";
                    out.table_doc = build_user_component_table(u.name, out.return_type, f.name, out.description);
                    return true;
                }
            }
        }
    }

    // 3) 实时全局变量 -> 已保存全局变量
    for (const auto& g : live.globals) {
        if (g.name == name) {
            fill_live_var(g, "全局变量", CompletionKind::GlobalVar, "工程全局作用域");
            return true;
        }
    }
    if (creq.project) {
        for (const auto& g : creq.project->program.globals) {
            if (g.name != name) continue;
            if (g.flags & 0x0200u) {
                const std::string_view mod_name = find_module_name_for_id(*creq.project, g.id);
                if (mod_name.empty()) continue;
                fill_saved_var(g, "模块全局变量", CompletionKind::GlobalVar,
                               "所属易模块: " + std::string(mod_name));
                return true;
            }
            fill_saved_var(g, "全局变量", CompletionKind::GlobalVar, "工程全局作用域");
            return true;
        }
        // 4) 窗口对象及其他窗口的组件
        for (const auto& f : visible_forms(*creq.project)) {
            if (f.name == name) {
                return build_type_hover_tip(creq, live, name, out);
            }
            for (const auto& u : f.units) {
                if (u.name == name) {
                    out.active = true;
                    out.kind = CompletionKind::Member;
                    out.kind_tag = "窗口组件";
                    out.title = u.name;
                    out.return_type = describe_type(creq.project, creq.sdk, u.dataType);
                    out.meta_line = "所属窗口: " + f.name;
                    out.description = "窗口内的可视化组件。";
                    out.table_doc = build_user_component_table(u.name, out.return_type, f.name, out.description);
                    return true;
                }
            }
        }
    }

    return false;
}

bool build_member_hover_tip(const CompletionRequest& creq,
                            const LiveSymbolIndex& live,
                            std::string_view full_expr,
                            std::string_view recv_expr,
                            std::string_view member_name,
                            bool followed_by_paren,
                            HoverTipResult& out) {
    member_name = trim_easy_ws_sv(member_name);
    if (member_name.empty()) return false;

    // 若后接括号，优先按对象方法 / 类方法解析完整参数签名
    if (followed_by_paren && build_callable_hover_tip(creq, live, full_expr, false, out)) {
        return true;
    }

    const ResolvedType owner = resolve_receiver_expr(creq, live, recv_expr);
    if (!owner.valid()) return false;

    const std::string owner_label = !owner.display_name.empty()
        ? owner.display_name : describe_type(creq.project, creq.sdk, owner.type_id);

    // 1) 实时自定义数据类型成员
    if (owner.live_struct) {
        for (const auto& m : owner.live_struct->members) {
            if (m.name != member_name) continue;
            out.active = true;
            out.kind = CompletionKind::Member;
            out.kind_tag = "数据类型成员";
            out.title = owner.live_struct->name + "." + m.name;
            out.return_type = append_array_suffix(m.type_name, m.array_spec);
            out.meta_line = join_meta(m.flags, "所属数据类型: " + owner.live_struct->name);
            out.description = m.remark;
            {
                UserVarInfo vi;
                vi.name = m.name;
                vi.type_text = out.return_type;
                vi.remark = m.remark;
                vi.tag = "数据类型成员";
                vi.owner_label = "所属数据类型: " + owner.live_struct->name;
                vi.is_byref = ut::flags_has(m.flags, "传址");
                vi.is_array = !m.array_spec.empty() || ut::flags_has(m.flags, "数组");
                out.table_doc = build_user_var_table(vi);
            }
            return true;
        }
    }

    // 2) 已保存自定义数据类型成员
    if (creq.project && edk::ids::IsUserDataType(owner.type_id)) {
        for (const auto& dt : creq.project->program.dataTypes) {
            if (dt.id != owner.type_id) continue;
            for (const auto& m : dt.memberList) {
                if (m.name != member_name) continue;
                out.active = true;
                out.kind = CompletionKind::Member;
                out.kind_tag = "数据类型成员";
                out.title = dt.name + "." + m.name;
                out.return_type = append_array_suffix(
                    describe_type(creq.project, creq.sdk, m.type), ec::core::array_dims_text(m));
                std::string fl = (m.flags & 0x0002u) ? "传址" : "";
                out.meta_line = join_meta(fl, "所属数据类型: " + dt.name);
                out.description = m.remark;
                {
                    UserVarInfo vi;
                    vi.name = m.name;
                    vi.type_text = out.return_type;
                    vi.remark = m.remark;
                    vi.tag = "数据类型成员";
                    vi.owner_label = "所属数据类型: " + dt.name;
                    vi.is_byref = (m.flags & 0x0002u) != 0;
                    vi.is_array = !ec::core::array_dims_text(m).empty();
                    out.table_doc = build_user_var_table(vi);
                }
                return true;
            }
        }
    }

    // 3) 窗口子组件：`窗口名.按钮1`
    if (creq.project && edk::ids::AllType(owner.type_id) == edk::ids::kKindForm) {
        for (const auto& f : visible_forms(*creq.project)) {
            if (f.id != owner.type_id) continue;
            for (const auto& u : f.units) {
                if (u.parent != 0u && u.name == member_name) {
                    out.active = true;
                    out.kind = CompletionKind::Member;
                    out.kind_tag = "窗口组件";
                    out.title = f.name + "." + u.name;
                    out.return_type = describe_type(creq.project, creq.sdk, u.dataType);
                    out.meta_line = "所属窗口: " + f.name;
                    out.description = "窗口“" + f.name + "”内的可视化组件。";
                    out.table_doc = build_user_component_table(u.name, out.return_type, f.name, out.description);
                    return true;
                }
            }
        }
    }

    // 4) 支持库窗口组件属性 / 结构体元素 / 枚举值
    const uint32_t sdk_tid = (edk::ids::AllType(owner.type_id) == edk::ids::kKindForm)
        ? window_root_type(creq.sdk) : owner.type_id;
    if (creq.sdk && edk::ids::IsLibraryDataType(sdk_tid)) {
        if (const auto* prop = find_sdk_property_for_req(creq, sdk_tid, member_name)) {
            const auto* tm = creq.sdk->find_type_by_id(sdk_tid);
            if (!tm) return false;
            out.active = true;
            out.kind = tm->is_enum ? CompletionKind::Constant : CompletionKind::Member;
            out.kind_tag = sdk_property_label(*tm, *prop);
            out.title = owner_label.empty() ? prop->name : (owner_label + "." + prop->name);
            out.return_type = describe_type(creq.project, creq.sdk, prop->value_type);
            std::string eng = prop->english.empty() || prop->english == prop->name
                ? std::string{} : ("英文名: " + prop->english);
            std::string own = owner_label.empty() ? std::string{} : ("所属类型: " + owner_label);
            out.meta_line = join_meta(eng, own);
            if (!prop->explain.empty()) out.description = prop->explain;
            return true;
        }
    }

    // 5) 未带括号的方法名回退（如悬停在 `对象.方法` 的方法名上）
    return build_callable_hover_tip(creq, live, full_expr, false, out);
}

} // namespace easycore_ide::core::hover_tip_detail
