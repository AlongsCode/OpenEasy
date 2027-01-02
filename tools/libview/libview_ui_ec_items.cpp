#include "libview_ui_paint_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace libview::ui {
using namespace detail;

// EcModule Subroutine / Class / Constant / Section Views

void LibViewApp::paint_ec_sub_list(alg_canvas* cv, int32_t asm_idx, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    std::vector<int32_t> indices;
    std::string heading;
    if (asm_idx >= 0 && static_cast<size_t>(asm_idx) < ec_assemblies.size()) {
        const auto& ag = ec_assemblies[static_cast<size_t>(asm_idx)];
        for (int32_t sid : ag.sub_indices) {
            if (!ec_public_only || ec_mod.subroutines[static_cast<size_t>(sid)].is_public) indices.push_back(sid);
        }
        heading = "程序集 · " + ag.name + " (" + std::to_string(indices.size()) + ")";
    } else {
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.subroutines.size()); ++i) {
            const auto& s = ec_mod.subroutines[static_cast<size_t>(i)];
            if (s.is_class_method) continue;
            if (!ec_public_only || s.is_public) indices.push_back(i);
        }
        heading = std::string(ec_public_only ? "公开子程序 (" : "全部子程序 (") + std::to_string(indices.size()) + ")";
    }

    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const alg_rect th{x, y + list_off, w, 30.0f};
    alg_canvas_fill_round_rect(cv, &th, 8.0f, p.surface);
    const alg_rect c1{x + 12.0f, y + list_off, 210.0f, 30.0f};
    const alg_rect c2{x + 226.0f, y + list_off, 96.0f, 30.0f};
    const alg_rect c3{x + 326.0f, y + list_off, std::max(60.0f, w - 338.0f), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "子程序名", &c1, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "返回值", &c2, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "备注说明（点击查看参数）", &c3, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    y += 35.0f;

    const float row_h = 36.0f;
    const float list_top = y;
    const float vis_top = detail_pane_rect.y - row_h;
    const float vis_bot = detail_pane_rect.y + detail_pane_rect.h + row_h;

    for (std::size_t k = 0; k < indices.size(); ++k) {
        const float ry = list_top + static_cast<float>(k) * row_h + list_off;
        if (ry + row_h < vis_top || ry > vis_bot) continue;
        const int32_t sid = indices[k];
        const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:sub:" + std::to_string(sid)});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (k % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 206.0f, row_h - 2.0f};
        const alg_rect r2{x + 226.0f, ry, 92.0f, row_h - 2.0f};
        const alg_rect r3{x + 326.0f, ry, std::max(60.0f, w - 338.0f), row_h - 2.0f};
        alg_canvas_push_clip_rect(cv, &r1);
        alg_canvas_draw_text_sized(cv, canvas_w, sub.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, sub.return_type.c_str(), &r2, p.emerald, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
        const std::string rem = sub.remark.empty() ? "-" : collapse_single_line(sub.remark, 84);
        alg_canvas_push_clip_rect(cv, &r3);
        alg_canvas_draw_text_sized(cv, canvas_w, rem.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
    }

    const float total_h = (list_top + sy - (detail_pane_rect.y + 18.0f)) +
                          static_cast<float>(indices.size()) * row_h + 22.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_sub_detail(alg_canvas* cv, int32_t sub_idx, const Palette& p) {
    if (sub_idx < 0 || static_cast<size_t>(sub_idx) >= ec_mod.subroutines.size()) return;
    const auto& sub = ec_mod.subroutines[static_cast<size_t>(sub_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_ec_action_btn(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const std::string title = (sub.is_class_method && !sub.assembly_name.empty())
                                  ? (sub.assembly_name + "." + sub.name) : sub.name;
    const alg_rect tr{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, title.c_str(), &tr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 36.0f;

    float tx = x;
    const std::string ret_lbl = "返回: " + sub.return_type + (sub.return_type_index >= 0 ? " →" : "");
    const float ret_w = draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, ret_lbl.c_str(),
                                        badge_fill(p.emerald, p.dark), badge_fg(p.emerald, p.dark),
                                        badge_border(p.emerald, p.dark), 11.0f, 8.5f);
    if (sub.return_type_index >= 0) {
        hit_buttons.push_back(HitButton{alg_rect{tx, y + s0, ret_w, 22.0f},
                                        HIT_SELECT_TREE_KEY, "ec:type:" + std::to_string(sub.return_type_index)});
    }
    tx += ret_w + 6.0f;
    tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, sub.is_public ? "公开" : "私有",
                          badge_fill(sub.is_public ? p.accent : p.amber, p.dark),
                          badge_fg(sub.is_public ? p.accent : p.amber, p.dark),
                          badge_border(sub.is_public ? p.accent : p.amber, p.dark), 10.8f, 8.0f) + 6.0f;
    if (!sub.assembly_name.empty()) {
        const std::string own = std::string(sub.is_class_method ? "类: " : "程序集: ") + sub.assembly_name;
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, own.c_str(),
                              p.surface, p.text_secondary, p.card_border, 10.8f, 8.0f) + 6.0f;
    }
    {
        char mbuf[64];
        std::snprintf(mbuf, sizeof(mbuf), "%d 局部 · %d 语句", sub.local_count, sub.statement_count);
        draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, mbuf, p.surface, p.text_muted, p.card_border, 10.6f, 7.5f);
    }
    y += 32.0f;

    const float s1 = card_enter_offset(1);
    float cx = x;
    cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制调用代码", 0, HIT_COPY_TEXT,
                             "已复制调用代码\n" + format_ec_sub_call(sub, false),
                             hover_hit_id, hit_buttons, p, true) + 8.0f;
    cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制带参说明", 0, HIT_COPY_TEXT,
                             "已复制带参调用格式\n" + format_ec_sub_call(sub, true),
                             hover_hit_id, hit_buttons, p) + 8.0f;
    draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制 .子程序 声明", 0, HIT_COPY_TEXT,
                       "已复制子程序声明代码\n" + format_ec_sub_decl(sub),
                       hover_hit_id, hit_buttons, p);
    y += 40.0f;

    const auto sig_lines = wrap_utf8_lines(cv, canvas_w, sub.signature, w - 28.0f, 12.4f, 6);
    const float sig_h = std::max(44.0f, 22.0f + static_cast<float>(sig_lines.size()) * 20.0f);
    const alg_rect sig_box{x, y + s1, w, sig_h};
    alg_canvas_fill_round_rect(cv, &sig_box, 10.0f, p.code_bg);
    alg_canvas_stroke_round_rect(cv, &sig_box, 10.0f, p.card_border, 1.0f);
    for (std::size_t i = 0; i < sig_lines.size(); ++i) {
        const alg_rect lr{x + 14.0f, y + s1 + 11.0f + static_cast<float>(i) * 20.0f, w - 28.0f, 19.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, sig_lines[i].c_str(), &lr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
    }
    y += sig_h + 14.0f;

    const float s2 = card_enter_offset(2);
    if (!sub.remark.empty()) {
        const auto rlines = wrap_utf8_lines(cv, canvas_w, sub.remark, w - 32.0f, 12.4f, 14);
        const float rh = 40.0f + static_cast<float>(rlines.size()) * 20.0f + 10.0f;
        const alg_rect rc{x, y + s2, w, rh};
        draw_elevated_card(cv, rc, 12.0f, p);
        const alg_rect rhr{x + 16.0f, y + s2 + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "子程序备注", &rhr, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
        for (std::size_t i = 0; i < rlines.size(); ++i) {
            const alg_rect lr{x + 16.0f, y + s2 + 36.0f + static_cast<float>(i) * 20.0f, w - 32.0f, 19.0f};
            alg_canvas_draw_text_sized(cv, canvas_w, rlines[i].c_str(), &lr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        }
        y += rh + 14.0f;
    }

    const float s3 = card_enter_offset(3);
    if (sub.args.empty()) {
        const alg_rect ac{x, y + s3, w, 46.0f};
        draw_elevated_card(cv, ac, 12.0f, p);
        const alg_rect ar{x + 16.0f, y + s3, w - 32.0f, 46.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "参数列表：无参数", &ar, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        y += 58.0f;
    } else {
        const float exp_w = std::max(140.0f, w - 300.0f);
        std::vector<std::vector<std::string>> wraps;
        std::vector<std::string> arg_flags;
        std::vector<float> hs;
        float tot_h = 0.0f;
        for (const auto& a : sub.args) {
            auto wl = wrap_utf8_lines(cv, canvas_w, a.remark.empty() ? "-" : a.remark, exp_w, 12.0f, 6);
            if (wl.empty()) wl.emplace_back("-");
            std::string flags;
            if (a.by_ref)   flags += "参考 ";
            if (a.optional) flags += "可空 ";
            if (a.is_array) flags += "数组 ";
            const float min_h = flags.empty() ? 38.0f : 48.0f;
            const float rh = std::max(min_h, 16.0f + static_cast<float>(wl.size()) * 19.0f);
            hs.push_back(rh);
            wraps.push_back(std::move(wl));
            arg_flags.push_back(std::move(flags));
            tot_h += rh;
        }
        const float card_h = 44.0f + tot_h + 10.0f;
        const alg_rect ac{x, y + s3, w, card_h};
        draw_elevated_card(cv, ac, 12.0f, p);
        const std::string ptitle = "参数列表 (" + std::to_string(sub.args.size()) + ")";
        const alg_rect phr{x + 16.0f, y + s3 + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, ptitle.c_str(), &phr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.2f);
        const alg_rect psep{x + 16.0f, y + s3 + 37.0f, w - 32.0f, 1.0f};
        alg_canvas_fill_rect(cv, &psep, p.hairline);

        float py = y + s3 + 43.0f;
        for (std::size_t i = 0; i < sub.args.size(); ++i) {
            const auto& a = sub.args[i];
            const float rh = hs[i];
            if (i > 0) {
                const alg_rect hl{x + 16.0f, py, w - 32.0f, 1.0f};
                alg_canvas_fill_rect(cv, &hl, with_alpha(p.hairline, 0.60f));
            }
            const std::string nm = std::to_string(i + 1) + ". " + a.name;
            const alg_rect nr{x + 16.0f, py + 7.0f, 136.0f, 20.0f};
            alg_canvas_push_clip_rect(cv, &nr);
            alg_canvas_draw_text_sized(cv, canvas_w, nm.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);

            const std::string tp = a.type_name + (a.is_array ? "[]" : "") + (a.target_type_index >= 0 ? " →" : "");
            const alg_rect tpr{x + 158.0f, py + 7.0f, 118.0f, 20.0f};
            if (a.target_type_index >= 0) {
                hit_buttons.push_back(HitButton{tpr, HIT_SELECT_TREE_KEY,
                                                "ec:type:" + std::to_string(a.target_type_index)});
                if (pt_in_rect(pointer_x, pointer_y, tpr)) {
                    const alg_rect pill{tpr.x - 4.0f, tpr.y - 1.0f, tpr.w + 4.0f, tpr.h + 2.0f};
                    alg_canvas_fill_round_rect(cv, &pill, 5.0f, badge_fill(p.accent_violet, p.dark));
                }
            }
            alg_canvas_push_clip_rect(cv, &tpr);
            alg_canvas_draw_text_sized(cv, canvas_w, tp.c_str(), &tpr,
                                       a.target_type_index >= 0 ? p.accent_violet : p.emerald,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
            alg_canvas_pop_clip(cv);

            if (!arg_flags[i].empty()) {
                const alg_rect flr{x + 158.0f, py + 27.0f, 118.0f, 16.0f};
                alg_canvas_draw_text_sized(cv, canvas_w, arg_flags[i].c_str(), &flr, p.amber, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 10.6f);
            }
            const auto& wl = wraps[i];
            for (std::size_t li = 0; li < wl.size(); ++li) {
                const alg_rect er{x + 282.0f, py + 7.0f + static_cast<float>(li) * 19.0f, exp_w, 19.0f};
                alg_canvas_draw_text_sized(cv, canvas_w, wl[li].c_str(), &er, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
            }
            py += rh;
        }
        y += card_h + 14.0f;
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_type_list(alg_canvas* cv, bool classes_only, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    std::vector<int32_t> indices;
    for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++i) {
        const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(i)];
        if (classes_only && tc.kind != EcTypeOrClass::Kind::Class) continue;
        if (!classes_only && tc.kind == EcTypeOrClass::Kind::Class) continue;
        if (ec_public_only && tc.kind != EcTypeOrClass::Kind::Form && !tc.is_public) continue;
        indices.push_back(i);
    }

    const std::string heading = std::string(classes_only ? "类模块 (" : "自定义数据类型与窗口 (") +
                                std::to_string(indices.size()) + ")";
    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const float row_h = 42.0f;
    for (std::size_t k = 0; k < indices.size(); ++k) {
        const float ry = y + static_cast<float>(k) * row_h + list_off;
        if (ry + row_h < detail_pane_rect.y - 42.0f || ry > detail_pane_rect.y + detail_pane_rect.h + 42.0f) continue;
        const int32_t ti = indices[k];
        const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
        const alg_rect rr{x, ry, w, row_h - 4.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:type:" + std::to_string(ti)});
        draw_elevated_card(cv, rr, 9.0f, p, pt_in_rect(pointer_x, pointer_y, rr) ? 0.7f : 0.0f);

        const alg_rect nr{x + 14.0f, ry, 210.0f, row_h - 4.0f};
        alg_canvas_push_clip_rect(cv, &nr);
        alg_canvas_draw_text_sized(cv, canvas_w, tc.name.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.6f);
        alg_canvas_pop_clip(cv);
        std::string meta = std::to_string(tc.members.size()) + " 成员";
        if (tc.kind == EcTypeOrClass::Kind::Class) meta += " · " + std::to_string(tc.method_indices.size()) + " 方法";
        if (!tc.base_name.empty()) meta += " · 基类: " + tc.base_name;
        const alg_rect mr{x + 228.0f, ry, std::max(60.0f, w - 242.0f), row_h - 4.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, meta.c_str(), &mr, p.text_secondary, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.8f);
    }

    const float total_h = 56.0f + static_cast<float>(indices.size()) * row_h + 20.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_type_detail(alg_canvas* cv, int32_t type_idx, const Palette& p) {
    if (type_idx < 0 || static_cast<size_t>(type_idx) >= ec_mod.types_and_classes.size()) return;
    const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(type_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_ec_action_btn(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const alg_rect tr{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, tc.name.c_str(), &tr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 36.0f;

    float tx = x;
    const char* kind_lbl = tc.kind == EcTypeOrClass::Kind::Class ? "类模块"
                           : (tc.kind == EcTypeOrClass::Kind::Form ? "窗口" : "自定义数据类型");
    tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, kind_lbl,
                          badge_fill(p.accent_violet, p.dark), badge_fg(p.accent_violet, p.dark),
                          badge_border(p.accent_violet, p.dark), 11.0f, 8.5f) + 6.0f;
    if (tc.name_stripped) {
        char idbuf[32];
        std::snprintf(idbuf, sizeof(idbuf), "0x%08X", static_cast<unsigned>(tc.id));
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, "私有 · .ec 编译已剥离原名",
                              badge_fill(p.amber, p.dark), badge_fg(p.amber, p.dark),
                              badge_border(p.amber, p.dark), 10.6f, 8.0f) + 6.0f;
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, idbuf,
                              p.surface, p.text_muted, p.card_border, 10.4f, 7.5f) + 6.0f;
    } else if (!tc.is_public && tc.kind != EcTypeOrClass::Kind::Form) {
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, "私有",
                              badge_fill(p.amber, p.dark), badge_fg(p.amber, p.dark),
                              badge_border(p.amber, p.dark), 10.6f, 8.0f) + 6.0f;
    }
    if (!tc.base_name.empty()) {
        const std::string blbl = "基类: " + tc.base_name + (tc.base_type_index >= 0 ? " →" : "");
        const float bw = draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, blbl.c_str(),
                                         p.surface, tc.base_type_index >= 0 ? p.accent_violet : p.text_secondary,
                                         p.card_border, 10.8f, 8.0f);
        if (tc.base_type_index >= 0) {
            hit_buttons.push_back(HitButton{alg_rect{tx, y + s0, bw, 22.0f},
                                            HIT_SELECT_TREE_KEY, "ec:type:" + std::to_string(tc.base_type_index)});
        }
        tx += bw + 6.0f;
    }
    if (!tc.name_stripped) {
        draw_ec_action_btn(cv, canvas_w, tx + 4.0f, y - 3.0f + s0, 28.0f, "复制变量声明", 0, HIT_COPY_TEXT,
                           "已复制类/类型变量声明\n.局部变量 变量1, " + tc.name,
                           hover_hit_id, hit_buttons, p);
    }
    y += 36.0f;

    if (tc.kind == EcTypeOrClass::Kind::Class) {
        std::size_t vis_methods = 0;
        for (int32_t sid : tc.method_indices) {
            if (sid < 0 || static_cast<size_t>(sid) >= ec_mod.subroutines.size()) continue;
            if (ec_public_only && !ec_mod.subroutines[static_cast<size_t>(sid)].is_public) continue;
            ++vis_methods;
        }
        const std::string lbls[2] = {
            "类方法 (" + std::to_string(vis_methods) + ")",
            "内部成员变量 (" + std::to_string(tc.members.size()) + ")",
        };
        float sx = x;
        for (int i = 0; i < 2; ++i) {
            const float btn_w = (i == 0) ? 124.0f : 148.0f;
            const alg_rect sr{sx, y, btn_w, 31.0f};
            hit_buttons.push_back(HitButton{sr, HIT_EC_TYPE_SUBTAB_BASE + i, {}});
            const bool sel = (ec_type_subtab == i);
            alg_canvas_fill_round_rect(cv, &sr, 8.0f, sel ? badge_fill(p.emerald, p.dark) : p.surface);
            alg_canvas_stroke_round_rect(cv, &sr, 8.0f, sel ? badge_border(p.emerald, p.dark) : p.card_border, 1.0f);
            alg_canvas_draw_text_sized(cv, canvas_w, lbls[i].c_str(), &sr,
                                       sel ? badge_fg(p.emerald, p.dark) : p.text_secondary,
                                       ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 12.0f);
            sx += btn_w + 8.0f;
        }
        y += 42.0f;
    }

    const float list_off = card_enter_offset(1);
    const bool show_members = (tc.kind != EcTypeOrClass::Kind::Class) || (ec_type_subtab == 1);
    if (show_members) {
        std::string note_text;
        if (tc.kind == EcTypeOrClass::Kind::Class && !tc.members.empty()) {
            bool has_stripped_ref = false;
            for (const auto& m : tc.members) {
                if (m.target_type_index >= 0 &&
                    static_cast<size_t>(m.target_type_index) < ec_mod.types_and_classes.size() &&
                    ec_mod.types_and_classes[static_cast<size_t>(m.target_type_index)].name_stripped) {
                    has_stripped_ref = true;
                    break;
                }
            }
            note_text = has_stripped_ref
                            ? "说明：类成员变量仅类内部使用；「私有结构#N」原名已被 .ec 编译器剥离，点击可查看其字段布局"
                            : "说明：类成员变量仅类内部使用，点击带箭头的类型名可跳转查看定义";
        } else if (tc.name_stripped && !tc.members.empty()) {
            note_text = "说明：该私有自定义类型的原名已被 .ec 编译器剥离，以下为模块中保留的真实字段类型布局";
        }
        if (!note_text.empty()) {
            const auto nlines = wrap_utf8_lines(cv, canvas_w, note_text, w - 4.0f, 11.2f, 2);
            for (std::size_t ni = 0; ni < nlines.size(); ++ni) {
                const alg_rect note{x + 2.0f, y + list_off - 4.0f + static_cast<float>(ni) * 17.0f, w - 4.0f, 17.0f};
                alg_canvas_draw_text_sized(cv, canvas_w, nlines[ni].c_str(), &note,
                                           p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.2f);
            }
            y += 6.0f + static_cast<float>(nlines.size()) * 17.0f;
        }
        for (const auto& m : tc.members) {
            const float ry = y + list_off;
            const alg_rect rr{x, ry, w, 38.0f};
            const bool clickable = (m.target_type_index >= 0);
            if (clickable) {
                hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY,
                                                "ec:type:" + std::to_string(m.target_type_index)});
            }
            const bool hovered = clickable && pt_in_rect(pointer_x, pointer_y, rr);
            draw_elevated_card(cv, rr, 9.0f, p, hovered ? 0.7f : 0.0f);
            const alg_rect r1{x + 14.0f, ry, 174.0f, 38.0f};
            const alg_rect r2{x + 192.0f, ry, 156.0f, 38.0f};
            const alg_rect r3{x + 354.0f, ry, std::max(50.0f, w - 368.0f), 38.0f};
            std::string tp = m.type_name + m.array_dims + (m.by_ref ? " (传址)" : "");
            if (clickable) tp += " →";
            alg_canvas_push_clip_rect(cv, &r1);
            alg_canvas_draw_text_sized(cv, canvas_w, m.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r2);
            alg_canvas_draw_text_sized(cv, canvas_w, tp.c_str(), &r2,
                                       clickable ? p.accent_violet : p.emerald,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r3);
            alg_canvas_draw_text_sized(cv, canvas_w, m.remark.empty() ? "-" : m.remark.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            y += 42.0f;
        }
    } else {
        for (int32_t sid : tc.method_indices) {
            if (sid < 0 || static_cast<size_t>(sid) >= ec_mod.subroutines.size()) continue;
            const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
            if (ec_public_only && !sub.is_public) continue;
            const float ry = y + list_off;
            const alg_rect rr{x, ry, w, 38.0f};
            hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:sub:" + std::to_string(sid)});
            draw_elevated_card(cv, rr, 9.0f, p, pt_in_rect(pointer_x, pointer_y, rr) ? 0.7f : 0.0f);
            const alg_rect r1{x + 14.0f, ry, 194.0f, 38.0f};
            const alg_rect r2{x + 212.0f, ry, 96.0f, 38.0f};
            const alg_rect r3{x + 312.0f, ry, std::max(50.0f, w - 326.0f), 38.0f};
            alg_canvas_push_clip_rect(cv, &r1);
            alg_canvas_draw_text_sized(cv, canvas_w, sub.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r2);
            alg_canvas_draw_text_sized(cv, canvas_w, sub.return_type.c_str(), &r2, p.emerald, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            const std::string rem = sub.remark.empty() ? "-" : collapse_single_line(sub.remark, 78);
            alg_canvas_push_clip_rect(cv, &r3);
            alg_canvas_draw_text_sized(cv, canvas_w, rem.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            y += 42.0f;
        }
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_const_list(alg_canvas* cv, EcConstantItem::Kind filter_kind,
                                     const char* title, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    std::vector<int32_t> indices;
    for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.consts_and_dlls.size()); ++i) {
        const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(i)];
        const bool kind_ok = (filter_kind == EcConstantItem::Kind::Picture)
                                 ? (it.kind == EcConstantItem::Kind::Picture || it.kind == EcConstantItem::Kind::Sound)
                                 : (it.kind == filter_kind);
        if (!kind_ok) continue;
        if (ec_public_only && !it.is_public &&
            it.kind != EcConstantItem::Kind::Picture && it.kind != EcConstantItem::Kind::Sound) continue;
        indices.push_back(i);
    }

    const std::string heading = std::string(title) + " (" + std::to_string(indices.size()) + ")";
    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const float row_h = 36.0f;
    const float list_top = y;
    for (std::size_t k = 0; k < indices.size(); ++k) {
        const float ry = list_top + static_cast<float>(k) * row_h + list_off;
        if (ry + row_h < detail_pane_rect.y - row_h || ry > detail_pane_rect.y + detail_pane_rect.h + row_h) continue;
        const int32_t ci = indices[k];
        const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(ci)];
        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:const:" + std::to_string(ci)});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (k % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 194.0f, row_h - 2.0f};
        const alg_rect r2{x + 210.0f, ry, 126.0f, row_h - 2.0f};
        const alg_rect r3{x + 340.0f, ry, std::max(60.0f, w - 352.0f), row_h - 2.0f};
        alg_canvas_push_clip_rect(cv, &r1);
        alg_canvas_draw_text_sized(cv, canvas_w, it.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        const std::string mid = (it.kind == EcConstantItem::Kind::DllCommand && !it.dll_library.empty())
                                    ? it.dll_library : it.type_label;
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, mid.c_str(), &r2,
                                   it.kind == EcConstantItem::Kind::DllCommand ? p.rose : p.amber,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
        const std::string val = collapse_single_line(
            it.kind == EcConstantItem::Kind::DllCommand ? it.dll_api : (it.value_or_sig.empty() ? it.remark : it.value_or_sig), 84);
        alg_canvas_push_clip_rect(cv, &r3);
        alg_canvas_draw_text_sized(cv, canvas_w, val.empty() ? "-" : val.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
    }

    const float total_h = 56.0f + static_cast<float>(indices.size()) * row_h + 20.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_const_detail(alg_canvas* cv, int32_t const_idx, const Palette& p) {
    if (const_idx < 0 || static_cast<size_t>(const_idx) >= ec_mod.consts_and_dlls.size()) return;
    const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(const_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_ec_action_btn(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const std::string heading = (it.kind == EcConstantItem::Kind::Constant ? "#" : "") + it.name;
    const alg_rect tr{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &tr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 40.0f;

    float cx = x;
    const float s1 = card_enter_offset(1);
    if (it.kind == EcConstantItem::Kind::DllCommand) {
        cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制 .DLL命令 声明", 0, HIT_COPY_TEXT,
                                 "已复制 .DLL命令 完整声明\n" + format_ec_dll_decl(it),
                                 hover_hit_id, hit_buttons, p, true, p.rose) + 8.0f;
        if (!it.dll_api.empty()) {
            cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制 API 名", 0, HIT_COPY_TEXT,
                                     "已复制导出函数名\n" + it.dll_api, hover_hit_id, hit_buttons, p) + 8.0f;
        }
    } else {
        cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制名称", 0, HIT_COPY_TEXT,
                                 "已复制名称\n" + heading, hover_hit_id, hit_buttons, p, true) + 8.0f;
    }
    if (!it.value_or_sig.empty()) {
        draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制值 / 签名", 0, HIT_COPY_TEXT,
                           "已复制值/签名\n" + it.value_or_sig, hover_hit_id, hit_buttons, p);
    }
    y += 44.0f;

    std::vector<std::pair<std::string, std::string>> rows;
    rows.emplace_back("名称", it.name);
    rows.emplace_back("返回/类型", it.type_label);
    rows.emplace_back("可见性", it.is_public ? "公开" : "私有");
    if (!it.dll_library.empty())  rows.emplace_back("导入库文件", it.dll_library);
    if (!it.dll_api.empty())      rows.emplace_back("库中导出 API", it.dll_api);
    if (it.byte_size > 0)         rows.emplace_back("资源体积", format_byte_size(it.byte_size));
    if (!it.value_or_sig.empty()) rows.emplace_back("值 / 签名", collapse_single_line(it.value_or_sig, 140));
    if (!it.remark.empty())       rows.emplace_back("备注", collapse_single_line(it.remark, 140));
    y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(2), w,
                         it.kind == EcConstantItem::Kind::DllCommand ? "DLL 导入函数信息" : "项目详情", rows, p) + 14.0f;

    if (!it.dll_args.empty()) {
        std::vector<std::pair<std::string, std::string>> arows;
        for (std::size_t i = 0; i < it.dll_args.size(); ++i) {
            const auto& a = it.dll_args[i];
            arows.emplace_back(std::to_string(i + 1) + ". " + a.name,
                               a.type_name + (a.by_ref ? " (传址)" : "") + (a.is_array ? "[]" : "") +
                               (a.remark.empty() ? "" : (" · " + collapse_single_line(a.remark, 48))));
        }
        y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(3), w, "DLL 参数表", arows, p) + 14.0f;
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_sections(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    const float s0 = card_enter_offset(0);
    const alg_rect hr{x, y + s0, w - 226.0f, 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "归档段结构与模块 JSON", &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    draw_ec_action_btn(cv, canvas_w, x + w - 216.0f, y + s0, 30.0f, "复制 JSON", 0, HIT_JSON_COPY, {},
                       hover_hit_id, hit_buttons, p);
    draw_ec_action_btn(cv, canvas_w, x + w - 104.0f, y + s0, 30.0f, "导出文件", 2, HIT_JSON_SAVE, {},
                       hover_hit_id, hit_buttons, p, true);
    y += 42.0f;

    if (!ec_mod.sections.empty()) {
        const float cy = y + card_enter_offset(1);
        uint64_t max_b = 1;
        for (const auto& s : ec_mod.sections) max_b = std::max(max_b, s.bytes);
        const float rh = 32.0f;
        const float sh = 44.0f + static_cast<float>(ec_mod.sections.size()) * rh + 8.0f;
        const alg_rect sc{x, cy, w, sh};
        draw_elevated_card(cv, sc, 12.0f, p);
        const alg_rect shr{x + 16.0f, cy + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "二进制归档段清单", &shr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.0f);
        const alg_rect ssep{x + 16.0f, cy + 37.0f, w - 32.0f, 1.0f};
        alg_canvas_fill_rect(cv, &ssep, p.hairline);

        float ry = cy + 43.0f;
        for (const auto& s : ec_mod.sections) {
            char hexbuf[32];
            std::snprintf(hexbuf, sizeof(hexbuf), "0x%08X", s.id);
            const float bw = draw_pill_badge(cv, canvas_w, x + 16.0f, ry + 6.0f, 20.0f, hexbuf,
                                             p.surface, p.accent, p.card_border, 10.4f, 7.0f);
            const alg_rect nr{x + 26.0f + bw, ry, 162.0f, rh};
            alg_canvas_push_clip_rect(cv, &nr);
            alg_canvas_draw_text_sized(cv, canvas_w, s.name.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.2f);
            alg_canvas_pop_clip(cv);

            const float bar_x = x + 194.0f + bw;
            const float bar_w = std::max(50.0f, w - (194.0f + bw) - 96.0f);
            const alg_rect track{bar_x, ry + 13.0f, bar_w, 6.0f};
            alg_canvas_fill_round_rect(cv, &track, 3.0f, p.surface);
            const float fill_w = std::max(4.0f, bar_w * static_cast<float>(s.bytes) / static_cast<float>(max_b));
            const alg_rect fill{bar_x, ry + 13.0f, fill_w, 6.0f};
            alg_canvas_fill_round_rect(cv, &fill, 3.0f, p.emerald);

            const std::string sz = format_byte_size(s.bytes);
            const alg_rect szr{x + w - 92.0f, ry, 76.0f, rh};
            alg_canvas_draw_text_sized(cv, canvas_w, sz.c_str(), &szr, p.text_secondary, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.4f);
            ry += rh;
        }
        y += sh + 14.0f;
    }

    const float s2 = card_enter_offset(2);
    const std::string preview = ec_mod.summary_json.size() > 6400
                                    ? (ec_mod.summary_json.substr(0, 6400) + "\n...（完整 JSON 请点击右上角复制/导出）")
                                    : ec_mod.summary_json;
    const auto lines = wrap_utf8_lines(cv, canvas_w, preview, w - 28.0f, 11.8f, 90);
    const float jh = 26.0f + static_cast<float>(lines.size()) * 18.0f;
    const alg_rect jb{x, y + s2, w, jh};
    alg_canvas_fill_round_rect(cv, &jb, 12.0f, p.code_bg);
    alg_canvas_stroke_round_rect(cv, &jb, 12.0f, p.card_border, 1.0f);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const alg_rect lr{x + 14.0f, y + s2 + 13.0f + static_cast<float>(i) * 18.0f, w - 28.0f, 17.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, lines[i].c_str(), &lr, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
    }
    y += jh + 16.0f;

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

} // namespace libview::ui
