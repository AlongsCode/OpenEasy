#include "ide_hint_table_internal.hpp"

#include <cstring>
#include <utility>

namespace easycore_ide::hint_detail {

// ---------------- 文本工具 ----------------
std::string ht_trim(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && (static_cast<unsigned char>(sv[b]) <= 0x20u)) ++b;
    while (e > b && (static_cast<unsigned char>(sv[e - 1]) <= 0x20u)) --e;
    return std::string(sv.substr(b, e - b));
}

bool ht_starts(const std::string& s, const char* p) {
    const size_t n = std::strlen(p);
    return s.size() >= n && s.compare(0, n, p) == 0;
}

bool ht_ends(const std::string& s, const char* p) {
    const size_t n = std::strlen(p);
    return s.size() >= n && s.compare(s.size() - n, n, p) == 0;
}

// 从开引号之后取到闭引号：返回内容，out_end 为闭引号之后位置
std::string ht_quoted(const std::string& s, size_t from, size_t* out_end) {
    const size_t e = s.find("”", from);
    if (e == std::string::npos) {
        if (out_end) *out_end = s.size();
        return s.substr(from);
    }
    if (out_end) *out_end = e + std::strlen("”");
    return s.substr(from, e - from);
}

namespace {
const char* const kHintLabels[] = {
    "调用格式", "数据类型名称", "英文名称", "名称", "类型", "操作系统需求",
    "支持库名称及版本", "所支持语言", "数字签名 (GUID)", "支持库文件名", "事件名称",
    "作者姓名", "邮政编码", "通信地址", "电话号码", "QQ号码", "电子信箱",
    "主页地址", "其它信息", "说明",
};
} // namespace

// 若 pos 处是已知标签且紧跟全角冒号，返回标签文本与“：”之后的位置
const char* ht_label_at(const std::string& s, size_t pos, size_t* out_colon_end) {
    for (const char* lbl : kHintLabels) {
        const size_t n = std::strlen(lbl);
        if (s.compare(pos, n, lbl) != 0) continue;
        size_t c = pos + n;
        while (c < s.size() && (s[c] == ' ' || s[c] == '\t')) ++c;
        if (c < s.size() && s.compare(c, 3, "：") == 0) {
            if (out_colon_end) *out_colon_end = c + 3;
            return lbl;
        }
    }
    return nullptr;
}

// 在 from 之后寻找「空白 + 已知标签：」的起点（用于一行多个“标签：值”）
size_t ht_find_next_label(const std::string& s, size_t from) {
    size_t i = from;
    while (i < s.size()) {
        if (s[i] == ' ' || s[i] == '\t') {
            size_t j = i;
            while (j < s.size() && (s[j] == ' ' || s[j] == '\t')) ++j;
            if (j - i >= 2 && j < s.size() && ht_label_at(s, j, nullptr)) return j;
            i = j;
        } else {
            ++i;
        }
    }
    return std::string::npos;
}

// ---------------- 解析 ----------------
// 提示文本由 core::format_lib_* 生成，格式固定；这里按文档种类还原成与原版结构一致的表格：
//   命令/方法：三段四列（子程序段 / 英文名·系统需求·命令所属 / 参数段）
//   常量：五列（常量名 / 类型 / 值 / 英文名 / 备注）
//   成员属性/结构成员/枚举常量值：五列（成员名称 / 类型 / 所属组件 / 英文名称 / 备注）
//   事件：五列 + 事件参数子行
//   数据类型：摘要段 + 成员段 + 组件事件段（带参数展开）+ 成员命令段
//   支持库根：两列（项目 / 内容）
// 其余不认识的文本回退到通用「标签：值」解析，再不行整行正文保留。

HintLines ht_split_lines(const std::string& text) {
    HintLines out;
    std::string cur;
    for (size_t i = 0; i <= text.size(); ++i) {
        const char ch = i < text.size() ? text[i] : '\n';
        if (ch == '\n') {
            if (!cur.empty() && cur.back() == '\r') cur.pop_back();
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(ch);
        }
    }
    return out;
}

HintCell hc(std::string t, int span, int32_t role) {
    HintCell c;
    c.text = std::move(t);
    c.span = span;
    c.role = role;
    return c;
}

HintRow hhead(std::vector<HintCell> cells) {
    HintRow r;
    r.kind = 1;
    r.cells = std::move(cells);
    return r;
}

HintRow hrow(std::vector<HintCell> cells, int kind) {
    HintRow r;
    r.kind = kind;
    r.cells = std::move(cells);
    return r;
}

// 以 open 引号（“）之后为起点取到闭引号（”）
bool ht_q(const std::string& s, const char* key, std::string* out) {
    const size_t k = s.find(key);
    if (k == std::string::npos) return false;
    const size_t q = s.find("“", k + std::strlen(key));
    if (q == std::string::npos) return false;
    size_t end = 0;
    const std::string v = ht_quoted(s, q + std::strlen("“"), &end);
    if (out) *out = v;
    return true;
}

bool ht_q_end(const std::string& s, const char* key, std::string* out, size_t* out_end) {
    const size_t k = s.find(key);
    if (k == std::string::npos) return false;
    const size_t q = s.find("“", k + std::strlen(key));
    if (q == std::string::npos) return false;
    size_t end = 0;
    const std::string v = ht_quoted(s, q + std::strlen("“"), &end);
    if (out) *out = v;
    if (out_end) *out_end = end;
    return true;
}

// 去掉类型串尾部的「（int）」英文标注
std::string ht_strip_en(std::string t) {
    if (ht_ends(t, "）")) {
        const size_t p = t.rfind("（");
        if (p != std::string::npos) {
            const std::string inner = t.substr(p + std::strlen("（"), t.size() - p - std::strlen("（") - std::strlen("）"));
            bool ascii = !inner.empty();
            for (unsigned char c : inner) {
                if (c >= 0x80u) { ascii = false; break; }
            }
            if (ascii) t.erase(p);
        }
    }
    return t;
}

// 解析「参数<N>的名称为“X”，类型为“Y”，[可以被省略]，[只可提供变量]。说明。」
bool ht_parse_param_line(const std::string& L, HtParam* p) {
    if (!(ht_starts(L, "参数<") || ht_starts(L, "事件参数<"))) return false;
    std::string name;
    size_t nend = 0;
    if (!ht_q_end(L, "的名称为", &name, &nend)) return false;
    p->name = name;
    ht_q(L, "类型为", &p->type);
    p->type = ht_strip_en(p->type);
    if (L.find("传址") != std::string::npos) p->type += "（传址）";
    // 类型子句之后到第一个句号 = 修饰子句，其后为说明
    const size_t cut = L.find("。", nend);
    std::string left = (cut == std::string::npos) ? L.substr(nend) : L.substr(nend, cut - nend);
    p->opt = left.find("可以被省略") != std::string::npos;
    if (cut != std::string::npos) p->note = ht_trim(L.substr(cut + std::strlen("。")));
    return true;
}

// 取「类型为“X”」之后（跳过紧随的逗号/句号）的备注文字
std::string ht_after_type_clause(const std::string& s) {
    const size_t tp = s.find("类型为“");
    if (tp == std::string::npos) return std::string{};
    const size_t e = s.find("”", tp);
    if (e == std::string::npos) return std::string{};
    size_t p = e + std::strlen("”");
    if (p < s.size() && s.compare(p, 3, "，") == 0) p += 3;
    else if (p < s.size() && s.compare(p, 3, "。") == 0) p += 3;
    return ht_trim(s.substr(p));
}

// 去掉注释文字里的「类型为“X”」子句
std::string ht_strip_type_clause(std::string s) {
    const size_t tp = s.find("类型为“");
    if (tp == std::string::npos) return s;
    const size_t e = s.find("”", tp);
    if (e == std::string::npos) return s;
    size_t after = e + std::strlen("”");
    if (after < s.size() && s.compare(after, 3, "，") == 0) after += 3;
    else if (after < s.size() && s.compare(after, 3, "。") == 0) after += 3;
    size_t before = tp;
    if (before >= 3 && s.compare(before - 3, 3, "，") == 0) before -= 3;
    return ht_trim(s.substr(0, before) + s.substr(after));
}

// ---- 命令 / 方法：三段四列 ----
bool ht_parse_command_doc(const HintLines& lines, HintTableDoc& doc) {
    std::string call, english, os_text, desc;
    std::vector<HtParam> params;
    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (L.empty()) continue;
        if (ht_starts(L, "调用格式：")) { call = L; continue; }
        if (ht_starts(L, "英文名称：")) { english = ht_trim(L.substr(std::strlen("英文名称："))); continue; }
        if (ht_starts(L, "操作系统需求：")) { os_text = ht_trim(L.substr(std::strlen("操作系统需求："))); continue; }
        if (ht_starts(L, "参数<")) {
            HtParam p;
            if (ht_parse_param_line(L, &p)) params.push_back(std::move(p));
            continue;
        }
        if (L == "本命令已经被隐藏。" || ht_starts(L, "注意：本命令在其现行所在的支持库中不被支持") ||
            ht_starts(L, "本命令仅在易程序的调试版本中被执行")) {
            desc = desc.empty() ? L : desc + " " + L;
            continue;
        }
        if (L == "本命令为初级命令。" || L == "本命令为中级命令。" || L == "本命令为高级命令。" ||
            L == "本命令为初级对象成员命令。" || L == "本命令为中级对象成员命令。" ||
            L == "本命令为高级对象成员命令。") {
            if (desc.empty()) desc = L;
            continue;
        }
        desc = desc.empty() ? L : desc + L;
    }
    if (call.empty()) return false;

    // 调用格式： 〈ret〉 [对象．]name （args） - lib->cat
    std::string ret = "无返回值";
    const size_t lb = call.find("〈");
    const size_t rb = call.find("〉");
    if (lb != std::string::npos && rb != std::string::npos && rb > lb) {
        ret = call.substr(lb + std::strlen("〈"), rb - (lb + std::strlen("〈")));
    }
    std::string owner;
    std::string head_part = call;
    const size_t dash = call.rfind("） - ");
    if (dash != std::string::npos) {
        owner = ht_trim(call.substr(dash + std::strlen("） - ")));
        head_part = call.substr(0, dash);
    }
    size_t nm = (rb != std::string::npos) ? rb + std::strlen("〉") : 0;
    while (nm < head_part.size() && head_part[nm] == ' ') ++nm;
    const size_t paren = head_part.find("（", nm);
    std::string name = ht_trim(head_part.substr(nm, paren == std::string::npos ? std::string::npos : paren - nm));
    bool is_member = false;
    for (const char* pref : {"对象．", "对象."}) {
        const size_t pl = std::strlen(pref);
        if (name.rfind(pref, 0) == 0) { is_member = true; name = name.substr(pl); break; }
    }

    const std::vector<float> w = {0.28f, 0.16f, 0.08f, 0.48f};
    // ① 子程序段
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleCmd, kHintRoleRet, kHintRoleNote, kHintRoleNote};
        sg.rows.push_back(hhead({hc("子程序名"), hc("返回值类型"), hc("备注", 2)}));
        sg.rows.push_back(hrow({hc(is_member ? ("对象." + name) : name), hc(ret),
                                hc(desc.empty() ? "—" : desc, 2)}));
        doc.segs.push_back(std::move(sg));
    }
    // ② 英文名称 / 系统需求 / 命令所属
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleText, kHintRoleText, kHintRoleVar, kHintRoleText};
        sg.rows.push_back(hhead({hc("英文名称"), hc("系统需求"), hc("命令所属", 2)}));
        sg.rows.push_back(hrow({hc(english.empty() ? "—" : english),
                                hc(os_text.empty() ? "Windows" : os_text),
                                hc(owner.empty() ? "—" : owner, 2)}));
        doc.segs.push_back(std::move(sg));
    }
    // ③ 参数段
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleParam, kHintRoleType, kHintRoleVar, kHintRoleNote};
        sg.rows.push_back(hhead({hc("参数名"), hc("类型"), hc("可空"), hc("备注")}));
        if (params.empty()) {
            sg.rows.push_back(hrow({hc("—"), hc("—"), hc(""), hc("本命令没有参数")}));
        } else {
            for (const auto& p : params) {
                sg.rows.push_back(hrow({hc(p.name), hc(p.type.empty() ? "—" : p.type),
                                        hc(p.opt ? "√" : ""), hc(p.note.empty() ? "—" : p.note)}));
            }
        }
        doc.segs.push_back(std::move(sg));
    }
    return true;
}

// ---- 常量：五列 ----
bool ht_parse_constant_doc(const HintLines& lines, HintTableDoc& doc) {
    std::string name, english, type, value, explain;
    bool has_type = false;
    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (L.empty()) continue;
        if (ht_starts(L, "名称：")) {
            std::string rest = L.substr(std::strlen("名称："));
            const size_t en = rest.find("英文名称：");
            if (en != std::string::npos) {
                english = ht_trim(rest.substr(en + std::strlen("英文名称：")));
                rest = rest.substr(0, en);
            }
            name = ht_trim(rest);
            continue;
        }
        if (ht_starts(L, "英文名称：")) { english = ht_trim(L.substr(std::strlen("英文名称："))); continue; }
        if (ht_starts(L, "类型：")) {
            has_type = true;
            std::string rest = L.substr(std::strlen("类型："));
            const size_t vp = rest.find("值：");
            if (vp != std::string::npos) {
                value = ht_trim(rest.substr(vp + std::strlen("值：")));
                rest = rest.substr(0, vp);
            }
            type = ht_trim(rest);
            continue;
        }
        explain = explain.empty() ? L : (explain + L);
    }
    if (name.empty() || !has_type) return false;

    HintSeg sg;
    sg.weights = {0.16f, 0.10f, 0.14f, 0.14f, 0.46f};
    sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleParam, kHintRoleText, kHintRoleNote};
    sg.rows.push_back(hhead({hc("常量名"), hc("类型"), hc("值"), hc("英文名"),
                             hc("备注")}));
    sg.rows.push_back(hrow({hc(name), hc(type.empty() ? "—" : type), hc(value.empty() ? "—" : value),
                            hc(english.empty() ? "—" : english), hc(explain.empty() ? "—" : explain)}));
    doc.segs.push_back(std::move(sg));
    return true;
}

// ---- 成员属性 / 结构成员 / 枚举常量值：五列 ----
bool ht_parse_property_doc(const HintLines& lines, HintTableDoc& doc) {
    std::string first;
    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (!L.empty()) { first = L; break; }
    }
    if (first.empty()) return false;
    const size_t q1 = first.find("“");
    if (q1 == std::string::npos) return false;
    size_t qend = 0;
    const std::string name = ht_quoted(first, q1 + std::strlen("“"), &qend);
    if (name.empty()) return false;

    std::string owner, english, type;
    for (const char* key : {"所在数据类型为", "所处集合数据类型为"}) {
        if (ht_q(first, key, &owner)) break;
    }
    ht_q(first, "英文名称为", &english);
    if (!ht_q(first, "，类型为", &type)) ht_q(first, "类型为", &type);
    type = ht_strip_en(type);
    const bool is_enum_el = ht_starts(first, "枚举常量值“");
    std::string value_note;
    if (is_enum_el) {
        const size_t vp = first.find("值为");
        if (vp != std::string::npos) {
            size_t p = vp + std::strlen("值为");
            std::string num;
            while (p < first.size() && first[p] >= '0' && first[p] <= '9') num.push_back(first[p++]);
            if (!num.empty()) value_note = "值为 " + num;
        }
    } else {
        const size_t ap = first.find("数组维数定义为：");
        if (ap != std::string::npos) {
            size_t p = ap + std::strlen("数组维数定义为：");
            size_t e = first.find("，", p);
            value_note = "数组维数：" + first.substr(p, e == std::string::npos ? std::string::npos : e - p);
        }
        const size_t dp = first.find("默认值为");
        if (dp != std::string::npos) {
            size_t p = dp + std::strlen("默认值为");
            size_t e = first.find_first_of("，。", p);
            const std::string dv = first.substr(p, e == std::string::npos ? std::string::npos : e - p);
            if (!value_note.empty()) value_note += "；";
            value_note += "默认值 " + dv;
        }
    }
    std::string tail;
    bool after_first = false;
    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (L.empty()) continue;
        if (!after_first && L == first) { after_first = true; continue; }
        tail = tail.empty() ? L : (tail + " " + L);
    }
    std::string note = value_note;
    if (!tail.empty()) {
        if (!note.empty() && !ht_ends(note, "。")) note += "。";
        note += tail;
    }

    HintSeg sg;
    sg.weights = {0.17f, 0.13f, 0.13f, 0.17f, 0.40f};
    sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleVar, kHintRoleText, kHintRoleNote};
    sg.rows.push_back(hhead({hc("成员名称"), hc("类型"), hc("所属组件"), hc("英文名称"),
                             hc("备注")}));
    sg.rows.push_back(hrow({hc(name), hc(type.empty() ? "—" : type), hc(owner.empty() ? "—" : owner),
                            hc(english.empty() ? "—" : english), hc(note.empty() ? "—" : note)}));
    doc.segs.push_back(std::move(sg));
    return true;
}

// ---- 事件：五列 + 参数子行 ----
bool ht_parse_event_doc(const HintLines& lines, HintTableDoc& doc) {
    std::string first;
    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (!L.empty()) { first = L; break; }
    }
    if (!ht_starts(first, "事件名称：")) return false;
    const std::string name = ht_trim(first.substr(std::strlen("事件名称：")));
    std::string desc, ret;
    bool ret_needed = true;
    std::vector<HtParam> params;
    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (L.empty() || L == first) continue;
        if (ht_starts(L, "此事件的用户处理子程序不需要返回数据")) { ret_needed = false; continue; }
        if (ht_starts(L, "此事件的用户处理子程序所需返回数据的类型为")) {
            std::string rt;
            if (ht_q(L, "类型为", &rt)) ret = ht_strip_en(rt);
            continue;
        }
        if (ht_starts(L, "事件参数<")) {
            HtParam p;
            if (ht_parse_param_line(L, &p)) params.push_back(std::move(p));
            continue;
        }
        desc = desc.empty() ? L : (desc + L);
    }
    (void)ret_needed;

    HintSeg sg;
    sg.weights = {0.17f, 0.13f, 0.13f, 0.17f, 0.40f};
    sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleVar, kHintRoleText, kHintRoleNote};
    sg.rows.push_back(hhead({hc("事件名称"), hc("类型"), hc("所属组件"), hc("英文名称"),
                             hc("备注")}));
    sg.rows.push_back(hrow({hc(name), hc(ret.empty() ? "—" : ret), hc("—"), hc("—"),
                            hc(desc.empty() ? "—" : desc)}));
    for (const auto& p : params) {
        sg.rows.push_back(hrow({hc("　" + p.name), hc(p.type.empty() ? "—" : p.type),
                                hc("—"), hc("—"), hc(p.note.empty() ? "—" : p.note)}));
    }
    doc.segs.push_back(std::move(sg));
    return true;
}

// ---- 支持库根节点：两列（项目 / 内容） ----
bool ht_parse_root_doc(const HintLines& lines, HintTableDoc& doc) {
    std::string first;
    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (!L.empty()) { first = L; break; }
    }
    if (!ht_starts(first, "支持库名称及版本：")) return false;

    HintSeg sg;
    sg.weights = {0.24f, 0.76f};
    sg.col_roles = {kHintRoleText, kHintRoleText};
    sg.rows.push_back(hhead({hc("项目", 1, kHintRoleCmd), hc("内容", 1, kHintRoleCmd)}));
    auto add = [&](const std::string& k, const std::string& v, int32_t role) {
        if (v.empty()) return;
        sg.rows.push_back(hrow({hc(k), hc(v, 1, role)}));
    };

    std::string name_part = ht_trim(first.substr(std::strlen("支持库名称及版本：")));
    // 形如「名称 （1.2版）」
    const size_t ver_open = name_part.rfind("（");
    if (ver_open != std::string::npos && ht_ends(name_part, "）") && ht_ends(name_part, "版）")) {
        const std::string ver = name_part.substr(ver_open + std::strlen("（"),
                                                 name_part.size() - ver_open - std::strlen("（") - std::strlen("）"));
        const std::string base = ht_trim(name_part.substr(0, ver_open));
        add("支持库名称", base, kHintRoleCmd);
        std::string vnum = ver;
        if (vnum.size() >= 3 && vnum.compare(vnum.size() - 3, 3, "版") == 0) vnum.erase(vnum.size() - 3);
        add("版本", vnum, kHintRoleText);
    } else {
        add("支持库名称", name_part, kHintRoleCmd);
    }

    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (L.empty() || L == first) continue;
        if (ht_starts(L, "-----") && ht_ends(L, "-----")) {
            HintRow r;
            r.kind = 3;
            r.role = kHintRoleCmd;
            r.cells = {hc(L, 2, kHintRoleCmd)};
            sg.rows.push_back(std::move(r));
            continue;
        }
        if (ht_starts(L, "所支持语言：")) { add("所支持语言", ht_trim(L.substr(std::strlen("所支持语言："))), kHintRoleText); continue; }
        if (ht_starts(L, "操作系统需求：")) { add("操作系统需求", ht_trim(L.substr(std::strlen("操作系统需求："))), kHintRoleNote); continue; }
        if (ht_starts(L, "数字签名 (GUID)：")) { add("数字签名 (GUID)", ht_trim(L.substr(std::strlen("数字签名 (GUID)："))), kHintRoleText); continue; }
        if (ht_starts(L, "支持库文件名：")) { add("支持库文件名", ht_trim(L.substr(std::strlen("支持库文件名："))), kHintRoleText); continue; }
        if (ht_starts(L, "本库为")) {
            add("库类型与统计", L, kHintRoleVar);
            continue;
        }
        // 作者信息等「标签：值」行
        size_t val_start = 0;
        const char* lbl = ht_label_at(L, 0, &val_start);
        if (lbl && val_start > 0 && val_start <= L.size()) {
            add(lbl, ht_trim(L.substr(val_start)), kHintRoleText);
            continue;
        }
        add("说明", L, kHintRoleNote);
    }
    doc.segs.push_back(std::move(sg));
    return true;
}

} // namespace easycore_ide::hint_detail
