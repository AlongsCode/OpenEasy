#include "ide_hint_table_internal.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

namespace easycore_ide::hint_detail {

namespace {

// ---- 数据类型：摘要段 + 成员段 + 组件事件段 + 成员命令段 ----
struct HtDtMember {
    std::string name, english, type, note;
    bool is_elem = false;
};

struct HtDtEvent {
    std::string name, desc, ret;
    std::vector<HtParam> params;
};

// ---- 通用回退解析：标签行 / 参数块 / 成员块 / 纯文本 ----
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

HintTableDoc ht_build_doc_from_lines(const HintLines& lines) {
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

} // namespace

bool ht_parse_datatype_doc(const HintLines& lines, HintTableDoc& doc) {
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

} // namespace easycore_ide::hint_detail

namespace easycore_ide {

HintTableDoc build_hint_table_doc(const std::string& hint_utf8) {
    return hint_detail::ht_build_doc_from_lines(hint_detail::ht_split_lines(hint_utf8));
}

} // namespace easycore_ide
