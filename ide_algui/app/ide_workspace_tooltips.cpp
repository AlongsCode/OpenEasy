#include "ide_workspace.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

// 代码页鼠标悬停提示卡片（QuickInfo / 声明表表头与单元格说明）

size_t hover_utf8_step(std::string_view s, size_t i) noexcept {
    if (i >= s.size()) return s.size();
    const unsigned char c = static_cast<unsigned char>(s[i]);
    size_t step = 1;
    if ((c & 0x80u) == 0u) step = 1;
    else if ((c & 0xE0u) == 0xC0u) step = 2;
    else if ((c & 0xF0u) == 0xE0u) step = 3;
    else if ((c & 0xF8u) == 0xF0u) step = 4;
    return std::min(s.size(), i + step);
}

std::vector<std::string> wrap_hover_text_lines(alg_window win, alg_widget widget,
                                               std::string_view text,
                                               float max_w, size_t max_lines) {
    std::vector<std::string> out;
    if (!win || !widget || text.empty() || max_w <= 24.0f || max_lines == 0) return out;

    size_t p = 0;
    while (p < text.size() && out.size() < max_lines) {
        const size_t nl = text.find('\n', p);
        std::string_view para = (nl == std::string_view::npos)
            ? text.substr(p) : text.substr(p, nl - p);
        p = (nl == std::string_view::npos) ? text.size() : nl + 1;
        while (!para.empty() && (para.back() == '\r')) para.remove_suffix(1);
        if (para.empty()) continue;

        size_t pos = 0;
        while (pos < para.size() && out.size() < max_lines) {
            size_t best_end = pos;
            size_t soft_break = std::string_view::npos;
            size_t cur = pos;
            while (cur < para.size()) {
                const size_t nx = hover_utf8_step(para, cur);
                const std::string candidate(para.substr(pos, nx - pos));
                const float w = alg_window_measure_text(win, widget, candidate.c_str(), 0.0f).w;
                if (w > max_w && best_end > pos) {
                    break;
                }
                best_end = nx;
                const std::string_view ch = para.substr(cur, nx - cur);
                if (ch == " " || ch == "," || ch == "，" || ch == "、" || ch == "；" || ch == "·") {
                    soft_break = nx;
                }
                cur = nx;
                if (w > max_w) break;
            }
            if (best_end < para.size() && soft_break != std::string_view::npos &&
                soft_break > pos + (best_end - pos) / 2) {
                best_end = soft_break;
            }
            std::string line(para.substr(pos, best_end - pos));
            while (!line.empty() && line.back() == ' ') line.pop_back();
            pos = best_end;
            while (pos < para.size() && para[pos] == ' ') ++pos;

            if (out.size() + 1 == max_lines && (pos < para.size() || p < text.size())) {
                line += "…";
            }
            if (!line.empty()) out.push_back(std::move(line));
        }
    }
    return out;
}

int32_t ALG_CALL hover_tip_proc(alg_widget self, int32_t event,
                                const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) HoverTipState();
        st->magic = kHoverTipMagic;
        alg_spring_init(&st->fade, 1.0f, 0.12f, 1.0f);
        return 1;
    }
    auto* st = static_cast<HoverTipState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~HoverTipState();
        return 0;
    }
    if (st->magic != kHoverTipMagic) return 0;
    if (event == ALG_WE_TICK) {
        const float dt = (info && info->delta > 0.0f) ? std::clamp(info->delta, 1.0f, 50.0f) : 16.0f;
        const int32_t active = alg_spring_step(&st->fade, dt);
        invalidate_overlay_shadow_on_parent(self);
        return active;
    }
    if (event != ALG_WE_PAINT || !info || !info->canvas || !st->tip.active) return 0;

    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = st->light_theme;
    const auto& tip = st->tip;
    const float alpha = std::clamp(st->fade.value, 0.0f, 1.0f);
    const float lift_y = std::clamp((1.0f - alpha) / 0.22f * 2.5f, 0.0f, 3.0f);
    const bool use_fade_layer = (alpha < 0.995f);

    CompletionKindVisual kv = completion_kind_visual(tip.kind, lt);
    if (tip.is_header_guide) {
        kv = lt ? CompletionKindVisual{"i", {228, 240, 255, 255}, {58, 128, 214, 255}, {24, 86, 168, 255}}
                : CompletionKindVisual{"i", {36, 66, 108, 255},   {102, 168, 242, 255}, {178, 218, 255, 255}};
    } else if (tip.diag_severity == 0 && tip.title.empty()) {
        kv = lt ? CompletionKindVisual{"×", {255, 232, 232, 255}, {214, 48, 49, 255}, {176, 24, 24, 255}}
                : CompletionKindVisual{"×", {88, 30, 34, 255},    {235, 87, 87, 255}, {255, 168, 168, 255}};
    } else if (tip.diag_severity == 1 && tip.title.empty()) {
        kv = lt ? CompletionKindVisual{"!", {255, 246, 218, 255}, {214, 144, 0, 255}, {148, 86, 0, 255}}
                : CompletionKindVisual{"!", {84, 62, 20, 255},    {240, 178, 42, 255}, {255, 222, 130, 255}};
    }

    const alg_color bg      = lt ? alg_color{252, 252, 255, 255} : alg_color{39, 40, 48, 255};
    const alg_color border  = lt ? alg_color{168, 174, 198, 255} : alg_color{96, 102, 124, 255};
    const alg_color divider = lt ? alg_color{222, 226, 238, 255} : alg_color{62, 65, 76, 255};
    const alg_color ink     = lt ? alg_color{22, 24, 34, 255}    : alg_color{242, 244, 250, 255};
    const alg_color muted   = lt ? alg_color{96, 102, 122, 255}  : alg_color{164, 170, 188, 255};
    const alg_color ret_fg  = lt ? alg_color{20, 124, 138, 255}  : alg_color{78, 206, 180, 255};
    const alg_color sig_fg  = lt ? alg_color{46, 66, 118, 255}   : alg_color{176, 206, 248, 255};
    const alg_color desc_fg = lt ? alg_color{46, 50, 66, 255}    : alg_color{216, 220, 230, 255};

    // 柔和悬浮投影 + 轻量化首次出现淡入上浮
    const alg_rect sh_box{b.x, b.y + lift_y, b.w, b.h};
    const uint8_t sh_a = static_cast<uint8_t>(std::lround(
        std::clamp((lt ? 44.0f : 114.0f) * alpha, 0.0f, 255.0f)));
    if (sh_a > 2u) {
        alg_canvas_draw_round_rect_shadow(cv, &sh_box, 6.0f, 0.0f, 5.0f, 12.0f, 0.0f,
                                          alg_color{0, 0, 0, sh_a});
    }
    if (lift_y > 0.01f) alg_canvas_push_translation(cv, 0.0f, lift_y);
    if (use_fade_layer) alg_canvas_push_opacity(cv, alpha, &b);

    // 卡片底色、描边与左侧按符号类型（或诊断严重度）着色的 3px 引导条
    alg_canvas_fill_round_rect(cv, &b, 6.0f, bg);
    alg_canvas_stroke_round_rect(cv, &b, 6.0f, border, 1.0f);
    const alg_color accent_bar = (tip.diag_severity == 0)
        ? (lt ? alg_color{214, 48, 49, 255} : alg_color{235, 87, 87, 255})
        : (tip.diag_severity == 1)
            ? (lt ? alg_color{214, 144, 0, 255} : alg_color{240, 178, 42, 255})
            : kv.badge_bd;
    const alg_rect bar{b.x + 4.0f, b.y + 6.0f, 3.0f, std::max(8.0f, b.h - 12.0f)};
    alg_canvas_fill_round_rect(cv, &bar, 1.5f, accent_bar);

    const alg_rect inner{b.x + 13.0f, b.y + 6.0f, std::max(0.0f, b.w - 24.0f), std::max(0.0f, b.h - 12.0f)};
    alg_canvas_push_clip_rect(cv, &inner);

    float y = b.y + 8.0f;

    // 置顶编译诊断横幅（错误红 / 警告琥珀黄）
    if (!st->diag_lines.empty()) {
        const bool is_err = (tip.diag_severity == 0);
        const alg_color dbg = is_err
            ? (lt ? alg_color{255, 240, 240, 255} : alg_color{74, 30, 34, 255})
            : (lt ? alg_color{255, 248, 226, 255} : alg_color{72, 54, 22, 255});
        const alg_color dbd = is_err
            ? (lt ? alg_color{236, 156, 156, 255} : alg_color{180, 68, 72, 255})
            : (lt ? alg_color{232, 184, 72, 255}  : alg_color{190, 138, 36, 255});
        const alg_color dfg = is_err
            ? (lt ? alg_color{176, 24, 24, 255}   : alg_color{255, 168, 168, 255})
            : (lt ? alg_color{142, 82, 0, 255}    : alg_color{255, 220, 128, 255});
        const float box_h = 8.0f + static_cast<float>(st->diag_lines.size()) * 17.5f;
        const alg_rect dbox{inner.x, y, inner.w, box_h};
        alg_canvas_fill_round_rect(cv, &dbox, 4.0f, dbg);
        alg_canvas_stroke_round_rect(cv, &dbox, 4.0f, dbd, 1.0f);
        float dy = y + 4.0f;
        for (const auto& dl : st->diag_lines) {
            const alg_rect dr{inner.x + 7.0f, dy, std::max(10.0f, inner.w - 14.0f), 17.5f};
            alg_canvas_draw_text_sized(cv, self, dl.c_str(), &dr, dfg,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
            dy += 17.5f;
        }
        y += box_h;
        if (!tip.title.empty()) y += 7.0f;
    }

    if (tip.title.empty()) {
        alg_canvas_pop_clip(cv);
        if (use_fade_layer) alg_canvas_pop_layer(cv);
        if (lift_y > 0.01f) alg_canvas_pop_translation(cv);
        return 1;
    }

    const float hdr_h = 20.0f;

    // 左侧 16×16 分类徽章
    const alg_rect badge{inner.x, y + 2.0f, 16.0f, 16.0f};
    alg_canvas_fill_round_rect(cv, &badge, 3.5f, kv.badge_bg);
    alg_canvas_stroke_round_rect(cv, &badge, 3.5f, kv.badge_bd, 1.0f);
    alg_canvas_draw_text_sized(cv, self, kv.glyph, &badge, kv.badge_fg,
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);

    // 右上角来源胶囊标签
    float right_limit = inner.x + inner.w;
    if (!tip.kind_tag.empty()) {
        const alg_size tm = alg_canvas_measure_text(cv, self, tip.kind_tag.c_str(), 0.0f);
        const float pw = std::clamp(tm.w * 0.88f + 14.0f, 44.0f, 112.0f);
        const alg_rect pill{inner.x + inner.w - pw, y + 1.5f, pw, 17.0f};
        alg_color pbg = kv.badge_bg;
        pbg.a = lt ? 235 : 210;
        alg_color pbd = kv.badge_bd;
        pbd.a = lt ? 160 : 155;
        alg_canvas_fill_round_rect(cv, &pill, 4.0f, pbg);
        alg_canvas_stroke_round_rect(cv, &pill, 4.0f, pbd, 1.0f);
        alg_canvas_draw_text_sized(cv, self, tip.kind_tag.c_str(), &pill, kv.badge_fg,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.0f);
        right_limit = pill.x - 8.0f;
    }

    // 标题行：命令/子程序用 `〈返回类型〉 名称`，变量/成员/常量用 `名称 : 类型`
    float tx = badge.x + badge.w + 7.0f;
    auto draw_hdr_seg = [&](const std::string& txt, alg_color fg, int32_t weight) {
        if (txt.empty() || tx >= right_limit) return;
        const alg_size ms = alg_canvas_measure_text(cv, self, txt.c_str(), 0.0f);
        const float w = std::max(2.0f, ms.w + (weight >= 600 ? 2.0f : 0.5f));
        const alg_rect r{tx, y, std::min(w + 2.0f, right_limit - tx), hdr_h};
        if (weight >= 600) {
            alg_canvas_draw_text_weighted(cv, self, txt.c_str(), &r, fg,
                                          ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, weight);
        } else {
            alg_canvas_draw_text(cv, self, txt.c_str(), &r, fg,
                                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        }
        tx += w;
    };

    const bool callable_hdr = !tip.signature.empty() && tip.signature.front() == '(';
    if (callable_hdr) {
        if (!tip.return_type.empty()) draw_hdr_seg("〈" + tip.return_type + "〉 ", ret_fg, 400);
        draw_hdr_seg(tip.title, ink, 700);
    } else {
        draw_hdr_seg(tip.title, ink, 700);
        if (!tip.return_type.empty()) {
            draw_hdr_seg(" : ", muted, 400);
            draw_hdr_seg(tip.return_type, ret_fg, 600);
        }
    }
    y += hdr_h;

    // 参数签名 / 常量值行（多行自动换行）
    if (!st->sig_lines.empty()) {
        y += 3.0f;
        for (const auto& sl : st->sig_lines) {
            const alg_rect sr{inner.x, y, inner.w, 17.5f};
            alg_canvas_draw_text_sized(cv, self, sl.c_str(), &sr, sig_fg,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
            y += 17.5f;
        }
    }

    // 元信息行（英文名 / 支持库分类 / 修饰符 / DLL 路径）
    if (!tip.meta_line.empty()) {
        y += 2.5f;
        const alg_rect mr{inner.x, y, inner.w, 16.5f};
        alg_canvas_draw_text_sized(cv, self, tip.meta_line.c_str(), &mr, muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
        y += 16.5f;
    }

    // 分隔线 + 详细说明 / 备注 / 成员摘要
    if (!st->desc_lines.empty()) {
        y += 5.0f;
        const alg_rect sep{inner.x, std::floor(y), inner.w, 1.0f};
        alg_canvas_fill_rect(cv, &sep, divider);
        y += 5.0f;
        for (const auto& dl : st->desc_lines) {
            const alg_rect dr{inner.x, y, inner.w, 17.5f};
            alg_canvas_draw_text_sized(cv, self, dl.c_str(), &dr, desc_fg,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
            y += 17.5f;
        }
    }

    alg_canvas_pop_clip(cv);
    if (use_fade_layer) alg_canvas_pop_layer(cv);
    if (lift_y > 0.01f) alg_canvas_pop_translation(cv);
    return 1;
}

void HoverTipOverlay::ensure_created(alg_window win) {
    if (widget || !win) return;
    alg_widget root = alg_window_root(win);
    const alg_rect zero{0, 0, 0, 0};
    widget = alg_widget_create_ex(root, "easycore.hover_tip", &zero);
    alg_widget_set_visible(widget, 0);
    alg_widget_set_focusable(widget, 0);
    alg_widget_set_font_family(widget, ALGUI_EC_BODY_FONT_UTF8);
    alg_widget_set_font_size(widget, 12.0f);
}

void HoverTipOverlay::sync_font(float size_pt) {
    if (!widget) return;
    alg_widget_set_font_family(widget, ALGUI_EC_BODY_FONT_UTF8);
    alg_widget_set_font_size(widget, std::clamp(size_pt, 11.5f, 15.0f));
    alg_widget_invalidate(widget);
}

void HoverTipOverlay::apply_theme(bool lt) {
    light_theme = lt;
    if (!widget) return;
    if (auto* st = static_cast<HoverTipState*>(alg_widget_user_data(widget))) {
        st->light_theme = lt;
    }
    alg_widget_invalidate(widget);
}

void HoverTipOverlay::hide() {
    if (widget) {
        invalidate_overlay_shadow_on_parent(widget);
        alg_widget_set_visible(widget, 0);
    }
    target_editor = 0;
    state = {};
}

bool HoverTipOverlay::is_visible() const {
    return widget != 0 && alg_widget_is_visible(widget) != 0 && state.active;
}

void HoverTipOverlay::show_at(alg_window win,
                              alg_widget editor,
                              const core::HoverTipResult& tip,
                              const alg_rect& anchor_rect,
                              bool lt) {
    if (!win || !editor || !tip.active) {
        hide();
        return;
    }
    const bool was_visible = is_visible();
    ensure_created(win);
    light_theme = lt;
    target_editor = editor;
    state = tip;

    const alg_size ws = alg_window_client_size(win);
    const float max_card_w = std::max(320.0f, std::min(680.0f, ws.w - 24.0f));

    // 依据诊断横幅、标题、签名、元信息与说明动态收紧卡片宽度，保持紧凑且不裁切文本
    float desired_inner = 0.0f;
    if (!tip.diag_banner.empty()) {
        size_t lp = 0;
        while (lp < tip.diag_banner.size()) {
            const size_t nl = tip.diag_banner.find('\n', lp);
            const std::string seg(nl == std::string::npos
                ? tip.diag_banner.substr(lp) : tip.diag_banner.substr(lp, nl - lp));
            desired_inner = std::max(desired_inner,
                alg_window_measure_text(win, widget, seg.c_str(), 0.0f).w + 22.0f);
            if (nl == std::string::npos) break;
            lp = nl + 1;
        }
    }
    if (!tip.title.empty()) {
        std::string hdr_probe = tip.title;
        if (!tip.return_type.empty()) hdr_probe += " 〈" + tip.return_type + "〉";
        const float hdr_w = alg_window_measure_text(win, widget, hdr_probe.c_str(), 0.0f).w + 36.0f +
                            (tip.kind_tag.empty() ? 0.0f : (alg_window_measure_text(win, widget, tip.kind_tag.c_str(), 0.0f).w + 26.0f));
        desired_inner = std::max(desired_inner, hdr_w);
    }
    if (!tip.signature.empty()) {
        desired_inner = std::max(desired_inner,
            alg_window_measure_text(win, widget, tip.signature.c_str(), 0.0f).w + 10.0f);
    }
    if (!tip.meta_line.empty()) {
        desired_inner = std::max(desired_inner,
            alg_window_measure_text(win, widget, tip.meta_line.c_str(), 0.0f).w + 10.0f);
    }
    if (!tip.description.empty()) {
        size_t lp = 0;
        while (lp < tip.description.size()) {
            const size_t nl = tip.description.find('\n', lp);
            const std::string seg(nl == std::string::npos
                ? tip.description.substr(lp) : tip.description.substr(lp, nl - lp));
            desired_inner = std::max(desired_inner,
                alg_window_measure_text(win, widget, seg.c_str(), 0.0f).w + 10.0f);
            if (nl == std::string::npos) break;
            lp = nl + 1;
        }
    }
    const float pw = std::clamp(std::ceil(desired_inner + 28.0f), 250.0f, max_card_w);
    const float inner_w = std::max(120.0f, pw - 26.0f);

    const float avail_h = std::max(160.0f, ws.h - 110.0f);
    const size_t max_desc_lines = static_cast<size_t>(std::clamp(std::floor(avail_h / 17.5f), 10.0f, 34.0f));
    auto diag_lines = tip.diag_banner.empty()
        ? std::vector<std::string>{}
        : wrap_hover_text_lines(win, widget, tip.diag_banner, std::max(100.0f, inner_w - 14.0f), 12);
    auto sig_lines = wrap_hover_text_lines(win, widget, tip.signature, inner_w, 6);
    auto desc_lines = wrap_hover_text_lines(win, widget, tip.description, inner_w, max_desc_lines);

    float ph = 16.0f; // 顶距 + 底距
    if (!diag_lines.empty()) {
        ph += 8.0f + static_cast<float>(diag_lines.size()) * 17.5f;
        if (!tip.title.empty()) ph += 7.0f;
    }
    if (!tip.title.empty()) {
        ph += 20.0f;
        if (!sig_lines.empty()) ph += 3.0f + static_cast<float>(sig_lines.size()) * 17.5f;
        if (!tip.meta_line.empty()) ph += 2.5f + 16.5f;
        if (!desc_lines.empty()) ph += 10.0f + static_cast<float>(desc_lines.size()) * 17.5f;
    }
    ph = std::ceil(std::max(38.0f, ph));

    if (auto* st = static_cast<HoverTipState*>(alg_widget_user_data(widget))) {
        st->tip = state;
        st->diag_lines = std::move(diag_lines);
        st->sig_lines = std::move(sig_lines);
        st->desc_lines = std::move(desc_lines);
        st->light_theme = lt;
        if (!was_visible) {
            alg_spring_snap(&st->fade, 0.78f);
            alg_spring_set_target(&st->fade, 1.0f);
            alg_widget_request_frame(widget, 16.0f);
        }
    }

    // 默认锚定在悬停字符/表头正下方，贴底时自动翻至上方
    float px = std::clamp(anchor_rect.x - 6.0f, 8.0f, std::max(8.0f, ws.w - pw - 10.0f));
    float py = anchor_rect.y + anchor_rect.h + 6.0f;
    if (py + ph > ws.h - 28.0f) {
        const float above = anchor_rect.y - ph - 6.0f;
        if (above >= 32.0f) {
            py = above;
        } else {
            py = std::max(32.0f, ws.h - ph - 28.0f);
        }
    }

    if (was_visible) invalidate_overlay_shadow_on_parent(widget);
    const alg_rect br{std::floor(px), std::floor(py), pw, ph};
    alg_widget_set_bounds(widget, &br);
    alg_widget_set_visible(widget, 1);
    invalidate_overlay_shadow_on_parent(widget);
}

} // namespace easycore_ide
