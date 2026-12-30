#pragma once

// 提示面板的「表格文档」构建器：直接由真实结构（SDK 元数据 / 签名参数结构）生成，
// 结构对齐原版易语言提示表格（命令/方法三段四列、常量五列、成员五列、数据类型摘要+成员+事件、支持库根两列）。
// 只产出 core::HintTableDoc 数据；绘制由 app/ide_hint_table.cpp 走 AlGUI 跨平台画布完成。

#include "ide_completion.hpp"
#include "ide_lib_hint.hpp"

#include <cstdio>
#include <utility>

namespace easycore_ide::core {

namespace ht {

inline HintCell cell(std::string text, int span = 1, int32_t role = -1) {
    HintCell c;
    c.text = std::move(text);
    c.span = span;
    c.role = role;
    return c;
}

inline HintRow head(std::vector<HintCell> cells) {
    HintRow r;
    r.kind = 1;
    r.cells = std::move(cells);
    return r;
}

inline HintRow row(std::vector<HintCell> cells, int kind = 0) {
    HintRow r;
    r.kind = kind;
    r.cells = std::move(cells);
    return r;
}

inline std::string sys_type_disp(const SdkMetadataIndex& sdk, uint32_t dt, bool with_en) {
    std::string cn, en;
    if (!detail::lookup_type_names(sdk, dt, cn, en) || cn.empty()) return "—";
    if (with_en && !en.empty()) return cn + "（" + en + "）";
    return cn;
}

inline std::string os_command(const SdkCommandMeta& cmd) {
    std::string s;
    if (cmd.explicit_os_mask) {
        s = (cmd.ext_os_mask != 0ull) ? edk::platform::format_os_list(cmd.ext_os_mask, "、") : std::string("无");
    } else {
        detail::append_os_requirements(cmd.state, s);
    }
    return s.empty() ? std::string("Windows") : s;
}

inline std::string os_type(const SdkTypeMeta& dt) {
    std::string s;
    if (dt.explicit_os_mask) {
        s = (dt.ext_os_mask != 0ull) ? edk::platform::format_os_list(dt.ext_os_mask, "、") : std::string("无");
    } else {
        detail::append_os_requirements(static_cast<uint16_t>(dt.state >> 16), s);
    }
    return s.empty() ? std::string("Windows") : s;
}

inline std::string command_owner(const SdkCommandMeta& cmd, const SdkMetadataIndex& sdk,
                                 std::string_view owner_type_name) {
    const auto* li = sdk.find_library_info(cmd.library_slot);
    const std::string lib_name = (li && !li->name.empty())
        ? li->name
        : (cmd.library_slot == 0u ? "系统核心支持库" : ("支持库槽" + std::to_string(cmd.library_slot)));
    const bool is_member = (cmd.category == -1) || !owner_type_name.empty();
    std::string cat_or_owner;
    if (is_member) {
        if (!owner_type_name.empty()) {
            cat_or_owner = std::string(owner_type_name);
        } else {
            for (const auto& t : sdk.types()) {
                if (t.library_slot != cmd.library_slot) continue;
                for (uint32_t mid : t.method_cmd_ids) {
                    if (mid == cmd.command_id) { cat_or_owner = t.name; break; }
                }
                if (!cat_or_owner.empty()) break;
            }
        }
    } else if (li && cmd.category > 0 && static_cast<size_t>(cmd.category) <= li->categories.size()) {
        cat_or_owner = strip_lib_category_prefix(li->categories[static_cast<size_t>(cmd.category - 1)]);
    }
    std::string owner = lib_name;
    if (!cat_or_owner.empty()) owner += "->" + cat_or_owner;
    return owner;
}

inline std::string property_note(const SdkTypeMeta& owner, const SdkPropertyMeta& p, const SdkMetadataIndex& sdk) {
    (void)sdk;
    std::string note;
    if (p.is_element) {
        if (owner.is_enum) {
            note = "值为 " + std::to_string(p.default_value);
        } else {
            if (!p.array_spec.empty()) note = "数组维数：" + p.array_spec;
            std::string dfl;
            detail::append_element_default_clause(p, dfl);
            if (!dfl.empty()) note += dfl;
        }
    } else {
        const auto pstate = static_cast<edk::abi::PropertyState>(p.prop_state);
        if (edk::abi::HasFlag(pstate, edk::abi::PropertyState::CannotInit)) {
            note = "（设计时不可用，运行时可读可写）";
        } else if (edk::abi::HasFlag(pstate, edk::abi::PropertyState::ReadOnly)) {
            note = "（只可读）";
        }
    }
    if (!p.explain.empty()) {
        if (!note.empty() && !detail::ends_with_sentence_punct(note)) note += "。";
        note += p.explain;
        if (!detail::ends_with_sentence_punct(note)) note += "。";
    }
    if (!p.pick_options.empty()) {
        std::string pick;
        detail::append_property_pick_list(p, pick);
        if (!pick.empty()) {
            if (!note.empty()) note += " ";
            note += pick;
        }
    }
    return note.empty() ? std::string("—") : note;
}

inline std::string datatype_summary(const SdkTypeMeta& dt) {
    const auto dstate = static_cast<edk::abi::DataTypeState>(dt.state);
    std::string s = "本数据类型为";
    if (dt.is_window_unit) {
        if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::Container)) s += "容器窗口组件型";
        else if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::FunctionProvider)) s += "功能窗口组件型";
        else s += "窗口组件型";
        if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::CannotGetFocus)) s += "，不能接受输入焦点";
    } else if (dt.is_enum) {
        s += "枚举常量集合类型";
    } else {
        s += "普通类型";
    }
    size_t prop_cnt = 0, elem_cnt = 0;
    for (const auto& p : dt.properties) {
        if (p.is_element) ++elem_cnt;
        else ++prop_cnt;
    }
    bool has = false;
    auto add_count = [&](size_t n, const char* unit) {
        if (n == 0) return;
        s += has ? "， " : "，共包含 ";
        s += std::to_string(n) + " 个" + unit;
        has = true;
    };
    add_count(dt.method_cmd_ids.size(), "成员命令");
    add_count(prop_cnt, "成员属性");
    add_count(elem_cnt, dt.is_enum ? "枚举常量值" : "子成员");
    add_count(dt.events.size(), dt.is_window_unit ? "组件事件" : "对象事件");
    s += "。";
    if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::Hidden)) s = "注意：本数据类型已经被隐藏。" + s;
    if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::Error)) s = "注意：本数据类型在其现行所在的支持库中不被支持！" + s;
    if (!dt.explain.empty()) {
        s += dt.explain;
        if (!detail::ends_with_sentence_punct(s)) s += "。";
    }
    return s;
}

} // namespace ht

/// 命令 / 对象成员方法：三段四列（子程序段 / 英文名·系统需求·命令所属 / 参数段），前 3 列按内容定宽。
inline HintTableDoc build_lib_command_table(const SdkCommandMeta& cmd,
                                            const SdkMetadataIndex& sdk,
                                            std::string_view owner_type_name = {}) {
    // 参数段修饰符动态列：按全部参数实际出现的 参考/可空/数组 分别出列，行内打勾。
    // 所有段保持同一列数/权重，沿用原版的固定列 + 末列自然宽度布局，避免上下表宽度错位。
    struct ArgFlags {
        bool ref = false;
        bool opt = false;
        bool arr = false;
    };
    std::vector<ArgFlags> arg_flags;
    arg_flags.reserve(cmd.args.size());
    bool any_ref = false, any_opt = false, any_arr = false;
    for (const auto& a : cmd.args) {
        const auto astate = static_cast<edk::abi::ArgState>(a.state);
        ArgFlags f;
        f.ref = edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVar) ||
                edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVarArray) ||
                edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVarOrArray);
        f.arr = edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveArrayData) ||
                edk::abi::HasFlag(astate, edk::abi::ArgState::ReceiveVarArray);
        f.opt = edk::abi::HasFlag(astate, edk::abi::ArgState::DefaultValueEmpty) ||
                edk::abi::HasFlag(astate, edk::abi::ArgState::HasDefaultValue);
        any_ref = any_ref || f.ref;
        any_opt = any_opt || f.opt;
        any_arr = any_arr || f.arr;
        arg_flags.push_back(f);
    }
    std::vector<std::string> flag_cols;
    if (any_ref) flag_cols.emplace_back("参考");
    if (any_opt) flag_cols.emplace_back("可空");
    if (any_arr) flag_cols.emplace_back("数组");
    const int nflag = static_cast<int>(flag_cols.size());
    // 列：参数名/类型 + nflag 个修饰符列 + 备注；所有段共用这一列网格。
    const int table_cols = 3 + nflag;
    const int top_span = 1 + nflag; // 信息段末列跨过 nflag 个修饰符列 + 备注列
    std::vector<float> w(table_cols, 0.0f);
    w[0] = 0.28f;
    w[1] = 0.16f;
    for (int k = 0; k < nflag; ++k) w[2 + k] = 0.08f;
    w[2 + nflag] = 0.48f;
    std::vector<int32_t> top_roles = {kHintRoleCmd, kHintRoleRet};
    for (int k = 0; k < nflag; ++k) top_roles.push_back(kHintRoleVar);
    top_roles.push_back(kHintRoleNote);

    HintTableDoc doc;
    doc.fixed_cols = table_cols - 1;
    if (const auto* lib = sdk.find_library_info(cmd.library_slot)) doc.source_library = lib->name;
    const bool is_member = (cmd.category == -1) || !owner_type_name.empty();
    const auto cstate = static_cast<edk::abi::CommandState>(cmd.state);

    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = top_roles;
        sg.rows.push_back(ht::head({ht::cell("子程序名"), ht::cell("返回值类型"),
                                    ht::cell("备注", top_span)}));
        std::string ret = "无返回值";
        if (cmd.return_type != 0u) {
            const std::string cn = ht::sys_type_disp(sdk, cmd.return_type, false);
            if (cn != "—") ret = cn;
        }
        std::string desc = cmd.explain;
        if (!desc.empty() && !detail::ends_with_sentence_punct(desc)) desc += "。";
        if (desc.empty()) {
            desc = "本命令为";
            if (cmd.user_level == static_cast<int16_t>(edk::abi::level::simple)) desc += is_member ? "初级对象成员命令。" : "初级命令。";
            else if (cmd.user_level == static_cast<int16_t>(edk::abi::level::secondary)) desc += is_member ? "中级对象成员命令。" : "中级命令。";
            else desc += is_member ? "高级对象成员命令。" : "高级命令。";
        }
        if (edk::abi::HasFlag(cstate, edk::abi::CommandState::Hidden)) desc += " 本命令已经被隐藏。";
        if (edk::abi::HasFlag(cstate, edk::abi::CommandState::Error)) desc += " 注意：本命令在其现行所在的支持库中不被支持！";
        if (edk::abi::HasFlag(cstate, edk::abi::CommandState::DisabledInRelease)) desc += " 本命令仅在易程序的调试版本中被执行，在发布版本中将被直接跳过。";
        sg.rows.push_back(ht::row({ht::cell((is_member ? "对象." : "") + cmd.name), ht::cell(ret),
                                   ht::cell(desc.empty() ? "—" : desc, top_span)}));
        doc.segs.push_back(std::move(sg));
    }
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = top_roles;
        sg.rows.push_back(ht::head({ht::cell("英文名称"), ht::cell("系统需求"), ht::cell("命令所属", top_span)}));
        sg.rows.push_back(ht::row({ht::cell(cmd.english.empty() ? "—" : cmd.english),
                                   ht::cell(ht::os_command(cmd)),
                                   ht::cell(ht::command_owner(cmd, sdk, owner_type_name), top_span)}));
        doc.segs.push_back(std::move(sg));
    }
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleParam, kHintRoleType};
        for (int k = 0; k < nflag; ++k) sg.col_roles.push_back(kHintRoleVar);
        sg.col_roles.push_back(kHintRoleNote);
        std::vector<HintCell> hdr;
        hdr.push_back(ht::cell("参数名"));
        hdr.push_back(ht::cell("类型"));
        for (const auto& fc : flag_cols) hdr.push_back(ht::cell(fc));
        hdr.push_back(ht::cell("备注"));
        sg.rows.push_back(ht::head(std::move(hdr)));
        if (cmd.args.empty()) {
            std::vector<HintCell> rc;
            rc.push_back(ht::cell("—"));
            rc.push_back(ht::cell("—"));
            for (size_t k = 0; k < flag_cols.size(); ++k) rc.push_back(ht::cell(""));
            rc.push_back(ht::cell("本命令没有参数"));
            sg.rows.push_back(ht::row(std::move(rc)));
        } else {
            for (size_t i = 0; i < cmd.args.size(); ++i) {
                const auto& a = cmd.args[i];
                const ArgFlags& f = arg_flags[i];
                std::string type = ht::sys_type_disp(sdk, a.type, true);
                const std::string name = a.name.empty() ? ("参数" + std::to_string(i + 1)) : a.name;
                std::string note = a.explain;
                if (!note.empty() && !detail::ends_with_sentence_punct(note)) note += "。";
                std::vector<HintCell> rc;
                rc.push_back(ht::cell(name));
                rc.push_back(ht::cell(type));
                for (const auto& fc : flag_cols) {
                    const bool on = (fc == "参考") ? f.ref : (fc == "可空") ? f.opt : f.arr;
                    rc.push_back(ht::cell(on ? "✓" : ""));
                }
                rc.push_back(ht::cell(note.empty() ? "—" : note));
                sg.rows.push_back(ht::row(std::move(rc)));
            }
        }
        doc.segs.push_back(std::move(sg));
    }
    return doc;
}

/// 库常量：五列（常量名 / 类型 / 值 / 英文名 / 备注）。
inline HintTableDoc build_lib_constant_table(const SdkConstMeta& c) {
    HintTableDoc doc;
    doc.fixed_cols = 4;
    HintSeg sg;
    sg.weights = {0.16f, 0.10f, 0.14f, 0.14f, 0.46f};
    sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleParam, kHintRoleText, kHintRoleNote};
    sg.rows.push_back(ht::head({ht::cell("常量名"), ht::cell("类型"), ht::cell("值"),
                                ht::cell("英文名"), ht::cell("备注")}));
    std::string type = "未知", val = "—";
    switch (static_cast<edk::abi::ConstType>(c.const_type)) {
    case edk::abi::ConstType::Num: {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "%g", c.num_value);
        type = "数值型";
        val = buf;
        break;
    }
    case edk::abi::ConstType::Bool: type = "逻辑型"; val = (c.num_value != 0.0) ? "真" : "假"; break;
    case edk::abi::ConstType::Text: type = "文本型"; val = "“" + detail::escape_constant_text(c.text_value) + "”"; break;
    default: break;
    }
    std::string note = c.explain;
    if (!note.empty() && !detail::ends_with_sentence_punct(note)) note += "。";
    sg.rows.push_back(ht::row({ht::cell(c.name), ht::cell(type), ht::cell(val),
                               ht::cell(c.english.empty() ? "—" : c.english),
                               ht::cell(note.empty() ? "—" : note)}));
    doc.segs.push_back(std::move(sg));
    return doc;
}

/// 单个成员属性 / 结构成员 / 枚举常量值：五列（成员名称 / 类型 / 所属组件 / 英文名称 / 备注）。
inline HintTableDoc build_lib_property_table(const SdkTypeMeta& owner,
                                             const SdkPropertyMeta& prop,
                                             const SdkMetadataIndex& sdk) {
    HintTableDoc doc;
    doc.fixed_cols = 4;
    HintSeg sg;
    sg.weights = {0.17f, 0.13f, 0.13f, 0.17f, 0.40f};
    sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleCmd, kHintRoleText, kHintRoleNote};
    sg.rows.push_back(ht::head({ht::cell("成员名称"), ht::cell("类型"), ht::cell("所属组件"),
                                ht::cell("英文名称"), ht::cell("备注")}));
    sg.rows.push_back(ht::row({ht::cell(prop.name), ht::cell(ht::sys_type_disp(sdk, prop.value_type, false)),
                               ht::cell(owner.name),
                               ht::cell(prop.english.empty() ? "—" : prop.english),
                               ht::cell(ht::property_note(owner, prop, sdk))}));
    doc.segs.push_back(std::move(sg));
    return doc;
}

/// 单个事件：五列（事件名称 / 类型 / 所属组件 / 英文名称 / 备注）+ 参数缩进子行。
inline HintTableDoc build_lib_event_table(const SdkTypeMeta& owner,
                                          const SdkEventMeta& ev,
                                          const SdkMetadataIndex& sdk) {
    HintTableDoc doc;
    doc.fixed_cols = 4;
    HintSeg sg;
    sg.weights = {0.17f, 0.13f, 0.13f, 0.17f, 0.40f};
    sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleCmd, kHintRoleText, kHintRoleNote};
    sg.rows.push_back(ht::head({ht::cell("事件名称"), ht::cell("类型"), ht::cell("所属组件"),
                                ht::cell("英文名称"), ht::cell("备注")}));
    std::string ret = ht::sys_type_disp(sdk, ev.return_type, false);
    std::string note = ev.explain;
    if (!note.empty() && !detail::ends_with_sentence_punct(note)) note += "。";
    if (ev.return_type == 0u) {
        if (!note.empty()) note += " ";
        note += "此事件的用户处理子程序不需要返回数据。";
    } else if (ret != "—") {
        if (!note.empty()) note += " ";
        note += "用户处理子程序需返回“" + ret + "”类型数据。";
    }
    sg.rows.push_back(ht::row({ht::cell(ev.name), ht::cell(ev.return_type == 0u ? "—" : ret),
                               ht::cell(owner.name), ht::cell("—"),
                               ht::cell(note.empty() ? "—" : note)}));
    for (size_t i = 0; i < ev.args.size(); ++i) {
        const auto& a = ev.args[i];
        std::string type = ht::sys_type_disp(sdk, a.type, false);
        if (a.by_ref) type += "（传址）";
        std::string an = a.explain;
        if (!an.empty() && !detail::ends_with_sentence_punct(an)) an += "。";
        sg.rows.push_back(ht::row({ht::cell("　" + (a.name.empty() ? ("参数" + std::to_string(i + 1)) : a.name)),
                                   ht::cell(type), ht::cell("—"), ht::cell("—"),
                                   ht::cell(an.empty() ? "—" : an)}));
    }
    doc.segs.push_back(std::move(sg));
    return doc;
}

/// 数据类型：摘要段 + 成员段 + 组件事件段（带参事件展开参数段）+ 成员命令段。
inline HintTableDoc build_lib_datatype_table(const SdkTypeMeta& dt, const SdkMetadataIndex& sdk) {
    HintTableDoc doc;
    doc.fixed_cols = 3;
    const std::vector<float> w = {0.16f, 0.12f, 0.18f, 0.54f};
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleCmd, kHintRoleVar, kHintRoleText, kHintRoleNote};
        sg.rows.push_back(ht::head({ht::cell("数据类型名称"), ht::cell("操作系统需求"),
                                    ht::cell("英文名称"), ht::cell("备注")}));
        sg.rows.push_back(ht::row({ht::cell(dt.name), ht::cell(ht::os_type(dt)),
                                   ht::cell(dt.english.empty() ? "—" : dt.english),
                                   ht::cell(ht::datatype_summary(dt))}, 3));
        doc.segs.push_back(std::move(sg));
    }
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleText, kHintRoleNote};
        sg.rows.push_back(ht::head({ht::cell("成员名称"), ht::cell("类型"), ht::cell("英文名称"),
                                    ht::cell("备注")}));
        bool any = false;
        for (const auto& p : dt.properties) {
            if (p.is_element) continue;
            any = true;
            sg.rows.push_back(ht::row({ht::cell(p.name), ht::cell(ht::sys_type_disp(sdk, p.value_type, false)),
                                       ht::cell(p.english.empty() ? "—" : p.english),
                                       ht::cell(ht::property_note(dt, p, sdk))}));
        }
        for (const auto& el : dt.properties) {
            if (!el.is_element) continue;
            any = true;
            sg.rows.push_back(ht::row({ht::cell(el.name), ht::cell(ht::sys_type_disp(sdk, el.value_type, false)),
                                       ht::cell(el.english.empty() ? "—" : el.english),
                                       ht::cell(ht::property_note(dt, el, sdk))}));
        }
        if (any) doc.segs.push_back(std::move(sg));
    }
    if (!dt.events.empty()) {
        HintSeg evsg;
        evsg.weights = w;
        evsg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleText, kHintRoleNote};
        evsg.rows.push_back(ht::head({ht::cell("组件事件"), ht::cell("返回类型"), ht::cell("英文名称"),
                                      ht::cell("备注")}));
        bool any_plain = false;
        for (const auto& ev : dt.events) {
            const std::string ev_ret = ev.return_type == 0u ? "—" : ht::sys_type_disp(sdk, ev.return_type, false);
            std::string note = ev.explain;
            if (!note.empty() && !detail::ends_with_sentence_punct(note)) note += "。";
            if (ev.args.empty()) {
                any_plain = true;
                evsg.rows.push_back(ht::row({ht::cell(ev.name), ht::cell(ev_ret), ht::cell("—"),
                                             ht::cell(note.empty() ? "—" : note)}));
            } else {
                if (evsg.rows.size() > 1) {
                    doc.segs.push_back(std::move(evsg));
                    evsg = HintSeg{};
                    evsg.weights = w;
                    evsg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleText, kHintRoleNote};
                    evsg.rows.push_back(ht::head({ht::cell("组件事件"), ht::cell("返回类型"), ht::cell("英文名称"),
                                                  ht::cell("备注")}));
                }
                evsg.rows.push_back(ht::row({ht::cell(ev.name), ht::cell(ev_ret), ht::cell("—"),
                                             ht::cell(note.empty() ? "—" : note)}, 3));
                doc.segs.push_back(std::move(evsg));
                HintSeg ps;
                ps.weights = {0.22f, 0.16f, 0.10f, 0.52f};
                ps.col_roles = {kHintRoleParam, kHintRoleType, kHintRoleVar, kHintRoleNote};
                ps.rows.push_back(ht::head({ht::cell("　事件参数"), ht::cell("类型"), ht::cell("传址"), ht::cell("备注")}));
                for (size_t ai = 0; ai < ev.args.size(); ++ai) {
                    const auto& a = ev.args[ai];
                    std::string an = a.explain;
                    if (!an.empty() && !detail::ends_with_sentence_punct(an)) an += "。";
                    ps.rows.push_back(ht::row({ht::cell("　　" + (a.name.empty() ? ("参数" + std::to_string(ai + 1)) : a.name)),
                                               ht::cell(ht::sys_type_disp(sdk, a.type, false)),
                                               ht::cell(a.by_ref ? "√" : ""),
                                               ht::cell(an.empty() ? "—" : an)}));
                }
                doc.segs.push_back(std::move(ps));
                evsg = HintSeg{};
                evsg.weights = w;
                evsg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleText, kHintRoleNote};
                evsg.rows.push_back(ht::head({ht::cell("组件事件"), ht::cell("返回类型"), ht::cell("英文名称"),
                                              ht::cell("备注")}));
            }
        }
        if (any_plain || evsg.rows.size() > 1) doc.segs.push_back(std::move(evsg));
    }
    if (!dt.method_cmd_ids.empty()) {
        HintSeg sg;
        sg.weights = {0.24f, 0.16f, 0.16f, 0.44f};
        sg.col_roles = {kHintRoleCmd, kHintRoleRet, kHintRoleText, kHintRoleNote};
        sg.rows.push_back(ht::head({ht::cell("成员命令"), ht::cell("返回值类型"), ht::cell("英文名称"),
                                    ht::cell("备注")}));
        for (uint32_t mid : dt.method_cmd_ids) {
            const auto* mc = sdk.find_command_by_id(dt.library_slot, mid);
            if (!mc) continue;
            const std::string mret = (mc->return_type != 0u) ? ht::sys_type_disp(sdk, mc->return_type, false) : "无返回值";
            std::string mnote = mc->explain;
            if (!mnote.empty() && !detail::ends_with_sentence_punct(mnote)) mnote += "。";
            sg.rows.push_back(ht::row({ht::cell(mc->name), ht::cell(mret),
                                       ht::cell(mc->english.empty() ? "—" : mc->english),
                                       ht::cell(mnote.empty() ? "—" : mnote)}));
        }
        doc.segs.push_back(std::move(sg));
    }
    return doc;
}

/// 支持库根节点：两列（项目 / 内容）。
inline HintTableDoc build_lib_root_table(const SdkLibraryInfo& info,
                                         int32_t type_count,
                                         int32_t cmd_count,
                                         int32_t const_count) {
    HintTableDoc doc;
    doc.fixed_cols = 1;
    HintSeg sg;
    sg.weights = {0.24f, 0.76f};
    sg.col_roles = {kHintRoleText, kHintRoleText};
    sg.rows.push_back(ht::head({ht::cell("项目"), ht::cell("内容")}));
    auto add = [&](const char* k, const std::string& v, int32_t role) {
        if (v.empty()) return;
        sg.rows.push_back(ht::row({ht::cell(k), ht::cell(v, 1, role)}));
    };
    add("支持库名称", info.name.empty() ? info.file_stem : info.name, kHintRoleCmd);
    if (info.major_ver > 0 || info.minor_ver > 0) {
        add("版本", std::to_string(info.major_ver) + "." + std::to_string(info.minor_ver), kHintRoleText);
    }
    add("所支持语言", detail::library_lang_text(info.language), kHintRoleText);
    add("支持库文件名", info.file_path, kHintRoleText);
    {
        const uint64_t mask = library_ext_os_mask(info);
        add("操作系统需求", (mask != 0ull) ? edk::platform::format_os_list(mask, "、") : std::string("—"), kHintRoleVar);
    }
    {
        std::string stat = ((info.state & 1u) != 0u || info.slot == 0u) ? "易语言系统的基本库之一" : "一般支持库";
        if (info.req_sys_major > 0) {
            stat += "，需要易系统" + std::to_string(info.req_sys_major) + "." +
                    std::to_string(info.req_sys_minor) + "版本的支持";
        }
        add("库类型", stat, kHintRoleVar);
    }
    if (cmd_count > 0) add("命令数", std::to_string(cmd_count), kHintRoleParam);
    if (type_count > 0) add("数据类型数", std::to_string(type_count), kHintRoleParam);
    if (const_count > 0) add("常量数", std::to_string(const_count), kHintRoleParam);
    add("数字签名 (GUID)", info.guid, kHintRoleText);
    add("说明", info.explain, kHintRoleNote);
    const std::pair<const char*, const std::string*> fields[] = {
        {"作者姓名", &info.author}, {"邮政编码", &info.zip_code}, {"通信地址", &info.address},
        {"电话号码", &info.phone}, {"QQ号码", &info.qq_fax}, {"电子信箱", &info.email},
        {"主页地址", &info.homepage}, {"其它信息", &info.other},
    };
    for (const auto& [lbl, val] : fields) {
        if (val && !val->empty()) add(lbl, *val, kHintRoleText);
    }
    doc.segs.push_back(std::move(sg));
    return doc;
}

/// 调用签名提示（子程序 / DLL 命令 / 支持库命令 / 对象方法等）：由 SignatureHelpResult 真实参数结构生成。
/// 列按真实数据动态出现（对齐原版易语言子程序声明表）：
///   常驻列 子程序名|返回值类型|备注 / 参数名|类型|备注；
///   「公开」列仅公开时出现（与参数「参考」列对齐）；
///   参数段「参考」「可空」「数组」任一参数具备则全部参数都绘制该列；
///   声明表的「属性名」「属性值」列任一非空才出现（子程序或任一参数有值时，两段都绘制）。
inline HintTableDoc build_sig_hint_table(const SignatureHelpResult& sig,
                                         const std::string& owner_text,
                                         const std::string& desc_override = {},
                                         bool is_public = false,
                                         bool compact = false) {
    HintTableDoc doc;
    if (sig.is_sdk || sig.kind_tag == "易模块") doc.source_library = sig.library_name;
    const bool any_ref = std::any_of(sig.params.begin(), sig.params.end(),
        [](const SignatureParam& p) { return p.flags.find("参考") != std::string::npos; });
    const bool any_opt = std::any_of(sig.params.begin(), sig.params.end(),
        [](const SignatureParam& p) { return p.optional || p.flags.find("可空") != std::string::npos; });
    const bool any_arr = std::any_of(sig.params.begin(), sig.params.end(),
        [](const SignatureParam& p) { return p.flags.find("数组") != std::string::npos; });
    const bool any_pattr = std::any_of(sig.params.begin(), sig.params.end(),
        [](const SignatureParam& p) {
            return !p.attrs.empty() || !p.attr_name.empty() || !p.attr_value.empty();
        });
    const bool show_attr = !sig.attrs.empty() || !sig.attr_name.empty() || !sig.attr_value.empty() || any_pattr;
    auto attr_pairs_of = [](const std::vector<std::pair<std::string, std::string>>& attrs,
                            const std::string& n, const std::string& val) {
        std::vector<std::pair<std::string, std::string>> out;
        if (!attrs.empty()) {
            for (const auto& pr : attrs) {
                if (!pr.first.empty() || !pr.second.empty()) out.push_back(pr);
            }
        }
        if (out.empty() && (!n.empty() || !val.empty())) out.push_back({n, val});
        // 去重，避免声明行属性与 .属性 续行重复绘制
        std::vector<std::pair<std::string, std::string>> uniq;
        for (const auto& pr : out) {
            if (std::find(uniq.begin(), uniq.end(), pr) == uniq.end()) uniq.push_back(pr);
        }
        return uniq;
    };

    // 参数属性列顺序：参考、可空、数组
    struct FlagCol { const char* title; int which; };
    std::vector<FlagCol> flag_cols;
    if (any_ref) flag_cols.push_back({"参考", 0});
    if (any_opt) flag_cols.push_back({"可空", 1});
    if (any_arr) flag_cols.push_back({"数组", 2});
    int flag_n = static_cast<int>(flag_cols.size());
    if (is_public && flag_n == 0) { flag_n = 1; flag_cols.push_back({"公开", 3}); } // 仅公开时占一个属性列
    const int attr_n = show_attr ? 2 : 0;
    const int ncols = 2 + flag_n + attr_n + 1; // 名称 类型 [属性列/公开列] [属性名 属性值] 备注
    doc.fixed_cols = ncols - 1;

    std::vector<float> w;
    w.push_back(0.34f);
    w.push_back(0.13f);
    for (int i = 0; i < flag_n; ++i) w.push_back(0.055f);
    for (int i = 0; i < attr_n; ++i) w.push_back(0.13f);
    w.push_back(0.24f);

    std::string desc = desc_override.empty() ? sig.explain : desc_override;
    if (!desc.empty() && !detail::ends_with_sentence_punct(desc)) desc += "。";

    // ① 子程序行：子程序名 | 返回值类型 | 公开? | 属性名 属性值? | 备注
    {
        HintSeg sg;
        sg.weights = w;
        std::vector<HintCell> h;
        std::vector<HintCell> r;
        std::string name_role0 = sig.callee_name;
        h.push_back(ht::cell("子程序名"));
        h.push_back(ht::cell("返回值类型"));
        r.push_back(ht::cell(name_role0));
        r.push_back(ht::cell(sig.return_type.empty() ? "无返回值" : sig.return_type));
        sg.col_roles.push_back(kHintRoleCmd);
        sg.col_roles.push_back(kHintRoleRet);
        int used = 2;
        if (is_public) {
            h.push_back(ht::cell("公开"));
            r.push_back(ht::cell("√"));
            sg.col_roles.push_back(kHintRoleVar);
            ++used;
        } else if (flag_n > 0) {
            // 参数段有属性列但子程序行无公开：该区域并入备注
        }
        const auto sub_pairs = attr_pairs_of(sig.attrs, sig.attr_name, sig.attr_value);
        if (show_attr) {
            h.push_back(ht::cell("属性名"));
            h.push_back(ht::cell("属性值"));
            r.push_back(ht::cell(sub_pairs.empty() ? "" : sub_pairs[0].first));
            r.push_back(ht::cell(sub_pairs.empty() ? "" : sub_pairs[0].second));
            sg.col_roles.push_back(kHintRoleVar);
            sg.col_roles.push_back(kHintRoleText);
            used += 2;
        }
        const int rem_span = ncols - used;
        h.push_back(ht::cell("备注", rem_span));
        r.push_back(ht::cell(desc.empty() ? "—" : desc, rem_span));
        sg.col_roles.push_back(kHintRoleNote);
        sg.rows.push_back(ht::row(std::move(h)));
        sg.rows.push_back(ht::row(std::move(r)));
        // 第 2+ 条属性：同表续行（空名称/类型/公开列，只填属性名/属性值）
        for (size_t ai = 1; ai < sub_pairs.size(); ++ai) {
            std::vector<HintCell> rc;
            rc.push_back(ht::cell(""));
            rc.push_back(ht::cell(""));
            if (is_public) rc.push_back(ht::cell(""));
            if (show_attr) {
                rc.push_back(ht::cell(sub_pairs[ai].first));
                rc.push_back(ht::cell(sub_pairs[ai].second));
            }
            rc.push_back(ht::cell("", rem_span));
            sg.rows.push_back(ht::row(std::move(rc)));
        }
        if (compact && !owner_text.empty()) {
            // 紧凑悬停表：把所属折叠成一行，避免「英文名称/系统需求」空列。
            std::vector<HintCell> ro;
            ro.push_back(ht::cell("所属"));
            ro.push_back(ht::cell(owner_text, ncols - 1));
            sg.rows.push_back(ht::row(std::move(ro)));
        }
        // 表头行
        sg.rows[0].kind = 1;
        doc.segs.push_back(std::move(sg));
    }
    // ② 来源行：英文名称 | 系统需求 | 命令所属（跨剩余列）；紧凑模式不加这一整段
    if (!compact) {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleText, kHintRoleVar};
        std::vector<HintCell> h;
        std::vector<HintCell> r;
        h.push_back(ht::cell("英文名称"));
        h.push_back(ht::cell("系统需求"));
        r.push_back(ht::cell(sig.english.empty() ? "—" : sig.english));
        r.push_back(ht::cell("—"));
        std::string owner = owner_text;
        if (owner.empty()) {
            owner = sig.library_name;
            if (!sig.category_name.empty()) owner += (owner.empty() ? "" : "->") + sig.category_name;
        }
        const int span = ncols - 2;
        h.push_back(ht::cell("命令所属", span));
        r.push_back(ht::cell(owner.empty() ? "—" : owner, span));
        sg.col_roles.push_back(kHintRoleCmd);
        for (int i = 0; i < span; ++i) sg.col_roles.push_back(kHintRoleCmd);
        sg.rows.push_back(ht::row(std::move(h)));
        sg.rows.push_back(ht::row(std::move(r)));
        sg.rows[0].kind = 1;
        doc.segs.push_back(std::move(sg));
    }
    // ③ 参数行：参数名 | 类型 | [参考|可空|数组] | [属性名 属性值] | 备注
    if (!(compact && sig.params.empty())) {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles.push_back(kHintRoleParam);
        sg.col_roles.push_back(kHintRoleType);
        std::vector<HintCell> h;
        std::vector<HintCell> r0;
        h.push_back(ht::cell("参数名"));
        h.push_back(ht::cell("类型"));
        for (int i = 0; i < flag_n; ++i) {
            h.push_back(ht::cell(flag_cols[static_cast<size_t>(i)].title));
            sg.col_roles.push_back(kHintRoleVar);
        }
        if (show_attr) {
            h.push_back(ht::cell("属性名"));
            h.push_back(ht::cell("属性值"));
            sg.col_roles.push_back(kHintRoleVar);
            sg.col_roles.push_back(kHintRoleText);
        }
        h.push_back(ht::cell("备注"));
        sg.col_roles.push_back(kHintRoleNote);
        sg.rows.push_back(ht::row(std::move(h)));
        sg.rows[0].kind = 1;
        if (sig.params.empty()) {
            std::vector<HintCell> rc;
            rc.push_back(ht::cell("—"));
            rc.push_back(ht::cell("—"));
            for (int i = 0; i < flag_n; ++i) rc.push_back(ht::cell(""));
            if (show_attr) { rc.push_back(ht::cell("")); rc.push_back(ht::cell("")); }
            rc.push_back(ht::cell("本命令没有参数"));
            sg.rows.push_back(ht::row(std::move(rc)));
        } else {
            for (const auto& p : sig.params) {
                const bool by_ref = p.flags.find("参考") != std::string::npos;
                const bool is_arr = p.flags.find("数组") != std::string::npos;
                const bool opt = p.optional || p.flags.find("可空") != std::string::npos;
                std::string note = p.remark;
                if (!compact && !note.empty() && !detail::ends_with_sentence_punct(note)) note += "。";
                const auto p_pairs = attr_pairs_of(p.attrs, p.attr_name, p.attr_value);
                std::vector<HintCell> rc;
                rc.push_back(ht::cell(p.name.empty() ? "—" : p.name));
                rc.push_back(ht::cell(p.type_name.empty() ? "—" : p.type_name));
                for (int i = 0; i < flag_n; ++i) {
                    const int which = flag_cols[static_cast<size_t>(i)].which;
                    const bool on = which == 0 ? by_ref : which == 1 ? opt : which == 2 ? is_arr : false;
                    rc.push_back(ht::cell(on ? "√" : ""));
                }
                if (show_attr) {
                    rc.push_back(ht::cell(p_pairs.empty() ? "" : p_pairs[0].first));
                    rc.push_back(ht::cell(p_pairs.empty() ? "" : p_pairs[0].second));
                }
                rc.push_back(ht::cell(note.empty() ? "—" : note));
                sg.rows.push_back(ht::row(std::move(rc)));
                for (size_t ai = 1; ai < p_pairs.size(); ++ai) {
                    std::vector<HintCell> rc2;
                    rc2.push_back(ht::cell(""));
                    rc2.push_back(ht::cell(""));
                    for (int i = 0; i < flag_n; ++i) rc2.push_back(ht::cell(""));
                    if (show_attr) {
                        rc2.push_back(ht::cell(p_pairs[ai].first));
                        rc2.push_back(ht::cell(p_pairs[ai].second));
                    }
                    rc2.push_back(ht::cell(""));
                    sg.rows.push_back(ht::row(std::move(rc2)));
                }
            }
        }
        doc.segs.push_back(std::move(sg));
    }
    return doc;
}

} // namespace easycore_ide::core
