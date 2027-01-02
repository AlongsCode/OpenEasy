#include "setup_app.hpp"

#include <algorithm>
#include <cmath>

namespace setup {

alg_layer_filter_desc make_blur(float sigma, float opacity) {
    alg_layer_filter_desc d{};
    d.struct_size = sizeof(d);
    d.flags = ALG_FILTER_BLUR | ALG_FILTER_OPACITY;
    d.opacity = opacity;
    d.blur_sigma_x = sigma;
    d.blur_sigma_y = sigma;
    return d;
}


void stroke_path(alg_canvas *cv, const algui::PathBuilder &p, alg_color col, float width,
                 float trim_s, float trim_e) {
    alg_path_stroke_desc sd{};
    sd.struct_size = sizeof(sd);
    sd.width = width;
    sd.cap = ALG_CAP_ROUND;
    sd.join = ALG_JOIN_ROUND;
    if (trim_s >= 0.0f) {
        sd.trim_enable = 1;
        sd.trim_start = clampf(trim_s, 0.0f, 1.0f);
        sd.trim_end = clampf(trim_e, 0.0f, 1.0f);
    }
    sd.glow_sigma = 0.0f;
    p.stroke(cv, col, &sd);
}

algui::PathBuilder circle_path(float cx, float cy, float r) {
    const float k = r * 0.55228475f;
    algui::PathBuilder p;
    p.move_to(cx, cy - r)
        .cubic_to(cx + k, cy - r, cx + r, cy - k, cx + r, cy)
        .cubic_to(cx + r, cy + k, cx + k, cy + r, cx, cy + r)
        .cubic_to(cx - k, cy + r, cx - r, cy + k, cx - r, cy)
        .cubic_to(cx - r, cy - k, cx - k, cy - r, cx, cy - r)
        .close();
    return p;
}

algui::PathBuilder round_rect_path(const alg_rect &r, float rad) {
    const float cr = std::min(rad, std::min(r.w * 0.5f, r.h * 0.5f));
    const float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
    const float cx = (x0 + x1) * 0.5f;
    algui::PathBuilder p;
    p.move_to(cx, y0)
        .line_to(x1 - cr, y0)
        .quad_to(x1, y0, x1, y0 + cr)
        .line_to(x1, y1 - cr)
        .quad_to(x1, y1, x1 - cr, y1)
        .line_to(x0 + cr, y1)
        .quad_to(x0, y1, x0, y1 - cr)
        .line_to(x0, y0 + cr)
        .quad_to(x0, y0, x0 + cr, y0)
        .line_to(cx, y0)
        .close();
    return p;
}

void draw_text_w(alg_canvas *cv, alg_widget owner, const char *text, const alg_rect &r, alg_color col,
                 float size_pt, int32_t weight, alg_halign h,
                 alg_valign v) {
    if (!text || !text[0] || col.a == 0) return;
    alg_text_effect_desc fx{};
    fx.kind = ALG_TEXT_FX_PLAIN;
    fx.size_pt = size_pt;
    fx.weight = weight;
    fx.fill = col;
    alg_canvas_draw_text_effect(cv, owner, text, &r, h, v, &fx);
}

void draw_soft_neutral_shadow(alg_canvas *cv, const alg_rect &r, float rad, float dy, float sigma,
                                     uint8_t alpha) {
    if (alpha == 0) return;
    const float pad = sigma * 3.0f + 4.0f;
    const alg_rect sr{r.x, r.y + dy, r.w, r.h};
    const alg_rect lb{sr.x - pad, sr.y - pad, sr.w + pad * 2.0f, sr.h + pad * 2.0f};
    const auto flt = make_blur(sigma, 1.0f);
    alg_canvas_push_filter_layer(cv, &lb, &flt);
    alg_canvas_fill_round_rect(cv, &sr, rad, rgba(17, 25, 22, alpha));
    alg_canvas_pop_layer(cv);
}

std::string middle_ellipsis_utf8(const std::wstring &src, size_t max_chars) {
    if (src.size() <= max_chars || max_chars < 12) return utf8(src);
    const size_t head = (max_chars - 1) * 9 / 20;
    const size_t tail = max_chars - 1 - head;
    return utf8(src.substr(0, head) + L"…" + src.substr(src.size() - tail));
}

alg_image resource_image(alg_engine engine, int id) {
    auto module = GetModuleHandleW(nullptr);
    auto res = FindResourceW(module, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!res) return 0;
    auto data = LoadResource(module, res);
    return data ? alg_image_load_memory(engine, LockResource(data), SizeofResource(module, res)) : 0;
}

// ---- Crisp 1.5px Vector Iconography ----
void draw_icon_windows(alg_canvas *cv, float x, float y, float s, alg_color col) {
    const float g = s * 0.12f;
    const float h = (s - g) * 0.5f;
    const float rad = std::max(1.2f, s * 0.08f);
    const alg_rect q[4] = {
        {x, y, h, h},
        {x + h + g, y, h, h},
        {x, y + h + g, h, h},
        {x + h + g, y + h + g, h, h},
    };
    for (const auto &r : q) alg_canvas_fill_round_rect(cv, &r, rad, col);
}

void draw_icon_linux(alg_canvas *cv, float x, float y, float s, alg_color col) {
    const alg_rect frame{x, y + s * 0.09f, s, s * 0.82f};
    alg_canvas_stroke_round_rect(cv, &frame, 3.5f, col, 1.55f);
    algui::PathBuilder p;
    p.move_to(x + s * 0.25f, y + s * 0.36f)
        .line_to(x + s * 0.44f, y + s * 0.52f)
        .line_to(x + s * 0.25f, y + s * 0.68f)
        .move_to(x + s * 0.52f, y + s * 0.68f)
        .line_to(x + s * 0.76f, y + s * 0.68f);
    stroke_path(cv, p, col, 1.6f);
}

void draw_icon_android(alg_canvas *cv, float x, float y, float s, alg_color col) {
    const float cx = x + s * 0.5f;
    const float cy = y + s * 0.65f;
    const float r = s * 0.42f;
    algui::PathBuilder dome;
    dome.move_to(cx - r, cy)
        .cubic_to(cx - r, cy - r * 1.05f, cx + r, cy - r * 1.05f, cx + r, cy)
        .line_to(cx - r, cy)
        .close();
    stroke_path(cv, dome, col, 1.55f);
    algui::PathBuilder ant;
    ant.move_to(cx - r * 0.48f, cy - r * 0.76f)
        .line_to(cx - r * 0.76f, cy - r * 1.15f)
        .move_to(cx + r * 0.48f, cy - r * 0.76f)
        .line_to(cx + r * 0.76f, cy - r * 1.15f);
    stroke_path(cv, ant, col, 1.45f);
    const alg_rect e1{cx - r * 0.42f - 1.35f, cy - r * 0.38f - 1.35f, 2.7f, 2.7f};
    const alg_rect e2{cx + r * 0.42f - 1.35f, cy - r * 0.38f - 1.35f, 2.7f, 2.7f};
    alg_canvas_fill_ellipse(cv, &e1, col);
    alg_canvas_fill_ellipse(cv, &e2, col);
}

void draw_icon_folder(alg_canvas *cv, float x, float y, float s, alg_color col) {
    algui::PathBuilder p;
    p.move_to(x + 1.0f, y + s * 0.24f)
        .line_to(x + s * 0.38f, y + s * 0.24f)
        .line_to(x + s * 0.50f, y + s * 0.38f)
        .line_to(x + s - 1.0f, y + s * 0.38f)
        .line_to(x + s - 1.0f, y + s * 0.86f)
        .line_to(x + 1.0f, y + s * 0.86f)
        .close();
    stroke_path(cv, p, col, 1.45f);
}

void draw_icon_shield(alg_canvas *cv, float x, float y, float s, alg_color col) {
    const float cx = x + s * 0.5f;
    algui::PathBuilder p;
    p.move_to(cx, y + s * 0.08f)
        .line_to(x + s * 0.88f, y + s * 0.24f)
        .line_to(x + s * 0.84f, y + s * 0.58f)
        .cubic_to(x + s * 0.80f, y + s * 0.78f, cx + s * 0.14f, y + s * 0.90f, cx, y + s * 0.94f)
        .cubic_to(cx - s * 0.14f, y + s * 0.90f, x + s * 0.20f, y + s * 0.78f, x + s * 0.16f, y + s * 0.58f)
        .line_to(x + s * 0.12f, y + s * 0.24f)
        .close();
    stroke_path(cv, p, col, 1.35f);
    algui::PathBuilder chk;
    chk.move_to(cx - s * 0.18f, y + s * 0.52f)
        .line_to(cx - s * 0.03f, y + s * 0.66f)
        .line_to(cx + s * 0.22f, y + s * 0.38f);
    stroke_path(cv, chk, col, 1.35f);
}

void draw_icon_info(alg_canvas *cv, float cx, float cy, float r, alg_color col) {
    stroke_path(cv, circle_path(cx, cy, r), col, 1.3f);
    const alg_rect dot{cx - 0.9f, cy - r * 0.52f, 1.8f, 1.8f};
    alg_canvas_fill_ellipse(cv, &dot, col);
    algui::PathBuilder stem;
    stem.move_to(cx, cy - r * 0.10f).line_to(cx, cy + r * 0.48f);
    stroke_path(cv, stem, col, 1.4f);
}

void draw_icon_layers(alg_canvas *cv, float cx, float cy, float r, alg_color col) {
    algui::PathBuilder top;
    top.move_to(cx, cy - r * 0.76f)
        .line_to(cx + r * 0.86f, cy - r * 0.26f)
        .line_to(cx, cy + r * 0.24f)
        .line_to(cx - r * 0.86f, cy - r * 0.26f)
        .close();
    stroke_path(cv, top, col, 1.3f);
    algui::PathBuilder mid;
    mid.move_to(cx - r * 0.80f, cy + r * 0.24f)
        .line_to(cx, cy + r * 0.70f)
        .line_to(cx + r * 0.80f, cy + r * 0.24f);
    stroke_path(cv, mid, col, 1.3f);
}

// Flat crisp #03 Check Morph — zero outer glow, pure geometric precision
void draw_flat_check(alg_canvas *cv, float cx, float cy, float r, float t, alg_color ring_off, alg_color fill_on) {
    const float ct = clampf(t, 0.0f, 1.0f);
    if (ct < 0.98f) {
        stroke_path(cv, circle_path(cx, cy, r), with_alpha(ring_off, 1.0f - ct * 0.7f), 1.35f);
    }
    if (ct > 0.02f) {
        const float sc = clampf((ct - 0.04f) / 0.96f, 0.0f, 1.0f);
        const float fr = r * (0.45f + 0.55f * sc);
        const alg_rect fr_r{cx - fr, cy - fr, fr * 2.0f, fr * 2.0f};
        alg_canvas_fill_ellipse(cv, &fr_r, with_alpha(fill_on, sc));
        algui::PathBuilder chk;
        chk.move_to(cx - r * 0.40f, cy + r * 0.03f)
            .line_to(cx - r * 0.10f, cy + r * 0.33f)
            .line_to(cx + r * 0.44f, cy - r * 0.28f);
        const float draw_t = clampf((ct - 0.16f) / 0.84f, 0.0f, 1.0f);
        if (draw_t > 0.01f) stroke_path(cv, chk, rgba(255, 255, 255), std::max(1.65f, r * 0.21f), 0.0f, draw_t);
    }
}

// macOS/iOS-grade spring pill switch with tactile press anticipation stretch
void draw_pill_switch(alg_canvas *cv, const alg_rect &r, float t, float pressT) {
    t = clampf(t, 0.0f, 1.0f);
    pressT = clampf(pressT, 0.0f, 1.0f);
    const float rad = r.h * 0.5f;
    const alg_color bg = lerp_color(rgba(210, 220, 216), kAccent, t);
    alg_canvas_fill_round_rect(cv, &r, rad, bg);

    const float pad = 2.5f;
    const float d = r.h - pad * 2.0f;
    const float travelStretch = std::sin(t * kPi) * 3.4f;
    const float holdStretch = pressT * 4.2f;
    const float kw = d + std::max(travelStretch, holdStretch);
    const float xLeft = r.x + pad;
    const float xRight = r.x + r.w - pad - kw;
    const float kx = lerpf(xLeft, xRight, t);
    const alg_rect knob{kx, r.y + pad, kw, d};
    alg_canvas_draw_round_rect_shadow(cv, &knob, d * 0.5f, 0.0f, 1.0f, 2.0f, 0.0f, rgba(17, 25, 22, 34));
    alg_canvas_fill_round_rect(cv, &knob, d * 0.5f, rgba(255, 255, 255));
}

} // namespace setup
