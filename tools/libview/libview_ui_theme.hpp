#pragma once

// EasyLibView UI 主题、配色与矢量图标

#include <algui/algui.h>
#include <algui/algui.hpp>
#include <algui/algui_extras.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace libview::ui {

inline constexpr float kPi = 3.14159265358979323846f;

constexpr alg_color rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return alg_color{r, g, b, a};
}

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

inline alg_color lerp_color(alg_color a, alg_color b, float t) {
    t = clampf(t, 0.0f, 1.0f);
    return alg_color{
        static_cast<uint8_t>(std::lround(clampf(lerpf(static_cast<float>(a.r), static_cast<float>(b.r), t), 0.0f, 255.0f))),
        static_cast<uint8_t>(std::lround(clampf(lerpf(static_cast<float>(a.g), static_cast<float>(b.g), t), 0.0f, 255.0f))),
        static_cast<uint8_t>(std::lround(clampf(lerpf(static_cast<float>(a.b), static_cast<float>(b.b), t), 0.0f, 255.0f))),
        static_cast<uint8_t>(std::lround(clampf(lerpf(static_cast<float>(a.a), static_cast<float>(b.a), t), 0.0f, 255.0f))),
    };
}

inline alg_color with_alpha(alg_color c, float mul) {
    c.a = static_cast<uint8_t>(std::lround(clampf(static_cast<float>(c.a) * mul, 0.0f, 255.0f)));
    return c;
}

inline bool pt_in_rect(float x, float y, const alg_rect& r) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

struct Palette {
    alg_color bg;
    alg_color sidebar_bg;
    alg_color header_glass;
    alg_color hairline;
    alg_color card_bg;
    alg_color card_hover;
    alg_color card_border;
    alg_color card_border_hover;
    alg_color surface;          // Subtle recessed pill / control surface
    alg_color code_bg;          // Code / signature well
    alg_color text;
    alg_color text_secondary;
    alg_color text_muted;
    alg_color accent;           // Restrained Slate Blue
    alg_color accent_2;         // Clean Teal-Sky
    alg_color accent_violet;    // Muted Iris
    alg_color emerald;          // Clean Forest/Mint Green
    alg_color amber;            // Warm Ochre
    alg_color rose;             // Clean Coral Red
    alg_color hero_start;
    alg_color hero_mid;
    alg_color hero_end;
    alg_color hero_text;
    alg_color hero_subtext;
    bool      dark = true;
    float     night = 1.0f;
};

inline Palette make_palette(float night_t) {
    const float t = clampf(night_t, 0.0f, 1.0f);
    Palette p{};
    p.night = t;
    p.dark = t >= 0.5f;

    // Surfaces & borders glide smoothly on GPU with zero text-layout invalidation.
    p.bg                = lerp_color(rgba(0xF6, 0xF7, 0xF9), rgba(0x11, 0x13, 0x18), t);
    p.sidebar_bg        = lerp_color(rgba(0xFC, 0xFC, 0xFD), rgba(0x15, 0x18, 0x1E), t);
    p.header_glass      = lerp_color(rgba(0xFF, 0xFF, 0xFF, 226), rgba(0x16, 0x19, 0x20, 224), t);
    p.hairline          = lerp_color(rgba(0xE5, 0xE7, 0xEB), rgba(0x25, 0x29, 0x32), t);
    p.card_bg           = lerp_color(rgba(0xFF, 0xFF, 0xFF), rgba(0x19, 0x1D, 0x24), t);
    p.card_hover        = lerp_color(rgba(0xF9, 0xFA, 0xFB), rgba(0x20, 0x25, 0x2F), t);
    p.card_border       = lerp_color(rgba(0xE5, 0xE7, 0xEB), rgba(0x2A, 0x30, 0x3B), t);
    p.card_border_hover = lerp_color(rgba(0xC7, 0xD2, 0xFE), rgba(0x3D, 0x46, 0x57), t);
    p.surface           = lerp_color(rgba(0xF1, 0xF3, 0xF6), rgba(0x1E, 0x22, 0x2B), t);
    p.code_bg           = lerp_color(rgba(0xF4, 0xF6, 0xF8), rgba(0x12, 0x15, 0x1B), t);

    // 前景色在明暗切换中点直接跳变，避免渐变动效逐帧失效 SkParagraph 文本缓存。
    p.text              = p.dark ? rgba(0xED, 0xF0, 0xF5) : rgba(0x11, 0x18, 0x27);
    p.text_secondary    = p.dark ? rgba(0x9A, 0xA4, 0xB2) : rgba(0x4B, 0x55, 0x63);
    p.text_muted        = p.dark ? rgba(0x69, 0x73, 0x84) : rgba(0x9C, 0xA3, 0xAF);
    p.accent            = p.dark ? rgba(0x5E, 0x81, 0xF4) : rgba(0x3B, 0x5B, 0xDB);
    p.accent_2          = p.dark ? rgba(0x38, 0xA3, 0xC7) : rgba(0x0E, 0x74, 0x90);
    p.accent_violet     = p.dark ? rgba(0x8E, 0x79, 0xF6) : rgba(0x6D, 0x4A, 0xFF);
    p.emerald           = p.dark ? rgba(0x2A, 0xB5, 0x80) : rgba(0x0F, 0x8A, 0x5F);
    p.amber             = p.dark ? rgba(0xE0, 0x9F, 0x3E) : rgba(0xC2, 0x78, 0x03);
    p.rose              = p.dark ? rgba(0xE0, 0x5D, 0x6A) : rgba(0xD9, 0x38, 0x48);

    // Subtle matte graphite/slate hero card (elegant, not flashy)
    p.hero_start        = lerp_color(rgba(0x1F, 0x29, 0x37), rgba(0x1B, 0x20, 0x29), t);
    p.hero_mid          = lerp_color(rgba(0x24, 0x30, 0x42), rgba(0x1F, 0x25, 0x30), t);
    p.hero_end          = lerp_color(rgba(0x2B, 0x3A, 0x4F), rgba(0x23, 0x2A, 0x37), t);
    p.hero_text         = rgba(0xF8, 0xFA, 0xFC);
    p.hero_subtext      = rgba(0xB8, 0xC4, 0xD4);
    return p;
}

inline void stroke_path_ex(alg_canvas* cv, const algui::PathBuilder& p, alg_color col,
                           float width, float trim_s = -1.0f, float trim_e = 1.0f,
                           float glow = 0.0f, const float* dash = nullptr,
                           int32_t dash_n = 0, float dash_phase = 0.0f) {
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
    sd.dash_intervals = dash;
    sd.dash_count = dash_n;
    sd.dash_phase = dash_phase;
    sd.glow_sigma = glow;
    p.stroke(cv, col, &sd);
}

inline void draw_hero_soft_shadow(alg_canvas* cv, const alg_rect& r, float radius, bool dark) {
    const float a = dark ? 34.0f : 16.0f;
    const alg_rect s3{r.x - 2.0f, r.y + 7.0f, r.w + 4.0f, r.h + 1.0f};
    const alg_rect s2{r.x - 1.0f, r.y + 4.0f, r.w + 2.0f, r.h + 0.5f};
    const alg_rect s1{r.x,        r.y + 2.0f, r.w,        r.h};
    alg_canvas_fill_round_rect(cv, &s3, radius + 2.0f, rgba(0, 0, 0, static_cast<uint8_t>(a * 0.35f)));
    alg_canvas_fill_round_rect(cv, &s2, radius + 1.0f, rgba(0, 0, 0, static_cast<uint8_t>(a * 0.65f)));
    alg_canvas_fill_round_rect(cv, &s1, radius,        rgba(0, 0, 0, static_cast<uint8_t>(a)));
}

inline void draw_elevated_card(alg_canvas* cv, const alg_rect& r, float radius,
                               const Palette& p, float lift = 0.0f,
                               alg_color border_override = rgba(0, 0, 0, 0)) {
    const alg_rect cr{r.x, r.y - lift * 2.0f, r.w, r.h};
    // Multi-layer feathered soft shadow: zero CPU Gaussian blur stall -> locked 60/120fps.
    const float base_a = p.dark ? (16.0f + 24.0f * lift) : (8.0f + 12.0f * lift);
    const alg_rect s2{cr.x - 1.0f, cr.y + 3.0f + lift * 3.0f, cr.w + 2.0f, cr.h + 1.0f};
    const alg_rect s1{cr.x,        cr.y + 1.5f + lift * 1.5f, cr.w,        cr.h};
    alg_canvas_fill_round_rect(cv, &s2, radius + 1.5f,
                               rgba(0, 0, 0, static_cast<uint8_t>(clampf(base_a * 0.50f, 0.0f, 255.0f))));
    alg_canvas_fill_round_rect(cv, &s1, radius + 0.5f,
                               rgba(0, 0, 0, static_cast<uint8_t>(clampf(base_a, 0.0f, 255.0f))));
    alg_canvas_fill_round_rect(cv, &cr, radius, lerp_color(p.card_bg, p.card_hover, lift));
    const alg_color border = border_override.a > 0
                                 ? border_override
                                 : lerp_color(p.card_border, p.card_border_hover, lift);
    alg_canvas_stroke_round_rect(cv, &cr, radius, border, 1.0f);
}

// Fast, zero-SkParagraph UTF-8 width estimator (keeps 60/120fps silky smooth!).
inline float estimate_utf8_text_width(std::string_view text, float font_pt) noexcept {
    float units = 0.0f;
    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80u) {
            if (c == ' ' || c == '.' || c == ',' || c == ':' || c == ';' ||
                c == '\'' || c == '|' || c == '!' || c == 'i' || c == 'l' || c == 'I') {
                units += 0.34f;
            } else if (c == 'W' || c == 'M' || c == '@' || c == '%') {
                units += 0.82f;
            } else if ((c >= 'A' && c <= 'Z') || c == '_' || c == '#') {
                units += 0.64f;
            } else {
                units += 0.54f;
            }
            ++i;
        } else if ((c & 0xE0u) == 0xC0u) {
            units += 0.65f;
            i += 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            units += 1.02f; // CJK ideographs / Chinese punctuation
            i += 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            units += 1.10f;
            i += 4;
        } else {
            units += 0.55f;
            ++i;
        }
    }
    return std::ceil(units * font_pt);
}

// Crisp pill badge helper — returns drawn width for horizontal flow layouts (zero measure_text cost).
inline float draw_pill_badge(alg_canvas* cv, alg_widget owner, float x, float y, float h,
                             const char* text, alg_color fill, alg_color fg,
                             alg_color border = rgba(0, 0, 0, 0), float font_pt = 11.0f,
                             float pad_x = 9.0f) {
    if (!text || text[0] == '\0') return 0.0f;
    const float tw = estimate_utf8_text_width(text, font_pt);
    const float w = std::max(h, tw + pad_x * 2.0f);
    const alg_rect r{x, y, w, h};
    const float rad = h * 0.5f;
    alg_canvas_fill_round_rect(cv, &r, rad, fill);
    if (border.a > 0) {
        alg_canvas_stroke_round_rect(cv, &r, rad, border, 1.0f);
    }
    alg_canvas_draw_text_sized(cv, owner, text, &r, fg, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, font_pt);
    return w;
}

// Blazing-fast UTF-8 safe word/character wrapper (0 SkParagraph calls -> 2000x faster!).
inline std::vector<std::string> wrap_utf8_lines(alg_canvas* /*cv*/, alg_widget /*owner*/,
                                                std::string_view text, float max_w,
                                                float font_pt, int max_lines = 12) {
    std::vector<std::string> lines;
    if (text.empty() || max_w < 24.0f) return lines;

    auto rune_adv = [&](unsigned char c, std::size_t& clen) -> float {
        if (c < 0x80u) {
            clen = 1;
            if (c == ' ' || c == '.' || c == ',' || c == ':' || c == ';' ||
                c == '\'' || c == '|' || c == '!' || c == 'i' || c == 'l' || c == 'I') return font_pt * 0.34f;
            if (c == 'W' || c == 'M' || c == '@' || c == '%') return font_pt * 0.82f;
            if ((c >= 'A' && c <= 'Z') || c == '_' || c == '#') return font_pt * 0.64f;
            return font_pt * 0.54f;
        }
        if ((c & 0xE0u) == 0xC0u) { clen = 2; return font_pt * 0.65f; }
        if ((c & 0xF0u) == 0xE0u) { clen = 3; return font_pt * 1.02f; }
        if ((c & 0xF8u) == 0xF0u) { clen = 4; return font_pt * 1.10f; }
        clen = 1;
        return font_pt * 0.55f;
    };

    std::size_t pos = 0;
    while (pos < text.size() && static_cast<int>(lines.size()) < max_lines) {
        if (text[pos] == '\n') { lines.emplace_back(); ++pos; continue; }
        if (text[pos] == '\r') { ++pos; continue; }

        std::string cur;
        float cur_w = 0.0f;
        std::size_t last_break_pos = pos;
        std::size_t last_break_len = 0;
        bool broke_by_width = false;

        while (pos < text.size()) {
            if (text[pos] == '\r') { ++pos; continue; }
            if (text[pos] == '\n') { ++pos; break; }
            std::size_t clen = 1;
            const float adv = rune_adv(static_cast<unsigned char>(text[pos]), clen);
            clen = std::min(clen, text.size() - pos);
            if (cur_w + adv > max_w && !cur.empty()) {
                if (last_break_len > 0 && last_break_len * 3 >= cur.size() * 2) {
                    cur.resize(last_break_len);
                    pos = last_break_pos;
                    while (pos < text.size() && text[pos] == ' ') ++pos;
                }
                broke_by_width = true;
                break;
            }
            cur.append(text.data() + pos, clen);
            cur_w += adv;
            pos += clen;
            if (clen == 1 && (cur.back() == ' ' || cur.back() == ',' || cur.back() == ';' ||
                              cur.back() == '/' || cur.back() == ')' || cur.back() == '_')) {
                last_break_pos = pos;
                last_break_len = cur.size();
            }
        }
        lines.push_back(std::move(cur));
        if (static_cast<int>(lines.size()) == max_lines && (broke_by_width || pos < text.size())) {
            if (!lines.back().empty()) lines.back() += "…";
        }
    }
    return lines;
}

// 矢量图标绘制

inline void draw_brand_prism_icon(alg_canvas* cv, float cx, float cy, float r, float /*time_s*/,
                                  const Palette& p, bool emerald_tint = false) {
    const alg_rect badge{cx - r, cy - r, r * 2.0f, r * 2.0f};
    const alg_color c1 = emerald_tint ? p.emerald : p.accent;
    const alg_color c2 = emerald_tint ? p.accent_2 : lerp_color(p.accent, p.accent_2, 0.55f);
    alg_canvas_fill_round_rect_gradient(cv, &badge, 8.0f, c1, c2, 1);

    algui::PathBuilder hex;
    const float hr = r * 0.58f;
    for (int i = 0; i < 6; ++i) {
        const float a = (-90.0f + static_cast<float>(i) * 60.0f) * kPi / 180.0f;
        const float vx = cx + std::cos(a) * hr;
        const float vy = cy + std::sin(a) * hr;
        if (i == 0) hex.move_to(vx, vy);
        else        hex.line_to(vx, vy);
    }
    hex.close();
    stroke_path_ex(cv, hex, rgba(255, 255, 255, 240), 1.45f);

    algui::PathBuilder inner;
    inner.move_to(cx, cy).line_to(cx, cy - hr * 0.90f)
         .move_to(cx, cy).line_to(cx + hr * 0.78f, cy + hr * 0.45f)
         .move_to(cx, cy).line_to(cx - hr * 0.78f, cy + hr * 0.45f);
    stroke_path_ex(cv, inner, rgba(255, 255, 255, 190), 1.2f);
}

// Precision trim-path ring gauge (crisp stroke, zero glare)
inline void draw_clean_ring_gauge(alg_canvas* cv, float cx, float cy, float radius,
                                  float thickness, float progress,
                                  alg_color track_col, alg_color arc_col) {
    const alg_rect oval{cx - radius, cy - radius, radius * 2.0f, radius * 2.0f};
    algui::PathBuilder track;
    track.arc_to(oval, -90.0f, 359.5f);
    stroke_path_ex(cv, track, track_col, thickness);

    const float p = clampf(progress, 0.0f, 1.0f);
    if (p > 0.01f) {
        algui::PathBuilder arc;
        arc.arc_to(oval, -90.0f, 359.5f);
        stroke_path_ex(cv, arc, arc_col, thickness, 0.0f, p, 0.0f);
    }
}

// Animated rotating disclosure chevron (open_t: 0.0 = pointing right, 1.0 = pointing down)
inline void draw_tree_chevron(alg_canvas* cv, float cx, float cy, float s, float open_t, alg_color col) {
    const float rad = clampf(open_t, 0.0f, 1.0f) * (kPi * 0.5f);
    const float cs = std::cos(rad);
    const float sn = std::sin(rad);
    auto rot = [&](float dx, float dy) -> std::pair<float, float> {
        return {cx + dx * cs - dy * sn, cy + dx * sn + dy * cs};
    };
    const auto [x1, y1] = rot(-s * 0.25f, -s * 0.48f);
    const auto [x2, y2] = rot( s * 0.30f,  0.0f);
    const auto [x3, y3] = rot(-s * 0.25f,  s * 0.48f);
    algui::PathBuilder p;
    p.move_to(x1, y1).line_to(x2, y2).line_to(x3, y3);
    stroke_path_ex(cv, p, col, 1.45f);
}

// Semantic tree node glyph (0=info, 1=folder/group, 2=func/bolt, 3=class/cube, 4=struct/grid, 5=tag, 6=dll/plug, 7=code/json)
inline void draw_tree_node_icon(alg_canvas* cv, int kind, float cx, float cy, float s, alg_color col) {
    algui::PathBuilder p;
    switch (kind) {
        case 0: { // Info circle + dot
            const alg_rect ov{cx - s * 0.44f, cy - s * 0.44f, s * 0.88f, s * 0.88f};
            p.arc_to(ov, 0.0f, 359.5f);
            p.move_to(cx, cy - s * 0.04f).line_to(cx, cy + s * 0.22f);
            stroke_path_ex(cv, p, col, 1.3f);
            const alg_rect dot{cx - 0.8f, cy - s * 0.24f, 1.6f, 1.6f};
            alg_canvas_fill_round_rect(cv, &dot, 0.8f, col);
            break;
        }
        case 1: { // Clean folder
            p.move_to(cx - s * 0.44f, cy - s * 0.30f)
             .line_to(cx - s * 0.10f, cy - s * 0.30f)
             .line_to(cx + s * 0.04f, cy - s * 0.16f)
             .line_to(cx + s * 0.44f, cy - s * 0.16f)
             .line_to(cx + s * 0.44f, cy + s * 0.32f)
             .line_to(cx - s * 0.44f, cy + s * 0.32f).close();
            stroke_path_ex(cv, p, col, 1.3f);
            break;
        }
        case 2: { // Function / command chevron `ƒ` / `>`
            p.move_to(cx - s * 0.30f, cy - s * 0.28f)
             .line_to(cx + s * 0.04f, cy)
             .line_to(cx - s * 0.30f, cy + s * 0.28f)
             .move_to(cx + s * 0.06f, cy + s * 0.28f)
             .line_to(cx + s * 0.36f, cy + s * 0.28f);
            stroke_path_ex(cv, p, col, 1.35f);
            break;
        }
        case 3: { // Class / component hexagon
            const float r = s * 0.44f;
            for (int i = 0; i < 6; ++i) {
                const float a = (-90.0f + static_cast<float>(i) * 60.0f) * kPi / 180.0f;
                const float x = cx + std::cos(a) * r;
                const float y = cy + std::sin(a) * r;
                if (i == 0) p.move_to(x, y);
                else        p.line_to(x, y);
            }
            p.close();
            stroke_path_ex(cv, p, col, 1.3f);
            break;
        }
        case 4: { // Struct / datatype table box
            const alg_rect b{cx - s * 0.40f, cy - s * 0.36f, s * 0.80f, s * 0.72f};
            alg_canvas_stroke_round_rect(cv, &b, 2.0f, col, 1.3f);
            p.move_to(cx - s * 0.38f, cy - s * 0.08f).line_to(cx + s * 0.38f, cy - s * 0.08f);
            stroke_path_ex(cv, p, col, 1.15f);
            break;
        }
        case 5: { // Constant diamond
            p.move_to(cx, cy - s * 0.42f)
             .line_to(cx + s * 0.42f, cy)
             .line_to(cx, cy + s * 0.42f)
             .line_to(cx - s * 0.42f, cy).close();
            stroke_path_ex(cv, p, col, 1.3f);
            break;
        }
        case 6: { // DLL / External link arrow
            p.move_to(cx - s * 0.36f, cy + s * 0.36f).line_to(cx + s * 0.36f, cy - s * 0.36f)
             .move_to(cx - s * 0.06f, cy - s * 0.36f).line_to(cx + s * 0.36f, cy - s * 0.36f)
             .line_to(cx + s * 0.36f, cy + s * 0.06f);
            stroke_path_ex(cv, p, col, 1.35f);
            break;
        }
        default: { // Code braces `{ }`
            p.move_to(cx - s * 0.14f, cy - s * 0.38f)
             .line_to(cx - s * 0.34f, cy - s * 0.18f)
             .line_to(cx - s * 0.34f, cy + s * 0.18f)
             .line_to(cx - s * 0.14f, cy + s * 0.38f)
             .move_to(cx + s * 0.14f, cy - s * 0.38f)
             .line_to(cx + s * 0.34f, cy - s * 0.18f)
             .line_to(cx + s * 0.34f, cy + s * 0.18f)
             .line_to(cx + s * 0.14f, cy + s * 0.38f);
            stroke_path_ex(cv, p, col, 1.3f);
            break;
        }
    }
}

inline void draw_shield_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col, bool checked) {
    algui::PathBuilder p;
    p.move_to(cx, cy - s * 0.52f)
     .line_to(cx + s * 0.44f, cy - s * 0.32f)
     .line_to(cx + s * 0.38f, cy + s * 0.14f)
     .quad_to(cx + s * 0.22f, cy + s * 0.44f, cx, cy + s * 0.54f)
     .quad_to(cx - s * 0.22f, cy + s * 0.44f, cx - s * 0.38f, cy + s * 0.14f)
     .line_to(cx - s * 0.44f, cy - s * 0.32f)
     .close();
    stroke_path_ex(cv, p, col, 1.4f);
    if (checked) {
        algui::PathBuilder chk;
        chk.move_to(cx - s * 0.18f, cy + s * 0.02f)
           .line_to(cx - s * 0.04f, cy + s * 0.16f)
           .line_to(cx + s * 0.22f, cy - s * 0.14f);
        stroke_path_ex(cv, chk, col, 1.5f);
    }
}

inline void draw_link_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col) {
    algui::PathBuilder p;
    p.move_to(cx - s * 0.12f, cy - s * 0.24f)
     .line_to(cx + s * 0.24f, cy - s * 0.24f)
     .quad_to(cx + s * 0.48f, cy - s * 0.24f, cx + s * 0.48f, cy)
     .quad_to(cx + s * 0.48f, cy + s * 0.24f, cx + s * 0.24f, cy + s * 0.24f)
     .line_to(cx + s * 0.12f, cy + s * 0.24f);
    p.move_to(cx + s * 0.12f, cy + s * 0.24f)
     .line_to(cx - s * 0.24f, cy + s * 0.24f)
     .quad_to(cx - s * 0.48f, cy + s * 0.24f, cx - s * 0.48f, cy)
     .quad_to(cx - s * 0.48f, cy - s * 0.24f, cx - s * 0.24f, cy - s * 0.24f)
     .line_to(cx - s * 0.12f, cy - s * 0.24f);
    stroke_path_ex(cv, p, col, 1.4f);
}

inline void draw_copy_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col) {
    const alg_rect back{cx - s * 0.40f, cy - s * 0.40f, s * 0.58f, s * 0.62f};
    const alg_rect front{cx - s * 0.16f, cy - s * 0.16f, s * 0.58f, s * 0.62f};
    alg_canvas_stroke_round_rect(cv, &back, 1.8f, with_alpha(col, 0.55f), 1.2f);
    alg_canvas_stroke_round_rect(cv, &front, 1.8f, col, 1.3f);
}

inline void draw_folder_open_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col) {
    algui::PathBuilder p;
    p.move_to(cx - s * 0.44f, cy - s * 0.32f)
     .line_to(cx - s * 0.10f, cy - s * 0.32f)
     .line_to(cx + s * 0.04f, cy - s * 0.16f)
     .line_to(cx + s * 0.44f, cy - s * 0.16f)
     .line_to(cx + s * 0.44f, cy + s * 0.32f)
     .line_to(cx - s * 0.44f, cy + s * 0.32f)
     .close();
    stroke_path_ex(cv, p, col, 1.35f);
}

inline void draw_library_shelf_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col) {
    algui::PathBuilder p;
    p.move_to(cx - s * 0.36f, cy - s * 0.36f).line_to(cx - s * 0.36f, cy + s * 0.36f)
     .move_to(cx - s * 0.06f, cy - s * 0.36f).line_to(cx - s * 0.06f, cy + s * 0.36f)
     .move_to(cx + s * 0.20f, cy - s * 0.32f).line_to(cx + s * 0.40f, cy + s * 0.36f);
    stroke_path_ex(cv, p, col, 1.45f);
}

inline void draw_export_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col) {
    algui::PathBuilder p;
    p.move_to(cx, cy + s * 0.14f).line_to(cx, cy - s * 0.40f)
     .move_to(cx - s * 0.22f, cy - s * 0.18f).line_to(cx, cy - s * 0.40f).line_to(cx + s * 0.22f, cy - s * 0.18f)
     .move_to(cx - s * 0.40f, cy + s * 0.10f).line_to(cx - s * 0.40f, cy + s * 0.36f)
     .line_to(cx + s * 0.40f, cy + s * 0.36f).line_to(cx + s * 0.40f, cy + s * 0.10f);
    stroke_path_ex(cv, p, col, 1.35f);
}

inline void draw_back_arrow_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col) {
    algui::PathBuilder p;
    p.move_to(cx + s * 0.36f, cy).line_to(cx - s * 0.34f, cy)
     .move_to(cx - s * 0.06f, cy - s * 0.28f).line_to(cx - s * 0.34f, cy).line_to(cx - s * 0.06f, cy + s * 0.28f);
    stroke_path_ex(cv, p, col, 1.4f);
}

inline void draw_win_control_icon(alg_canvas* cv, int kind, float cx, float cy, alg_color col) {
    algui::PathBuilder p;
    if (kind == 0) {
        p.move_to(cx - 5.0f, cy + 0.5f).line_to(cx + 5.0f, cy + 0.5f);
    } else if (kind == 1) {
        p.move_to(cx - 4.5f, cy - 4.5f).line_to(cx + 4.5f, cy - 4.5f)
         .line_to(cx + 4.5f, cy + 4.5f).line_to(cx - 4.5f, cy + 4.5f).close();
    } else {
        p.move_to(cx - 4.5f, cy - 4.5f).line_to(cx + 4.5f, cy + 4.5f)
         .move_to(cx + 4.5f, cy - 4.5f).line_to(cx - 4.5f, cy + 4.5f);
    }
    stroke_path_ex(cv, p, col, 1.3f);
}

inline void draw_platform_glyph(alg_canvas* cv, int os_idx, float cx, float cy, float s, alg_color col) {
    switch (os_idx) {
        case 0: {
            const float g = s * 0.08f;
            const float c = s * 0.33f;
            const alg_rect q1{cx - c - g, cy - c - g, c, c};
            const alg_rect q2{cx + g,     cy - c - g, c, c};
            const alg_rect q3{cx - c - g, cy + g,     c, c};
            const alg_rect q4{cx + g,     cy + g,     c, c};
            alg_canvas_fill_round_rect(cv, &q1, 1.2f, col);
            alg_canvas_fill_round_rect(cv, &q2, 1.2f, col);
            alg_canvas_fill_round_rect(cv, &q3, 1.2f, col);
            alg_canvas_fill_round_rect(cv, &q4, 1.2f, col);
            break;
        }
        case 1:
        case 2: {
            const alg_rect box{cx - s * 0.42f, cy - s * 0.34f, s * 0.84f, s * 0.68f};
            alg_canvas_stroke_round_rect(cv, &box, 2.2f, col, 1.3f);
            algui::PathBuilder p;
            p.move_to(cx - s * 0.22f, cy - s * 0.13f)
             .line_to(cx - s * 0.05f, cy)
             .line_to(cx - s * 0.22f, cy + s * 0.13f)
             .move_to(cx + s * 0.02f, cy + s * 0.13f)
             .line_to(cx + s * 0.22f, cy + s * 0.13f);
            stroke_path_ex(cv, p, col, 1.3f);
            break;
        }
        case 3: {
            algui::PathBuilder p;
            p.arc_to(alg_rect{cx - s * 0.34f, cy - s * 0.24f, s * 0.68f, s * 0.68f}, 180.0f, 180.0f)
             .close()
             .move_to(cx - s * 0.17f, cy - s * 0.20f).line_to(cx - s * 0.28f, cy - s * 0.40f)
             .move_to(cx + s * 0.17f, cy - s * 0.20f).line_to(cx + s * 0.28f, cy - s * 0.40f);
            stroke_path_ex(cv, p, col, 1.35f);
            break;
        }
        case 4: {
            algui::PathBuilder p;
            p.arc_to(alg_rect{cx - s * 0.34f, cy - s * 0.34f, s * 0.68f, s * 0.68f}, 0.0f, 359.0f);
            stroke_path_ex(cv, p, col, 1.85f);
            break;
        }
        case 5: {
            const alg_rect ph{cx - s * 0.26f, cy - s * 0.42f, s * 0.52f, s * 0.84f};
            alg_canvas_stroke_round_rect(cv, &ph, 2.8f, col, 1.35f);
            const alg_rect home{cx - s * 0.08f, cy + s * 0.24f, s * 0.16f, 1.5f};
            alg_canvas_fill_rect(cv, &home, col);
            break;
        }
        default: {
            const alg_rect mon{cx - s * 0.42f, cy - s * 0.36f, s * 0.84f, s * 0.56f};
            alg_canvas_stroke_round_rect(cv, &mon, 2.2f, col, 1.35f);
            algui::PathBuilder p;
            p.move_to(cx, cy + s * 0.20f).line_to(cx, cy + s * 0.36f)
             .move_to(cx - s * 0.20f, cy + s * 0.36f).line_to(cx + s * 0.20f, cy + s * 0.36f);
            stroke_path_ex(cv, p, col, 1.35f);
            break;
        }
    }
}

} // namespace libview::ui
