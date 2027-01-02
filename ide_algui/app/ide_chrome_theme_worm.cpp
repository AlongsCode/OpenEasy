#include "ide_chrome_internal.hpp"
#include "dialogs_ide.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <string>
#include <string_view>

namespace easycore_ide {

// ---- 标题栏多主题蠕虫分段切换器（Motion180 #030） -----------------------------
namespace {

constexpr uint32_t kThemeWormMagic = 0x5457524Du; // "TWRM"

bool is_gif_backdrop_path(std::string_view p) {
    if (p.size() < 4) return false;
    auto lc = [](unsigned char c) {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c);
    };
    const size_t n = p.size();
    return p[n - 4] == '.' && lc(static_cast<unsigned char>(p[n - 3])) == 'g' &&
           lc(static_cast<unsigned char>(p[n - 2])) == 'i' &&
           lc(static_cast<unsigned char>(p[n - 1])) == 'f';
}

alg_color worm_lerp_color(alg_color a, alg_color b, float t) {
    const float u = std::clamp(t, 0.0f, 1.0f);
    auto ch = [u](uint8_t x, uint8_t y) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(
            std::lround(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * u),
            0L, 255L));
    };
    return {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), ch(a.a, b.a)};
}

alg_color worm_with_alpha(alg_color c, uint8_t a) {
    c.a = a;
    return c;
}

std::string compact_theme_label(const std::string& utf8, int max_cols = 6) {
    if (utf8.empty()) return "自定";
    int cols = 0;
    size_t i = 0;
    while (i < utf8.size()) {
        const unsigned char ch = static_cast<unsigned char>(utf8[i]);
        size_t len = 1;
        int w = 1;
        if ((ch & 0xE0u) == 0xC0u) { len = 2; w = 2; }
        else if ((ch & 0xF0u) == 0xE0u) { len = 3; w = 2; }
        else if ((ch & 0xF8u) == 0xF0u) { len = 4; w = 2; }
        if (i + len > utf8.size()) len = utf8.size() - i;
        if (cols + w > max_cols) {
            // 超宽时保留前缀并追加省略号
            int pcols = 0;
            size_t pi = 0;
            const int budget = std::max(2, max_cols - 1);
            while (pi < utf8.size()) {
                const unsigned char pc = static_cast<unsigned char>(utf8[pi]);
                size_t plen = 1;
                int pw = 1;
                if ((pc & 0xE0u) == 0xC0u) { plen = 2; pw = 2; }
                else if ((pc & 0xF0u) == 0xE0u) { plen = 3; pw = 2; }
                else if ((pc & 0xF8u) == 0xF0u) { plen = 4; pw = 2; }
                if (pi + plen > utf8.size()) plen = utf8.size() - pi;
                if (pcols + pw > budget) break;
                pcols += pw;
                pi += plen;
            }
            return utf8.substr(0, pi) + "…";
        }
        cols += w;
        i += len;
    }
    return utf8;
}

alg_color clamp_pill_color_for_white_text(alg_color c) {
    c.a = 255;
    const float lum = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
    if (lum > 158.0f) {
        const float s = 148.0f / lum;
        c.r = static_cast<uint8_t>(std::clamp(std::lround(c.r * s), 0L, 255L));
        c.g = static_cast<uint8_t>(std::clamp(std::lround(c.g * s), 0L, 255L));
        c.b = static_cast<uint8_t>(std::clamp(std::lround(c.b * s), 0L, 255L));
    } else if (lum < 52.0f) {
        c = worm_lerp_color(c, {99, 102, 241, 255}, 0.42f);
    }
    return c;
}

void derive_profile_worm_colors(const core::IdeCodeProfile& prof,
                                alg_color& out_a, alg_color& out_b, alg_color& out_swatch) {
    const bool prof_light = (prof.base == "classic_light");
    core::IdeCodeColorScheme base_preset = core::preset_ide_code_colors(
        prof.base.empty() ? (prof_light ? "classic_light" : "classic_dark") : prof.base,
        prof_light);
    auto pick_col = [](const std::string& primary, const std::string& fallback, alg_color def) -> alg_color {
        uint8_t r = 0, g = 0, b = 0, a = 255;
        if (!primary.empty() && core::parse_ide_hex_color(primary, r, g, b, a)) return {r, g, b, 255};
        if (!fallback.empty() && core::parse_ide_hex_color(fallback, r, g, b, a)) return {r, g, b, 255};
        return def;
    };
    const alg_color kw = pick_col(prof.colors.keyword, base_preset.keyword, {56, 189, 248, 255});
    const alg_color fn = pick_col(prof.colors.function, base_preset.function, {129, 140, 248, 255});
    const alg_color bg = pick_col(prof.colors.background, base_preset.background,
                                  prof_light ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 42, 255});
    out_a = clamp_pill_color_for_white_text(kw);
    out_b = clamp_pill_color_for_white_text(fn);
    const int diff = std::abs(static_cast<int>(out_a.r) - static_cast<int>(out_b.r)) +
                     std::abs(static_cast<int>(out_a.g) - static_cast<int>(out_b.g)) +
                     std::abs(static_cast<int>(out_a.b) - static_cast<int>(out_b.b));
    if (diff < 45) {
        out_b = clamp_pill_color_for_white_text(worm_lerp_color(out_a, {99, 102, 241, 255}, 0.55f));
    }
    // 特征点：如果背景色与纯黑/纯白有明显色彩倾向则展示主强调色，便于一眼区分多套自定义方案
    const int bg_sat = std::max({bg.r, bg.g, bg.b}) - std::min({bg.r, bg.g, bg.b});
    out_swatch = (bg_sat >= 28) ? bg : out_a;
}

int32_t theme_worm_hit_slot(const ThemeWormSwitcherState& st, float local_x, float w) {
    const int32_t n = static_cast<int32_t>(st.slots.size());
    if (n <= 0 || w <= 4.0f) return -1;
    const float pad = 2.0f;
    const float inner_w = std::max(1.0f, w - pad * 2.0f);
    const float rel = local_x - pad;
    if (rel < 0.0f || rel > inner_w) return -1;
    return std::clamp(static_cast<int32_t>(rel / (inner_w / static_cast<float>(n))), 0, n - 1);
}

float theme_worm_preferred_width(const ThemeWormSwitcherState& st) {
    const int32_t n = static_cast<int32_t>(st.slots.size());
    if (n <= 0) return 48.0f;
    const float seg_w = (n <= 3) ? 54.0f : 50.0f;
    return seg_w * static_cast<float>(n) + 4.0f;
}

} // namespace

int32_t ALG_CALL theme_worm_proc(alg_widget self, int32_t event,
                                 const alg_widget_event_info* info, void*) {
    void* raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) ThemeWormSwitcherState();
        st->magic = kThemeWormMagic;
        // Motion180 #030 蠕虫分段：快头慢尾双弹簧，切换时胶囊产生弹性蠕动拉伸与回缩
        alg_spring_init(&st->lead, 0.0f, 0.18f, 0.72f);
        alg_spring_init(&st->tail, 0.0f, 0.36f, 0.78f);
        st->from_a = {99, 102, 241, 255};
        st->from_b = {56, 189, 248, 255};
        st->to_a = st->from_a;
        st->to_b = st->from_b;
        return 1;
    }
    auto* st = static_cast<ThemeWormSwitcherState*>(raw);
    if (event == ALG_WE_DESTROY) {
        st->~ThemeWormSwitcherState();
        return 0;
    }
    if (st->magic != kThemeWormMagic || !st->app) return 0;

    if (event == ALG_WE_POINTER_LEAVE) {
        if (st->hover_idx != -1 || st->pressed_idx != -1) {
            st->hover_idx = -1;
            st->pressed_idx = -1;
            alg_widget_invalidate(self);
        }
        return 1;
    }

    if (event == ALG_WE_POINTER_MOVE && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        const int32_t hit = theme_worm_hit_slot(*st, info->x, b.w);
        if (hit != st->hover_idx) {
            st->hover_idx = hit;
            if (hit >= 0 && static_cast<size_t>(hit) < st->slots.size()) {
                const auto& sl = st->slots[static_cast<size_t>(hit)];
                std::string tip = sl.full_name;
                if (sl.has_gif) tip += "（含动态 GIF 背景）";
                else if (sl.has_backdrop) tip += "（含自定义背景图）";
                if (!sl.is_more) tip += " · 右键可查看全部方案";
                algui_tooltip_attach(self, tip.c_str());
            }
            alg_widget_invalidate(self);
        }
        return 1;
    }

    if (event == ALG_WE_POINTER_DOWN && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        st->pressed_idx = theme_worm_hit_slot(*st, info->x, b.w);
        alg_widget_invalidate(self);
        return st->pressed_idx >= 0 ? 1 : 0;
    }

    if (event == ALG_WE_POINTER_UP && info) {
        const alg_rect b = alg_widget_get_bounds(self);
        const int32_t hit = theme_worm_hit_slot(*st, info->x, b.w);
        const int32_t pressed = st->pressed_idx;
        st->pressed_idx = -1;
        alg_widget_invalidate(self);
        if (hit >= 0 && hit == pressed && static_cast<size_t>(hit) < st->slots.size()) {
            const ThemeWormSlot sl = st->slots[static_cast<size_t>(hit)];
            if (sl.is_more) {
                open_title_theme_menu(*st->app, self);
            } else {
                activate_ide_theme_choice(*st->app, sl.id, true);
            }
        }
        return 1;
    }

    if (event == ALG_WE_POINTER_DOWN_RIGHT) {
        st->pressed_idx = -1;
        open_title_theme_menu(*st->app, self);
        return 1;
    }

    if (event == ALG_WE_TICK) {
        const float dt_ms = info ? std::clamp(info->delta, 0.0f, 64.0f) : 16.0f;
        const int32_t m1 = alg_spring_step(&st->lead, dt_ms);
        const int32_t m2 = alg_spring_step(&st->tail, dt_ms);
        if (st->color_t < 1.0f) {
            st->color_t = std::min(1.0f, st->color_t + dt_ms / 220.0f);
        }
        if (st->shimmer_timer > 0.0f) {
            st->shimmer_timer = std::max(0.0f, st->shimmer_timer - dt_ms * 0.001f);
            st->shimmer_phase += dt_ms * 0.0075f;
        }
        alg_widget_invalidate(self);
        return (m1 != 0 || m2 != 0 || st->color_t < 1.0f || st->shimmer_timer > 0.0f) ? 1 : 0;
    }

    if (event != ALG_WE_PAINT || !info || !info->canvas) return 0;

    const int32_t n = static_cast<int32_t>(st->slots.size());
    if (n <= 0) return 1;
    alg_canvas* cv = info->canvas;
    const alg_rect b = alg_widget_get_bounds(self);
    const bool lt = st->app->light_theme;
    const float pad = 2.0f;
    const float r_track = b.h * 0.5f;

    // 1) 胶囊轨道底色与细腻边框
    const alg_color track_bg = lt ? alg_color{226, 227, 236, 255} : alg_color{25, 26, 33, 255};
    const alg_color track_bd = lt ? alg_color{184, 188, 202, 255} : alg_color{66, 69, 82, 255};
    alg_canvas_fill_round_rect(cv, &b, r_track, track_bg);
    alg_canvas_stroke_round_rect(cv, &b, r_track, track_bd, 1.0f);

    const float seg_w = std::max(1.0f, (b.w - pad * 2.0f) / static_cast<float>(n));

    // 2) 悬停槽轻反馈（非当前选中槽）
    if (st->hover_idx >= 0 && st->hover_idx < n && st->hover_idx != st->active_idx) {
        const alg_rect hr{b.x + pad + static_cast<float>(st->hover_idx) * seg_w + 0.5f,
                          b.y + pad, std::max(2.0f, seg_w - 1.0f), std::max(2.0f, b.h - pad * 2.0f)};
        const alg_color hv = lt ? alg_color{210, 212, 225, 195} : alg_color{50, 53, 66, 200};
        alg_canvas_fill_round_rect(cv, &hr, hr.h * 0.5f, hv);
    }

    // 3) Motion180 #030 蠕虫胶囊：快头慢尾双弹簧拉伸 + 纵向弹性微收缩
    const float max_pos = static_cast<float>(std::max(0, n - 1));
    const float lo = std::clamp(std::min(st->lead.value, st->tail.value), -0.10f, max_pos + 0.10f);
    const float hi = std::clamp(std::max(st->lead.value, st->tail.value), -0.10f, max_pos + 0.10f);
    const float stretch = std::clamp(hi - lo, 0.0f, 2.0f);
    const float py = pad + std::min(stretch, 1.5f) * 1.15f;
    const alg_rect pill{b.x + pad + lo * seg_w,
                        b.y + py,
                        std::max(seg_w, (hi - lo + 1.0f) * seg_w),
                        std::max(4.0f, b.h - py * 2.0f)};
    const alg_color col_a = worm_lerp_color(st->from_a, st->to_a, st->color_t);
    const alg_color col_b = worm_lerp_color(st->from_b, st->to_b, st->color_t);
    alg_canvas_draw_round_rect_shadow(cv, &pill, pill.h * 0.5f, 0.0f, 1.5f, 4.5f, 0.0f,
                                      worm_with_alpha(col_a, lt ? 84u : 112u));
    alg_canvas_fill_round_rect_gradient(cv, &pill, pill.h * 0.5f, col_a, col_b, 1);

    // 4) 各分段文本、色点与动态 GIF 背景标识点
    const float mid_pos = (lo + hi) * 0.5f;
    const alg_color inactive_ink = lt ? alg_color{78, 82, 98, 255} : alg_color{172, 176, 192, 255};
    const alg_color active_ink{255, 255, 255, 255};
    for (int32_t i = 0; i < n; ++i) {
        const auto& sl = st->slots[static_cast<size_t>(i)];
        const float active = sl.is_more
            ? 0.0f
            : std::clamp(1.0f - std::fabs(mid_pos - static_cast<float>(i)) * 1.35f, 0.0f, 1.0f);
        const float sx = b.x + pad + static_cast<float>(i) * seg_w;
        alg_rect tr{sx, b.y, seg_w, b.h};
        if (sl.is_custom && seg_w >= 40.0f) {
            // 自定义配色左侧绘制小色点，便于多套配色快速辨识
            const float dot_d = 5.0f;
            const alg_rect dot_r{sx + 5.0f, b.y + (b.h - dot_d) * 0.5f, dot_d, dot_d};
            const alg_color dot_col = (active > 0.55f)
                ? worm_lerp_color(sl.swatch, {255, 255, 255, 255}, 0.55f)
                : sl.swatch;
            alg_canvas_fill_round_rect(cv, &dot_r, dot_d * 0.5f, dot_col);
            alg_canvas_stroke_round_rect(cv, &dot_r, dot_d * 0.5f,
                                         active > 0.55f ? alg_color{255, 255, 255, 210}
                                                        : (lt ? alg_color{120, 125, 142, 180}
                                                              : alg_color{220, 224, 240, 130}),
                                         0.8f);
            tr.x += 8.0f;
            tr.w = std::max(8.0f, tr.w - 9.0f);
        }
        alg_canvas_draw_text_sized(cv, self, sl.label.c_str(), &tr,
                                   worm_lerp_color(inactive_ink, active_ink, active),
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.5f);
        if (sl.has_gif) {
            // 动态 GIF 背景在右上角绘一枚呼吸微光小点
            const float pulse = (st->shimmer_timer > 0.0f && i == st->active_idx)
                ? (0.55f + 0.45f * std::sin(st->shimmer_phase))
                : 0.85f;
            const float gp = 3.5f;
            const alg_rect gr{sx + seg_w - gp - 3.5f, b.y + 3.5f, gp, gp};
            const uint8_t ga = static_cast<uint8_t>(std::clamp(std::lround(255.0f * pulse), 90L, 255L));
            alg_canvas_fill_round_rect(cv, &gr, gp * 0.5f,
                                       active > 0.5f ? alg_color{254, 240, 138, ga}
                                                     : alg_color{56, 189, 248, ga});
        }
    }
    return 1;
}

void activate_ide_theme_choice(IdeApp& app, const std::string& choice_id, bool persist) {
    // 离开非亮色的内置暗色方案时记住它，切回「暗」时自动恢复（如海洋深蓝 / VS 2026 暗色）
    if (!app.editor_settings.active_profile() &&
        !app.editor_settings.color_scheme.empty() &&
        app.editor_settings.color_scheme != "classic_light" &&
        core::is_ide_code_scheme(app.editor_settings.color_scheme)) {
        app.last_builtin_dark_scheme = app.editor_settings.color_scheme;
    }

    std::string log_msg;
    if (choice_id == "__dark__") {
        const std::string dark_id =
            (!app.last_builtin_dark_scheme.empty() &&
             app.last_builtin_dark_scheme != "classic_light" &&
             core::is_ide_code_scheme(app.last_builtin_dark_scheme))
                ? app.last_builtin_dark_scheme
                : std::string("classic_dark");
        app.editor_settings.color_scheme = dark_id;
        app.light_theme = false;
        log_msg = "已切换至暗色主题（全部面板、代码配色与背景同步生效）";
    } else if (choice_id == "__light__") {
        app.editor_settings.color_scheme = "classic_light";
        app.light_theme = true;
        log_msg = "已切换至亮色主题（全部面板、代码配色与背景同步生效）";
    } else if (choice_id.rfind("builtin:", 0) == 0) {
        const std::string bid = choice_id.substr(8);
        if (!core::is_ide_code_scheme(bid)) return;
        app.editor_settings.color_scheme = bid;
        if (bid != "classic_light") app.last_builtin_dark_scheme = bid;
        app.light_theme = (bid == "classic_light");
        log_msg = "已切换至内置配色方案：" + bid;
    } else if (choice_id.rfind("custom:", 0) == 0) {
        const std::string pname = choice_id.substr(7);
        const core::IdeCodeProfile* found = nullptr;
        for (const auto& p : app.editor_settings.profiles) {
            if (p.name == pname) {
                found = &p;
                break;
            }
        }
        if (!found) return;
        app.editor_settings.color_scheme = choice_id;
        app.light_theme = (found->base == "classic_light");
        log_msg = "已切换至自定义配色方案：" + found->name;
        if (is_gif_backdrop_path(found->backdrop.path)) log_msg += "（含动态 GIF 背景）";
        else if (!found->backdrop.path.empty()) log_msg += "（含自定义背景图）";
    } else {
        return;
    }

    app.general_settings.light_theme = app.light_theme;
    app.general_settings.light_theme_explicit = true;
    apply_ide_theme(app);
    if (persist && !app.suppress_mru_persist) {
        (void)core::save_ide_editor_settings(app.editor_settings);
        (void)core::save_ide_general_settings(app.general_settings);
    }
    if (!log_msg.empty()) log_out(app, ALG_CONSOLE_INFO, log_msg);
}

void open_title_theme_menu(IdeApp& app, alg_widget anchor) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return;

    const auto* active_prof = app.editor_settings.active_profile();
    const std::string eff_builtin = active_prof
        ? std::string()
        : (app.editor_settings.color_scheme.empty()
               ? (app.light_theme ? std::string("classic_light") : std::string("classic_dark"))
               : app.editor_settings.color_scheme);

    struct BuiltinMenuEntry {
        const char* id;
        const char* label;
        const char* tone;
    };
    static constexpr BuiltinMenuEntry kBuiltins[] = {
        {"classic_dark",  "经典暗色（默认）", "暗底"},
        {"classic_light", "易语言经典浅灰",   "亮底"},
        {"high_contrast", "高对比度深炭黑",   "暗底"},
        {"ocean_blue",    "海洋深蓝",         "暗底"},
        {"vs2026_dark",   "VS 2026 暗色",     "暗底"},
    };
    for (const auto& bi : kBuiltins) {
        const std::string cid = std::string("builtin:") + bi.id;
        const int32_t id = ctx_menu_add(app, -1, bi.label, bi.tone, ALGUI_MENU_ITEM_CHECK, [&app, cid]() {
            activate_ide_theme_choice(app, cid, true);
        });
        if (id >= 0) algui_menu_set_item_check(m, id, (!active_prof && eff_builtin == bi.id) ? 1 : 0);
    }

    if (!app.editor_settings.profiles.empty()) {
        algui_menu_add_separator(m, -1);
        for (const auto& p : app.editor_settings.profiles) {
            std::string lbl = p.name;
            if (is_gif_backdrop_path(p.backdrop.path)) lbl += "  [动态GIF]";
            else if (!p.backdrop.path.empty()) lbl += "  [背景图]";
            const char* tone = (p.base == "classic_light") ? "亮底" : "暗底";
            const std::string cid = "custom:" + p.name;
            const int32_t id = ctx_menu_add(app, -1, lbl.c_str(), tone, ALGUI_MENU_ITEM_CHECK, [&app, cid]() {
                activate_ide_theme_choice(app, cid, true);
            });
            if (id >= 0) algui_menu_set_item_check(m, id, (active_prof && active_prof->name == p.name) ? 1 : 0);
        }
    }

    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "自定义配色与动态背景图...", "", 0, [&app]() {
        (void)open_dialog_by_name(app, "sys_config_colors", true);
    });

    const alg_rect ab = anchor ? alg_widget_get_bounds(anchor) : alg_rect{0, 0, 0, 0};
    const float px = std::max(8.0f, ab.x);
    const float py = ab.y + ab.h + 4.0f;
    (void)algui_menu_popup(m, px, py);
}

void sync_title_theme_switcher(IdeApp& app) {
    if (!app.theme_worm) {
        layout_title_theme_switch(app);
        return;
    }
    auto* st = static_cast<ThemeWormSwitcherState*>(alg_widget_user_data(app.theme_worm));
    if (!st || st->magic != kThemeWormMagic) {
        layout_title_theme_switch(app);
        return;
    }
    st->app = &app;

    const auto& profiles = app.editor_settings.profiles;
    if (profiles.empty()) {
        // 仅有暗/亮两套主题时保留经典 Motion180 #000 日夜切换开关
        st->slots.clear();
        st->springs_ready = false;
        layout_title_theme_switch(app);
        return;
    }

    const auto* active_prof = app.editor_settings.active_profile();
    std::vector<ThemeWormSlot> next_slots;
    next_slots.reserve(4);

    // 槽 0：暗色
    {
        ThemeWormSlot s;
        s.id = "__dark__";
        s.label = "暗";
        s.full_name = "暗色主题";
        s.accent_a = {99, 102, 241, 255};
        s.accent_b = {59, 130, 246, 255};
        s.swatch = {129, 140, 248, 255};
        s.has_backdrop = !app.editor_settings.backdrop_dark.path.empty();
        s.has_gif = is_gif_backdrop_path(app.editor_settings.backdrop_dark.path);
        next_slots.push_back(std::move(s));
    }
    // 槽 1：亮色
    {
        ThemeWormSlot s;
        s.id = "__light__";
        s.label = "亮";
        s.full_name = "亮色主题";
        s.accent_a = {245, 158, 11, 255};
        s.accent_b = {14, 165, 233, 255};
        s.swatch = {251, 191, 36, 255};
        s.has_backdrop = !app.editor_settings.backdrop_light.path.empty();
        s.has_gif = is_gif_backdrop_path(app.editor_settings.backdrop_light.path);
        next_slots.push_back(std::move(s));
    }

    auto make_custom_slot = [](const core::IdeCodeProfile& p) -> ThemeWormSlot {
        ThemeWormSlot s;
        s.id = "custom:" + p.name;
        s.label = compact_theme_label(p.name, 5);
        s.full_name = "自定义方案：" + p.name;
        derive_profile_worm_colors(p, s.accent_a, s.accent_b, s.swatch);
        s.is_custom = true;
        s.has_backdrop = !p.backdrop.path.empty();
        s.has_gif = is_gif_backdrop_path(p.backdrop.path);
        return s;
    };

    if (profiles.size() <= 2) {
        // 3 项或 4 项主题直接全部平铺在蠕虫分段条里
        for (const auto& p : profiles) next_slots.push_back(make_custom_slot(p));
    } else {
        // >= 3 套自定义配色（总计 >= 5）：展示 暗 | 亮 | 当前(或首个)自定义 | +N▾
        const core::IdeCodeProfile& featured = active_prof ? *active_prof : profiles.front();
        next_slots.push_back(make_custom_slot(featured));
        ThemeWormSlot more;
        more.id = "__more__";
        more.label = "+" + std::to_string(profiles.size() - 1) + "▾";
        more.full_name = "展开全部 " + std::to_string(profiles.size()) + " 套自定义方案与内置配色";
        more.accent_a = {99, 102, 241, 255};
        more.accent_b = {56, 189, 248, 255};
        more.is_more = true;
        next_slots.push_back(std::move(more));
    }

    int32_t target_idx = app.light_theme ? 1 : 0;
    if (active_prof) {
        const std::string want = "custom:" + active_prof->name;
        for (int32_t i = 0; i < static_cast<int32_t>(next_slots.size()); ++i) {
            if (next_slots[static_cast<size_t>(i)].id == want) {
                target_idx = i;
                break;
            }
        }
    }

    const bool changed_slot = (!st->springs_ready) || (target_idx != st->active_idx) ||
                              (st->slots.size() != next_slots.size());
    st->slots = std::move(next_slots);
    st->active_idx = std::clamp(target_idx, 0, static_cast<int32_t>(st->slots.size()) - 1);
    const auto& cur_slot = st->slots[static_cast<size_t>(st->active_idx)];

    if (!st->springs_ready) {
        alg_spring_snap(&st->lead, static_cast<float>(st->active_idx));
        alg_spring_snap(&st->tail, static_cast<float>(st->active_idx));
        st->from_a = st->to_a = cur_slot.accent_a;
        st->from_b = st->to_b = cur_slot.accent_b;
        st->color_t = 1.0f;
        st->shimmer_timer = cur_slot.has_gif ? 1.5f : 0.0f;
        st->springs_ready = true;
        if (st->shimmer_timer > 0.0f) alg_widget_request_frame(app.theme_worm, 0.0f);
    } else if (changed_slot || st->to_a.r != cur_slot.accent_a.r ||
               st->to_a.g != cur_slot.accent_a.g || st->to_a.b != cur_slot.accent_a.b) {
        st->from_a = worm_lerp_color(st->from_a, st->to_a, st->color_t);
        st->from_b = worm_lerp_color(st->from_b, st->to_b, st->color_t);
        st->to_a = cur_slot.accent_a;
        st->to_b = cur_slot.accent_b;
        st->color_t = 0.0f;
        st->shimmer_timer = cur_slot.has_gif ? 1.5f : 0.0f;
        alg_spring_set_target(&st->lead, static_cast<float>(st->active_idx));
        alg_spring_set_target(&st->tail, static_cast<float>(st->active_idx));
        alg_widget_request_frame(app.theme_worm, 0.0f);
    }
    alg_widget_invalidate(app.theme_worm);
    layout_title_theme_switch(app);
}

void layout_title_theme_switch(IdeApp& app) {
    if ((!app.theme_switch && !app.theme_worm) || !app.window) return;
    auto title_bar = alg_window_title_part(app.window, ALG_TITLE_BAR);
    auto min_btn = alg_window_title_part(app.window, ALG_TITLE_MINIMIZE);
    if (!title_bar || !min_btn) return;
    const alg_rect bar_b = alg_widget_get_bounds(title_bar);
    const alg_rect min_b = alg_widget_get_bounds(min_btn);
    constexpr float kSwW = 48.0f;
    constexpr float kSwH = 22.0f;
    float left_limit = 36.0f;
    if (app.module_quick_btn && alg_widget_is_visible(app.module_quick_btn)) {
        const alg_rect mq = alg_widget_get_bounds(app.module_quick_btn);
        left_limit = std::max(left_limit, mq.x + mq.w + 8.0f);
    } else if (app.menu_bar && alg_widget_is_visible(app.menu_bar)) {
        const alg_rect mb = alg_widget_get_bounds(app.menu_bar);
        left_limit = mb.x + mb.w + 8.0f;
    }

    const bool want_worm = app.theme_worm != 0 && !app.editor_settings.profiles.empty();
    float worm_w = 166.0f;
    if (want_worm) {
        if (auto* st = static_cast<ThemeWormSwitcherState*>(alg_widget_user_data(app.theme_worm))) {
            if (st->magic == kThemeWormMagic && !st->slots.empty()) {
                worm_w = theme_worm_preferred_width(*st);
            }
        }
    }
    const float worm_sx = min_b.x - worm_w - 10.0f;
    const bool show_worm = want_worm && (worm_sx >= left_limit);
    const float sw_sx = min_b.x - kSwW - 10.0f;
    const bool show_sw = (!show_worm) && (app.theme_switch != 0) && (sw_sx >= left_limit);
    const float sy = bar_b.y + (bar_b.h - kSwH) * 0.5f;

    if (app.theme_worm) {
        alg_widget_set_visible(app.theme_worm, show_worm ? 1 : 0);
        if (show_worm) {
            const alg_rect rc{worm_sx, sy, worm_w, kSwH};
            alg_widget_set_bounds(app.theme_worm, &rc);
        }
    }
    if (app.theme_switch) {
        alg_widget_set_visible(app.theme_switch, show_sw ? 1 : 0);
        if (show_sw) {
            const alg_rect rc{sw_sx, sy, kSwW, kSwH};
            alg_widget_set_bounds(app.theme_switch, &rc);
        }
    }
    const float reserve = show_worm ? (worm_w + 16.0f) : (show_sw ? (kSwW + 16.0f) : 16.0f);
    alg_widget_set_style_number(title_bar, "title-right-reserve", reserve, ALG_STYLE_ANY_STATE);
}

} // namespace easycore_ide
