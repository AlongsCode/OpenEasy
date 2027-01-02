#include "ide_mobile_designer_internal.hpp"
#include "ide_core/ide_project_store.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace easycore_ide::mobile_designer {
namespace detail {

alg_color with_alpha(alg_color c, float factor) noexcept {
    c.a = static_cast<uint8_t>(std::lround(std::clamp(static_cast<float>(c.a) * factor, 0.0f, 255.0f)));
    return c;
}

PhoneTheme make_phone_theme(bool dark, bool is_harmony) noexcept {
    const alg_color accent = is_harmony ? alg_color{46, 134, 245, 255} : alg_color{20, 158, 128, 255};
    if (!dark) {
        return PhoneTheme{
            /* bg               */ {242, 241, 238, 255}, // Pulsr Warm Porcelain
            /* card             */ {255, 255, 255, 244},
            /* card_border      */ {226, 224, 218, 255},
            /* text             */ {22, 24, 30, 255},
            /* text_sub         */ {110, 114, 124, 255},
            /* accent           */ accent,
            /* accent_soft      */ with_alpha(accent, 0.14f),
            /* pill_bg          */ {236, 235, 230, 255},
            /* input_bg         */ {246, 245, 242, 255},
            /* track_bg         */ {218, 216, 210, 255},
            /* champagne_bg     */ {250, 244, 231, 248},
            /* champagne_border */ {226, 206, 166, 255},
            /* champagne_accent */ {162, 116, 36, 255},
            /* cta_bg           */ {24, 26, 32, 255},
            /* cta_fg           */ {255, 255, 255, 255},
            /* cta_sub          */ {182, 186, 198, 255},
        };
    }
    return PhoneTheme{
        /* bg               */ {14, 14, 16, 255}, // Pulsr Warm Carbon
        /* card             */ {26, 27, 32, 246},
        /* card_border      */ {48, 50, 62, 255},
        /* text             */ {244, 245, 248, 255},
        /* text_sub         */ {148, 152, 166, 255},
        /* accent           */ accent,
        /* accent_soft      */ with_alpha(accent, 0.24f),
        /* pill_bg          */ {38, 40, 48, 255},
        /* input_bg         */ {32, 34, 42, 255},
        /* track_bg         */ {58, 60, 74, 255},
        /* champagne_bg     */ {44, 38, 28, 246},
        /* champagne_border */ {112, 92, 54, 255},
        /* champagne_accent */ {232, 192, 114, 255},
        /* cta_bg           */ accent,
        /* cta_fg           */ {255, 255, 255, 255},
        /* cta_sub          */ {226, 240, 255, 230},
    };
}

namespace {

void draw_text_px(alg_canvas* c, alg_widget owner, const char* text,
                  const alg_rect& r, alg_color color, float size_px, int32_t weight,
                  alg_halign h = ALG_ALIGN_LEFT, alg_valign v = ALG_VALIGN_MIDDLE) {
    if (!c || !text || !*text || r.w <= 1.0f || r.h <= 1.0f || color.a == 0) return;
    alg_text_effect_desc fx{};
    fx.kind = ALG_TEXT_FX_PLAIN;
    fx.size_pt = size_px;
    fx.weight = weight;
    fx.fill = color;
    alg_canvas_push_clip_rect(c, &r);
    (void)alg_canvas_draw_text_effect(c, owner, text, &r, h, v, &fx);
    alg_canvas_pop_clip(c);
}

void paint_dock_widget(alg_canvas* c, alg_widget owner, const MobileUiNode& node,
                       const alg_rect& r, const PhoneTheme& pt, bool selected, bool hovered) {
    const std::string raw_tabs = node.prop_str("项目", "选项", "总览|探索|我的");
    const int active_tab = std::max(0, static_cast<int>(parse_float_or(node.prop_str("当前索引", "当前"), 0.0f)));
    std::vector<std::string> tabs;
    const char sep = (raw_tabs.find('|') != std::string::npos) ? '|' : ',';
    size_t p = 0;
    while (p <= raw_tabs.size()) {
        size_t pos = raw_tabs.find(sep, p);
        if (pos == std::string::npos) pos = raw_tabs.size();
        const std::string tok = trim_copy(std::string_view(raw_tabs).substr(p, pos - p));
        if (!tok.empty()) tabs.push_back(tok);
        p = pos + 1;
    }
    if (tabs.empty()) tabs = {"总览", "探索", "我的"};
    alg_canvas_draw_round_rect_shadow(c, &r, 25.0f, 0.0f, 4.0f, 12.0f, 0.0f, {0, 0, 0, 34});
    alg_canvas_fill_round_rect(c, &r, 25.0f, pt.card);
    alg_canvas_stroke_round_rect(c, &r, 25.0f, pt.card_border, 1.0f);
    const float tw = (r.w - 10.0f) / static_cast<float>(tabs.size());
    for (size_t i = 0; i < tabs.size(); ++i) {
        const alg_rect tr{r.x + 5.0f + tw * static_cast<float>(i), r.y + 5.0f, tw, r.h - 10.0f};
        const bool act = (static_cast<int>(i) == active_tab);
        if (act) alg_canvas_fill_round_rect(c, &tr, 20.0f, pt.accent_soft);
        draw_text_px(c, owner, tabs[i].c_str(), tr, act ? pt.accent : pt.text_sub, 12.0f,
                     act ? 700 : 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    }
    if (selected) {
        const alg_rect sr{r.x - 1.5f, r.y - 1.5f, r.w + 3.0f, r.h + 3.0f};
        alg_canvas_stroke_round_rect(c, &sr, 26.0f, {108, 92, 231, 255}, 2.0f);
    } else if (hovered) {
        const alg_rect hr{r.x - 1.0f, r.y - 1.0f, r.w + 2.0f, r.h + 2.0f};
        alg_canvas_stroke_round_rect(c, &hr, 26.0f, {108, 92, 231, 130}, 1.25f);
    }
}

void paint_mobile_node(alg_canvas* c, alg_widget owner, const MobileUiTree& tree, int32_t idx,
                       float ox, float oy, const PhoneTheme& pt, int32_t sel_idx, int32_t hover_idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= tree.nodes.size()) return;
    const auto& node = tree.nodes[static_cast<size_t>(idx)];
    if (node.preview_hidden || is_overlay_type(node.type)) return;
    if (idx == tree.dock_index && node.parent == tree.root_index) return;

    const alg_rect r{ox + node.layout_rect.x, oy + node.layout_rect.y, node.layout_rect.w, node.layout_rect.h};
    const std::string& t = node.type;

    if (is_mobile_card_type(t)) {
        const float rad = std::clamp(parse_float_or(node.prop_str("圆角"), 22.0f), 8.0f, 28.0f);
        alg_canvas_fill_round_rect(c, &r, rad, pt.card);
        const alg_rect br{r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f};
        alg_canvas_stroke_round_rect(c, &br, rad, pt.card_border, 1.0f);
    } else if (t == "呼吸光晕评分") {
        const float score = std::clamp(parse_float_or(node.prop_str("总分", "分数"), 92.0f), 0.0f, 100.0f);
        const std::string tag    = node.prop_str("标签", "", "OPENEASY RUNTIME");
        const std::string grade  = node.prop_str("等级", "", "极佳");
        const std::string unit   = node.prop_str("单位", "", "分");
        const std::string l_name = node.prop_str("左指标名", "", "原生渲染");
        const std::string l_val  = node.prop_str("左指标值", "", "98");
        const std::string l_sub  = node.prop_str("左副标题");
        const std::string r_name = node.prop_str("右指标名", "", "Rust 内核");
        const std::string r_val  = node.prop_str("右指标值", "", "95");
        const std::string r_sub  = node.prop_str("右副标题");

        alg_canvas_fill_round_rect(c, &r, 22.0f, pt.card);
        alg_canvas_stroke_round_rect(c, &r, 22.0f, pt.card_border, 1.0f);
        // 左侧自适应柔和光晕环（在 1360x760 标准窗与 1920x1080 全屏下均完整显示）
        const bool compact = (r.w < 276.0f);
        const float side = std::clamp(r.w * (compact ? 0.32f : 0.30f), 68.0f, 88.0f);
        const float pad_l = compact ? 10.0f : 14.0f;
        const alg_rect glow_r{r.x + pad_l - 3.0f, r.y + (r.h - side) * 0.5f - 3.0f, side + 6.0f, side + 6.0f};
        alg_canvas_fill_ellipse(c, &glow_r, with_alpha(pt.accent, 0.11f));
        const alg_rect ring_r{r.x + pad_l, r.y + (r.h - side) * 0.5f, side, side};
        alg_canvas_fill_ring_sector(c, &ring_r, side * 0.38f, -90.0f, 360.0f, pt.track_bg);
        alg_canvas_fill_ring_sector(c, &ring_r, side * 0.38f, -90.0f, 360.0f * (score / 100.0f), pt.accent);
        char sbuf[24]{};
        std::snprintf(sbuf, sizeof(sbuf), "%.0f", score);
        draw_text_px(c, owner, sbuf, {ring_r.x, ring_r.y + side * 0.18f, side, side * 0.38f},
                     pt.text, compact ? 20.0f : 24.0f, 700, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        const std::string sub_grade = grade + " · " + unit;
        draw_text_px(c, owner, sub_grade.c_str(), {ring_r.x, ring_r.y + side * 0.57f, side, side * 0.22f},
                     pt.accent, compact ? 9.0f : 10.0f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);

        // 右侧眉标 + 左右双指标子卡
        const float rx = ring_r.x + side + (compact ? 10.0f : 14.0f);
        const float rw = std::max(72.0f, r.x + r.w - rx - pad_l);
        draw_text_px(c, owner, tag.c_str(), {rx, r.y + 11.0f, rw, 15.0f}, pt.accent,
                     compact ? 8.5f : 9.5f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        if (rw < 126.0f) {
            const float row_h = (r.h - 40.0f) * 0.5f;
            auto draw_row = [&](float my, const std::string& nm, const std::string& vl) {
                const alg_rect mr{rx, my, rw, row_h - 3.0f};
                alg_canvas_fill_round_rect(c, &mr, 10.0f, pt.pill_bg);
                draw_text_px(c, owner, nm.c_str(), {mr.x + 8.0f, mr.y, mr.w - 38.0f, mr.h},
                             pt.text_sub, 10.0f, 500, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
                draw_text_px(c, owner, vl.c_str(), {mr.x + mr.w - 34.0f, mr.y, 26.0f, mr.h},
                             pt.text, 13.5f, 700, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
            };
            draw_row(r.y + 30.0f, l_name, l_val);
            draw_row(r.y + 30.0f + row_h + 2.0f, r_name, r_val);
        } else {
            const float mgap = compact ? 6.0f : 8.0f;
            const float half_w = (rw - mgap) * 0.5f;
            auto draw_metric = [&](float mx, const std::string& nm, const std::string& vl, const std::string& sb) {
                const alg_rect mr{mx, r.y + 32.0f, half_w, r.h - 44.0f};
                alg_canvas_fill_round_rect(c, &mr, 12.0f, pt.pill_bg);
                draw_text_px(c, owner, nm.c_str(), {mr.x + 6.0f, mr.y + 7.0f, mr.w - 12.0f, 15.0f},
                             pt.text_sub, compact ? 9.5f : 10.5f, 500);
                draw_text_px(c, owner, vl.c_str(), {mr.x + 6.0f, mr.y + 25.0f, mr.w - 12.0f, 24.0f},
                             pt.text, compact ? 16.0f : 19.0f, 700);
                if (!sb.empty()) {
                    draw_text_px(c, owner, sb.c_str(), {mr.x + 6.0f, mr.y + mr.h - 20.0f, mr.w - 12.0f, 15.0f},
                                 pt.text_sub, 9.0f, 500);
                }
            };
            draw_metric(rx, l_name, l_val, l_sub);
            draw_metric(rx + half_w + mgap, r_name, r_val, r_sub);
        }
    } else if (t == "香槟洞察卡") {
        const std::string title = node.prop_str("标题", "", "智能洞察");
        const std::string body  = node.prop_str("正文", "内容", "");
        const std::string act   = node.prop_str("操作文字");
        const bool compact = (r.w < 268.0f);
        alg_canvas_fill_round_rect(c, &r, 18.0f, pt.champagne_bg);
        alg_canvas_stroke_round_rect(c, &r, 18.0f, pt.champagne_border, 1.0f);
        const float btn_w = act.empty() ? 0.0f : (compact ? 56.0f : 66.0f);
        const float tx_w = std::max(60.0f, r.w - 22.0f - (btn_w > 0.0f ? btn_w + 6.0f : 0.0f));
        draw_text_px(c, owner, title.c_str(), {r.x + 12.0f, r.y + 11.0f, tx_w, 20.0f},
                     pt.champagne_accent, compact ? 11.5f : 13.0f, 700);
        draw_text_px(c, owner, body.c_str(), {r.x + 12.0f, r.y + 34.0f, tx_w, r.h - 42.0f},
                     pt.text, compact ? 10.5f : 11.5f, 400, ALG_ALIGN_LEFT, ALG_VALIGN_TOP);
        if (!act.empty()) {
            const alg_rect br{r.x + r.w - btn_w - 10.0f, r.y + (r.h - 26.0f) * 0.5f, btn_w, 26.0f};
            alg_canvas_fill_round_rect(c, &br, 13.0f, pt.champagne_accent);
            draw_text_px(c, owner, act.c_str(), br, {255, 255, 255, 255}, compact ? 10.0f : 11.0f, 600,
                         ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        }
    } else if (t == "E顶部栏" || t == "顶部栏") {
        const std::string title = node.prop_str("标题", "文本", "主页面");
        const std::string sub   = node.prop_str("副标题", "子标题");
        draw_text_px(c, owner, title.c_str(), {r.x + 2.0f, r.y + 2.0f, r.w - 4.0f, 26.0f}, pt.text, 20.0f, 700);
        if (!sub.empty()) {
            draw_text_px(c, owner, sub.c_str(), {r.x + 2.0f, r.y + 30.0f, r.w - 4.0f, 18.0f}, pt.text_sub, 11.5f, 500);
        }
    } else if (t == "文本" || t == "E标签" || t == "标签") {
        const std::string txt = node.prop_str("内容", "文本", "文本标签");
        const std::string sty = node.prop_str("样式");
        float def_fsz = 12.5f;
        bool def_bold = false;
        alg_color fg = pt.text;
        if (sty == "标题") { def_fsz = std::clamp(r.w * 0.115f, 14.5f, 20.0f); def_bold = true; }
        else if (sty == "副标题") { def_fsz = 13.5f; def_bold = true; }
        else if (sty == "说明") { def_fsz = 11.0f; fg = pt.text_sub; }
        else if (sty == "强调") { def_fsz = 13.0f; def_bold = true; fg = pt.accent; }
        const float fsz = std::clamp(parse_float_or(node.prop_str("字号"), def_fsz), 10.0f, 30.0f);
        const bool bold = parse_bool_zh(node.prop_str("粗体"), def_bold);
        const std::string col_s = node.prop_str("颜色");
        if (col_s == "次色" || col_s == "灰色" || col_s == "次要") fg = pt.text_sub;
        else if (col_s == "主色" || col_s == "强调色") fg = pt.accent;
        else (void)parse_hex_color(col_s, fg);
        const std::string align_s = node.prop_str("对齐");
        const alg_halign ha = (align_s == "居中") ? ALG_ALIGN_CENTER : (align_s == "右对齐" ? ALG_ALIGN_RIGHT : ALG_ALIGN_LEFT);
        draw_text_px(c, owner, txt.c_str(), r, fg, fsz, bold ? 700 : 400, ha, ALG_VALIGN_TOP);
    } else if (t == "胶囊标签" || t == "E状态胶囊" || t == "状态胶囊" || t == "E徽章" || t == "徽章") {
        const std::string txt = node.prop_str("文字", "文本", "标签");
        const bool hi = parse_bool_zh(node.prop_raw("高亮"), t != "胶囊标签");
        alg_canvas_fill_round_rect(c, &r, r.h * 0.5f, hi ? pt.accent_soft : pt.pill_bg);
        alg_canvas_stroke_round_rect(c, &r, r.h * 0.5f, hi ? with_alpha(pt.accent, 0.40f) : pt.card_border, 1.0f);
        draw_text_px(c, owner, txt.c_str(), r, hi ? pt.accent : pt.text, 11.0f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (t == "主操作按钮" || t == "E按钮" || t == "按钮") {
        const std::string label = node.prop_str("文字", "标题", "操作按钮");
        const std::string sub   = node.prop_str("副标题");
        const std::string eye   = node.prop_str("眉标");
        const bool primary = (t == "主操作按钮") || parse_bool_zh(node.prop_str("主色", "主要"), false);
        const float rad = std::clamp(parse_float_or(node.prop_str("圆角"), primary ? 18.0f : 14.0f), 8.0f, 26.0f);
        if (primary) {
            alg_canvas_fill_round_rect(c, &r, rad, pt.cta_bg);
            if (!sub.empty() || !eye.empty()) {
                if (!eye.empty()) {
                    draw_text_px(c, owner, eye.c_str(), {r.x + 16.0f, r.y + 8.0f, r.w - 32.0f, 13.0f},
                                 pt.cta_sub, 8.5f, 600, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
                }
                draw_text_px(c, owner, label.c_str(), {r.x + 16.0f, r.y + (eye.empty() ? 10.0f : 22.0f), r.w - 32.0f, 22.0f},
                             pt.cta_fg, 14.5f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
                if (!sub.empty()) {
                    draw_text_px(c, owner, sub.c_str(), {r.x + 16.0f, r.y + r.h - 21.0f, r.w - 32.0f, 15.0f},
                                 pt.cta_sub, 10.5f, 400, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
                }
            } else {
                draw_text_px(c, owner, label.c_str(), r, pt.cta_fg, 13.5f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
            }
        } else {
            alg_canvas_fill_round_rect(c, &r, rad, pt.pill_bg);
            alg_canvas_stroke_round_rect(c, &r, rad, pt.card_border, 1.0f);
            draw_text_px(c, owner, label.c_str(), r, pt.text, 13.0f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        }
    } else if (t == "E输入框" || t == "输入框") {
        const std::string lbl = node.prop_str("标签");
        const std::string ph  = node.prop_str("占位提示", "占位", "请输入内容...");
        const std::string val = node.prop_str("内容", "值");
        float box_y = r.y;
        float box_h = r.h;
        if (!lbl.empty()) {
            draw_text_px(c, owner, lbl.c_str(), {r.x + 2.0f, r.y, r.w - 4.0f, 18.0f}, pt.text_sub, 11.5f, 600);
            box_y += 20.0f;
            box_h = std::max(34.0f, r.h - 20.0f);
        }
        const alg_rect box{r.x, box_y, r.w, box_h};
        alg_canvas_fill_round_rect(c, &box, 12.0f, pt.input_bg);
        alg_canvas_stroke_round_rect(c, &box, 12.0f, pt.card_border, 1.0f);
        draw_text_px(c, owner, val.empty() ? ph.c_str() : val.c_str(),
                     {box.x + 12.0f, box.y, std::max(10.0f, box.w - 24.0f), box.h},
                     val.empty() ? pt.text_sub : pt.text, 12.5f, 400);
    } else if (t == "E开关" || t == "开关") {
        const std::string title = node.prop_str("标签", "标题", "功能开关");
        const bool on = parse_bool_zh(node.prop_str("已开启", "值"), true);
        draw_text_px(c, owner, title.c_str(), {r.x + 2.0f, r.y, std::max(40.0f, r.w - 56.0f), r.h}, pt.text, 13.0f, 500);
        const alg_rect sw{r.x + r.w - 46.0f, r.y + (r.h - 26.0f) * 0.5f, 44.0f, 26.0f};
        alg_canvas_fill_round_rect(c, &sw, 13.0f, on ? pt.accent : pt.track_bg);
        const alg_rect knob{on ? (sw.x + sw.w - 23.0f) : (sw.x + 3.0f), sw.y + 3.0f, 20.0f, 20.0f};
        alg_canvas_fill_ellipse(c, &knob, {255, 255, 255, 255});
    } else if (t == "E滑块" || t == "滑块") {
        const std::string title = node.prop_str("标签", "标题", "滑动调节");
        const float min_v = parse_float_or(node.prop_str("最小值"), 0.0f);
        const float max_v = std::max(min_v + 1.0f, parse_float_or(node.prop_str("最大值"), 100.0f));
        const float val = std::clamp(parse_float_or(node.prop_str("当前值", "值"), 68.0f), min_v, max_v);
        const float ratio = (val - min_v) / (max_v - min_v);
        draw_text_px(c, owner, title.c_str(), {r.x + 2.0f, r.y, std::max(40.0f, r.w - 50.0f), 20.0f}, pt.text, 12.5f, 500);
        char pct_buf[16]{};
        std::snprintf(pct_buf, sizeof(pct_buf), "%.0f", val);
        draw_text_px(c, owner, pct_buf, {r.x + r.w - 46.0f, r.y, 44.0f, 20.0f}, pt.accent, 12.0f, 600, ALG_ALIGN_RIGHT);
        const alg_rect track{r.x + 4.0f, r.y + 31.0f, std::max(20.0f, r.w - 8.0f), 6.0f};
        alg_canvas_fill_round_rect(c, &track, 3.0f, pt.track_bg);
        const float fw = track.w * ratio;
        const alg_rect fill{track.x, track.y, std::max(6.0f, fw), track.h};
        alg_canvas_fill_round_rect(c, &fill, 3.0f, pt.accent);
        const alg_rect thumb{track.x + fw - 8.0f, track.y - 5.0f, 16.0f, 16.0f};
        alg_canvas_fill_ellipse(c, &thumb, {255, 255, 255, 255});
        alg_canvas_stroke_round_rect(c, &thumb, 8.0f, pt.accent, 2.0f);
    } else if (t == "临床三色条") {
        const std::string l_lbl = node.prop_str("左标签", "", "正常");
        const std::string m_lbl = node.prop_str("中标签", "", "轻度");
        const std::string r_lbl = node.prop_str("右标签", "", "严重");
        const float min_v = parse_float_or(node.prop_str("最小值"), 0.0f);
        const float max_v = std::max(min_v + 1.0f, parse_float_or(node.prop_str("最大值"), 50.0f));
        const float val = std::clamp(parse_float_or(node.prop_str("当前值"), 18.5f), min_v, max_v);
        const std::string title = node.prop_str("标签", "", node.ident.empty() ? "临床三色指标" : node.ident);
        draw_text_px(c, owner, title.c_str(), {r.x, r.y, r.w - 52.0f, 18.0f}, pt.text, 12.0f, 600);
        char vbuf[24]{};
        std::snprintf(vbuf, sizeof(vbuf), "%.1f", val);
        draw_text_px(c, owner, vbuf, {r.x + r.w - 52.0f, r.y, 52.0f, 18.0f}, pt.accent, 11.5f, 700, ALG_ALIGN_RIGHT);
        const float by = r.y + 23.0f;
        const float seg_w = (r.w - 6.0f) / 3.0f;
        const alg_rect s1{r.x, by, seg_w, 8.0f};
        const alg_rect s2{r.x + seg_w + 3.0f, by, seg_w, 8.0f};
        const alg_rect s3{r.x + (seg_w + 3.0f) * 2.0f, by, seg_w, 8.0f};
        alg_canvas_fill_round_rect(c, &s1, 4.0f, {32, 178, 132, 230});
        alg_canvas_fill_round_rect(c, &s2, 4.0f, {236, 172, 48, 230});
        alg_canvas_fill_round_rect(c, &s3, 4.0f, {226, 78, 86, 230});
        const float ratio = std::clamp((val - min_v) / (max_v - min_v), 0.04f, 0.96f);
        const float mx = r.x + ratio * r.w;
        const alg_rect dot{mx - 6.0f, by - 2.0f, 12.0f, 12.0f};
        alg_canvas_fill_ellipse(c, &dot, {255, 255, 255, 255});
        alg_canvas_stroke_round_rect(c, &dot, 6.0f, pt.text, 2.0f);
        draw_text_px(c, owner, l_lbl.c_str(), {s1.x, by + 11.0f, seg_w, 14.0f}, pt.text_sub, 9.5f, 500, ALG_ALIGN_LEFT);
        draw_text_px(c, owner, m_lbl.c_str(), {s2.x, by + 11.0f, seg_w, 14.0f}, pt.text_sub, 9.5f, 500, ALG_ALIGN_CENTER);
        draw_text_px(c, owner, r_lbl.c_str(), {s3.x, by + 11.0f, seg_w, 14.0f}, pt.text_sub, 9.5f, 500, ALG_ALIGN_RIGHT);
    } else if (t == "长按确认表盘") {
        const std::string lbl = node.prop_str("标签", "", "长按确认");
        const float side = std::min(r.w, r.h);
        const alg_rect dial{r.x + (r.w - side) * 0.5f, r.y + (r.h - side) * 0.5f, side, side};
        alg_canvas_fill_ellipse(c, &dial, pt.accent_soft);
        alg_canvas_stroke_round_rect(c, &dial, side * 0.5f, pt.accent, 2.0f);
        draw_text_px(c, owner, lbl.c_str(), dial, pt.accent, 10.5f, 700, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (t == "评分环" || t == "E体态评分环" || t == "体态评分环") {
        const float score = std::clamp(parse_float_or(node.prop_str("分数", "值"), 88.0f), 0.0f, 100.0f);
        const std::string lbl = node.prop_str("标签", "标题", "评分");
        const float side = std::min(r.w, r.h);
        const alg_rect ring_r{r.x + (r.w - side) * 0.5f, r.y + (r.h - side) * 0.5f, side, side};
        const float r_in = side * 0.37f;
        alg_canvas_fill_ring_sector(c, &ring_r, r_in, -90.0f, 360.0f, pt.track_bg);
        alg_canvas_fill_ring_sector(c, &ring_r, r_in, -90.0f, 360.0f * (score / 100.0f), pt.accent);
        char sbuf[16]{};
        std::snprintf(sbuf, sizeof(sbuf), "%.0f", score);
        draw_text_px(c, owner, sbuf, {ring_r.x, ring_r.y + side * 0.22f, side, side * 0.34f}, pt.text, side * 0.26f, 700,
                     ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        draw_text_px(c, owner, lbl.c_str(), {ring_r.x, ring_r.y + side * 0.56f, side, side * 0.22f}, pt.text_sub, 10.0f, 500,
                     ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (is_dock_type(t)) {
        paint_dock_widget(c, owner, node, r, pt, idx == sel_idx, idx == hover_idx);
        return;
    } else if (t == "E分割线" || t == "分割线") {
        const alg_rect line{r.x, r.y + r.h * 0.5f, r.w, 1.0f};
        alg_canvas_fill_rect(c, &line, pt.card_border);
    } else if (t == "间距") {
        // 空白间距组件仅在选中或悬停时显示高亮边框
    } else if (t == "E进度条" || t == "进度条") {
        float raw_v = parse_float_or(node.prop_str("进度", "值"), 0.72f);
        const float ratio = (raw_v <= 1.05f) ? std::clamp(raw_v, 0.0f, 1.0f) : std::clamp(raw_v / 100.0f, 0.0f, 1.0f);
        const std::string lbl = node.prop_str("标签", "标题");
        const std::string rt  = node.prop_str("右侧文字");
        float bar_y = r.y + 6.0f;
        if (!lbl.empty()) {
            draw_text_px(c, owner, lbl.c_str(), {r.x, r.y, r.w - 48.0f, 18.0f}, pt.text_sub, 11.5f, 500);
            if (!rt.empty()) {
                draw_text_px(c, owner, rt.c_str(), {r.x + r.w - 48.0f, r.y, 48.0f, 18.0f}, pt.accent, 11.5f, 600, ALG_ALIGN_RIGHT);
            }
            bar_y = r.y + 22.0f;
        }
        const alg_rect tr{r.x, bar_y, r.w, 7.0f};
        alg_canvas_fill_round_rect(c, &tr, 3.5f, pt.track_bg);
        const alg_rect fr{tr.x, tr.y, std::max(8.0f, tr.w * ratio), tr.h};
        alg_canvas_fill_round_rect(c, &fr, 3.5f, pt.accent);
    } else if (t == "E图片" || t == "图片") {
        alg_canvas_fill_round_rect(c, &r, 14.0f, pt.pill_bg);
        alg_canvas_stroke_round_rect(c, &r, 14.0f, pt.card_border, 1.0f);
        draw_text_px(c, owner, "图片占位", r, pt.text_sub, 12.0f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (!node.is_container()) {
        alg_canvas_fill_round_rect(c, &r, 12.0f, pt.pill_bg);
        alg_canvas_stroke_round_rect(c, &r, 12.0f, pt.card_border, 1.0f);
        draw_text_px(c, owner, node.type.c_str(), r, pt.text_sub, 12.0f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    }

    for (int32_t ch : node.children) {
        paint_mobile_node(c, owner, tree, ch, ox, oy, pt, sel_idx, hover_idx);
    }

    if (idx == sel_idx && idx > 0) {
        const alg_rect sr{r.x - 1.5f, r.y - 1.5f, r.w + 3.0f, r.h + 3.0f};
        alg_canvas_stroke_round_rect(c, &sr, 12.0f, {108, 92, 231, 255}, 2.0f);
        const std::string badge = node.ident.empty() ? node.type : (node.type + " · " + node.ident);
        const float bw = std::min(r.w + 24.0f, std::max(60.0f, static_cast<float>(badge.size()) * 4.4f + 18.0f));
        const alg_rect pill{sr.x, std::max(oy, sr.y - 18.0f), bw, 17.0f};
        alg_canvas_fill_round_rect(c, &pill, 4.0f, {108, 92, 231, 242});
        draw_text_px(c, owner, badge.c_str(), pill, {255, 255, 255, 255}, 10.0f, 600,
                     ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
    } else if (idx == hover_idx && idx > 0) {
        const alg_rect hr{r.x - 1.0f, r.y - 1.0f, r.w + 2.0f, r.h + 2.0f};
        alg_canvas_stroke_round_rect(c, &hr, 12.0f, {108, 92, 231, 130}, 1.25f);
    }
}

alg_rect pinned_dock_rect(const MobileStudioState& st) noexcept {
    return {
        st.screen_rect.x + 12.0f,
        st.screen_rect.y + st.screen_rect.h - 56.0f,
        std::max(120.0f, st.screen_rect.w - 24.0f),
        50.0f,
    };
}

int32_t hit_test_phone_node(const MobileStudioState& st, float wx, float wy) {
    const alg_rect scr = st.screen_rect;
    if (wx < scr.x || wx > scr.x + scr.w || wy < scr.y || wy > scr.y + scr.h) return -1;
    if (st.tree.dock_index >= 0 && static_cast<size_t>(st.tree.dock_index) < st.tree.nodes.size() &&
        st.tree.nodes[static_cast<size_t>(st.tree.dock_index)].parent == st.tree.root_index) {
        const alg_rect dr = pinned_dock_rect(st);
        if (wx >= dr.x && wx <= dr.x + dr.w && wy >= dr.y && wy <= dr.y + dr.h) {
            return st.tree.dock_index;
        }
    }
    const float sx = wx - scr.x;
    const float sy = wy - scr.y + st.scroll_y;
    int32_t best = -1;
    int32_t best_depth = -1;
    for (size_t i = 0; i < st.tree.nodes.size(); ++i) {
        const auto& nd = st.tree.nodes[i];
        if (nd.preview_hidden || is_overlay_type(nd.type)) continue;
        if (static_cast<int32_t>(i) == st.tree.dock_index && nd.parent == st.tree.root_index) continue;
        const auto& r = nd.layout_rect;
        if (r.w <= 0.5f || r.h <= 0.5f) continue;
        if (sx >= r.x && sx <= r.x + r.w && sy >= r.y && sy <= r.y + r.h) {
            int32_t d = 0;
            for (int32_t p = nd.parent; p >= 0 && d < 32; p = st.tree.nodes[static_cast<size_t>(p)].parent) ++d;
            if (d >= best_depth) {
                best_depth = d;
                best = static_cast<int32_t>(i);
            }
        }
    }
    return best;
}

int32_t ALG_CALL mobile_phone_canvas_proc(alg_widget self, int32_t event,
                                          const alg_widget_event_info* info, void*) {
    auto* ud = static_cast<PhoneCanvasUserData*>(alg_widget_user_data(self));
    if (!ud || !ud->studio || !ud->studio->app) return 0;
    MobileStudioState& st = *ud->studio;
    IdeApp& app = *st.app;

    switch (event) {
        case ALG_WE_WHEEL: {
            if (!info) return 0;
            const float max_scroll = std::max(0.0f, st.content_h - st.screen_rect.h + 24.0f);
            if (max_scroll <= 0.0f) return 0;
            st.scroll_y = std::clamp(st.scroll_y - info->delta * 42.0f, 0.0f, max_scroll);
            alg_widget_invalidate(self);
            return 1;
        }
        case ALG_WE_POINTER_MOVE: {
            if (!info) return 0;
            const alg_rect b = alg_widget_get_bounds(self);
            const int32_t hit = hit_test_phone_node(st, b.x + info->x, b.y + info->y);
            if (hit != st.hover_node) {
                st.hover_node = hit;
                alg_widget_invalidate(self);
            }
            return 1;
        }
        case ALG_WE_POINTER_LEAVE:
            if (st.hover_node != -1) {
                st.hover_node = -1;
                alg_widget_invalidate(self);
            }
            return 1;
        case ALG_WE_POINTER_DOWN: {
            if (!info) return 0;
            alg_widget_set_focus(self);
            const alg_rect b = alg_widget_get_bounds(self);
            const int32_t hit = hit_test_phone_node(st, b.x + info->x, b.y + info->y);

            if (!app.armed_tool_name.empty() && app.armed_tool_name != "指针") {
                if (!is_debug_readonly(app) && !app.safe_view_only) {
                    const std::string tool = app.armed_tool_name;
                    (void)insert_widget_into_studio(st, tool, hit >= 0 ? hit : st.selected_node);
                }
                disarm_toolbox_tool(app, true);
                return 1;
            }

            if (hit >= 0) {
                const double now_ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                const bool is_dbl = (hit == st.last_click_node && (now_ms - st.last_click_ms) < 420.0);
                st.last_click_node = hit;
                st.last_click_ms = now_ms;

                st.selected_node = hit;
                app.selected_live_unit = static_cast<size_t>(hit);
                refresh_prop_target_combo(app, static_cast<size_t>(hit));
                alg_widget_invalidate(self);

                if (is_dbl && static_cast<size_t>(hit) < st.tree.nodes.size()) {
                    const std::string ev = st.tree.nodes[static_cast<size_t>(hit)].event_handler();
                    open_paired_code_tab(st, ev);
                }
            }
            return 1;
        }
        case ALG_WE_KEY_DOWN: {
            if (!info) return 0;
            if (info->key == ALG_KEY_ESCAPE && !app.armed_tool_name.empty()) {
                disarm_toolbox_tool(app, true);
                return 1;
            }
            if (info->key == ALG_KEY_DELETE || info->key == ALG_KEY_BACKSPACE) {
                (void)erase_selected(app);
                return 1;
            }
            return 0;
        }
        case ALG_WE_PAINT: {
            if (!info || !info->canvas) return 0;
            alg_canvas* c = info->canvas;
            const alg_rect b = alg_widget_get_bounds(self);
            const bool lt = app.light_theme;

            // 1) 设计工作室底板 + 细微点阵网格
            const alg_color studio_bg = lt ? alg_color{236, 238, 244, 255} : alg_color{26, 27, 32, 255};
            alg_canvas_fill_rect(c, &b, studio_bg);
            const alg_color dot_c = lt ? alg_color{204, 208, 218, 170} : alg_color{54, 56, 68, 160};
            for (float gx = b.x + 18.0f; gx < b.x + b.w - 8.0f; gx += 22.0f) {
                for (float gy = b.y + 18.0f; gy < b.y + b.h - 8.0f; gy += 22.0f) {
                    const alg_rect dot{gx, gy, 1.5f, 1.5f};
                    alg_canvas_fill_rect(c, &dot, dot_c);
                }
            }

            // 2) 居中自适应金属手机边框
            const float avail_h = std::max(360.0f, b.h - 24.0f);
            const float avail_w = std::max(280.0f, b.w - 28.0f);
            const float bezel_h = std::min(744.0f, avail_h);
            const float bezel_w = std::min(372.0f, std::min(avail_w, bezel_h * 0.56f));
            const alg_rect bezel{
                std::floor(b.x + (b.w - bezel_w) * 0.5f),
                std::floor(b.y + (b.h - bezel_h) * 0.5f - 4.0f),
                std::floor(bezel_w),
                std::floor(bezel_h),
            };

            alg_canvas_draw_round_rect_shadow(c, &bezel, 36.0f, 0.0f, 10.0f, 22.0f, 2.0f, {0, 0, 0, lt ? uint8_t{42} : uint8_t{110}});
            alg_canvas_fill_round_rect(c, &bezel, 36.0f, {24, 25, 30, 255});
            const alg_rect outer_stroke{bezel.x + 0.5f, bezel.y + 0.5f, bezel.w - 1.0f, bezel.h - 1.0f};
            alg_canvas_stroke_round_rect(c, &outer_stroke, 36.0f, {92, 96, 110, 220}, 1.5f);

            const float pad = 9.0f;
            const alg_rect full_screen{bezel.x + pad, bezel.y + pad, bezel.w - pad * 2.0f, bezel.h - pad * 2.0f};
            const bool is_harmony = (app.project_doc.raw.systemInfo.target == eobjparse::sections::CompileTarget::HarmonyNativeApp);
            const PhoneTheme pt = make_phone_theme(st.phone_dark, is_harmony);

            alg_canvas_push_clip_round_rect(c, &full_screen, 27.0f);
            alg_canvas_fill_rect(c, &full_screen, pt.bg);

            // 状态栏（时间 + 顶部传感器胶囊 + 信号电量）
            const float status_h = 32.0f;
            const float pill_w = std::clamp(full_screen.w * 0.27f, 52.0f, 82.0f);
            const float side_w = std::max(44.0f, (full_screen.w - pill_w) * 0.5f - 14.0f);
            const alg_rect time_r{full_screen.x + 14.0f, full_screen.y + 6.0f, side_w, 20.0f};
            draw_text_px(c, self, "9:41", time_r, pt.text, 11.0f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
            const alg_rect pill{full_screen.x + (full_screen.w - pill_w) * 0.5f, full_screen.y + 8.0f, pill_w, 18.0f};
            alg_canvas_fill_round_rect(c, &pill, 9.0f, {14, 15, 18, 255});
            const alg_rect sig_r{full_screen.x + full_screen.w - side_w - 14.0f, full_screen.y + 6.0f, side_w, 20.0f};
            draw_text_px(c, self, "5G 100%", sig_r, pt.text, 10.0f, 600, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);

            const float home_h = 18.0f;
            st.screen_rect = {full_screen.x, full_screen.y + status_h, full_screen.w,
                              std::max(100.0f, full_screen.h - status_h - home_h)};

            if (st.tree.root_index >= 0) {
                st.content_h = measure_and_layout_node(st.tree, st.tree.root_index, 0.0f, 0.0f, st.screen_rect.w);
                const bool has_pinned_dock = (st.tree.dock_index >= 0 &&
                                              static_cast<size_t>(st.tree.dock_index) < st.tree.nodes.size() &&
                                              st.tree.nodes[static_cast<size_t>(st.tree.dock_index)].parent == st.tree.root_index);
                const float bottom_pad = has_pinned_dock ? 72.0f : 24.0f;
                const float max_scroll = std::max(0.0f, st.content_h - st.screen_rect.h + bottom_pad);
                st.scroll_y = std::clamp(st.scroll_y, 0.0f, max_scroll);

                alg_canvas_push_clip_rect(c, &st.screen_rect);
                paint_mobile_node(c, self, st.tree, st.tree.root_index,
                                  st.screen_rect.x, st.screen_rect.y - st.scroll_y,
                                  pt, st.selected_node, st.hover_node);
                bool has_content_widgets = false;
                for (const auto& nd : st.tree.nodes) {
                    if (nd.type != "页面" && nd.type != "滚动区域" && nd.type != "弹性下拉刷新") {
                        has_content_widgets = true;
                        break;
                    }
                }
                if (!has_content_widgets) {
                    const float dw = std::max(140.0f, st.screen_rect.w - 36.0f);
                    const float dh = 148.0f;
                    const alg_rect drop_r{
                        st.screen_rect.x + (st.screen_rect.w - dw) * 0.5f,
                        st.screen_rect.y + std::max(28.0f, (st.screen_rect.h - dh) * 0.42f),
                        dw, dh};
                    alg_canvas_fill_round_rect(c, &drop_r, 18.0f, with_alpha(pt.card, 0.72f));
                    alg_canvas_stroke_round_rect(c, &drop_r, 18.0f, with_alpha(pt.accent, 0.42f), 1.25f);
                    const alg_rect badge_r{drop_r.x + (drop_r.w - 116.0f) * 0.5f, drop_r.y + 24.0f, 116.0f, 24.0f};
                    alg_canvas_fill_round_rect(c, &badge_r, 12.0f, pt.accent_soft);
                    const std::string badge_txt = "空白页面 · " + st.page_name;
                    draw_text_px(c, self, badge_txt.c_str(), badge_r, pt.accent, 11.0f, 600,
                                 ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
                    draw_text_px(c, self, "双击右侧组件箱添加组件",
                                 {drop_r.x + 12.0f, drop_r.y + 62.0f, drop_r.w - 24.0f, 22.0f},
                                 pt.text, 12.5f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
                    draw_text_px(c, self, "或点选组件后单击此处放置",
                                 {drop_r.x + 12.0f, drop_r.y + 88.0f, drop_r.w - 24.0f, 20.0f},
                                 pt.text_sub, 11.0f, 400, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
                    draw_text_px(c, self, "也可在右侧 .ui.ez 中直接编排",
                                 {drop_r.x + 12.0f, drop_r.y + 110.0f, drop_r.w - 24.0f, 18.0f},
                                 with_alpha(pt.text_sub, 0.85f), 10.5f, 400, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
                }
                if (has_pinned_dock) {
                    const alg_rect dr = pinned_dock_rect(st);
                    const alg_rect scrim{st.screen_rect.x, dr.y - 8.0f, st.screen_rect.w,
                                         st.screen_rect.y + st.screen_rect.h - (dr.y - 8.0f)};
                    alg_canvas_fill_rect(c, &scrim, with_alpha(pt.bg, 0.92f));
                    paint_dock_widget(c, self, st.tree.nodes[static_cast<size_t>(st.tree.dock_index)],
                                      dr, pt, st.selected_node == st.tree.dock_index,
                                      st.hover_node == st.tree.dock_index);
                }
                alg_canvas_pop_clip(c);
            } else {
                draw_text_px(c, self, "暂无界面元素，请从右侧组件箱添加或在 .ui.ez 中编辑",
                             st.screen_rect, pt.text_sub, 12.5f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
            }

            const alg_rect home_bar{full_screen.x + (full_screen.w - 112.0f) * 0.5f,
                                    full_screen.y + full_screen.h - 10.0f, 112.0f, 4.0f};
            alg_canvas_fill_round_rect(c, &home_bar, 2.0f, with_alpha(pt.text, 0.28f));
            alg_canvas_pop_clip(c);

            const alg_rect tip_r{b.x, bezel.y + bezel.h + 4.0f, b.w, 16.0f};
            if (tip_r.y + tip_r.h <= b.y + b.h + 2.0f) {
                draw_text_px(c, self,
                             "单击选中改属性 · 双击跳逻辑事件 · 右侧组件箱双击插入 · Delete 删除 · 滚轮滚动预览",
                             tip_r, lt ? alg_color{102, 108, 124, 220} : alg_color{148, 152, 168, 220},
                             11.0f, 400, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
            }
            return 1;
        }
        default:
            return 0;
    }
}

} // namespace

void ensure_mobile_canvas_registered(alg_engine engine) {
    if (!engine) return;
    alg_widget_class cls{};
    cls.struct_size = sizeof(cls);
    cls.class_name_utf8 = kPhoneCanvasClass;
    cls.user_data_size = static_cast<uint32_t>(sizeof(PhoneCanvasUserData));
    cls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE;
    cls.cursor = ALG_CURSOR_ARROW;
    cls.proc = &mobile_phone_canvas_proc;
    (void)alg_widget_class_register(engine, &cls);
}

} // namespace detail

bool render_previews(IdeApp& app, const std::string& out_dir_utf8) {
    if (!app.window || out_dir_utf8.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(core::utf8_to_fs_path(out_dir_utf8), ec);
    bool ok = true;

    // 1) 新建空白安卓原生程序 (实验性) —— 干净空白手机画布（亮色 IDE）
    if (create_new_project_in_workspace(app, core::ProjectTemplateKind::AndroidNativeApp, "新建程序", {})) {
        if (!app.light_theme) toggle_ide_theme(app);
        (void)alg_window_render_to_png(app.window, nullptr, 0, 0);
        const std::string p = out_dir_utf8 + "/mobile_designer_android_light.png";
        if (!alg_window_render_to_png(app.window, p.c_str(), 0, 0)) ok = false;
    } else {
        ok = false;
    }

    // 2) 打开官方例程「毛玻璃起步演示」 —— 暗色 IDE + 暗色手机预览 + 属性栏联动
    std::filesystem::path demo_eproj;
    {
        const std::filesystem::path rel =
            std::filesystem::path("mobile_rt") / "examples" /
            core::utf8_to_fs_path("毛玻璃起步演示") /
            core::utf8_to_fs_path("毛玻璃起步演示.eproj");
        if (std::filesystem::is_regular_file(rel, ec) && !ec) {
            demo_eproj = rel;
        } else {
            std::filesystem::path probe = core::utf8_to_fs_path(ec::platform::executable_dir());
            for (int depth = 0; depth <= 6 && !probe.empty(); ++depth) {
                const auto cand = probe / rel;
                if (std::filesystem::is_regular_file(cand, ec) && !ec) {
                    demo_eproj = cand;
                    break;
                }
                const auto parent = probe.parent_path();
                if (parent == probe) break;
                probe = parent;
            }
        }
    }
    bool loaded_demo = false;
    if (!demo_eproj.empty()) {
        request_open_eproject(app, core::fs_path_to_utf8(demo_eproj), true);
        loaded_demo = using_mobile_native(app);
    }
    if (!loaded_demo) {
        loaded_demo = create_new_project_in_workspace(
            app, core::ProjectTemplateKind::HarmonyNativeApp, "新建鸿蒙程序", {});
    }
    if (loaded_demo) {
        if (app.light_theme) toggle_ide_theme(app);
        if (auto* st = detail::get_studio(app)) {
            st->phone_dark = true;
            if (st->btn_preview_theme) alg_widget_set_text(st->btn_preview_theme, "☀ 亮色预览");
            for (size_t i = 0; i < st->tree.nodes.size(); ++i) {
                if (st->tree.nodes[i].type == "呼吸光晕评分" || st->tree.nodes[i].type == "香槟洞察卡") {
                    st->selected_node = static_cast<int32_t>(i);
                    app.selected_live_unit = i;
                    refresh_prop_target_combo(app, i);
                    break;
                }
            }
        }
        (void)alg_window_render_to_png(app.window, nullptr, 0, 0);
        const std::string p = out_dir_utf8 + "/mobile_designer_harmony_dark.png";
        if (!alg_window_render_to_png(app.window, p.c_str(), 0, 0)) ok = false;
    } else {
        ok = false;
    }
    return ok;
}

} // namespace easycore_ide::mobile_designer
