#include "libview_ui_paint_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace libview::ui {
using namespace detail;

// SupportLib Command Group / Detail / Type / Constant / JSON

void LibViewApp::paint_lib_cmd_list(alg_canvas* cv, int32_t cat_idx, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    std::vector<int32_t> indices;
    std::string heading;
    if (cat_idx >= 0 && static_cast<size_t>(cat_idx) < cmd_categories.size()) {
        indices = cmd_cat_items[static_cast<size_t>(cat_idx)];
        heading = "命令分类 · " + cmd_categories[static_cast<size_t>(cat_idx)] +
                  " (" + std::to_string(indices.size()) + ")";
    } else {
        heading = "全部支持库命令 (" + std::to_string(lib.meta.commands.size()) + ")";
        indices.reserve(lib.meta.commands.size());
        for (int32_t i = 0; i < static_cast<int32_t>(lib.meta.commands.size()); ++i) indices.push_back(i);
    }

    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const alg_rect th{x, y + list_off, w, 30.0f};
    alg_canvas_fill_round_rect(cv, &th, 8.0f, p.surface);
    const alg_rect c1{x + 12.0f, y + list_off, 180.0f, 30.0f};
    const alg_rect c2{x + 196.0f, y + list_off, 102.0f, 30.0f};
    const alg_rect c3{x + 302.0f, y + list_off, std::max(60.0f, w - 314.0f), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "命令名称", &c1, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "返回值", &c2, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "说明（点击查看参数）", &c3, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    y += 35.0f;

    const float row_h = 36.0f;
    const float list_top = y;
    const float vis_top = detail_pane_rect.y - row_h;
    const float vis_bot = detail_pane_rect.y + detail_pane_rect.h + row_h;

    for (std::size_t k = 0; k < indices.size(); ++k) {
        const float ry = list_top + static_cast<float>(k) * row_h + list_off;
        if (ry + row_h < vis_top || ry > vis_bot) continue;
        const int32_t cid = indices[k];
        const auto& cmd = lib.meta.commands[static_cast<size_t>(cid)];

        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "lib:cmd:" + std::to_string(cid)});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (k % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 178.0f, row_h - 2.0f};
        const alg_rect r2{x + 196.0f, ry, 100.0f, row_h - 2.0f};
        const alg_rect r3{x + 302.0f, ry, std::max(60.0f, w - 314.0f), row_h - 2.0f};
        const std::string ret = decode_data_type_name(cmd.return_type, &lib.meta);
        alg_canvas_push_clip_rect(cv, &r1);
        alg_canvas_draw_text_sized(cv, canvas_w, cmd.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, ret.c_str(), &r2, p.accent, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
        alg_canvas_push_clip_rect(cv, &r3);
        alg_canvas_draw_text_sized(cv, canvas_w, cmd.explain.empty() ? "-" : cmd.explain.c_str(), &r3,
                                   p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
    }

    const float total_h = (list_top + sy - (detail_pane_rect.y + 18.0f)) +
                          static_cast<float>(indices.size()) * row_h + 22.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_lib_cmd_detail(alg_canvas* cv, int32_t cmd_idx, const Palette& p) {
    if (cmd_idx < 0 || static_cast<size_t>(cmd_idx) >= lib.meta.commands.size()) return;
    const auto& cmd = lib.meta.commands[static_cast<size_t>(cmd_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_action_button(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const alg_rect title_r{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, cmd.name.c_str(), &title_r, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 36.0f;

    float tx = x;
    const std::string ret = decode_data_type_name(cmd.return_type, &lib.meta);
    tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, ("返回: " + ret).c_str(),
                          badge_fill(p.accent, p.dark), badge_fg(p.accent, p.dark),
                          badge_border(p.accent, p.dark), 11.0f, 8.5f) + 6.0f;
    if (!cmd.english.empty()) {
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, cmd.english.c_str(),
                              p.surface, p.text_secondary, p.card_border, 10.8f, 8.0f) + 6.0f;
    }
    const std::string lvl = decode_user_level_name(cmd.user_level);
    tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, lvl.c_str(),
                          p.surface, p.text_muted, p.card_border, 10.8f, 7.5f) + 6.0f;
    for (const auto& tg : decode_cmd_state_tags(cmd.state)) {
        if (tx > x + w - 90.0f) break;
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, tg.c_str(),
                              badge_fill(p.amber, p.dark), badge_fg(p.amber, p.dark),
                              badge_border(p.amber, p.dark), 10.6f, 7.5f) + 6.0f;
    }
    y += 32.0f;

    const float s1 = card_enter_offset(1);
    float cx = x;
    cx += draw_action_button(cv, canvas_w, cx, y + s1, 30.0f, "复制调用代码", 0, HIT_COPY_TEXT,
                             "已复制命令调用代码\n" + format_lib_cmd_call(lib.meta, cmd, false),
                             hover_hit_id, hit_buttons, p, true) + 8.0f;
    cx += draw_action_button(cv, canvas_w, cx, y + s1, 30.0f, "复制带参说明", 0, HIT_COPY_TEXT,
                             "已复制带参调用格式\n" + format_lib_cmd_call(lib.meta, cmd, true),
                             hover_hit_id, hit_buttons, p) + 8.0f;
    cx += draw_action_button(cv, canvas_w, cx, y + s1, 30.0f, "复制完整声明", 0, HIT_COPY_TEXT,
                             "已复制命令完整说明\n" + format_lib_cmd_decl(lib.meta, cmd),
                             hover_hit_id, hit_buttons, p) + 8.0f;
    if (!cmd.symbol.empty() && cx < x + w - 130.0f) {
        draw_action_button(cv, canvas_w, cx, y + s1, 30.0f, ("C: " + cmd.symbol).c_str(), 0,
                           HIT_COPY_TEXT, "已复制 C 导出符号\n" + cmd.symbol,
                           hover_hit_id, hit_buttons, p);
    }
    y += 40.0f;

    const std::string sig = format_command_signature(lib.meta, cmd);
    const auto sig_lines = wrap_utf8_lines(cv, canvas_w, sig, w - 28.0f, 12.4f, 6);
    const float sig_h = std::max(44.0f, 22.0f + static_cast<float>(sig_lines.size()) * 20.0f);
    const alg_rect sig_box{x, y + s1, w, sig_h};
    alg_canvas_fill_round_rect(cv, &sig_box, 10.0f, p.code_bg);
    alg_canvas_stroke_round_rect(cv, &sig_box, 10.0f, p.card_border, 1.0f);
    for (std::size_t i = 0; i < sig_lines.size(); ++i) {
        const alg_rect lr{x + 14.0f, y + s1 + 11.0f + static_cast<float>(i) * 20.0f, w - 28.0f, 19.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, sig_lines[i].c_str(), &lr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
    }
    y += sig_h + 14.0f;

    const float s2 = card_enter_offset(2);
    const ArchDiffInfo diff = inspect_command_arch_diff(lib.meta, cmd_idx, "x64");
    if (diff.has_diff) {
        const float dh = 40.0f;
        const alg_rect db{x, y + s2, w, dh};
        alg_canvas_fill_round_rect(cv, &db, 10.0f, badge_fill(p.amber, p.dark));
        alg_canvas_stroke_round_rect(cv, &db, 10.0f, badge_border(p.amber, p.dark), 1.0f);
        std::string msg = "x86 / x64 签名差异：";
        if (diff.ret_changed) msg += "返回 " + diff.x86_ret + " → " + diff.x64_ret + "  ";
        for (const auto& ad : diff.arg_diffs) {
            msg += "参数#" + std::to_string(ad.first + 1) + " " + ad.second.first + " → " + ad.second.second + "  ";
        }
        const alg_rect mr{x + 14.0f, y + s2, w - 28.0f, dh};
        alg_canvas_draw_text_sized(cv, canvas_w, msg.c_str(), &mr, badge_fg(p.amber, p.dark),
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
        y += dh + 12.0f;
    }

    if (!cmd.explain.empty()) {
        const auto elines = wrap_utf8_lines(cv, canvas_w, cmd.explain, w - 32.0f, 12.4f, 14);
        const float eh = 40.0f + static_cast<float>(elines.size()) * 20.0f + 10.0f;
        const alg_rect ec{x, y + s2, w, eh};
        draw_elevated_card(cv, ec, 12.0f, p);
        const alg_rect ehr{x + 16.0f, y + s2 + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "命令说明", &ehr, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
        for (std::size_t i = 0; i < elines.size(); ++i) {
            const alg_rect lr{x + 16.0f, y + s2 + 36.0f + static_cast<float>(i) * 20.0f, w - 32.0f, 19.0f};
            alg_canvas_draw_text_sized(cv, canvas_w, elines[i].c_str(), &lr, p.text,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        }
        y += eh + 14.0f;
    }

    const float s3 = card_enter_offset(3);
    if (cmd.args.empty()) {
        const alg_rect ac{x, y + s3, w, 46.0f};
        draw_elevated_card(cv, ac, 12.0f, p);
        const alg_rect ar{x + 16.0f, y + s3, w - 32.0f, 46.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "参数列表：无参数", &ar, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        y += 58.0f;
    } else {
        const float exp_w = std::max(140.0f, w - 300.0f);
        std::vector<std::vector<std::string>> arg_wraps;
        std::vector<std::string> arg_subs;
        std::vector<float> arg_hs;
        float total_arg_h = 0.0f;
        for (const auto& a : cmd.args) {
            auto wl = wrap_utf8_lines(cv, canvas_w, a.explain.empty() ? "-" : a.explain, exp_w, 12.0f, 6);
            if (wl.empty()) wl.emplace_back("-");
            std::string sub_t;
            for (const auto& tg : decode_arg_state_tags(a.state)) {
                if (!sub_t.empty()) sub_t += " · ";
                sub_t += tg;
            }
            if (a.default_value.has_value()) {
                if (!sub_t.empty()) sub_t += " · ";
                sub_t += "默认=" + format_typed_default(*a.default_value);
            }
            const float min_h = sub_t.empty() ? 38.0f : 48.0f;
            const float rh = std::max(min_h, 16.0f + static_cast<float>(wl.size()) * 19.0f);
            arg_hs.push_back(rh);
            arg_wraps.push_back(std::move(wl));
            arg_subs.push_back(std::move(sub_t));
            total_arg_h += rh;
        }
        const float card_h = 44.0f + total_arg_h + 10.0f;
        const alg_rect ac{x, y + s3, w, card_h};
        draw_elevated_card(cv, ac, 12.0f, p);

        const std::string ptitle = "参数列表 (" + std::to_string(cmd.args.size()) + ")";
        const alg_rect phr{x + 16.0f, y + s3 + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, ptitle.c_str(), &phr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.2f);
        const alg_rect psep{x + 16.0f, y + s3 + 37.0f, w - 32.0f, 1.0f};
        alg_canvas_fill_rect(cv, &psep, p.hairline);

        float py = y + s3 + 43.0f;
        for (std::size_t i = 0; i < cmd.args.size(); ++i) {
            const auto& a = cmd.args[i];
            const float rh = arg_hs[i];
            if (i > 0) {
                const alg_rect hl{x + 16.0f, py, w - 32.0f, 1.0f};
                alg_canvas_fill_rect(cv, &hl, with_alpha(p.hairline, 0.60f));
            }
            const std::string nm = std::to_string(i + 1) + ". " + (a.name.empty() ? "未命名" : a.name);
            const alg_rect nr{x + 16.0f, py + 7.0f, 136.0f, 20.0f};
            alg_canvas_push_clip_rect(cv, &nr);
            alg_canvas_draw_text_sized(cv, canvas_w, nm.c_str(), &nr, p.text,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);

            const std::string tp = decode_data_type_name(a.type, &lib.meta);
            const alg_rect tpr{x + 158.0f, py + 7.0f, 118.0f, 20.0f};
            alg_canvas_push_clip_rect(cv, &tpr);
            alg_canvas_draw_text_sized(cv, canvas_w, tp.c_str(), &tpr, p.accent,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
            alg_canvas_pop_clip(cv);

            if (!arg_subs[i].empty()) {
                const alg_rect str{x + 158.0f, py + 27.0f, 118.0f, 16.0f};
                alg_canvas_push_clip_rect(cv, &str);
                alg_canvas_draw_text_sized(cv, canvas_w, arg_subs[i].c_str(), &str, p.text_muted,
                                           ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 10.6f);
                alg_canvas_pop_clip(cv);
            }

            const auto& wl = arg_wraps[i];
            for (std::size_t li = 0; li < wl.size(); ++li) {
                const alg_rect er{x + 282.0f, py + 7.0f + static_cast<float>(li) * 19.0f, exp_w, 19.0f};
                alg_canvas_draw_text_sized(cv, canvas_w, wl[li].c_str(), &er, p.text_secondary,
                                           ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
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

void LibViewApp::paint_lib_type_list(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    const std::string heading = "数据类型与窗口组件 (" + std::to_string(lib.meta.types.size()) + ")";
    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const float row_h = 42.0f;
    for (std::size_t i = 0; i < lib.meta.types.size(); ++i) {
        const float ry = y + static_cast<float>(i) * row_h + list_off;
        if (ry + row_h < detail_pane_rect.y - 42.0f || ry > detail_pane_rect.y + detail_pane_rect.h + 42.0f) continue;
        const auto& t = lib.meta.types[i];
        const alg_rect rr{x, ry, w, row_h - 4.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "lib:type:" + std::to_string(i)});
        draw_elevated_card(cv, rr, 9.0f, p, pt_in_rect(pointer_x, pointer_y, rr) ? 0.7f : 0.0f);

        const alg_rect nr{x + 14.0f, ry, 180.0f, row_h - 4.0f};
        alg_canvas_push_clip_rect(cv, &nr);
        alg_canvas_draw_text_sized(cv, canvas_w, t.name.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.6f);
        alg_canvas_pop_clip(cv);
        const std::string kind_s = decode_type_primary_kind(t);
        draw_pill_badge(cv, canvas_w, x + 200.0f, ry + 9.0f, 20.0f, kind_s.c_str(),
                        badge_fill(p.accent_violet, p.dark), badge_fg(p.accent_violet, p.dark),
                        badge_border(p.accent_violet, p.dark), 10.6f, 7.5f);
        const std::string stats_s = std::to_string(t.properties.size()) + " 属性 · " +
                                    std::to_string(t.elements.size()) + " 成员 · " +
                                    std::to_string(t.events.size()) + " 事件 · " +
                                    std::to_string(t.method_cmd_ids.size()) + " 方法";
        const alg_rect sr{x + 310.0f, ry, std::max(60.0f, w - 324.0f), row_h - 4.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, stats_s.c_str(), &sr, p.text_secondary,
                                   ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.8f);
    }

    const float total_h = 56.0f + static_cast<float>(lib.meta.types.size()) * row_h + 20.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_lib_type_detail(alg_canvas* cv, int32_t type_idx, const Palette& p) {
    if (type_idx < 0 || static_cast<size_t>(type_idx) >= lib.meta.types.size()) return;
    const auto& t = lib.meta.types[static_cast<size_t>(type_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_action_button(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const alg_rect tr{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, t.name.c_str(), &tr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 36.0f;

    float tx = x;
    const std::string kind_s = decode_type_primary_kind(t);
    tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, kind_s.c_str(),
                          badge_fill(p.accent_violet, p.dark), badge_fg(p.accent_violet, p.dark),
                          badge_border(p.accent_violet, p.dark), 11.0f, 8.5f) + 6.0f;
    if (!t.english.empty()) {
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, t.english.c_str(),
                              p.surface, p.text_secondary, p.card_border, 10.8f, 8.0f) + 6.0f;
    }
    y += 34.0f;

    const std::string sub_lbls[4] = {
        "属性 (" + std::to_string(t.properties.size()) + ")",
        "成员 (" + std::to_string(t.elements.size()) + ")",
        "事件 (" + std::to_string(t.events.size()) + ")",
        "方法 (" + std::to_string(t.method_cmd_ids.size()) + ")",
    };
    float sx = x;
    for (int i = 0; i < 4; ++i) {
        const alg_rect sr{sx, y, 104.0f, 31.0f};
        hit_buttons.push_back(HitButton{sr, HIT_TYPE_SUBTAB_BASE + i, {}});
        const bool sel = (type_subtab == i);
        alg_canvas_fill_round_rect(cv, &sr, 8.0f, sel ? badge_fill(p.accent, p.dark) : p.surface);
        alg_canvas_stroke_round_rect(cv, &sr, 8.0f, sel ? badge_border(p.accent, p.dark) : p.card_border, 1.0f);
        alg_canvas_draw_text_sized(cv, canvas_w, sub_lbls[i].c_str(), &sr,
                                   sel ? badge_fg(p.accent, p.dark) : p.text_secondary,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 12.0f);
        sx += 112.0f;
    }
    y += 42.0f;

    const float list_off = card_enter_offset(1);
    if (type_subtab == 0) {
        for (const auto& pr : t.properties) {
            const float ry = y + list_off;
            const alg_rect rr{x, ry, w, 38.0f};
            draw_elevated_card(cv, rr, 9.0f, p);
            const alg_rect r1{x + 14.0f, ry, 152.0f, 38.0f};
            const alg_rect r2{x + 170.0f, ry, 114.0f, 38.0f};
            const alg_rect r3{x + 288.0f, ry, std::max(50.0f, w - 302.0f), 38.0f};
            alg_canvas_push_clip_rect(cv, &r1);
            alg_canvas_draw_text_sized(cv, canvas_w, pr.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r2);
            alg_canvas_draw_text_sized(cv, canvas_w, decode_property_kind_name(pr.kind).c_str(), &r2, p.accent, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r3);
            alg_canvas_draw_text_sized(cv, canvas_w, pr.explain.empty() ? "-" : pr.explain.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            y += 42.0f;
        }
    } else if (type_subtab == 1) {
        for (const auto& el : t.elements) {
            const float ry = y + list_off;
            const alg_rect rr{x, ry, w, 38.0f};
            draw_elevated_card(cv, rr, 9.0f, p);
            const alg_rect r1{x + 14.0f, ry, 162.0f, 38.0f};
            const alg_rect r2{x + 180.0f, ry, 118.0f, 38.0f};
            const alg_rect r3{x + 302.0f, ry, std::max(50.0f, w - 316.0f), 38.0f};
            alg_canvas_push_clip_rect(cv, &r1);
            alg_canvas_draw_text_sized(cv, canvas_w, el.name.empty() ? "(匿名句柄)" : el.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r2);
            alg_canvas_draw_text_sized(cv, canvas_w, decode_data_type_name(el.type, &lib.meta).c_str(), &r2, p.accent, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r3);
            alg_canvas_draw_text_sized(cv, canvas_w, el.explain.empty() ? "-" : el.explain.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            y += 42.0f;
        }
    } else if (type_subtab == 2) {
        for (const auto& ev : t.events) {
            const float ry = y + list_off;
            const alg_rect rr{x, ry, w, 40.0f};
            draw_elevated_card(cv, rr, 9.0f, p);
            const alg_rect r1{x + 14.0f, ry, 174.0f, 40.0f};
            const alg_rect r2{x + 192.0f, ry, std::max(60.0f, w - 206.0f), 40.0f};
            alg_canvas_push_clip_rect(cv, &r1);
            alg_canvas_draw_text_sized(cv, canvas_w, ev.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r2);
            alg_canvas_draw_text_sized(cv, canvas_w, ev.explain.empty() ? "-" : ev.explain.c_str(), &r2, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            y += 44.0f;
        }
    } else {
        for (int32_t cid : t.method_cmd_ids) {
            if (cid < 0 || static_cast<size_t>(cid) >= lib.meta.commands.size()) continue;
            const auto& mc = lib.meta.commands[static_cast<size_t>(cid)];
            const float ry = y + list_off;
            const alg_rect rr{x, ry, w, 38.0f};
            hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "lib:cmd:" + std::to_string(cid)});
            draw_elevated_card(cv, rr, 9.0f, p, pt_in_rect(pointer_x, pointer_y, rr) ? 0.7f : 0.0f);
            const alg_rect r1{x + 14.0f, ry, 184.0f, 38.0f};
            const alg_rect r2{x + 202.0f, ry, 102.0f, 38.0f};
            const alg_rect r3{x + 308.0f, ry, std::max(50.0f, w - 322.0f), 38.0f};
            alg_canvas_push_clip_rect(cv, &r1);
            alg_canvas_draw_text_sized(cv, canvas_w, mc.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r2);
            alg_canvas_draw_text_sized(cv, canvas_w, decode_data_type_name(mc.return_type, &lib.meta).c_str(), &r2, p.accent, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r3);
            alg_canvas_draw_text_sized(cv, canvas_w, mc.explain.empty() ? "-" : mc.explain.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            y += 42.0f;
        }
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_lib_const_list(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    const std::string heading = "支持库常量 (" + std::to_string(lib.meta.constants.size()) + ")";
    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const float row_h = 36.0f;
    const float list_top = y;
    for (std::size_t i = 0; i < lib.meta.constants.size(); ++i) {
        const float ry = list_top + static_cast<float>(i) * row_h + list_off;
        if (ry + row_h < detail_pane_rect.y - row_h || ry > detail_pane_rect.y + detail_pane_rect.h + row_h) continue;
        const auto& k = lib.meta.constants[i];
        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "lib:const:" + std::to_string(i)});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (i % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 194.0f, row_h - 2.0f};
        const alg_rect r2{x + 210.0f, ry, 132.0f, row_h - 2.0f};
        const alg_rect r3{x + 346.0f, ry, std::max(60.0f, w - 358.0f), row_h - 2.0f};
        alg_canvas_push_clip_rect(cv, &r1);
        alg_canvas_draw_text_sized(cv, canvas_w, k.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, format_const_value(k).c_str(), &r2, p.amber, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
        alg_canvas_push_clip_rect(cv, &r3);
        alg_canvas_draw_text_sized(cv, canvas_w, k.explain.empty() ? "-" : k.explain.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
    }

    const float total_h = 56.0f + static_cast<float>(lib.meta.constants.size()) * row_h + 20.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_lib_const_detail(alg_canvas* cv, int32_t const_idx, const Palette& p) {
    if (const_idx < 0 || static_cast<size_t>(const_idx) >= lib.meta.constants.size()) return;
    const auto& k = lib.meta.constants[static_cast<size_t>(const_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    float y = detail_pane_rect.y + 18.0f - detail_scroll.value;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_action_button(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const alg_rect tr{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, ("#" + k.name).c_str(), &tr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 40.0f;

    const std::string val = format_const_value(k);
    float cx = x;
    const float s1 = card_enter_offset(1);
    cx += draw_action_button(cv, canvas_w, cx, y + s1, 30.0f, "复制常量名", 0, HIT_COPY_TEXT,
                             "已复制常量引用\n#" + k.name, hover_hit_id, hit_buttons, p, true) + 8.0f;
    draw_action_button(cv, canvas_w, cx, y + s1, 30.0f, "复制常量值", 0, HIT_COPY_TEXT,
                       "已复制常量值\n" + val, hover_hit_id, hit_buttons, p);
    y += 44.0f;

    std::vector<std::pair<std::string, std::string>> rows;
    rows.emplace_back("常量名称", k.name);
    rows.emplace_back("英文名称", k.english.empty() ? "-" : k.english);
    rows.emplace_back("常量类型", decode_const_type_name(k.kind));
    rows.emplace_back("常量值", val);
    if (!k.explain.empty()) rows.emplace_back("说明", k.explain);
    y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(2), w, "常量属性", rows, p) + 14.0f;
    detail_max_scroll = 0.0f;
}

void LibViewApp::paint_lib_extensions(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    const float s0 = card_enter_offset(0);
    const alg_rect hr{x, y + s0, w - 226.0f, 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "扩展清单与 EDK v2 JSON", &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    draw_action_button(cv, canvas_w, x + w - 216.0f, y + s0, 30.0f, "复制 JSON", 0, HIT_JSON_COPY, {},
                       hover_hit_id, hit_buttons, p);
    draw_action_button(cv, canvas_w, x + w - 104.0f, y + s0, 30.0f, "导出文件", 2, HIT_JSON_SAVE, {},
                       hover_hit_id, hit_buttons, p, true);
    y += 42.0f;

    if (!lib.meta.ide_contributes.empty() || !lib.meta.attr_schemas.empty()) {
        std::vector<std::pair<std::string, std::string>> erows;
        erows.emplace_back("IDE 插入模板", std::to_string(lib.meta.ide_contributes.insert_items.size()) + " 项");
        erows.emplace_back("IDE 工具插件", std::to_string(lib.meta.ide_contributes.tools.size()) + " 项");
        erows.emplace_back("自定义编辑器", std::to_string(lib.meta.ide_contributes.custom_editors.size()) + " 项");
        erows.emplace_back("属性 Schema", std::to_string(lib.meta.attr_schemas.size()) + " 项");
        y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(1), w, "IDE 插件贡献与属性 Schema", erows, p) + 14.0f;
    }

    const float s2 = card_enter_offset(2);
    const std::string preview = lib.raw_json.size() > 6400 ? (lib.raw_json.substr(0, 6400) + "\n...（完整内容请点击右上角导出/复制）") : lib.raw_json;
    const auto lines = wrap_utf8_lines(cv, canvas_w, preview, w - 28.0f, 11.8f, 90);
    const float jh = 26.0f + static_cast<float>(lines.size()) * 18.0f;
    const alg_rect jb{x, y + s2, w, jh};
    alg_canvas_fill_round_rect(cv, &jb, 12.0f, p.code_bg);
    alg_canvas_stroke_round_rect(cv, &jb, 12.0f, p.card_border, 1.0f);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const alg_rect lr{x + 14.0f, y + s2 + 13.0f + static_cast<float>(i) * 18.0f, w - 28.0f, 17.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, lines[i].c_str(), &lr, p.text_secondary,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
    }
    y += jh + 16.0f;

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

} // namespace libview::ui
