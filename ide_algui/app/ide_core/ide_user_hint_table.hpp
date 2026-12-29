#pragma once

// 提示面板「表格文档」构建器（工程自定义符号）：参数 / 局部变量 / 程序集变量 / 全局变量 /
// 数据类型成员 / 工程常量 / 自定义数据类型。数据全部来自真实解析结果（Variable / LiveVarDecl /
// ResourceConstant / DataType），列按真实数据动态出现；绘制由 app/ide_hint_table.cpp 跨平台完成。

#include "ide_lib_hint_table.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

namespace ut {

inline bool flags_has(std::string_view flags, std::string_view tok) {
    return !tok.empty() && flags.find(tok) != std::string_view::npos;
}

} // namespace ut

/// 变量类符号（参数/局部/程序集变量/全局变量/数据类型成员）通用信息。
struct UserVarInfo {
    std::string name;
    std::string type_text;
    std::string remark;
    std::string attr_name;
    std::string attr_value;
    std::vector<std::pair<std::string, std::string>> attrs; // 多条属性（声明行 + .属性 续行）
    std::string tag;         // 种类：子程序参数 / 局部变量 / 程序集变量 / 全局变量 / 数据类型成员
    std::string owner_label; // 所属：子程序: xxx / 所属程序集: xxx / 工程全局作用域
    bool is_static = false;
    bool is_public = false;
    bool is_ref = false;
    bool is_optional = false;
    bool is_array = false;
    bool is_byref = false;
};

/// 工程常量 / 工程资源。
struct UserConstInfo {
    std::string name;
    std::string value;
    std::string type_name; // 文本型 / 数值型 / 逻辑型 / 日期时间型 / 字节集，可空（自动推断）
    std::string remark;
    std::string tag; // 工程常量 / 工程资源
    bool is_public = false;
    bool is_long_text = false; // 长文本常量：提示表格不绘制「值」列
    std::string length_text; // 长文本长度（常量值列提示显示「长度」列）
};

struct UserTypeMember {
    std::string name;
    std::string type_text;
    std::string remark;
    bool is_array = false;
};

/// 自定义数据类型。
struct UserTypeInfo {
    std::string name;
    std::string remark;
    std::string tag; // 自定义数据类型
    bool is_public = false;
    std::vector<UserTypeMember> members;
};

inline HintTableDoc build_user_var_table(const UserVarInfo& v) {
    HintTableDoc doc;
    HintSeg sg;
    std::vector<HintCell> head_cells, data_cells;
    std::vector<int32_t> roles;
    std::vector<float> weights;

    auto push_col = [&](const char* h, std::string val, int32_t hrole, int32_t vrole, float w) {
        head_cells.push_back(ht::cell(h, 1, hrole));
        data_cells.push_back(ht::cell(std::move(val), 1, vrole));
        roles.push_back(vrole);
        weights.push_back(w);
    };

    push_col("变量名", v.name.empty() ? "—" : v.name, kHintRoleCmd, kHintRoleCmd, 0.20f);
    push_col("类型", v.type_text.empty() ? "—" : v.type_text, kHintRoleCmd, kHintRoleType, 0.16f);

    auto push_flag = [&](const char* h, bool on, float w) {
        if (!on) return;
        push_col(h, "√", kHintRoleCmd, kHintRoleVar, w);
    };
    push_flag("静态", v.is_static, 0.08f);
    push_flag("公开", v.is_public, 0.08f);
    push_flag("参考", v.is_ref, 0.08f);
    push_flag("可空", v.is_optional, 0.08f);
    push_flag("数组", v.is_array, 0.08f);
    push_flag("传址", v.is_byref, 0.08f);

    std::vector<std::pair<std::string, std::string>> pairs;
    for (const auto& pr : v.attrs) {
        if (!pr.first.empty() || !pr.second.empty()) pairs.push_back(pr);
    }
    if (pairs.empty() && (!v.attr_name.empty() || !v.attr_value.empty())) pairs.push_back({v.attr_name, v.attr_value});
    int attr_col_idx = -1;
    if (!pairs.empty()) {
        attr_col_idx = static_cast<int>(head_cells.size());
        push_col("属性名", pairs[0].first.empty() ? "—" : pairs[0].first, kHintRoleCmd, kHintRoleText, 0.14f);
        push_col("属性值", pairs[0].second.empty() ? "—" : pairs[0].second, kHintRoleCmd, kHintRoleText, 0.14f);
    }
    push_col("备注", v.remark.empty() ? "—" : v.remark, kHintRoleCmd, kHintRoleNote, 0.34f);

    doc.fixed_cols = static_cast<int>(head_cells.size()) - 1;
    const std::vector<float> colw = weights;
    const int ncols = static_cast<int>(colw.size());
    sg.weights = colw;
    sg.col_roles = roles;
    sg.rows.push_back(ht::row(std::move(head_cells), 1));
    sg.rows.push_back(ht::row(std::move(data_cells), 0));
    // 第 2+ 条属性：同表续行（只填属性名/属性值列）
    for (size_t ai = 1; attr_col_idx >= 0 && ai < pairs.size(); ++ai) {
        std::vector<HintCell> rc(static_cast<size_t>(ncols), ht::cell(""));
        rc[static_cast<size_t>(attr_col_idx)] = ht::cell(pairs[ai].first);
        rc[static_cast<size_t>(attr_col_idx + 1)] = ht::cell(pairs[ai].second);
        sg.rows.push_back(ht::row(std::move(rc), 0));
    }
    doc.segs.push_back(std::move(sg));

    // 来源段与主表同构（同列宽）：第一列与「变量名」列对齐，值格跨到末列，与备注列右边界对齐
    HintSeg ctx;
    ctx.weights = colw;
    ctx.col_roles.resize(static_cast<size_t>(ncols), kHintRoleText);
    ctx.col_roles[0] = kHintRoleCmd;
    const int vspan = ncols > 1 ? ncols - 1 : 1;
    if (!v.tag.empty()) {
        ctx.rows.push_back(ht::row({ht::cell("类型", 1, kHintRoleCmd), ht::cell(v.tag, vspan, kHintRoleText)}, 0));
    }
    if (!v.owner_label.empty()) {
        ctx.rows.push_back(ht::row({ht::cell("来源", 1, kHintRoleCmd), ht::cell(v.owner_label, vspan, kHintRoleText)}, 0));
    }
    if (!ctx.rows.empty()) doc.segs.push_back(std::move(ctx));
    return doc;
}

inline HintTableDoc build_user_constant_table(const UserConstInfo& c) {
    HintTableDoc doc;
    const bool long_text = c.is_long_text;
    std::string type = c.type_name;
    if (long_text) {
        type = "文本型";
    } else if (type.empty()) {
        const std::string v = c.value;
        const bool quoted = v.size() >= 2 && ((v.starts_with("“") && v.find("”") != std::string::npos) ||
                                              (v.front() == '"' && v.back() == '"'));
        if (quoted) type = "文本型";
        else if (v == "真" || v == "假") type = "逻辑型";
        else if (!v.empty() && v.front() == '[') type = "日期时间型";
        else type = "数值型";
    }

    HintSeg sg;
    std::vector<HintCell> head_cells, data_cells;
    std::vector<int32_t> roles;
    std::vector<float> weights;
    auto push_col = [&](const char* h, std::string val, int32_t vrole, float w) {
        head_cells.push_back(ht::cell(h, 1, kHintRoleCmd));
        data_cells.push_back(ht::cell(std::move(val), 1, vrole));
        roles.push_back(vrole);
        weights.push_back(w);
    };
    const bool has_len = !c.length_text.empty();
    if (long_text) {
        push_col("常量名", c.name.empty() ? "—" : c.name, kHintRoleCmd, has_len ? 0.18f : 0.22f);
        push_col("类型", type.empty() ? "—" : type, kHintRoleType, has_len ? 0.12f : 0.14f);
        if (has_len) push_col("长度", c.length_text, kHintRoleText, 0.20f);
        push_col("公开", c.is_public ? "√" : "—", kHintRoleVar, has_len ? 0.10f : 0.12f);
        push_col("备注", c.remark.empty() ? "—" : c.remark, kHintRoleNote, has_len ? 0.40f : 0.52f);
    } else {
        push_col("常量名", c.name.empty() ? "—" : c.name, kHintRoleCmd, has_len ? 0.12f : 0.16f);
        push_col("类型", type.empty() ? "—" : type, kHintRoleType, has_len ? 0.10f : 0.12f);
        push_col("值", c.value.empty() ? "—" : c.value, kHintRoleText, has_len ? 0.26f : 0.28f);
        if (has_len) push_col("长度", c.length_text, kHintRoleText, 0.14f);
        push_col("公开", c.is_public ? "√" : "—", kHintRoleVar, has_len ? 0.08f : 0.10f);
        push_col("备注", c.remark.empty() ? "—" : c.remark, kHintRoleNote, has_len ? 0.30f : 0.34f);
    }

    doc.fixed_cols = static_cast<int>(head_cells.size()) - 1;
    const std::vector<float> colw = weights;
    const int ncols = static_cast<int>(colw.size());
    sg.weights = colw;
    sg.col_roles = roles;
    sg.rows.push_back(ht::row(std::move(head_cells), 1));
    sg.rows.push_back(ht::row(std::move(data_cells), 0));
    doc.segs.push_back(std::move(sg));

    if (!c.tag.empty()) {
        HintSeg ctx;
        ctx.weights = colw;
        ctx.col_roles.resize(static_cast<size_t>(ncols), kHintRoleText);
        ctx.col_roles[0] = kHintRoleCmd;
        ctx.rows.push_back(ht::row({ht::cell("类型", 1, kHintRoleCmd),
                                    ht::cell(c.tag, ncols > 1 ? ncols - 1 : 1, kHintRoleText)}, 0));
        doc.segs.push_back(std::move(ctx));
    }
    return doc;
}

/// 单条属性（声明行的属性名/属性值列，或 .属性 续行）：属性名 | 属性值。
inline HintTableDoc build_user_attr_table(const std::string& name, const std::string& value) {
    HintTableDoc doc;
    doc.fixed_cols = 1;
    HintSeg sg;
    sg.weights = {0.35f, 0.65f};
    sg.col_roles = {kHintRoleCmd, kHintRoleText};
    sg.rows.push_back(ht::head({ht::cell("属性名"), ht::cell("属性值")}));
    sg.rows.push_back(ht::row({ht::cell(name.empty() ? "—" : name),
                               ht::cell(value.empty() ? "—" : value)}));
    doc.segs.push_back(std::move(sg));
    return doc;
}

/// 窗口组件（窗体上的可视组件）：组件名 | 类型 | 所属窗口 | 备注。
inline HintTableDoc build_user_component_table(const std::string& name,
                                               const std::string& type_text,
                                               const std::string& owner_window,
                                               const std::string& remark) {
    HintTableDoc doc;
    doc.fixed_cols = 3;
    HintSeg sg;
    sg.weights = {0.22f, 0.18f, 0.20f, 0.40f};
    sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleVar, kHintRoleNote};
    sg.rows.push_back(ht::head({ht::cell("组件名"), ht::cell("类型"), ht::cell("所属窗口"),
                                ht::cell("备注")}));
    sg.rows.push_back(ht::row({ht::cell(name.empty() ? "—" : name),
                               ht::cell(type_text.empty() ? "—" : type_text),
                               ht::cell(owner_window.empty() ? "—" : owner_window),
                               ht::cell(remark.empty() ? "—" : remark)}));
    doc.segs.push_back(std::move(sg));
    return doc;
}

inline HintTableDoc build_user_datatype_table(const UserTypeInfo& t) {
    HintTableDoc doc;
    doc.fixed_cols = 3;
    const std::vector<float> w = {0.18f, 0.10f, 0.12f, 0.60f};
    size_t any_array = 0;
    for (const auto& m : t.members) any_array += m.is_array ? 1u : 0u;
    {
        // 摘要段：数据类型名 | 公开 | 成员数 | 备注
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleCmd, kHintRoleVar, kHintRoleText, kHintRoleNote};
        sg.rows.push_back(ht::head({ht::cell("数据类型名"), ht::cell("公开"), ht::cell("成员数"),
                                    ht::cell("备注")}));
        sg.rows.push_back(ht::row({ht::cell(t.name.empty() ? "—" : t.name),
                                   ht::cell(t.is_public ? "√" : ""),
                                   ht::cell(std::to_string(t.members.size())),
                                   ht::cell(t.remark.empty() ? "—" : t.remark)}));
        doc.segs.push_back(std::move(sg));
    }
    {
        // 成员段：成员名称 | 类型 | 数组 | 备注
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleParam, kHintRoleType, kHintRoleVar, kHintRoleNote};
        sg.rows.push_back(ht::head({ht::cell("成员名称"), ht::cell("类型"), ht::cell("数组"),
                                    ht::cell("备注")}));
        if (t.members.empty()) {
            sg.rows.push_back(ht::row({ht::cell("该数据类型暂无成员。", 4, kHintRoleText)}));
        } else {
            for (const auto& m : t.members) {
                sg.rows.push_back(ht::row({ht::cell(m.name.empty() ? "—" : m.name),
                                           ht::cell(m.type_text.empty() ? "—" : m.type_text),
                                           ht::cell(m.is_array ? "√" : ""),
                                           ht::cell(m.remark.empty() ? "—" : m.remark)}));
            }
        }
        doc.segs.push_back(std::move(sg));
    }
    return doc;
}

} // namespace easycore_ide::core
