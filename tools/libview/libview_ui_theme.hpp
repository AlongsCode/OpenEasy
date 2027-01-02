#pragma once

// EasyLibView UI 主题、配色与矢量图标声明

#include <algui/algui.h>
#include <algui/algui.hpp>
#include <algui/algui_extras.h>

#include <cmath>
#include <cstdint>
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
    alg_color surface;
    alg_color code_bg;
    alg_color text;
    alg_color text_secondary;
    alg_color text_muted;
    alg_color accent;
    alg_color accent_2;
    alg_color accent_violet;
    alg_color emerald;
    alg_color amber;
    alg_color rose;
    alg_color hero_start;
    alg_color hero_mid;
    alg_color hero_end;
    alg_color hero_text;
    alg_color hero_subtext;
    bool      dark = true;
    float     night = 1.0f;
};

Palette make_palette(float night_t);

void stroke_path_ex(alg_canvas* cv, const algui::PathBuilder& p, alg_color col,
                    float width, float trim_s = -1.0f, float trim_e = 1.0f,
                    float glow = 0.0f, const float* dash = nullptr,
                    int32_t dash_n = 0, float dash_phase = 0.0f);

void draw_hero_soft_shadow(alg_canvas* cv, const alg_rect& r, float radius, bool dark);

void draw_elevated_card(alg_canvas* cv, const alg_rect& r, float radius,
                        const Palette& p, float lift = 0.0f,
                        alg_color border_override = rgba(0, 0, 0, 0));

float estimate_utf8_text_width(std::string_view text, float font_pt) noexcept;

float draw_pill_badge(alg_canvas* cv, alg_widget owner, float x, float y, float h,
                      const char* text, alg_color fill, alg_color fg,
                      alg_color border = rgba(0, 0, 0, 0), float font_pt = 11.0f,
                      float pad_x = 9.0f);

std::vector<std::string> wrap_utf8_lines(alg_canvas* cv, alg_widget owner,
                                         std::string_view text, float max_w,
                                         float font_pt, int max_lines = 12);

void draw_brand_prism_icon(alg_canvas* cv, float cx, float cy, float r, float time_s,
                           const Palette& p, bool emerald_tint = false);

void draw_clean_ring_gauge(alg_canvas* cv, float cx, float cy, float radius,
                           float thickness, float progress,
                           alg_color track_col, alg_color arc_col);

void draw_tree_chevron(alg_canvas* cv, float cx, float cy, float s, float open_t, alg_color col);
void draw_tree_node_icon(alg_canvas* cv, int kind, float cx, float cy, float s, alg_color col);
void draw_shield_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col, bool checked);
void draw_link_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col);
void draw_copy_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col);
void draw_folder_open_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col);
void draw_library_shelf_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col);
void draw_export_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col);
void draw_back_arrow_icon(alg_canvas* cv, float cx, float cy, float s, alg_color col);
void draw_win_control_icon(alg_canvas* cv, int kind, float cx, float cy, alg_color col);
void draw_platform_glyph(alg_canvas* cv, int os_idx, float cx, float cy, float s, alg_color col);

} // namespace libview::ui
