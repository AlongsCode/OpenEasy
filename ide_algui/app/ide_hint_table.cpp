#include "ide_hint_table.hpp"
#include <algui/algui_desktop.h>
#include "../algui/extras/shared/window_services.h"

#include "ide_app.hpp"
#include "ide_core/ide_settings.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>

namespace easycore_ide {

namespace {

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

bool ht_find_quoted_after(const std::string& s, const char* key, std::string* out, size_t* out_end) {
    const size_t k = s.find(key);
    if (k == std::string::npos) return false;
    const size_t q = s.find("“", k + std::strlen(key));
    if (q == std::string::npos) return false;
    if (out) *out = ht_quoted(s, q + std::strlen("“"), out_end);
    else if (out_end) {
        (void)ht_quoted(s, q + std::strlen("“"), out_end);
    }
    return true;
}

const char* const kHintLabels[] = {
    "调用格式", "数据类型名称", "英文名称", "名称", "类型", "操作系统需求",
    "支持库名称及版本", "所支持语言", "数字签名 (GUID)", "支持库文件名", "事件名称",
    "作者姓名", "邮政编码", "通信地址", "电话号码", "QQ号码", "电子信箱",
    "主页地址", "其它信息", "说明",
};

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
// 提示文本由 core::format_lib_* 生成，格式固定；这里按文档种类还原成 epp 同构的表格：
//   命令/方法：三段四列（子程序段 / 英文名·系统需求·命令所属 / 参数段）
//   常量：五列（常量名 / 类型 / 值 / 英文名 / 备注）
//   成员属性/结构成员/枚举常量值：五列（成员名称 / 类型 / 所属组件 / 英文名称 / 备注）
//   事件：五列 + 事件参数子行
//   数据类型：摘要段 + 成员段 + 组件事件段（带参数展开）+ 成员命令段
//   支持库根：两列（项目 / 内容）
// 其余不认识的文本回退到通用「标签：值」解析，再不行整行正文保留。

using Lines = std::vector<std::string>;

Lines ht_split_lines(const std::string& text) {
    Lines out;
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

HintCell hc(std::string t, int span = 1, int32_t role = -1) {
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

HintRow hrow(std::vector<HintCell> cells, int kind = 0) {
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

struct HtParam {
    std::string name, type, note;
    bool opt = false;
};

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
bool ht_parse_command_doc(const Lines& lines, HintTableDoc& doc) {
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
bool ht_parse_constant_doc(const Lines& lines, HintTableDoc& doc) {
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
bool ht_parse_property_doc(const Lines& lines, HintTableDoc& doc) {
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
bool ht_parse_event_doc(const Lines& lines, HintTableDoc& doc) {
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

// ---- 数据类型：摘要段 + 成员段 + 组件事件段 + 成员命令段 ----
struct HtDtMember {
    std::string name, english, type, note;
    bool is_elem = false;
};

struct HtDtEvent {
    std::string name, desc, ret;
    std::vector<HtParam> params;
};

bool ht_parse_datatype_doc(const Lines& lines, HintTableDoc& doc) {
    std::string dt_name, dt_english, os_text, summary, explain;
    std::vector<HtDtMember> members;
    std::vector<HtDtEvent> events;
    bool in_events = false;
    HtDtEvent* cur_ev = nullptr;
    HtDtMember* cur_mem = nullptr;

    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (L.empty()) continue;
        if (ht_starts(L, "数据类型名称：")) {
            std::string rest = L.substr(std::strlen("数据类型名称："));
            const size_t en = rest.find("英文名称：");
            if (en != std::string::npos) {
                dt_english = ht_trim(rest.substr(en + std::strlen("英文名称：")));
                rest = rest.substr(0, en);
            }
            dt_name = ht_trim(rest);
            continue;
        }
        if (ht_starts(L, "操作系统需求：")) {
            os_text = ht_trim(L.substr(std::strlen("操作系统需求：")));
            continue;
        }
        if (ht_starts(L, "本数据类型为") || ht_starts(L, "注意：本数据类型")) {
            summary = L;
            continue;
        }
        if (L == "组件事件列表：") { in_events = true; cur_mem = nullptr; cur_ev = nullptr; continue; }

        if (in_events) {
            if (ht_starts(L, "事件 ") && ht_ends(L, "：")) {
                events.push_back(HtDtEvent{});
                cur_ev = &events.back();
                continue;
            }
            if (ht_starts(L, "事件名称：") && cur_ev) {
                cur_ev->name = ht_trim(L.substr(std::strlen("事件名称：")));
                continue;
            }
            if (cur_ev && ht_starts(L, "此事件的用户处理子程序不需要返回数据")) continue;
            if (cur_ev && ht_starts(L, "此事件的用户处理子程序所需返回数据的类型为")) {
                std::string rt;
                if (ht_q(L, "类型为", &rt)) cur_ev->ret = ht_strip_en(rt);
                continue;
            }
            if (cur_ev && ht_starts(L, "事件参数<")) {
                HtParam p;
                if (ht_parse_param_line(L, &p)) cur_ev->params.push_back(std::move(p));
                continue;
            }
            if (cur_ev) cur_ev->desc = cur_ev->desc.empty() ? L : (cur_ev->desc + L);
            continue;
        }

        if (ht_starts(L, "成员属性<") || ht_starts(L, "成员<") || ht_starts(L, "枚举常量值<")) {
            members.push_back(HtDtMember{});
            cur_mem = &members.back();
            cur_mem->is_elem = !ht_starts(L, "成员属性<");
            std::string nm, en, ty;
            ht_q(L, "的中文名称为", &nm);
            ht_q(L, "英文名称为", &en);
            ht_q(L, "类型为", &ty);
            cur_mem->name = nm;
            cur_mem->english = en;
            cur_mem->type = ht_strip_en(ty);
            if (cur_mem->is_elem) {
                if (ht_starts(L, "枚举常量值<")) {
                    const size_t vp = L.find("值为");
                    if (vp != std::string::npos) {
                        size_t p = vp + std::strlen("值为");
                        std::string num;
                        while (p < L.size() && L[p] >= '0' && L[p] <= '9') num.push_back(L[p++]);
                        if (!num.empty()) cur_mem->note = "值为 " + num;
                    }
                } else {
                    const size_t ap = L.find("数组维数定义为：");
                    if (ap != std::string::npos) {
                        size_t p = ap + std::strlen("数组维数定义为：");
                        size_t e = L.find("，", p);
                        cur_mem->note = "数组维数：" + L.substr(p, e == std::string::npos ? std::string::npos : e - p);
                    }
                }
            }
            continue;
        }

        if (cur_mem) {
            cur_mem->note = cur_mem->note.empty() ? L : (cur_mem->note + " " + L);
            continue;
        }
        // 摘要之后、成员之前的纯文本行 = 数据类型说明
        if (explain.empty() && L != summary && !ht_starts(L, "注意：")) explain = L;
    }
    if (dt_name.empty()) return false;

    const std::vector<float> w = {0.16f, 0.12f, 0.18f, 0.54f};
    // ① 摘要段
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleCmd, kHintRoleText, kHintRoleCmd, kHintRoleNote};
        sg.rows.push_back(hhead({hc("数据类型名称"), hc("操作系统需求"), hc("英文名称"),
                                 hc("备注")}));
        std::string note = summary;
        if (!explain.empty()) {
            if (!note.empty() && !ht_ends(note, "。")) note += "。";
            note += explain;
        }
        sg.rows.push_back(hrow({hc(dt_name), hc(os_text.empty() ? "Windows" : os_text),
                                hc(dt_english.empty() ? "—" : dt_english),
                                hc(note.empty() ? "—" : note)}, /*kind=*/3));
        doc.segs.push_back(std::move(sg));
    }
    // ② 属性/子成员段
    {
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleText, kHintRoleNote};
        sg.rows.push_back(hhead({hc("成员名称"), hc("类型"), hc("英文名称"),
                                 hc("备注")}));
        bool any = false;
        for (const auto& m : members) {
            if (m.is_elem) continue;
            any = true;
            sg.rows.push_back(hrow({hc(m.name), hc(m.type.empty() ? "—" : m.type),
                                    hc(m.english.empty() ? "—" : m.english),
                                    hc(m.note.empty() ? "—" : m.note)}));
        }
        for (const auto& m : members) {
            if (!m.is_elem) continue;
            any = true;
            sg.rows.push_back(hrow({hc(m.name), hc(m.type.empty() ? "—" : m.type),
                                    hc(m.english.empty() ? "—" : m.english),
                                    hc(m.note.empty() ? "—" : m.note)}));
        }
        if (any) doc.segs.push_back(std::move(sg));
    }
    // ③ 组件事件段
    for (const auto& ev : events) {
        if (ev.name.empty()) continue;
        const bool has_params = !ev.params.empty();
        HintSeg sg;
        sg.weights = w;
        sg.col_roles = {kHintRoleCmd, kHintRoleType, kHintRoleText, kHintRoleNote};
        sg.rows.push_back(hhead({hc("成员名称"), hc("类型"), hc("英文名称"),
                                 hc("备注")}));
        sg.rows.push_back(hrow({hc(ev.name), hc(ev.ret.empty() ? "—" : ev.ret), hc("—"),
                                hc(ev.desc.empty() ? "—" : ev.desc)}, has_params ? 3 : 0));
        doc.segs.push_back(std::move(sg));
        if (has_params) {
            HintSeg ps;
            ps.weights = {0.22f, 0.16f, 0.10f, 0.52f};
            ps.col_roles = {kHintRoleParam, kHintRoleType, kHintRoleVar, kHintRoleNote};
            ps.rows.push_back(hhead({hc("　事件参数"), hc("类型"), hc("可空"), hc("备注")}));
            for (const auto& p : ev.params) {
                ps.rows.push_back(hrow({hc("　　" + p.name), hc(p.type.empty() ? "—" : p.type),
                                        hc(p.opt ? "√" : ""), hc(p.note.empty() ? "—" : p.note)}));
            }
            doc.segs.push_back(std::move(ps));
        }
    }
    return true;
}

// ---- 支持库根节点：两列（项目 / 内容） ----
bool ht_parse_root_doc(const Lines& lines, HintTableDoc& doc) {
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

// ---- 通用兜底：标签行 / 参数块 / 成员块 / 纯文本 ----
struct HintParser {
    HintTableDoc doc;
    int open_kind = -1;

    HintSeg& open(int kind) {
        if (open_kind == kind && !doc.segs.empty()) return doc.segs.back();
        HintSeg sg;
        if (kind == 0) {
            sg.weights = {0.26f, 0.74f};
            sg.col_roles = {kHintRoleCmd, kHintRoleText};
        } else if (kind == 1) {
            sg.weights = {0.14f, 0.18f, 0.16f, 0.52f};
            sg.col_roles = {kHintRoleCmd, kHintRoleParam, kHintRoleType, kHintRoleText};
            sg.rows.push_back(hhead({hc("参数", 1, kHintRoleCmd), hc("名称", 1, kHintRoleParam),
                                     hc("类型", 1, kHintRoleType), hc("说明", 1, kHintRoleText)}));
        } else {
            sg.weights = {0.16f, 0.18f, 0.16f, 0.50f};
            sg.col_roles = {kHintRoleCmd, kHintRoleParam, kHintRoleType, kHintRoleText};
            sg.rows.push_back(hhead({hc("成员", 1, kHintRoleCmd), hc("名称", 1, kHintRoleParam),
                                     hc("类型", 1, kHintRoleType), hc("说明", 1, kHintRoleText)}));
        }
        doc.segs.push_back(std::move(sg));
        open_kind = kind;
        return doc.segs.back();
    }

    void add_pair(const std::string& label, const std::string& value, int32_t value_role, int kind) {
        auto& sg = open(0);
        sg.rows.push_back(hrow({hc(label, 1, kHintRoleCmd), hc(value, 1, value_role)}, kind));
    }

    void add_full(const std::string& text, int32_t role, int kind) {
        auto& sg = open(0);
        HintRow r;
        r.kind = kind;
        r.role = role;
        r.cells = {hc(text, static_cast<int>(std::max<size_t>(1, sg.weights.size())), role)};
        sg.rows.push_back(std::move(r));
    }

    void add_param_row(const std::string& tag, const std::string& name,
                       const std::string& type, const std::string& note) {
        auto& sg = open(1);
        sg.rows.push_back(hrow({hc(tag, 1, kHintRoleCmd), hc(name, 1, kHintRoleParam),
                                hc(type, 1, kHintRoleType), hc(note, 1, kHintRoleText)}));
    }

    void add_member_row(const std::string& tag, const std::string& name,
                        const std::string& type, const std::string& note) {
        auto& sg = open(2);
        sg.rows.push_back(hrow({hc(tag, 1, kHintRoleCmd), hc(name, 1, kHintRoleParam),
                                hc(type, 1, kHintRoleType), hc(note, 1, kHintRoleText)}));
    }
};

void ht_parse_generic_line(HintParser& p, const std::string& raw) {
    const std::string L = ht_trim(raw);
    if (L.empty()) return;

    if (ht_starts(L, "-----") && ht_ends(L, "-----")) {
        p.open_kind = -1;
        p.add_full(L, kHintRoleCmd, 3);
        return;
    }
    if ((ht_starts(L, "参数<") || ht_starts(L, "事件参数<")) &&
        L.find("的名称为“") != std::string::npos) {
        const size_t gt = L.find('>');
        if (gt == std::string::npos) { p.add_full(L, kHintRoleText, 0); return; }
        const std::string tag = L.substr(0, gt + 1);
        std::string name;
        size_t name_end = 0;
        (void)ht_q_end(L, "的名称为", &name, &name_end);
        size_t pos = name_end;
        if (pos < L.size() && L.compare(pos, 3, "，") == 0) pos += 3;
        else if (pos < L.size() && L.compare(pos, 3, "。") == 0) pos += 3;
        const std::string rest = pos < L.size() ? L.substr(pos) : std::string{};
        std::string type;
        ht_q(L, "类型为", &type);
        const std::string note = ht_strip_type_clause(rest);
        p.add_param_row(tag, name, type, note);
        return;
    }
    if ((ht_starts(L, "成员属性<") || ht_starts(L, "成员<") ||
         ht_starts(L, "枚举常量值<") || ht_starts(L, "子成员<")) &&
        L.find("的中文名称为“") != std::string::npos) {
        const size_t gt = L.find('>');
        if (gt == std::string::npos) { p.add_full(L, kHintRoleText, 0); return; }
        const std::string tag = L.substr(0, gt + 1);
        std::string name, english, type;
        ht_q(L, "的中文名称为", &name);
        ht_q(L, "英文名称为", &english);
        ht_q(L, "类型为", &type);
        std::string note = ht_after_type_clause(L);
        if (!english.empty()) {
            std::string en = "英文名：" + english;
            if (!note.empty()) en += "。" + note;
            note = std::move(en);
        }
        p.add_member_row(tag, name, type, note);
        return;
    }
    if (ht_starts(L, "组件事件列表")) { p.open_kind = -1; p.add_full(L, kHintRoleCmd, 3); return; }
    if (ht_starts(L, "事件 ") && ht_ends(L, "：") && L.size() <= 14) {
        p.open_kind = -1;
        p.add_full(L, kHintRoleCmd, 3);
        return;
    }

    size_t pos = 0;
    bool any = false;
    while (pos < L.size()) {
        while (pos < L.size() && (L[pos] == ' ' || L[pos] == '\t')) ++pos;
        if (pos >= L.size()) break;
        size_t val_start = 0;
        const char* lbl = ht_label_at(L, pos, &val_start);
        if (!lbl) break;
        const size_t next = ht_find_next_label(L, val_start);
        const std::string val = ht_trim(L.substr(val_start, next == std::string::npos ? std::string::npos : next - val_start));
        int32_t role = kHintRoleText;
        int kind = 0;
        if (std::strcmp(lbl, "调用格式") == 0) { kind = 1; role = kHintRoleText; }
        else if (std::strcmp(lbl, "数据类型名称") == 0) { kind = 1; role = kHintRoleType; }
        else if (std::strcmp(lbl, "名称") == 0 || std::strcmp(lbl, "事件名称") == 0) role = kHintRoleCmd;
        else if (std::strcmp(lbl, "类型") == 0) role = kHintRoleType;
        else if (std::strcmp(lbl, "操作系统需求") == 0) role = kHintRoleNote;
        p.add_pair(lbl, val, role, kind);
        any = true;
        if (next == std::string::npos) { pos = L.size(); break; }
        pos = next;
    }
    if (any) return;
    p.add_full(L, kHintRoleText, 0);
}

HintTableDoc ht_build_doc_from_lines(const Lines& lines) {
    HintTableDoc doc;
    std::string first;
    for (const auto& raw : lines) {
        const std::string L = ht_trim(raw);
        if (!L.empty()) { first = L; break; }
    }
    if (!first.empty()) {
        if (ht_starts(first, "调用格式：")) {
            if (ht_parse_command_doc(lines, doc)) return doc;
        } else if (ht_starts(first, "支持库名称及版本：")) {
            if (ht_parse_root_doc(lines, doc)) return doc;
        } else if (ht_starts(first, "数据类型名称：")) {
            if (ht_parse_datatype_doc(lines, doc)) return doc;
        } else if (ht_starts(first, "成员属性“") || ht_starts(first, "枚举常量值“") ||
                   ht_starts(first, "成员“")) {
            if (ht_parse_property_doc(lines, doc)) return doc;
        } else if (ht_starts(first, "事件名称：")) {
            if (ht_parse_event_doc(lines, doc)) return doc;
        } else if (ht_starts(first, "名称：")) {
            if (ht_parse_constant_doc(lines, doc)) return doc;
        }
    }
    HintParser p;
    for (const auto& raw : lines) ht_parse_generic_line(p, raw);
    return std::move(p.doc);
}

// ---------------- 绘制（AlGUI 跨平台画布） ----------------
constexpr float kHintPadX = 0.0f; // 表格从控件最左 0 位置开始绘制（与右侧留 1px 边线）
constexpr float kHintCellPadX = 6.0f;
constexpr float kHintCellPadY = 4.0f;
constexpr float kHintSegGap = 0.0f; // 段与段紧贴相连，不留间隙
constexpr float kHintScrollTrackW = 12.0f;
constexpr float kHintScrollHitW   = 15.0f;
constexpr float kHintScrollPadY   = 3.0f;

struct HintScrollGeo {
    bool  visible = false;
    float max_scroll = 0.0f;
    float track_y = 0.0f; // 控件局部坐标 Y
    float track_h = 0.0f;
    float thumb_y = 0.0f; // 控件局部坐标 Y
    float thumb_h = 0.0f;
};

HintScrollGeo ht_scroll_geo(const HintTableState& st, const alg_rect& b) {
    HintScrollGeo g{};
    if (st.content_h <= b.h + 0.5f || b.h <= 16.0f) return g;
    g.visible = true;
    g.max_scroll = std::max(1.0f, st.content_h - b.h);
    g.track_y = kHintScrollPadY;
    g.track_h = std::max(16.0f, b.h - 2.0f * kHintScrollPadY);
    g.thumb_h = std::clamp(g.track_h * (b.h / st.content_h), 24.0f, g.track_h);
    const float ratio = std::clamp(st.scroll / g.max_scroll, 0.0f, 1.0f);
    g.thumb_y = g.track_y + (g.track_h - g.thumb_h) * ratio;
    return g;
}

alg_color ht_hex_color(const std::string& hex, alg_color fallback) {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    if (!core::parse_ide_hex_color(hex, r, g, b, a)) return fallback;
    return alg_color{r, g, b, 255};
}

alg_color ht_light_theme_ink(alg_color c) {
    // 亮色主题下把默认的亮色文字压暗，保证可读
    return alg_color{static_cast<uint8_t>(c.r * 0.62f), static_cast<uint8_t>(c.g * 0.62f),
                     static_cast<uint8_t>(c.b * 0.68f), 255};
}

void ht_fill_seg(alg_canvas* cv, bool horiz, float x, float y, float len, float thick, alg_color c) {
    if (len <= 0.01f) return;
    alg_rect r = horiz ? alg_rect{x, y - thick * 0.5f, len, thick}
                       : alg_rect{x - thick * 0.5f, y, thick, len};
    alg_canvas_fill_rect(cv, &r, c);
}

void ht_draw_line(alg_canvas* cv, float x1, float y1, float x2, float y2,
                  alg_color c, float thick, int style) {
    const bool horiz = std::fabs(y2 - y1) < 0.01f;
    const float len = horiz ? std::fabs(x2 - x1) : std::fabs(y2 - y1);
    if (len <= 0.01f) return;
    const float x = std::min(x1, x2);
    const float y = std::min(y1, y2);
    if (style <= 0) {
        ht_fill_seg(cv, horiz, x, y, len, thick, c);
        return;
    }
    float pat[4] = {0, 0, 0, 0};
    int pn = 2;
    if (style == 1) { pat[0] = 6.0f; pat[1] = 4.0f; pn = 2; }        // 虚线
    else if (style == 2) { pat[0] = 1.5f; pat[1] = 3.0f; pn = 2; }   // 点线
    else { pat[0] = 8.0f; pat[1] = 3.0f; pat[2] = 1.5f; pat[3] = 3.0f; pn = 4; } // 点划线
    const float k = std::max(1.0f, thick);
    float pos = 0.0f;
    int idx = 0;
    int guard = 0;
    while (pos < len && guard++ < 20000) {
        const float end = std::min(len, pos + pat[idx % pn] * k);
        if ((idx % 2) == 0) {
            if (horiz) ht_fill_seg(cv, true, x + pos, y, end - pos, thick, c);
            else ht_fill_seg(cv, false, x, y + pos, end - pos, thick, c);
        }
        pos = end;
        ++idx;
    }
}

void ht_draw_cell_border(alg_canvas* cv, const alg_rect& r, alg_color c, float thick, int style) {
    ht_draw_line(cv, r.x, r.y, r.x + r.w, r.y, c, thick, style);
    ht_draw_line(cv, r.x, r.y + r.h, r.x + r.w, r.y + r.h, c, thick, style);
    ht_draw_line(cv, r.x, r.y, r.x, r.y + r.h, c, thick, style);
    ht_draw_line(cv, r.x + r.w, r.y, r.x + r.w, r.y + r.h, c, thick, style);
}

void ht_layout(HintTableState& st, alg_canvas* cv, alg_widget self, float width) {
    st.rows.clear();
    float y = 0.0f;
    const float usable = std::max(60.0f, width - kHintScrollTrackW - 1.0f);

    // 固定列宽：前 fixed_cols 列按内容（表头/名称/类型文字实测宽度）定宽，同构段各段同列等宽对齐；
    // 其余列再按权重分掉剩余宽度（原版易语言提示表格的做法）。
    const int fixed_n = st.doc.fixed_cols;
    const HintSeg* primary = st.doc.segs.empty() ? nullptr : &st.doc.segs[0];
    std::vector<float> fixed_w;
    if (fixed_n > 0 && primary && !primary->weights.empty()) {
        const size_t pcols = primary->weights.size();
        fixed_w.assign(pcols, 0.0f);
        for (size_t c = 0; c < pcols && static_cast<int>(c) < fixed_n; ++c) fixed_w[c] = 26.0f;
        for (const auto& sg : st.doc.segs) {
            if (sg.weights != primary->weights) continue;
            const int ncols = static_cast<int>(sg.weights.size());
            for (const auto& row : sg.rows) {
                if (row.kind == 4) continue;
                int col = 0;
                for (const auto& cell : row.cells) {
                    if (col >= ncols) break;
                    const int span = std::clamp(cell.span, 1, ncols - col);
                    if (span == 1 && col < fixed_n && !cell.text.empty()) {
                        const alg_size sz = alg_canvas_measure_text(cv, self, cell.text.c_str(), 4000.0f);
                        fixed_w[static_cast<size_t>(col)] = std::max(
                            fixed_w[static_cast<size_t>(col)], sz.w + 2.0f * kHintCellPadX + 3.0f);
                    }
                    col += span;
                }
            }
        }
        float sum_fixed = 0.0f;
        for (size_t c = 0; c < pcols && static_cast<int>(c) < fixed_n; ++c) sum_fixed += fixed_w[c];
        const float cap = usable * 0.62f; // 给末列留足空间
        if (sum_fixed > cap && sum_fixed > 1.0f) {
            const float k = cap / sum_fixed;
            for (size_t c = 0; c < pcols && static_cast<int>(c) < fixed_n; ++c) fixed_w[c] *= k;
        }
    }

    // 末列（备注列）自然宽度：按真实备注文字实测，备注短/为空时表格不铺满整行；超出面板宽度再按面板宽度换行
    float last_col_w = -1.0f; // <0 表示未启用（全部按权重铺满）
    float table_w = usable;
    if (fixed_n > 0 && primary && !primary->weights.empty()) {
        const int ncols_p = static_cast<int>(primary->weights.size());
        if (fixed_n < ncols_p) {
            float fixed_sum = 0.0f;
            for (int c = 0; c < fixed_n && c < static_cast<int>(fixed_w.size()); ++c) fixed_sum += fixed_w[static_cast<size_t>(c)];
            float natural = 0.0f;
            for (const auto& sg : st.doc.segs) {
                if (sg.weights != primary->weights) continue;
                for (const auto& row : sg.rows) {
                    if (row.kind == 1 || row.kind == 4 || row.cells.empty()) continue;
                    int startcol = 0;
                    for (size_t k = 0; k + 1 < row.cells.size(); ++k) {
                        startcol += std::max(1, row.cells[k].span);
                    }
                    if (startcol >= ncols_p) continue;
                    const HintCell& last = row.cells.back();
                    if (last.text.empty()) continue;
                    const alg_size sz = alg_canvas_measure_text(cv, self, last.text.c_str(), 4000.0f);
                    const float need = sz.w + 2.0f * kHintCellPadX + 3.0f;
                    float fixed_in = 0.0f;
                    for (int c = startcol; c < fixed_n && c < static_cast<int>(fixed_w.size()); ++c) {
                        fixed_in += fixed_w[static_cast<size_t>(c)];
                    }
                    natural = std::max(natural, need - fixed_in);
                }
            }
            const alg_size min_sz = alg_canvas_measure_text(cv, self, "备注", 4000.0f);
            const float min_last = min_sz.w + 2.0f * kHintCellPadX + 4.0f;
            natural = std::max(natural, min_last);
            const float rest = std::max(40.0f, usable - fixed_sum);
            last_col_w = std::min(rest, natural);
            table_w = fixed_sum + last_col_w;
        }
    }
    st.table_w = table_w;

    for (int si = 0; si < static_cast<int>(st.doc.segs.size()); ++si) {
        const HintSeg& sg = st.doc.segs[static_cast<size_t>(si)];
        const int ncols = std::max<int>(1, static_cast<int>(sg.weights.size()));
        float sum = 0.0f;
        for (float w : sg.weights) sum += std::max(0.0f, w);
        if (sum <= 0.0f) sum = 1.0f;
        std::vector<float> cw(static_cast<size_t>(ncols), 0.0f);
        std::vector<float> cx(static_cast<size_t>(ncols), 0.0f);
        float acc = kHintPadX;
        const bool use_fixed = fixed_n > 0 && !fixed_w.empty() && primary &&
                               sg.weights == primary->weights &&
                               static_cast<int>(fixed_w.size()) == ncols;
        if (use_fixed) {
            const int fn = std::min(fixed_n, ncols);
            float fixed_sum = 0.0f;
            for (int c = 0; c < fn; ++c) fixed_sum += fixed_w[static_cast<size_t>(c)];
            float rest_weight = 0.0f;
            for (int c = fn; c < ncols; ++c) rest_weight += std::max(0.0f, sg.weights[static_cast<size_t>(c)]);
            const float rest = std::max(40.0f, usable - fixed_sum);
            float rest_total = rest;
            if (last_col_w >= 0.0f && ncols - fn == 1) rest_total = last_col_w;
            for (int c = 0; c < ncols; ++c) {
                if (c < fn) cw[static_cast<size_t>(c)] = fixed_w[static_cast<size_t>(c)];
                else cw[static_cast<size_t>(c)] = rest_weight > 0.0f
                    ? rest_total * std::max(0.0f, sg.weights[static_cast<size_t>(c)]) / rest_weight
                    : rest_total / std::max(1, ncols - fn);
                cx[static_cast<size_t>(c)] = acc;
                acc += cw[static_cast<size_t>(c)];
            }
        } else {
            for (int c = 0; c < ncols; ++c) {
                const float wt = c < static_cast<int>(sg.weights.size()) ? std::max(0.0f, sg.weights[static_cast<size_t>(c)]) : 0.0f;
                cw[static_cast<size_t>(c)] = usable * wt / sum;
                cx[static_cast<size_t>(c)] = acc;
                acc += cw[static_cast<size_t>(c)];
            }
        }
        for (int ri = 0; ri < static_cast<int>(sg.rows.size()); ++ri) {
            const HintRow& row = sg.rows[static_cast<size_t>(ri)];
            if (row.kind == 4) { y += 10.0f; continue; }
            HintTableState::LaidRow lr;
            lr.seg = si;
            lr.row = ri;
            lr.y = y;
            float maxh = 18.0f;
            int col = 0;
            for (const HintCell& cell : row.cells) {
                if (col >= ncols) break;
                const int span = std::clamp(cell.span, 1, ncols - col);
                float w = 0.0f;
                for (int k = 0; k < span && col + k < ncols; ++k) w += cw[static_cast<size_t>(col + k)];
                HintTableState::LaidCell lc;
                lc.col = col;
                lc.span = span;
                lc.x = cx[static_cast<size_t>(col)];
                lc.w = w;
                lr.cells.push_back(lc);
                if (!cell.text.empty()) {
                    const float maxw = std::max(12.0f, w - 2.0f * kHintCellPadX);
                    const alg_size sz = alg_canvas_measure_text(cv, self, cell.text.c_str(), maxw);
                    maxh = std::max(maxh, sz.h + 2.0f * kHintCellPadY);
                }
                col += span;
            }
            lr.h = std::max(18.0f, maxh);
            y += lr.h;
            st.rows.push_back(std::move(lr));
        }
        y += kHintSegGap;
    }
    st.content_h = y;
    st.laid_out = true;
    st.lay_w = width;
}

const HintCell* ht_cell_at(const HintTableState& st, int row_idx, int cell_idx) {
    if (row_idx < 0 || row_idx >= static_cast<int>(st.rows.size())) return nullptr;
    const auto& lr = st.rows[static_cast<size_t>(row_idx)];
    if (lr.seg < 0 || lr.seg >= static_cast<int>(st.doc.segs.size())) return nullptr;
    const auto& sg = st.doc.segs[static_cast<size_t>(lr.seg)];
    if (lr.row < 0 || lr.row >= static_cast<int>(sg.rows.size())) return nullptr;
    const auto& row = sg.rows[static_cast<size_t>(lr.row)];
    if (cell_idx < 0 || cell_idx >= static_cast<int>(row.cells.size())) return nullptr;
    return &row.cells[static_cast<size_t>(cell_idx)];
}

void ht_paint(alg_canvas* cv, alg_widget self, HintTableState& st, IdeApp& app, const alg_rect& b) {
    const auto& g = app.general_settings;
    if (st.doc_dirty) {
        st.doc = build_hint_table_doc(st.source_text);
        st.doc_dirty = false;
        st.laid_out = false;
        st.sel_seg = st.sel_row = st.sel_col = -1;
    }
    if (!st.laid_out || std::fabs(st.lay_w - b.w) > 0.5f) ht_layout(st, cv, self, b.w);

    const alg_rect clip = b;
    alg_canvas_push_clip_rect(cv, &clip);

    st.scroll = std::clamp(st.scroll, 0.0f, std::max(0.0f, st.content_h - b.h));
    const float off = st.scroll;
    const bool lt = app.light_theme;
    alg_color line_col = ht_hex_color(g.hint_table_line_color, alg_color{82, 91, 104, 255});
    float line_w = static_cast<float>(std::clamp(g.hint_table_line_width, 1, 4));
    int style = (g.hint_table_line_style == "dashed") ? 1
              : (g.hint_table_line_style == "dotted") ? 2
              : (g.hint_table_line_style == "dashdot") ? 3 : 0;

    for (const auto& lr : st.rows) {
        const float ry = b.y + lr.y - off;
        if (ry + lr.h < b.y - 1.0f || ry > b.y + b.h + 1.0f) continue;
        if (lr.seg < 0 || lr.seg >= static_cast<int>(st.doc.segs.size())) continue;
        const HintSeg& sg = st.doc.segs[static_cast<size_t>(lr.seg)];
        if (lr.row < 0 || lr.row >= static_cast<int>(sg.rows.size())) continue;
        const HintRow& row = sg.rows[static_cast<size_t>(lr.row)];

        // 表头行（kind 1）默认透明无底色（字色保持）；摘要/强调行（kind 3）：浅底色高亮
        if (row.kind == 3) {
            const float band_w = (st.table_w > 0.0f && st.table_w < b.w) ? st.table_w : std::max(8.0f, b.w - 2.0f * kHintPadX);
            const alg_rect band{b.x + kHintPadX, ry, std::max(8.0f, band_w), lr.h};
            const alg_color bandc = lt ? alg_color{99, 82, 220, 16} : alg_color{156, 143, 250, 22};
            alg_canvas_fill_rect(cv, &band, bandc);
        }

        for (size_t ci = 0; ci < lr.cells.size() && ci < row.cells.size(); ++ci) {
            const HintCell& cell = row.cells[ci];
            const auto& lc = lr.cells[ci];
            const alg_rect cr{b.x + lc.x, ry, lc.w, lr.h};
            if (st.sel_seg == lr.seg && st.sel_row == lr.row && st.sel_col == static_cast<int>(ci)) {
                const alg_color sel = lt ? alg_color{99, 82, 220, 34} : alg_color{156, 143, 250, 48};
                alg_canvas_fill_rect(cv, &cr, sel);
            }
            int32_t role = cell.role;
            if (role < 0) role = row.role;
            if (role < 0 && lc.col < static_cast<int>(sg.col_roles.size()))
                role = sg.col_roles[static_cast<size_t>(lc.col)];
            if (role < 0 || role >= core::kIdeHintRoleCount) role = kHintRoleText;
            const std::string& hex = g.hint_table_colors[static_cast<size_t>(role)];
            alg_color ink = ht_hex_color(hex, alg_color{154, 164, 178, 255});
            if (lt) ink = ht_light_theme_ink(ink);
            if (row.kind == 1 && cell.role < 0) {
                ink = lt ? alg_color{44, 95, 158, 255} : alg_color{110, 168, 250, 255};
            }
            if (!cell.text.empty()) {
                const alg_rect tr{cr.x + kHintCellPadX, cr.y + kHintCellPadY,
                                  std::max(8.0f, cr.w - 2.0f * kHintCellPadX),
                                  std::max(8.0f, cr.h - 2.0f * kHintCellPadY)};
                const int weight = (row.kind >= 1 && row.kind <= 3) ? (g.hint_table_font_bold ? 700 : 600) : 400;
                alg_canvas_draw_text_weighted(cv, self, cell.text.c_str(), &tr, ink,
                                              ALG_ALIGN_LEFT, ALG_VALIGN_TOP, weight);
            }
            ht_draw_cell_border(cv, cr, line_col, line_w, style);
        }
    }

    // 右侧可交互竖向滚动条
    const HintScrollGeo sg = ht_scroll_geo(st, b);
    if (sg.visible) {
        const alg_rect track{b.x + b.w - kHintScrollTrackW, b.y, kHintScrollTrackW, b.h};
        const alg_color track_c = lt ? alg_color{0, 0, 0, 10} : alg_color{255, 255, 255, 10};
        alg_canvas_fill_rect(cv, &track, track_c);
        const bool active = st.sb_dragging || st.sb_hover;
        const float thumb_w = active ? 7.0f : 5.0f;
        const float thumb_x = b.x + b.w - kHintScrollTrackW + (kHintScrollTrackW - thumb_w) * 0.5f;
        const alg_rect thumb{thumb_x, b.y + sg.thumb_y, thumb_w, sg.thumb_h};
        const alg_color tc = st.sb_dragging
            ? (lt ? alg_color{90, 96, 118, 225} : alg_color{180, 186, 208, 220})
            : (st.sb_hover
                ? (lt ? alg_color{105, 110, 132, 195} : alg_color{166, 172, 194, 185})
                : (lt ? alg_color{120, 120, 140, 140} : alg_color{150, 155, 175, 130}));
        alg_canvas_fill_round_rect(cv, &thumb, thumb_w * 0.5f, tc);
    }

    alg_canvas_pop_clip(cv);
}

bool ht_hit_cell(const HintTableState& st, const alg_rect&, float lx, float ly,
                 int* out_row, int* out_cell) {
    const float cy = ly + st.scroll;
    for (int i = 0; i < static_cast<int>(st.rows.size()); ++i) {
        const auto& lr = st.rows[static_cast<size_t>(i)];
        if (cy < lr.y || cy >= lr.y + lr.h) continue;
        for (int c = 0; c < static_cast<int>(lr.cells.size()); ++c) {
            const auto& lc = lr.cells[static_cast<size_t>(c)];
            if (lx >= lc.x && lx <= lc.x + lc.w) {
                *out_row = i;
                *out_cell = c;
                return true;
            }
        }
    }
    return false;
}

// 自定义属性按所属对象和实际值判定；公开、参考、可空、数组等不是自定义属性。
static bool use_attribute_grid(const HintTableDoc& doc, std::string_view kind) {
    for (const auto& segment : doc.segs) {
        int attr=-1;
        for (const auto& row : segment.rows) {
            const auto& cells=row.cells;
            if (cells.empty()) continue;
            if (row.kind==1) {
                attr=-1;
                const auto& name=cells.front().text;
                if (name!="子程序名" && name!="命令名" && name!="命令名称" && name!="参数名" && name!="参数名称" &&
                    !(name=="变量名" && kind.ends_with("参数"))) continue;
                for (size_t j=1;j+1<cells.size();++j)
                    if (cells[j].text=="属性名" && cells[j+1].text=="属性值") attr=static_cast<int>(j);
            } else if (attr>=0 && static_cast<size_t>(attr+1)<cells.size()) {
                const auto present=[](const HintCell& c){return !c.text.empty() && c.text!="—";};
                if (present(cells[attr]) || present(cells[attr+1])) return true;
            }
        }
    }
    return false;
}

static constexpr alg_color kLightTipBg{231,239,250,255};
static constexpr alg_color kLightTipOutline{105,127,155,255};
static constexpr alg_color kLightTipText{27,42,63,255};
static constexpr alg_color kLightTipSecondary{59,78,101,255};

// 独立的悬停视图：只消费结构化单元格，不解析给人看的说明文字。
// 首行名称、类型、种类；参数共享列宽，属性续行紧跟所属参数。
static HintTableDoc classic_info_rows(const HintTableDoc& input, std::string kind) {
    HintTableDoc doc;
    auto& out = doc.segs.emplace_back().rows;
    auto add = [&](int style, std::string left, std::string mid = {}, std::string right = {}) {
        if (left.empty() && mid.empty() && right.empty()) return;
        HintRow r; r.kind = style;
        for (const auto* v : {&left, &mid, &right}) { HintCell c; c.text = *v; r.cells.push_back(std::move(c)); }
        r.cells.resize(6);
        out.push_back(std::move(r));
    };
    const bool single_param = kind == "参数" || kind == "子程序参数" || kind == "动态库参数";
    struct Attribute { std::string subject, name, value; };
    std::vector<Attribute> attrs;
    std::string subject;
    const auto check = [](HintRow& row,const std::string& flags) {
        const char* names[] = {"参考","可空","数组"};
        for (int i=0;i<3;++i) if (flags.find(names[i])!=std::string::npos) row.cells[3+i].text="✓";
    };
    std::string owner;
    for (const auto& sg : input.segs) {
        const HintRow* header = nullptr;
        for (const auto& r : sg.rows) {
            if (r.cells.empty()) continue;
            if (r.kind == 1) { header = &r; continue; }
            auto at = [&](size_t i) -> std::string {
                return i >= r.cells.size() || r.cells[i].text == "—" ? std::string{} : r.cells[i].text;
            };
            const auto key = at(0);
            if (r.cells.size() == 2 && (key == "所属" || key == "来源" || key == "所属模块" || key == "所属程序集")) { owner = at(1); continue; }
            if (r.cells.size() == 2 && key == "类型" && !header) continue;
            if (!header || header->cells.front().text == "项目") {
                if (key == "命令名") add(1, at(1), {}, "模块命令");
                else if (at(1).empty() && r.cells.size() == 2) continue;
                else if (key == "备注") add(0, at(1));
                else add(out.empty() ? 1 : 2, key, at(1), at(2));
                continue;
            }
            const auto& head = header->cells.front().text;
            if (head == "英文名称") { if (!at(2).empty()) owner = at(2); continue; }
            const bool child = head == "参数名" || head == "参数名称" || head == "成员名称" || head == "成员名";
            const bool first = out.empty();
            if (head == "属性名" && first) { add(1,key,at(1),"属性"); continue; }
            std::string type, note, attr, value, flags, detail;
            auto join = [](std::string& dst, const std::string& s){ if (!dst.empty()) dst += "  "; dst += s; };
            for (size_t i = 1; i < header->cells.size() && i < r.cells.size(); ++i) {
                const auto& h = header->cells[i].text;
                auto v = at(i); if (v.empty()) continue;
                if (h == "备注" || h == "说明" || h == "注释") note = v;
                else if (h == "属性名") attr = v;
                else if (h == "属性值") value = v;
                else if (h == "类型" || h == "数据类型" || h.starts_with("返回值")) type = v;
                else if (v == "✓" || v == "√") join(flags, h == "传址" ? "参考" : h);
                else if (h.starts_with("所属") || h == "命令所属") owner = v;
                else if (h != "英文名称") join(detail, h + "  " + v);
            }
            if (!key.empty()) subject = child ? key : (head == "子程序名" ? "子程序" : key);
            if (single_param && first && !key.empty()) {
                add(4, "参数名", "数据类型", "备注");
                add(2,key,type,note); check(out.back(),flags);
            } else if (!key.empty()) {
                if (first) {
                    if (kind.empty()) kind = head == "子程序名" ? "支持库命令" : head;
                    if (head.starts_with("子程序") || head.starts_with("命令")) type = "返回值类型：" + (type.empty() || type == "无返回值" ? std::string("无") : type);
                    add(1, key, type, input.source_library.empty() ? kind : input.source_library);
                    if (!note.starts_with("本命令为初级") && !note.starts_with("本命令为中级") && !note.starts_with("本命令为高级")) add(0, note);
                    if (flags.find("公开")!=std::string::npos) out.front().cells[2].text += "  ·  公开";
                    if (flags.find("静态")!=std::string::npos) out.front().cells[2].text += "  ·  静态";
                    if (flags.find("参考")!=std::string::npos || flags.find("数组")!=std::string::npos || flags.find("可空")!=std::string::npos) {
                        add(4,"变量名","数据类型"); add(2,key,type); check(out.back(),flags);
                    }
                } else {
                    if (child && &r == &sg.rows[1]) add(4, head.starts_with("参数") ? "参数名" : "成员名", "数据类型", "");
                    add(2, key, type, note);
                    check(out.back(), flags);
                }
            }
            if (!attr.empty() || !value.empty()) {
                attrs.push_back({subject,attr,value});
            }
            add(3, detail);
        }
    }
    if (const auto pos=owner.find(" -> "); pos!=std::string::npos) {
        auto next=owner.find_first_not_of("0123456789",pos+4);
        if (next!=std::string::npos) owner.replace(pos,next-pos,"  /  ");
    }
    if (!attrs.empty()) {
        const bool grouped = std::any_of(attrs.begin(), attrs.end(), [&](const auto& v){ return v.subject != attrs.front().subject; });
        add(6,grouped ? "所属" : "", "属性名", "属性值");
        std::string prior;
        for (const auto& v : attrs) {
            add(7, grouped && v.subject != prior ? v.subject : "", v.name, v.value);
            prior = v.subject;
        }
    }
    if (!input.source_library.empty() && owner.starts_with(input.source_library)) {
        owner.erase(0,input.source_library.size());
        if (owner.starts_with("  /  ")) owner.erase(0,5);
        else if (owner.starts_with("->")) owner.erase(0,2);
    }
    if (!owner.empty() && owner != kind) add(5, owner);
    return doc;
}

static alg_size measure_classic_info(IdeApp& app, alg_widget w, HintTableState& st, float maxw, float maxh) {
    st.rows.clear(); st.content_h=0;
    const auto& src = st.doc.segs.front().rows;
    const float cap = std::max(32.f, maxw - 28.f);
    auto measure = [&](const std::string& s, float wrap = 16384.f) { return alg_window_measure_text(app.window, w, s.c_str(), wrap); };
    const float line = std::ceil(measure("国Ag").h) + 4.f;
    float width = std::min(210.f, cap), col[3]{}, ac[3]{};
    auto& rows = st.doc.segs.front().rows;
    const bool has_notes = std::any_of(rows.begin(),rows.end(),[](const auto& r){ return r.kind == 2 && !r.cells[2].text.empty(); });
    float check_width[3]{}, checks = 0;
    const char* names[] = {"参考","可空","数组"};
    for (int i=0;i<3;++i) {
        if (std::none_of(rows.begin(),rows.end(),[i](const auto& r){return !r.cells[i+3].text.empty();})) continue;
        check_width[i] = std::ceil(measure(names[i]).w)+6;
        checks += check_width[i]+12;
        for (auto& r: rows) if (r.kind == 4) r.cells[i+3].text=names[i];
    }
    if (has_notes) for (auto& r : rows) if (r.kind == 4) r.cells[2].text = "备注";
    for (const auto& r : src) {
        float total = 0;
        for (int i = 0; i < 3; ++i) {
            const auto& s = r.cells[i].text;
            const float n = s.empty() ? 0.f : std::ceil(measure(s).w * (r.kind == 1 ? 1.08f : 1.f)) + 4.f;
            if (r.kind == 2 || r.kind == 4) col[i] = std::max(col[i], n);
            if (r.kind == 6 || r.kind == 7) ac[i] = std::max(ac[i], n);
            if (n) total += n + (total ? 16.f : 0.f);
        }
        width = std::max(width, total + (r.kind == 7 ? 20.f : 0.f));
    }
    width = std::max(width, ac[0]+ac[1]+ac[2]+40);
    width = std::min(cap, std::max(width, col[0] + col[1] + col[2] + checks + 32.f));
    float y = 10;
    for (size_t j = 0; j < src.size(); ++j) {
        const auto& r = src[j];
        HintTableState::LaidRow row; row.row = static_cast<int>(j); row.y = y; row.h = line;
        const bool grid = r.kind == 2 || r.kind == 4;
        float start[6]{}, end[6]{width,width,width,width,width,width};
        if (r.kind == 6 || r.kind == 7) {
            end[0] = std::min(width*.30f,ac[0]);
            start[1] = ac[0] ? end[0]+20 : 0;
            end[1] = start[1] + std::min(ac[1],width*.36f);
            start[2] = end[1]+20;
        }
        if (grid) {
            const float room = std::max(64.f,width-checks-32.f);
            end[0] = std::min(col[0],room*.45f);
            start[1] = end[0]+16;
            end[1] = start[1]+std::min(col[1], (room-end[0])*(col[2] ? .65f : 1.f));
            float cursor = end[1]+12;
            for(int i=0;i<3;++i) if(check_width[i]) {
                start[i+3]=cursor; end[i+3]=cursor+check_width[i]; cursor=end[i+3]+12;
            }
            start[2]=cursor+4;
        } else if (r.kind == 1) {
            const auto& values = r.cells;
            const auto natural = [&](int i){return values[i].text.empty()?0.f:std::ceil(measure(values[i].text).w*1.08f)+4;};
            const float tail = std::min(natural(2),width*.46f);
            start[2] = width-tail;
            end[1] = start[2]-(tail>0?16:0);
            end[0] = natural(1)>0 ? std::min(natural(0),std::max(24.f,end[1]-natural(1)-16)) : end[1];
            start[1] = end[0]+16;
        }
        if ((r.kind == 4 || r.kind == 5 || r.kind == 6) && j>0) row.y += 11;
        if (r.kind == 7 && j && src[j-1].kind == 7 && !r.cells[0].text.empty()) row.y += 4;
        for (int i = 0; i < 6; ++i) {
            const auto& s = r.cells[i].text; if (s.empty()) continue;
            const float avail = std::max(8.f, end[i] - start[i]);
            row.h = std::max(row.h, std::ceil(measure(s, avail).h) + 4.f);
            row.cells.push_back({i, 1, 14.f + start[i], avail});
        }
        if (row.y + row.h + 10 > maxh && !st.rows.empty()) { st.content_h=maxh+1; break; }
        y = row.y + row.h + (r.kind == 1 ? 4.f : 1.f);
        st.rows.push_back(std::move(row));
    }
    st.laid_out = true;
    return {width + 28, std::min(maxh, y + 8)};
}

static void paint_classic_info(alg_canvas* cv, alg_widget w, const HintTableState& st, alg_rect b, bool light) {
    const alg_color bg = light ? kLightTipBg : alg_color{35,37,42,255};
    const alg_color ink = light ? kLightTipText : alg_color{237,238,241,255};
    const alg_color muted = light ? kLightTipSecondary : alg_color{183,189,200,255};
    const alg_color edge = light ? alg_color{178,195,215,255} : alg_color{72,76,84,255};
    alg_canvas_fill_round_rect(cv, &b, 7.f, bg);
    alg_canvas_stroke_round_rect(cv, &b, 7.f, light ? kLightTipOutline : edge, 1.f);
    alg_canvas_push_clip_rect(cv, &b);
    for (const auto& lr : st.rows) {
        const auto& r = st.doc.segs.front().rows[lr.row];
        if ((r.kind == 4 || r.kind == 5 || r.kind == 6) && lr.row>0) {
            const alg_rect rule{b.x+14,b.y+lr.y-7,b.w-28,1};
            alg_canvas_fill_rect(cv, &rule, edge);
        }
        for (const auto& cell : lr.cells) {
            const alg_rect area{b.x+cell.x,b.y+lr.y,cell.w,lr.h};
            const bool strong = r.kind == 1 && cell.col == 0;
            const bool secondary = (r.kind >= 3 && r.kind != 7) || (cell.col == 2 && r.kind != 7);
            alg_canvas_draw_text_weighted(cv,w,r.cells[cell.col].text.c_str(),&area,
                secondary ? muted : ink,cell.col >= 3 ? ALG_ALIGN_CENTER : ALG_ALIGN_LEFT,ALG_VALIGN_TOP,strong ? 600 : 400);
        }
    }
    alg_canvas_pop_clip(cv);
}

static bool qi_check(const std::string& h) {
    return h=="公开" || h=="可空" || h=="数组" || h=="参考" || h=="静态" || h=="传址";
}
// 悬停专用视图：保留声明行及它的属性续行，不更改点击提示的段和跨度。
// kind 1 表头，2 声明，3 同一声明的后续属性，5 来源，6 字段/值。
static HintTableDoc quick_info_rows(const HintTableDoc& input, std::string kind) {
    HintTableDoc doc;
    auto& out=doc.segs.emplace_back().rows;
    std::string owner;
    for (const auto& sg : input.segs) {
        bool meta=false;
        int header=-1;
        for (auto r : sg.rows) {
            if (r.cells.empty()) continue;
            auto& c=r.cells;
            const auto key=c[0].text;
            if (r.kind==1) {
                meta=key=="英文名称";
                if (meta) continue;
                if (key=="常量名" && kind.find("资源")!=std::string::npos) c[0].text="资源名";
                if (key=="变量名") {
                    if (kind.find("参数")!=std::string::npos) c[0].text="参数名";
                    else if (kind.ends_with("变量")) c[0].text=kind;
                }
                if (key=="子程序名" && !input.source_library.empty()) c[0].text="命令名";
                for (auto& h:c) if (h.text=="类型") h.text="数据类型";
                header=static_cast<int>(out.size());
            } else if (meta) {
                if (c.size()>2) owner=c[2].text;
                continue;
            } else if (c.size()==2 && (key=="所属" || key=="来源" || key=="所属模块" || key=="所属程序集")) {
                owner=c[1].text; continue;
            } else if (header<0) {
                if (key=="类型" && c.size()==2 && (c[1].text==kind || kind.find("参数")!=std::string::npos)) continue;
                r.kind=6;
            } else {
                const auto& h=out[header].cells;
                r.kind=key.empty() && out.size()>static_cast<size_t>(header+1) ? 3 : 2;
                c.resize(h.size());
                for (size_t j=0;j<c.size();++j) {
                    if (qi_check(h[j].text) && c[j].text=="—") c[j].text.clear();
                    if (c[j].text=="√") c[j].text="✓";
                    if (c[j].text=="—" && h[j].text=="备注") c[j].text.clear();
                }
            }
            out.push_back(std::move(r));
        }
    }
    if (!input.source_library.empty()) {
        const auto sep=owner.find(" -> ");
        if (sep!=std::string::npos) {
            const auto digits=owner.find_first_not_of("0123456789",sep+4);
            owner.replace(sep,digits==sep+8 ? 8 : 4," / ");
        }
    }
    if (!input.source_library.empty() && !owner.starts_with(input.source_library))
        owner=input.source_library+(owner.empty()?std::string{}:"  ·  "+owner);
    if (!owner.empty()) { HintRow r; r.kind=5; r.cells.push_back({owner}); out.push_back(std::move(r)); }
    return doc;
}

static bool qi_note(const std::string& h) { return h=="备注" || h=="注释" || h=="说明"; }
static alg_size measure_quick_info(IdeApp& app, alg_widget w, HintTableState& st,float maxw,float maxh) {
    if (!st.attribute_grid) return measure_classic_info(app,w,st,maxw,maxh);
    const auto& src=st.doc.segs.front().rows;
    st.rows.clear();
    const auto measure=[&](const std::string& s,float max=65536.f){return alg_window_measure_text(app.window,w,s.c_str(),max);};
    const float line=std::ceil(measure("国Ag").h), step=std::max(16.f,line+1), pad=5, margin=5;
    struct Band { std::vector<float> widths; int attr=-1, note=-1; float prefix=0; };
    std::vector<Band> bands(src.size());
    std::vector<int> head(src.size());
    float prefix=0,ak=0,av=0,note=0,other=0;
    int group=0;
    for (size_t i=0;i<src.size();++i) {
        const auto& r=src[i];
        if (r.kind==1 || r.kind>=5) group=static_cast<int>(i);
        head[i]=group;
        auto& m=bands[group];
        const auto& h=src[group].cells;
        if (r.kind==5) {other=std::max(other,measure(r.cells[0].text).w+2*pad);continue;}
        m.widths.resize(h.size());
        for (size_t j=0;j<r.cells.size();++j) {
            const auto& label=h[j].text;
            if (label=="属性名" && j+1<h.size() && h[j+1].text=="属性值") m.attr=static_cast<int>(j);
            if (qi_note(label) && j+1==h.size()) m.note=static_cast<int>(j);
            const auto& text=r.cells[j].text;
            if (!text.empty()) m.widths[j]=std::max(m.widths[j],std::ceil(measure(text).w*(j==0?1.09f:1.f))+(qi_check(label)?8.f:2*pad)+3.f);
        }
    }
    for (auto& m:bands) {
        for (int j=0;j<static_cast<int>(m.widths.size());++j) {
            const float size=m.widths[j];
            if (j==m.note) note=std::max(note,size);
            else if (j==m.attr) ak=std::max(ak,size);
            else if (m.attr>=0 && j==m.attr+1) av=std::max(av,size);
            else m.prefix+=size;
        }
        prefix=std::max(prefix,m.prefix);
    }
    const float fixed=prefix+ak+av;
    const float cap=maxw-2*margin;
    const float width=std::ceil(std::max({other,fixed+std::min(note,std::max(64.f,cap-fixed)),130.f}));
    for(auto& m:bands) {
        if(m.widths.empty()) continue;
        if(m.attr>=0){m.widths[m.attr]=ak;m.widths[m.attr+1]=av;}
        const float left=m.attr>=0 ? prefix : fixed;
        m.widths[0]+=left-m.prefix;
        if(m.note>=0) m.widths[m.note]=width-fixed;
        else m.widths.back()+=width-fixed;
    }
    float y=4,block=0;
    for (size_t i=0;i<src.size();++i) {
        const auto& r=src[i]; const auto& m=bands[head[i]];
        HintTableState::LaidRow lr; lr.seg=head[i]; lr.row=static_cast<int>(i); lr.y=y;
        if (r.kind==5) {lr.h=line+6;lr.cells.push_back({0,1,margin,width});}
        else {
            size_t end=i+1;
            if (r.kind==2) {
                const auto next=std::find_if(src.begin()+end,src.end(),[](const auto& row){return row.kind!=3;});
                end=static_cast<size_t>(next-src.begin());
            }
            const float stack=step*static_cast<float>(end-i);
            lr.h=r.kind==1 ? line+5 : stack+4;
            if (r.kind==3) {lr.h=step;lr.y=block;block+=step;}
            else {
                if (m.note>=0 && r.kind!=1 && !r.cells[m.note].text.empty())
                    lr.h=std::max(lr.h,std::ceil(measure(r.cells[m.note].text,m.widths[m.note]-2*pad).h)+4);
                block=y+(lr.h-stack)*.5f+step;
            }
            float x=margin;
            for(int j=0;j<static_cast<int>(m.widths.size());++j) {
                if(r.kind!=3 || j==m.attr || (m.attr>=0 && j==m.attr+1)) lr.cells.push_back({j,1,x,m.widths[j]});
                x+=m.widths[j];
            }
        }
        if (r.kind!=3) y+=lr.h;
        st.rows.push_back(std::move(lr));
    }
    st.content_h=y; st.laid_out=true;
    return {width+2*margin,std::min(maxh,y)};
}

static void paint_quick_info(alg_canvas* cv,alg_widget w,const HintTableState& st,alg_rect b,bool light) {
    if (!st.attribute_grid) { paint_classic_info(cv,w,st,b,light); return; }
    const alg_color bg=light?kLightTipBg:alg_color{35,37,42,255};
    const alg_color ink=light?kLightTipText:alg_color{232,234,238,255};
    const alg_color text=light?alg_color{51,57,65,255}:alg_color{217,220,226,255};
    const alg_color muted=light?kLightTipSecondary:alg_color{179,186,197,255};
    const alg_color index=light?alg_color{217,229,245,255}:alg_color{40,42,48,255};
    const alg_color title=light?alg_color{202,218,238,255}:alg_color{48,51,58,255};
    const alg_color rule=light?alg_color{190,205,224,255}:alg_color{52,55,62,255};
    const alg_color minor=light?alg_color{202,215,232,255}:alg_color{48,51,58,255};
    const alg_color major=light?alg_color{164,185,211,255}:alg_color{68,72,80,255};
    alg_canvas_fill_round_rect(cv,&b,6.f,bg);
    alg_canvas_stroke_round_rect(cv,&b,6.f,light?kLightTipOutline:major,1.f);
    alg_canvas_push_clip_rect(cv,&b);
    auto fill=[&](float x,float y,float width,float height,alg_color col){const alg_rect box{b.x+x,b.y+y,width,height};alg_canvas_fill_rect(cv,&box,col);};
    const auto& src=st.doc.segs.front().rows;
    for (const auto& lr:st.rows) {
        const auto& r=src[lr.row];const auto& h=src[lr.seg].cells;
        const bool header=r.kind==1,footer=r.kind==5,cont=r.kind==3;
        const auto* next=static_cast<size_t>(lr.row+1)<st.rows.size()?&st.rows[lr.row+1]:nullptr;
        const bool more=next && src[next->row].kind==3;
        if (!footer && !cont && !lr.cells.empty()) fill(5,lr.y,lr.cells.front().w,lr.h,header?title:index);
        if (cont && lr.cells.size()==2) fill(lr.cells.front().x+9,lr.y,lr.cells.front().w+lr.cells.back().w-18,.7f,rule);
        else if(lr.row>0 && !cont) fill(5,lr.y,b.w-10,1,header||src[lr.row-1].kind==1?major:rule);
        for (const auto& cell:lr.cells) {
            const int j=cell.col; const auto& label=h[j].text;
            if (!cont && j>0) fill(cell.x,lr.y+4,1,lr.h-8,minor);
            const auto& value=r.cells[j].text;
            if (value.empty()) continue;
            const bool attr=label=="属性名" || label=="属性值";
            const bool check=qi_check(label);
            const float pad=check?3.f:5.f;
            const bool firstPart=attr && more && !cont;
            const float y=firstPart ? next->y-next->h : lr.y;
            const float height=firstPart ? next->h : lr.h;
            const alg_rect area{b.x+cell.x+pad,b.y+y,cell.w-2*pad,height};
            const bool name=j==0 && !footer;
            alg_canvas_draw_text_weighted(cv,w,value.c_str(),&area,name?ink:(footer||header||qi_note(label)?muted:text),
                footer?ALG_ALIGN_RIGHT:check?ALG_ALIGN_CENTER:ALG_ALIGN_LEFT,ALG_VALIGN_MIDDLE,name?600:400);
        }
    }
    alg_canvas_pop_clip(cv);
}

} // namespace

HintTableDoc build_hint_table_doc(const std::string& hint_utf8) {
    return ht_build_doc_from_lines(ht_split_lines(hint_utf8));
}

int32_t ALG_CALL hint_table_proc(alg_widget self, int32_t event,
                                 const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* s = new (raw) HintTableState();
        s->magic = kHintTableMagic;
        return 1;
    }
    auto* st = static_cast<HintTableState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~HintTableState();
        return 0;
    }
    if (st->magic != kHintTableMagic || !st->app) return 0;
    IdeApp& app = *st->app;
    const alg_rect b = alg_widget_get_bounds(self);

    if (st->overlay) {
        if (event == ALG_WE_POINTER_MOVE || event == ALG_WE_POINTER_LEAVE ||
            event == ALG_WE_POINTER_DOWN || event == ALG_WE_POINTER_DOWN_RIGHT ||
            event == ALG_WE_DOUBLE_CLICK) {
            // 悬停浮层：鼠标一动就立刻收起，不抢编辑区操作。
            hint_table_overlay_hide(app);
            return 1;
        }
        if (event == ALG_WE_PAINT) {
            if (!info || !info->canvas) return 0;
            paint_quick_info(info->canvas, self, *st, b, app.light_theme);
            return 1;
        }
    }

    switch (event) {
    case ALG_WE_WHEEL: {
        if (!info) return 0;
        const float step = 54.0f;
        st->scroll = std::clamp(st->scroll - info->delta * step, 0.0f,
                                std::max(0.0f, st->content_h - b.h));
        alg_widget_invalidate(self);
        return 1;
    }
    case ALG_WE_POINTER_DOWN: {
        if (!info) return 0;
        const HintScrollGeo sg = ht_scroll_geo(*st, b);
        if (sg.visible && info->x >= b.w - kHintScrollHitW && info->x <= b.w &&
            info->y >= 0.0f && info->y <= b.h) {
            st->sb_dragging = true;
            st->sb_hover = true;
            if (info->y >= sg.thumb_y && info->y <= sg.thumb_y + sg.thumb_h) {
                st->sb_drag_offset = info->y - sg.thumb_y;
            } else {
                st->sb_drag_offset = sg.thumb_h * 0.5f;
                const float avail = std::max(1.0f, sg.track_h - sg.thumb_h);
                const float ratio = std::clamp((info->y - sg.track_y - st->sb_drag_offset) / avail, 0.0f, 1.0f);
                st->scroll = ratio * sg.max_scroll;
            }
            alg_widget_invalidate(self);
            return 1;
        }
        int r = -1, c = -1;
        if (ht_hit_cell(*st, b, info->x, info->y, &r, &c)) {
            const auto& lr = st->rows[static_cast<size_t>(r)];
            st->sel_seg = lr.seg;
            st->sel_row = lr.row;
            st->sel_col = c;
            alg_widget_invalidate(self);
            return 1;
        }
        return 0;
    }
    case ALG_WE_POINTER_MOVE: {
        if (!info) return 0;
        const HintScrollGeo sg = ht_scroll_geo(*st, b);
        if (st->sb_dragging) {
            if (sg.visible) {
                const float avail = std::max(1.0f, sg.track_h - sg.thumb_h);
                const float ratio = std::clamp((info->y - sg.track_y - st->sb_drag_offset) / avail, 0.0f, 1.0f);
                st->scroll = ratio * sg.max_scroll;
                alg_widget_invalidate(self);
            }
            return 1;
        }
        const bool over_sb = sg.visible && info->x >= b.w - kHintScrollHitW && info->x <= b.w &&
                             info->y >= 0.0f && info->y <= b.h;
        if (over_sb != st->sb_hover) {
            st->sb_hover = over_sb;
            alg_widget_invalidate(self);
        }
        return 0;
    }
    case ALG_WE_POINTER_UP: {
        if (st->sb_dragging) {
            st->sb_dragging = false;
            const HintScrollGeo sg = ht_scroll_geo(*st, b);
            st->sb_hover = info && sg.visible && info->x >= b.w - kHintScrollHitW && info->x <= b.w &&
                           info->y >= 0.0f && info->y <= b.h;
            alg_widget_invalidate(self);
            return 1;
        }
        return 0;
    }
    case ALG_WE_POINTER_LEAVE: {
        if (st->sb_hover && !st->sb_dragging) {
            st->sb_hover = false;
            alg_widget_invalidate(self);
        }
        return 0;
    }
    case ALG_WE_DOUBLE_CLICK: {
        if (!info) return 0;
        const HintScrollGeo sg = ht_scroll_geo(*st, b);
        if (sg.visible && info->x >= b.w - kHintScrollHitW && info->x <= b.w) {
            return 1;
        }
        int r = -1, c = -1;
        if (ht_hit_cell(*st, b, info->x, info->y, &r, &c)) {
            const HintCell* cell = ht_cell_at(*st, r, c);
            if (cell && !cell->text.empty() && app.window) {
                alg_clipboard_set_text(app.window, cell->text.c_str());
                return 1;
            }
        }
        return 0;
    }
    case ALG_WE_POINTER_DOWN_RIGHT: {
        float wx = 0.0f, wy = 0.0f;
        if (app.window) (void)alg_window_pointer_pos(app.window, &wx, &wy);
        (void)show_hint_panel_context_menu(app, wx, wy);
        return 1;
    }
    case ALG_WE_PAINT: {
        if (!info || !info->canvas) return 0;
        ht_paint(info->canvas, self, *st, app, b);
        return 1;
    }
    default:
        break;
    }
    return 0;
}

void hint_table_set_source(IdeApp& app, const std::string& hint_utf8) {
    if (!app.hint_table_view) return;
    if (auto* st = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_view));
        st && st->magic == kHintTableMagic) {
        if (!app.hint_doc.empty()) {
            // 优先用真实结构生成的表格文档（SDK 元数据 / 签名参数），不靠文本解析
            if (st->source_text != hint_utf8 || st->doc_dirty || st->doc.empty()) {
                st->source_text = hint_utf8;
                st->doc = app.hint_doc;
                st->doc_dirty = false;
                st->laid_out = false; // 文档变了必须重排，否则沿用旧布局
                st->scroll = 0.0f;
                st->sb_dragging = false;
                st->sel_seg = st->sel_row = st->sel_col = -1;
            }
        } else if (st->source_text != hint_utf8) {
            st->source_text = hint_utf8;
            st->doc_dirty = true;
            st->laid_out = false;
            st->scroll = 0.0f;
            st->sb_dragging = false;
            st->sel_seg = st->sel_row = st->sel_col = -1;
        }
        alg_widget_invalidate(app.hint_table_view);
    }
}

void hint_table_set_doc(IdeApp& app, const std::string& hint_utf8, const core::HintTableDoc& doc) {
    if (!app.hint_table_view) return;
    if (auto* st = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_view));
        st && st->magic == kHintTableMagic) {
        st->source_text = hint_utf8;
        st->doc = doc;
        st->doc_dirty = false;
        st->laid_out = false; // 强制重排：新文档绝不复用旧布局
        st->scroll = 0.0f;
        st->sb_dragging = false;
        st->sel_seg = st->sel_row = st->sel_col = -1;
        alg_widget_invalidate(app.hint_table_view);
    }
}

void hint_table_refresh_settings(IdeApp& app) {
    if (!app.hint_table_view) return;
    const auto& g = app.general_settings;
    alg_widget_set_font_family(app.hint_table_view,
        g.hint_table_font_family.empty() ? core::default_ide_hint_table_font_family()
                                         : g.hint_table_font_family.c_str());
    alg_widget_set_font_size(app.hint_table_view,
        static_cast<float>(std::clamp(g.hint_table_font_size, 8, 32)));
    alg_widget_set_font_weight(app.hint_table_view, 400);
    if (auto* st = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_view));
        st && st->magic == kHintTableMagic) {
        st->laid_out = false;
        st->scroll = std::min(st->scroll, std::max(0.0f, st->content_h));
    }
    alg_widget_invalidate(app.hint_table_view);
}

bool hint_table_mode_active(const IdeApp& app) {
    return app.general_settings.hint_view_mode == 1;
}

void apply_hint_view_mode(IdeApp& app, bool table_mode, bool persist) {
    app.general_settings.hint_view_mode = table_mode ? 1 : 0;
    if (persist) (void)core::save_ide_general_settings(app.general_settings);
    if (app.hint_memo) {
        alg_widget_set_visible(app.hint_memo, table_mode ? 0 : 1);
        algui::layout_item(app.hint_memo).flex_grow(table_mode ? 0.0f : 1.0f);
    }
    if (app.hint_table_view) {
        alg_widget_set_visible(app.hint_table_view, table_mode ? 1 : 0);
        algui::layout_item(app.hint_table_view).flex_grow(table_mode ? 1.0f : 0.0f);
        if (table_mode) {
            // 文本模式可能刚更新过编辑框，切到表格时以编辑框最新文本为准
            std::string src = app.hint_raw_text;
            if (src.empty() && app.hint_memo) {
                const char* t = alg_widget_get_text(app.hint_memo);
                if (t) src = t;
            }
            hint_table_set_source(app, src);
            hint_table_refresh_settings(app);
        }
        alg_widget_invalidate(app.hint_table_view);
    }
    if (app.window) alg_widget_invalidate(alg_window_root(app.window));
}


static alg_widget hint_table_overlay_widget(IdeApp& app) {
    if (!app.window) return 0;
    alg_widget root = alg_window_root(app.window);
    if (!root) return 0;
    if (app.hint_table_overlay) {
        // AlGUI 按子控件创建顺序绘制。新文档后仅重建一次浮层，不在 MOVE/PAINT 调整树。
        const auto count = alg_widget_child_count(root);
        if (count > 0 && alg_widget_child_at(root, count-1) == app.hint_table_overlay)
            return app.hint_table_overlay;
        hint_table_overlay_hide(app);
        alg_widget_destroy(app.hint_table_overlay);
        app.hint_table_overlay = 0;
    }
    const alg_rect zero{0, 0, 0, 0};
    app.hint_table_overlay = alg_widget_create_ex(root, "easycore.hint_table", &zero);
    if (!app.hint_table_overlay) return 0;
    alg_widget_set_visible(app.hint_table_overlay, 0);
    alg_widget_set_focusable(app.hint_table_overlay, 0);
    if (auto* st = static_cast<HintTableState*>(alg_widget_user_data(app.hint_table_overlay));
        st && st->magic == kHintTableMagic) {
        st->app = &app;
        st->overlay = true;
    }
    return app.hint_table_overlay;
}

void hint_table_overlay_show(IdeApp& app, const std::string& hint_utf8,
                             const core::HintTableDoc& doc, const alg_rect& anchor_rect,
                             std::string kind, float /*editor_top*/) {
    hint_table_overlay_hide(app);
    alg_widget w = hint_table_overlay_widget(app);
    if (!w) return;
    auto* st = static_cast<HintTableState*>(alg_widget_user_data(w));
    if (!st || st->magic != kHintTableMagic) return;
    st->app = &app;
    st->overlay = true;
    (void)hint_utf8;
    st->attribute_grid = use_attribute_grid(doc,kind);
    st->doc = st->attribute_grid ? quick_info_rows(doc,std::move(kind)) : classic_info_rows(doc,std::move(kind));
    if (st->doc.segs.front().rows.empty()) { hint_table_overlay_hide(app); return; }
    st->doc_dirty = false;
    st->laid_out = false;
    st->lay_w = -1.0f;
    st->scroll = 0.0f;
    st->content_h = 0.0f;
    st->table_w = 0.0f;
    st->rows.clear();
    st->sel_seg = st->sel_row = st->sel_col = -1;
    st->sb_dragging = st->sb_hover = false;
    st->overlay_anchor = anchor_rect;
    st->overlay_size = alg_size{-1, -1};
    // 字体跟随编辑器字体设置。
    const auto& es = app.editor_settings;
    const std::string& fam = es.font_family.empty() ? std::string(core::default_ide_code_font_family()) : es.font_family;
    alg_widget_set_font_family(w, fam.c_str());
    alg_widget_set_font_size(w, static_cast<float>(std::clamp(es.font_size, 11, 20)));
    alg_widget_set_font_weight(w, 400);
    alg_widget_set_text_wrap(w, 1);
    const auto ws = alg_window_client_size(app.window);
    if (ws.w <= 0 || ws.h <= 0) return;
    // 仅在显示器边界转换坐标。所有排版、字号、间距都保持 AlGUI 逻辑单位。
    const float scale = alg_window_dpi_scale(app.window);
    const auto origin = algui_dock_client_to_screen(app.window,{0,0});
    const float ax = anchor_rect.x;
    alg_rect work{0,0,ws.w,ws.h};
    alg_monitor_info screens[16]{};
    const int count = std::min(16, alg_window_monitors(app.window,screens,16));
    for (int i=0; i<count && scale>0; ++i) {
        const auto& m = screens[i]; const auto& r = m.work_area;
        const float px = (origin.x+ax)*scale, py = (origin.y+anchor_rect.y+anchor_rect.h*.5f)*scale;
        if (px<m.bounds.x || px>=m.bounds.x+m.bounds.w || py<m.bounds.y || py>=m.bounds.y+m.bounds.h || r.w<1 || r.h<1) continue;
        work={r.x/scale-origin.x,r.y/scale-origin.y,r.w/scale,r.h/scale};
        break;
    }
    auto layout = [&](alg_rect area) {
        const float above=anchor_rect.y-area.y-18, below=area.y+area.h-anchor_rect.y-anchor_rect.h-26;
        const float limit=std::max(42.f,std::max(above,below));
        auto size=measure_quick_info(app,w,*st,area.w-16,limit);
        if (st->content_h>limit && area.h-16>limit)
            size=measure_quick_info(app,w,*st,area.w-16,area.h-16);
        const bool placeBelow=below>=size.h || (above<size.h && below>=above);
        const float x=std::clamp(ax,area.x+8,std::max(area.x+8,area.x+area.w-size.w-8));
        const float y=std::clamp(placeBelow ? anchor_rect.y+anchor_rect.h+18 : anchor_rect.y-size.h-10,
                                 area.y+8,std::max(area.y+8,area.y+area.h-size.h-8));
        return alg_rect{std::floor(x),std::floor(y),size.w,size.h};
    };
    auto box=layout(work);
    if (scale>0 && (box.x<0 || box.y<0 || box.x+box.w>ws.w || box.y+box.h>ws.h)) {
        // 不使用菜单弹层：它会安装全窗鼠标捕获板，导致编辑器收不到移动事件。
        alg_window_desc wd{}; wd.struct_size=sizeof(wd); wd.flags=ALG_WINDOW_FRAMELESS|ALG_WINDOW_POPUP;
        wd.width=static_cast<int>(std::ceil(box.w)); wd.height=static_cast<int>(std::ceil(box.h));
        if (auto win=alg_window_create(app.engine,&wd)) {
            alg_window_set_background_color(win,app.light_theme ? kLightTipBg : alg_color{35,37,42,255});
            const auto place=[&](){
                const alg_desktop_rect target{static_cast<int>(std::lround((origin.x+box.x)*scale)),
                    static_cast<int>(std::lround((origin.y+box.y)*scale)),static_cast<int>(std::ceil(box.w*scale)),
                    static_cast<int>(std::ceil(box.h*scale))};
                return alg_window_restore_bounds(win,&target)!=0;
            };
            bool placed=place();
            const float actual=alg_window_dpi_scale(win);
            if (placed && actual>0 && std::abs(actual-scale)>.001f) {
                const float k=scale/actual;
                const auto logical=[&](float v,float base){return base+(v-base)*k;};
                box=layout({logical(work.x,ax),logical(work.y,anchor_rect.y),work.w*k,work.h*k});
                box.x= ax+(box.x-ax)/k; box.y=anchor_rect.y+(box.y-anchor_rect.y)/k;
                box.w/=k; box.h/=k; placed=place();
            }
            const auto size=alg_window_client_size(win);
            const alg_rect local{0,0,size.w,size.h};
            if (placed && size.w>0 && size.h>0) {
                const auto child=alg_widget_create_ex(alg_window_root(win),"easycore.hint_table",&local);
                auto* copy=child ? static_cast<HintTableState*>(alg_widget_user_data(child)) : nullptr;
                if (copy && copy->magic==kHintTableMagic) {
                    *copy=*st; copy->detached=0;
                    alg_widget_set_font_family(child,fam.c_str());
                    alg_widget_set_font_size(child,static_cast<float>(std::clamp(es.font_size,11,20)));
                    alg_widget_set_font_weight(child,400); alg_widget_set_text_wrap(child,1);
                    alg_widget_set_focusable(child,0); alg_widget_set_visible(child,1);
                    alg_widget_set_bounds(w,&box); st->detached=win;
                    algui_dock_show_drag_window(win); alg_widget_invalidate(child); return;
                }
            }
            alg_window_destroy(win);
        }
        box=layout({0,0,ws.w,ws.h});
    }
    alg_widget_set_bounds(w,&box);
    alg_widget_set_visible(w, 1);
    alg_widget_invalidate(w);
}

void hint_table_overlay_hide(IdeApp& app) {
    const auto w=app.hint_table_overlay;
    if (!w) return;
    if (alg_widget_is_visible(w)) {
        // set_visible 只改变命中与绘制状态。移动或销毁前提交完整旧矩形，
        // 否则编辑器局部刷新只能擦掉交叠部分，侧栏和其他面板会留下旧像素。
        alg_widget_invalidate(w);
        alg_widget_set_visible(w,0);
    }
    auto* st=static_cast<HintTableState*>(alg_widget_user_data(w));
    if (st && st->magic==kHintTableMagic && st->detached) {
        const auto popup=st->detached; st->detached=0;
        alg_window_destroy(popup);
    }
}

bool hint_table_overlay_visible(const IdeApp& app) {
    const auto w=app.hint_table_overlay;
    if (!w) return false;
    const auto* st=static_cast<const HintTableState*>(alg_widget_user_data(w));
    return alg_widget_is_visible(w) || (st && st->magic==kHintTableMagic && st->detached);
}

} // namespace easycore_ide
