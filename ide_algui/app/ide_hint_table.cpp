#include "ide_hint_table.hpp"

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
    const alg_color line_col = ht_hex_color(g.hint_table_line_color, alg_color{82, 91, 104, 255});
    const float line_w = static_cast<float>(std::clamp(g.hint_table_line_width, 1, 4));
    const int style = (g.hint_table_line_style == "dashed") ? 1
                    : (g.hint_table_line_style == "dotted") ? 2
                    : (g.hint_table_line_style == "dashdot") ? 3 : 0;
    const bool lt = app.light_theme;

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
                const int weight = (row.kind >= 1 && row.kind <= 3)
                                       ? (g.hint_table_font_bold ? 700 : 600)
                                       : 400;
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

} // namespace easycore_ide
