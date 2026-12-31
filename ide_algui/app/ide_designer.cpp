#include "ide_app.hpp"
#include <chrono>

namespace easycore_ide {


constexpr float kDesignerScrollBarThick = 14.0f;

static bool is_nonvisual_unit_type(const IdeApp& app, uint32_t data_type) {
    if (data_type == 0u) return false;
    if (app.fne_host.is_unit_type_function_provider(data_type)) return true;
    if (const auto* tm = app.sdk_meta.find_type_by_id(data_type)) {
        const auto dstate = static_cast<edk::abi::DataTypeState>(tm->state);
        if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::FunctionProvider)) return true;
    }
    return false;
}

struct DesignerTrayChip {
    size_t      unit_idx = 0;
    alg_rect    rect{};
    std::string label;
    std::string type_tag;
};

struct DesignerTrayLayout {
    bool                          visible = false;
    bool                          armed_nonvisual = false;
    size_t                        total_count = 0;
    size_t                        overflow_count = 0;
    alg_rect                      band{};
    alg_rect                      header{};
    alg_rect                      toggle_btn{};
    std::vector<DesignerTrayChip> chips;
};

static DesignerTrayLayout compute_designer_tray_layout(alg_widget self, const IdeApp& app,
                                                       const alg_rect& b, bool portable) {
    DesignerTrayLayout out{};
    if (portable || is_project_windowless(app) || !app.general_settings.nonvisual_component_tray) {
        return out;
    }
    if (b.w < 120.0f || b.h < 140.0f) return out;
    const auto& units = active_designer(app).units(app);
    std::vector<size_t> nv_indices;
    nv_indices.reserve(units.size());
    for (size_t i = 1; i < units.size(); ++i) {
        if (is_nonvisual_unit_type(app, units[i].data_type)) {
            nv_indices.push_back(i);
        }
    }
    out.armed_nonvisual = (!app.debug_readonly && !app.armed_tool_name.empty() &&
                           is_nonvisual_unit_type(app, app.armed_tool_data_type));
    out.total_count = nv_indices.size();
    if (nv_indices.empty() && !out.armed_nonvisual) return out;

    constexpr float kHeaderH = 24.0f;
    constexpr float kPadX = 12.0f;
    constexpr float kPadTop = 8.0f;
    constexpr float kPadBot = 10.0f;
    constexpr float kChipH = 28.0f;
    constexpr float kGapX = 8.0f;
    constexpr float kGapY = 8.0f;

    const float usable_w = std::max(120.0f, b.w - kPadX * 2.0f);
    struct RawChip {
        size_t      unit_idx = 0;
        float       x = 0.0f;
        float       y = 0.0f;
        float       w = 0.0f;
        std::string label;
        std::string type_tag;
    };
    std::vector<RawChip> raw;
    raw.reserve(nv_indices.size());

    float cx = 0.0f;
    float cy = kHeaderH + kPadTop;
    int rows = nv_indices.empty() ? 1 : 1;
    for (size_t uidx : nv_indices) {
        const auto& u = units[uidx];
        const std::string name = u.name.empty() ? ("组件" + std::to_string(uidx)) : u.name;
        std::string tag;
        if (!u.type_name.empty() && name.find(u.type_name) == std::string::npos) {
            tag = u.type_name;
        }
        std::string measure_str = tag.empty() ? name : (name + " · " + tag);
        const alg_size m = app.window ? alg_window_measure_text(app.window, self, measure_str.c_str(), 0)
                                      : alg_size{static_cast<float>(measure_str.size()) * 7.5f, 14.0f};
        const float cw = std::clamp(std::ceil(m.w) + 38.0f, 118.0f, std::min(250.0f, usable_w));
        if (cx > 0.0f && cx + cw > usable_w + 0.5f) {
            cx = 0.0f;
            cy += kChipH + kGapY;
            ++rows;
        }
        raw.push_back(RawChip{uidx, kPadX + cx, cy, cw, name, tag});
        cx += cw + kGapX;
    }

    const float desired_h = kHeaderH + kPadTop +
                            static_cast<float>(rows) * kChipH +
                            static_cast<float>(std::max(0, rows - 1)) * kGapY + kPadBot;
    const float max_tray_h = std::max(68.0f, std::min(156.0f, std::floor(b.h * 0.34f)));
    const float tray_h = std::clamp(desired_h, 68.0f, max_tray_h);

    out.visible = true;
    out.band = alg_rect{b.x, b.y + b.h - tray_h, b.w, tray_h};
    out.header = alg_rect{out.band.x, out.band.y, out.band.w, kHeaderH};
    const float btn_w = 78.0f;
    out.toggle_btn = alg_rect{out.band.x + out.band.w - btn_w - 10.0f, out.band.y + 3.0f, btn_w, 18.0f};

    out.chips.reserve(raw.size());
    for (auto& rc : raw) {
        const float ay = out.band.y + rc.y;
        if (ay + kChipH <= out.band.y + out.band.h - 2.0f) {
            out.chips.push_back(DesignerTrayChip{
                rc.unit_idx,
                alg_rect{out.band.x + rc.x, ay, rc.w, kChipH},
                std::move(rc.label),
                std::move(rc.type_tag)
            });
        } else {
            ++out.overflow_count;
        }
    }
    return out;
}

static DesignerTrayLayout compute_designer_tray_layout_cached(alg_widget self, const IdeApp& app,
                                                              DesignerCanvasState* st,
                                                              const alg_rect& b, bool portable) {
    if (portable || is_project_windowless(app) || !app.general_settings.nonvisual_component_tray) {
        if (st) {
            st->tray_cache_valid = false;
            st->tray_cache_visible = false;
            st->tray_cache_chips.clear();
        }
        return DesignerTrayLayout{};
    }
    const auto& units = active_designer(app).units(app);
    const uint32_t fid = app.fne_host.active_form_id();
    const uint64_t rev = app.fne_host.active_form_content_revision();
    const bool armed_nv = (!app.debug_readonly && !app.armed_tool_name.empty() &&
                           is_nonvisual_unit_type(app, app.armed_tool_data_type));
    if (st && st->tray_cache_valid &&
        st->tray_cache_enabled == app.general_settings.nonvisual_component_tray &&
        st->tray_cache_armed_nv == armed_nv &&
        st->tray_cache_form_id == fid &&
        st->tray_cache_rev == rev &&
        st->tray_cache_unit_count == units.size() &&
        std::fabs(st->tray_cache_bounds.x - b.x) < 0.25f &&
        std::fabs(st->tray_cache_bounds.y - b.y) < 0.25f &&
        std::fabs(st->tray_cache_bounds.w - b.w) < 0.25f &&
        std::fabs(st->tray_cache_bounds.h - b.h) < 0.25f) {
        DesignerTrayLayout out{};
        out.visible = st->tray_cache_visible;
        out.armed_nonvisual = armed_nv;
        out.total_count = st->tray_cache_total;
        out.overflow_count = st->tray_cache_overflow;
        out.band = st->tray_cache_band;
        out.header = st->tray_cache_header;
        out.toggle_btn = st->tray_cache_toggle;
        out.chips.reserve(st->tray_cache_chips.size());
        for (const auto& cc : st->tray_cache_chips) {
            out.chips.push_back(DesignerTrayChip{cc.unit_idx, cc.rect, cc.label, cc.type_tag});
        }
        return out;
    }
    DesignerTrayLayout out = compute_designer_tray_layout(self, app, b, portable);
    if (st) {
        st->tray_cache_valid = true;
        st->tray_cache_bounds = b;
        st->tray_cache_form_id = fid;
        st->tray_cache_rev = rev;
        st->tray_cache_unit_count = units.size();
        st->tray_cache_enabled = app.general_settings.nonvisual_component_tray;
        st->tray_cache_armed_nv = armed_nv;
        st->tray_cache_visible = out.visible;
        st->tray_cache_total = out.total_count;
        st->tray_cache_overflow = out.overflow_count;
        st->tray_cache_band = out.band;
        st->tray_cache_header = out.header;
        st->tray_cache_toggle = out.toggle_btn;
        st->tray_cache_chips.clear();
        st->tray_cache_chips.reserve(out.chips.size());
        for (const auto& chip : out.chips) {
            st->tray_cache_chips.push_back(
                DesignerCanvasState::CachedTrayChip{chip.unit_idx, chip.rect, chip.label, chip.type_tag});
        }
    }
    return out;
}

static void draw_tray_dotted_rect(alg_canvas* canvas, const alg_rect& r, alg_color col) {
    if (!canvas || r.w <= 2.0f || r.h <= 2.0f) return;
    const float x0 = std::floor(r.x), y0 = std::floor(r.y);
    const float x1 = std::floor(r.x + r.w - 1.0f), y1 = std::floor(r.y + r.h - 1.0f);
    for (float x = x0; x <= x1; x += 3.0f) {
        const alg_rect t{x, y0, std::min(1.5f, x1 - x + 1.0f), 1.0f};
        const alg_rect bt{x, y1, std::min(1.5f, x1 - x + 1.0f), 1.0f};
        alg_canvas_fill_rect(canvas, &t, col);
        alg_canvas_fill_rect(canvas, &bt, col);
    }
    for (float y = y0 + 2.0f; y < y1; y += 3.0f) {
        const alg_rect l{x0, y, 1.0f, std::min(1.5f, y1 - y)};
        const alg_rect rg{x1, y, 1.0f, std::min(1.5f, y1 - y)};
        alg_canvas_fill_rect(canvas, &l, col);
        alg_canvas_fill_rect(canvas, &rg, col);
    }
}

static void paint_designer_tray(alg_widget self, const IdeApp& app, const DesignerCanvasState* st,
                                alg_canvas* canvas, const DesignerTrayLayout& tray,
                                const std::vector<size_t>& sel_list) {
    if (!canvas || !tray.visible) return;
    const bool lt = app.light_theme;
    const alg_color tray_bg = lt ? alg_color{244, 246, 250, 255} : alg_color{28, 29, 33, 255};
    const alg_color hdr_bg  = lt ? alg_color{234, 237, 244, 255} : alg_color{35, 37, 42, 255};
    const alg_color sep_col = lt ? alg_color{198, 205, 218, 255} : alg_color{64, 68, 78, 255};
    const alg_color sub_sep = lt ? alg_color{216, 221, 232, 255} : alg_color{48, 51, 58, 255};
    const alg_color hdr_fg  = lt ? alg_color{78, 86, 102, 255}   : alg_color{166, 174, 188, 255};

    alg_canvas_push_clip_rect(canvas, &tray.band);
    alg_canvas_fill_rect(canvas, &tray.band, tray_bg);
    alg_canvas_fill_rect(canvas, &tray.header, hdr_bg);
    const alg_rect top_border{tray.band.x, tray.band.y, tray.band.w, 1.5f};
    const alg_rect hdr_border{tray.header.x, tray.header.y + tray.header.h - 1.0f, tray.header.w, 1.0f};
    alg_canvas_fill_rect(canvas, &top_border, sep_col);
    alg_canvas_fill_rect(canvas, &hdr_border, sub_sep);

    std::string title = "组件托盘 (" + std::to_string(tray.total_count) + ")";
    if (tray.armed_nonvisual) {
        title += " · 点击此处放置「" + app.armed_tool_name + "」";
    } else if (tray.overflow_count > 0) {
        title += " · 另有 " + std::to_string(tray.overflow_count) + " 项可在属性栏切换";
    }
    const alg_rect title_rc{tray.header.x + 12.0f, tray.header.y,
                            std::max(40.0f, tray.toggle_btn.x - tray.header.x - 20.0f), tray.header.h};
    alg_canvas_draw_text_sized(canvas, self, title.c_str(), &title_rc, hdr_fg,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);

    const bool btn_hov = st && st->tray_hover_toggle;
    const alg_color btn_bg = btn_hov
        ? (lt ? alg_color{216, 223, 238, 255} : alg_color{62, 66, 78, 255})
        : (lt ? alg_color{226, 230, 240, 255} : alg_color{46, 49, 58, 255});
    const alg_color btn_bd = btn_hov
        ? (lt ? alg_color{140, 152, 180, 255} : alg_color{104, 112, 134, 255})
        : (lt ? alg_color{198, 205, 218, 255} : alg_color{68, 72, 84, 255});
    const alg_color btn_fg = btn_hov
        ? (lt ? alg_color{30, 36, 48, 255} : alg_color{236, 240, 248, 255})
        : hdr_fg;
    alg_canvas_fill_round_rect(canvas, &tray.toggle_btn, 3.0f, btn_bg);
    alg_canvas_stroke_round_rect(canvas, &tray.toggle_btn, 3.0f, btn_bd, 1.0f);
    alg_canvas_draw_text_sized(canvas, self, "画布摆放", &tray.toggle_btn, btn_fg,
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 11.0f);

    const auto& units = active_designer(app).units(app);
    if (tray.chips.empty() && tray.armed_nonvisual) {
        const alg_rect hint_rc{tray.band.x + 14.0f, tray.header.y + tray.header.h + 8.0f,
                               std::max(80.0f, tray.band.w - 28.0f), 28.0f};
        const alg_color hint_fg = lt ? alg_color{96, 108, 128, 255} : alg_color{148, 158, 176, 255};
        alg_canvas_draw_text_sized(canvas, self,
                                   "单击托盘空白区或设计窗，即可将不可视功能组件收纳到此处",
                                   &hint_rc, hint_fg, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
    }

    for (const auto& chip : tray.chips) {
        if (chip.unit_idx >= units.size()) continue;
        const auto& u = units[chip.unit_idx];
        const auto sel_it = std::find(sel_list.begin(), sel_list.end(), chip.unit_idx);
        const bool is_sel = (sel_it != sel_list.end());
        const bool is_primary = is_sel && (sel_it == sel_list.begin());
        const bool is_hov = st && (st->tray_hover_unit == chip.unit_idx);

        const alg_color chip_bg = is_sel
            ? (lt ? alg_color{226, 232, 252, 255} : alg_color{54, 52, 82, 255})
            : is_hov
                  ? (lt ? alg_color{236, 240, 248, 255} : alg_color{44, 47, 55, 255})
                  : (lt ? alg_color{255, 255, 255, 255} : alg_color{37, 39, 45, 255});
        const alg_color chip_bd = is_sel
            ? (lt ? alg_color{99, 82, 220, 255} : alg_color{138, 124, 246, 255})
            : is_hov
                  ? (lt ? alg_color{166, 178, 202, 255} : alg_color{86, 92, 108, 255})
                  : (lt ? alg_color{210, 216, 228, 255} : alg_color{56, 60, 70, 255});
        alg_canvas_fill_round_rect(canvas, &chip.rect, 4.0f, chip_bg);
        alg_canvas_stroke_round_rect(canvas, &chip.rect, 4.0f, chip_bd, is_sel ? 1.25f : 1.0f);

        if (is_sel) {
            const alg_rect focus_r{chip.rect.x - 2.0f, chip.rect.y - 2.0f,
                                   chip.rect.w + 4.0f, chip.rect.h + 4.0f};
            const alg_color dot_c = lt ? alg_color{88, 76, 184, 210} : alg_color{176, 172, 232, 205};
            draw_tray_dotted_rect(canvas, focus_r, dot_c);
            if (is_primary) {
                const alg_rect grab{focus_r.x - 1.5f, focus_r.y - 1.5f, 4.0f, 4.0f};
                alg_canvas_fill_rect(canvas, &grab,
                                     lt ? alg_color{99, 82, 220, 255} : alg_color{240, 242, 255, 255});
            }
        }

        const alg_image ic = app.icon(guess_extra_unit_icon(u.type_name));
        if (ic) {
            const alg_rect ic_r{chip.rect.x + 8.0f,
                                chip.rect.y + std::floor((chip.rect.h - 16.0f) * 0.5f),
                                16.0f, 16.0f};
            alg_canvas_draw_image(canvas, ic, &ic_r, 255);
        }
        const std::string text = chip.type_tag.empty() ? chip.label : (chip.label + " · " + chip.type_tag);
        const alg_rect txt_r{chip.rect.x + 28.0f, chip.rect.y,
                             std::max(16.0f, chip.rect.w - 34.0f), chip.rect.h};
        const alg_color txt_fg = is_sel
            ? (lt ? alg_color{28, 30, 56, 255} : alg_color{242, 244, 255, 255})
            : (lt ? alg_color{34, 38, 48, 255} : alg_color{220, 224, 234, 255});
        alg_canvas_draw_text_sized(canvas, self, text.c_str(), &txt_r, txt_fg,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
    }
    alg_canvas_pop_clip(canvas);
}

static void apply_designer_scrollbar_theme(const IdeApp& app, DesignerCanvasState* st) {
    if (!st) return;
    const alg_color track_c = app.light_theme ? alg_color{226, 228, 234, 255}
                                              : alg_color{34, 34, 36, 255};
    const alg_color thumb_c = app.light_theme ? alg_color{166, 174, 186, 230}
                                              : alg_color{96, 102, 114, 230};
    const alg_color thumb_h = app.light_theme ? alg_color{130, 140, 156, 255}
                                              : alg_color{134, 142, 158, 255};
    const alg_color arrow_c = app.light_theme ? alg_color{90, 98, 112, 255}
                                              : alg_color{180, 186, 198, 255};
    const alg_widget bars[2] = {st->hbar, st->vbar};
    for (alg_widget bar : bars) {
        if (!bar) continue;
        alg_widget_set_style_number(bar, ALGUI_STYLE_SCROLLBAR_RADIUS, 2.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_TRACK_COLOR, track_c, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_THUMB_COLOR, thumb_c, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_THUMB_COLOR, thumb_h, ALG_STATE_HOVER);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_THUMB_COLOR, thumb_h, ALG_STATE_PRESSED);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_ARROW_COLOR, arrow_c, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color(bar, ALGUI_STYLE_SCROLLBAR_ARROW_BACKGROUND, track_c, ALG_STYLE_ANY_STATE);
    }
    st->theme_applied = true;
    st->theme_light = app.light_theme;
}

static void on_designer_scrollbar_changed(alg_widget bar, float value, void* u) {
    auto* st = static_cast<DesignerCanvasState*>(u);
    if (!st || st->magic != kDesignerMagic || st->scroll_syncing || !st->app) return;
    if (bar == st->hbar) {
        st->scroll_x = std::clamp(value, 0.0f, st->max_scroll_x);
    } else if (bar == st->vbar) {
        st->scroll_y = std::clamp(value, 0.0f, st->max_scroll_y);
    }
    IdeApp& app = *st->app;
    const alg_widget owner = alg_widget_parent(bar);
    if (owner && owner == app.universal.overlay) {
        universal::apply_design_scroll(app, st->scroll_x, st->scroll_y, st->view_w, st->view_h);
        alg_widget_invalidate(owner);
        return;
    }
    if (active_designer(app).kind() != DesignerKind::Universal && app.native_host &&
        !app.fne_host.is_bridged() && !is_project_windowless(app) && owner) {
        const alg_rect cb = alg_widget_get_bounds(owner);
        const alg_rect host_r{cb.x + static_cast<float>(app.form_x) - st->scroll_x,
                              cb.y + static_cast<float>(app.form_y) - st->scroll_y,
                              static_cast<float>(app.form_w),
                              static_cast<float>(app.form_h)};
        alg_widget_set_bounds(app.native_host, &host_r);
        if (app.window) alg_window_sync_native_hosts(app.window);
    }
    if (owner) alg_widget_invalidate(owner);
}

static void ensure_designer_scrollbars(alg_widget canvas, IdeApp& app, DesignerCanvasState* st) {
    if (!canvas || !st ||
        (active_designer(app).kind() == DesignerKind::Universal && canvas != app.universal.overlay)) return;
    if (st->hbar && st->vbar) return;
    const alg_rect zero{0.0f, 0.0f, 0.0f, 0.0f};
    if (!st->hbar) {
        st->hbar = alg_widget_create_ex(canvas, ALGUI_CLASS_SCROLLBAR, &zero);
        if (st->hbar) {
            algui_scrollbar_set_vertical(st->hbar, 0);
            alg_widget_set_focusable(st->hbar, 0);
            alg_widget_set_visible(st->hbar, 0);
            algui_scrollbar_on_change(st->hbar, &on_designer_scrollbar_changed, st);
        }
    }
    if (!st->vbar) {
        st->vbar = alg_widget_create_ex(canvas, ALGUI_CLASS_SCROLLBAR, &zero);
        if (st->vbar) {
            algui_scrollbar_set_vertical(st->vbar, 1);
            alg_widget_set_focusable(st->vbar, 0);
            alg_widget_set_visible(st->vbar, 0);
            algui_scrollbar_on_change(st->vbar, &on_designer_scrollbar_changed, st);
        }
    }
    apply_designer_scrollbar_theme(app, st);
}

void sync_designer_scrollbars(alg_widget canvas) {
    if (!canvas) return;
    auto* raw = alg_widget_user_data(canvas);
    auto* st = static_cast<DesignerCanvasState*>(raw);
    if (!st || st->magic != kDesignerMagic || !st->app) return;
    IdeApp& app = *st->app;
    const alg_rect b = alg_widget_get_bounds(canvas);
    const bool is_uni = (active_designer(app).kind() == DesignerKind::Universal);
    const bool is_uni_overlay = (canvas == app.universal.overlay && canvas != 0);
    if (is_uni && !is_uni_overlay) {
        st->scroll_x = 0.0f;
        st->scroll_y = 0.0f;
        st->max_scroll_x = 0.0f;
        st->max_scroll_y = 0.0f;
        st->view_w = b.w;
        st->view_h = b.h;
        return;
    }
    ensure_designer_scrollbars(canvas, app, st);
    if (!st->theme_applied || st->theme_light != app.light_theme) {
        apply_designer_scrollbar_theme(app, st);
    }

    const DesignerTrayLayout tray = compute_designer_tray_layout_cached(canvas, app, st, b, is_uni_overlay);
    const float tray_h = (!is_uni_overlay && tray.visible) ? tray.band.h : 0.0f;
    const float avail_h = std::max(1.0f, b.h - tray_h);
    st->tray_h = tray_h;

    const float cw = is_project_windowless(app)
                         ? 0.0f
                         : std::max(0.0f, static_cast<float>(app.form_x + app.form_w) + 28.0f);
    const float ch = is_project_windowless(app)
                         ? 0.0f
                         : std::max(0.0f, static_cast<float>(app.form_y + app.form_h) + 28.0f);

    bool need_h = (b.w > 1.0f) && (cw > b.w + 0.5f);
    bool need_v = (avail_h > 1.0f) && (ch > avail_h + 0.5f);
    for (int pass = 0; pass < 2; ++pass) {
        const float vw_p = std::max(1.0f, b.w - (need_v ? kDesignerScrollBarThick : 0.0f));
        const float vh_p = std::max(1.0f, avail_h - (need_h ? kDesignerScrollBarThick : 0.0f));
        need_h = (b.w > 1.0f) && (cw > vw_p + 0.5f);
        need_v = (avail_h > 1.0f) && (ch > vh_p + 0.5f);
    }
    const float vw = std::max(1.0f, b.w - (need_v ? kDesignerScrollBarThick : 0.0f));
    const float vh = std::max(1.0f, avail_h - (need_h ? kDesignerScrollBarThick : 0.0f));
    const float max_sx = need_h ? std::max(0.0f, cw - vw) : 0.0f;
    const float max_sy = need_v ? std::max(0.0f, ch - vh) : 0.0f;

    st->view_w = vw;
    st->view_h = vh;
    st->max_scroll_x = max_sx;
    st->max_scroll_y = max_sy;
    st->scroll_x = std::clamp(st->scroll_x, 0.0f, max_sx);
    st->scroll_y = std::clamp(st->scroll_y, 0.0f, max_sy);

    st->scroll_syncing = true;
    if (st->vbar) {
        if (need_v && b.w > kDesignerScrollBarThick && vh > 2.0f) {
            const alg_rect vr{b.x + vw, b.y, kDesignerScrollBarThick, vh};
            alg_widget_set_visible(st->vbar, 1);
            alg_widget_set_bounds(st->vbar, &vr);
            algui_scrollbar_set_range(st->vbar, max_sy, vh, 40.0f);
            algui_scrollbar_set_value(st->vbar, st->scroll_y);
        } else {
            alg_widget_set_visible(st->vbar, 0);
        }
    }
    if (st->hbar) {
        if (need_h && avail_h > kDesignerScrollBarThick && vw > 2.0f) {
            const alg_rect hr{b.x, b.y + vh, vw, kDesignerScrollBarThick};
            alg_widget_set_visible(st->hbar, 1);
            alg_widget_set_bounds(st->hbar, &hr);
            algui_scrollbar_set_range(st->hbar, max_sx, vw, 40.0f);
            algui_scrollbar_set_value(st->hbar, st->scroll_x);
        } else {
            alg_widget_set_visible(st->hbar, 0);
        }
    }
    st->scroll_syncing = false;
    if (is_uni_overlay && !app.universal.preview) {
        universal::apply_design_scroll(app, st->scroll_x, st->scroll_y, st->view_w, st->view_h);
    }
}

void reset_designer_scroll(alg_widget canvas) {
    if (!canvas) return;
    auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(canvas));
    if (!st || st->magic != kDesignerMagic) return;
    st->scroll_x = 0.0f;
    st->scroll_y = 0.0f;
    sync_designer_scrollbars(canvas);
}

void designer_scroll_offset(alg_widget canvas, float& out_x, float& out_y) {
    out_x = 0.0f;
    out_y = 0.0f;
    if (!canvas) return;
    auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(canvas));
    if (!st || st->magic != kDesignerMagic) return;
    out_x = st->scroll_x;
    out_y = st->scroll_y;
}

void designer_handle_rects(const alg_rect& canvas_b, const IdeApp& app, alg_rect out[8],
                           float scroll_x, float scroll_y) {
    const alg_rect fr{canvas_b.x + static_cast<float>(app.form_x) - scroll_x,
                      canvas_b.y + static_cast<float>(app.form_y) - scroll_y,
                      static_cast<float>(app.form_w),
                      static_cast<float>(app.form_h)};
    tracker_handle_rects(fr, out);
}


int32_t ALG_CALL designer_canvas_proc(alg_widget self, int32_t event,
                                      const alg_widget_event_info* info, void*) {
    auto raw = alg_widget_user_data(self);
    if (!raw) return 0;
    if (event == ALG_WE_INIT) {
        auto* st = new (raw) DesignerCanvasState();
        st->magic = kDesignerMagic;
        return 1;
    }
    auto* st = static_cast<DesignerCanvasState*>(raw);
    if (event == ALG_WE_DESTROY) { st->~DesignerCanvasState(); return 0; }
    if (st->magic != kDesignerMagic || !st->app) return 0;
    IdeApp& app = *st->app;
    auto& designer = active_designer(app);
    if (designer.kind() == DesignerKind::MobileNative) return 0;
    const bool portable = (designer.kind() == DesignerKind::Universal);
    const bool canvas_editable = designer.supports_preview(app);
    const bool overlay = portable && self == app.universal.overlay;
    if (portable && !overlay && self != app.universal.canvas) return 0;
    if (portable && !overlay && event != ALG_WE_RESIZE && event != ALG_WE_PAINT) return 0;
    const alg_rect b = alg_widget_get_bounds(self);
    const DesignerTrayLayout tray = compute_designer_tray_layout_cached(self, app, st, b, portable || overlay);
    if (!portable && !overlay && std::fabs((tray.visible ? tray.band.h : 0.0f) - st->tray_h) > 0.5f) {
        sync_designer_scrollbars(self);
    }
    const float sx = (!portable || overlay) ? st->scroll_x : 0.0f;
    const float sy = (!portable || overlay) ? st->scroll_y : 0.0f;
    const alg_rect form_dst{b.x + static_cast<float>(app.form_x) - sx,
                            b.y + static_cast<float>(app.form_y) - sy,
                            static_cast<float>(app.form_w),
                            static_cast<float>(app.form_h)};
    const DesignerClientSize cli = designer.client_size(app);
    const float cli_off_x = static_cast<float>(cli.offset_x);
    const float cli_off_y = static_cast<float>(cli.offset_y);
    const float cli_w = static_cast<float>(std::max<int32_t>(0, cli.width));
    const float cli_h = static_cast<float>(std::max<int32_t>(0, cli.height));
    const alg_rect form_client{form_dst.x + cli_off_x, form_dst.y + cli_off_y, cli_w, cli_h};

    auto pt_in_rect = [](float px, float py, const alg_rect& r) -> bool {
        return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
    };

    auto hit_tray_chip = [&](float wx, float wy) -> size_t {
        if (!tray.visible || !pt_in_rect(wx, wy, tray.band)) return 0;
        for (const auto& chip : tray.chips) {
            if (pt_in_rect(wx, wy, chip.rect)) return chip.unit_idx;
        }
        return 0;
    };

    auto is_hosted_in_tray = [&](const FneLiveUnit& u) -> bool {
        return tray.visible && is_nonvisual_unit_type(app, u.data_type);
    };

    auto hit_child_unit = [&](float wx, float wy) -> size_t {
        const auto& units = designer.units(app);
        if (!pt_in_rect(wx, wy, form_client) || units.size() <= 1) return 0;
        if (portable) {
            size_t best_idx = 0;
            int best_depth = -1;
            for (size_t i = units.size(); i-- > 1;) {
                const alg_rect ur = unit_rect_in_canvas_coord(units, i, form_client);
                const alg_rect clip = unit_parent_clip_in_canvas(units, i, form_client);
                const alg_rect vis = intersect_rects(ur, clip);
                if (vis.w > 0.0f && vis.h > 0.0f && pt_in_rect(wx, wy, vis)) {
                    const int d = unit_ancestor_depth(units, i);
                    if (d > best_depth) {
                        best_depth = d;
                        best_idx = i;
                    }
                }
            }
            return best_idx;
        }
        // Win32 Form Designer: traverse top-down along live Win32 Z-order
        // (smaller z_order = visually topmost sibling; tie-break by smaller index).
        const uint32_t root_id = units.front().id;
        std::unordered_map<uint32_t, size_t> id_to_idx;
        id_to_idx.reserve(units.size());
        for (size_t k = 1; k < units.size(); ++k) {
            if (units[k].id != 0u) id_to_idx.try_emplace(units[k].id, k);
        }
        auto effective_parent = [&](size_t idx) -> uint32_t {
            const uint32_t pid = units[idx].parent_id;
            if (pid == 0u || pid == root_id) return root_id;
            auto it = id_to_idx.find(pid);
            if (it != id_to_idx.end() && it->second != idx) return pid;
            return root_id;
        };
        auto fast_unit_rect = [&](size_t idx) -> alg_rect {
            float ox = 0.0f, oy = 0.0f;
            uint32_t pid = units[idx].parent_id;
            for (int hop = 0; hop < 16 && pid != 0u && pid != root_id; ++hop) {
                auto it = id_to_idx.find(pid);
                if (it == id_to_idx.end() || it->second == idx) break;
                const auto& pu = units[it->second];
                ox += static_cast<float>(pu.left);
                oy += static_cast<float>(pu.top);
                pid = pu.parent_id;
            }
            const auto& u = units[idx];
            return {form_client.x + ox + static_cast<float>(u.left),
                    form_client.y + oy + static_cast<float>(u.top),
                    static_cast<float>(u.width),
                    static_cast<float>(u.height)};
        };
        auto fast_parent_clip = [&](size_t idx) -> alg_rect {
            const uint32_t pid = units[idx].parent_id;
            if (pid == 0u || pid == root_id) return form_client;
            auto it = id_to_idx.find(pid);
            if (it != id_to_idx.end() && it->second != idx) {
                return intersect_rects(form_client, fast_unit_rect(it->second));
            }
            return form_client;
        };
        uint32_t cur_parent = root_id;
        size_t hit_idx = 0;
        for (int depth = 0; depth < 16; ++depth) {
            size_t best_child = 0;
            uint32_t best_z = UINT32_MAX;
            for (size_t i = 1; i < units.size(); ++i) {
                if (is_hosted_in_tray(units[i]) || !units[i].design_visible) continue;
                if (effective_parent(i) != cur_parent) continue;
                const alg_rect ur = fast_unit_rect(i);
                const alg_rect clip = fast_parent_clip(i);
                const alg_rect vis = intersect_rects(ur, clip);
                if (vis.w > 0.0f && vis.h > 0.0f && pt_in_rect(wx, wy, vis)) {
                    if (best_child == 0 || units[i].z_order < best_z) {
                        best_z = units[i].z_order;
                        best_child = i;
                    }
                }
            }
            if (best_child == 0) break;
            hit_idx = best_child;
            cur_parent = units[best_child].id;
            if (cur_parent == 0u) break;
        }
        return hit_idx;
    };

    auto active_sel_list = [&]() -> std::vector<size_t> {
        const auto& units = designer.units(app);
        std::vector<size_t> res;
        for (size_t idx : app.selected_live_units) {
            if (idx > 0 && idx < units.size() &&
                std::find(res.begin(), res.end(), idx) == res.end()) {
                res.push_back(idx);
            }
        }
        if (res.empty() && app.selected_live_unit > 0 && app.selected_live_unit < units.size()) {
            res.push_back(app.selected_live_unit);
        }
        return res;
    };

    // 原版 0x51AEC0 HitTestSelection：倒序扫描选中组件手柄
    auto hit_selected_unit_handle = [&](const std::vector<size_t>& sel_list, float wx, float wy,
                                        size_t& out_unit) -> int {
        const auto& units = designer.units(app);
        for (size_t k = sel_list.size(); k-- > 0;) {
            const size_t uidx = sel_list[k];
            if (uidx == 0 || uidx >= units.size()) continue;
            if (is_hosted_in_tray(units[uidx]) || !units[uidx].design_visible) continue;
            const alg_rect clip = unit_parent_clip_in_canvas(units, uidx, form_client);
            if (!pt_in_rect(wx, wy, clip)) continue;
            const alg_rect ur = unit_rect_in_canvas_coord(units, uidx, form_client);
            alg_rect uh[8];
            unit_handle_rects(ur, uh);
            for (int i = 0; i < 8; ++i) {
                if (wx >= uh[i].x - 1.0f && wx <= uh[i].x + uh[i].w + 1.0f &&
                    wy >= uh[i].y - 1.0f && wy <= uh[i].y + uh[i].h + 1.0f) {
                    out_unit = uidx;
                    return i;
                }
            }
        }
        return -1;
    };

    auto cancel_active_drag = [&]() {
        st->drag_handle = -1;
        st->drag_active = false;
        st->drag_additive = false;
        st->drag_marquee_in_form = false;
        st->drag_unit_idx = 0;
        st->clicked_unit_idx = 0;
        st->clicked_in_multi = false;
        st->drag_group_start.clear();
        st->drag_preview_rects.clear();
        sync_status_and_title(app);
        alg_widget_invalidate(self);
    };

    switch (event) {
        case ALG_WE_PAINT: {
            if (!info->canvas) return 0;
            const alg_color canvas_bg = app.light_theme ? alg_color{236, 236, 242, 255}
                                                        : alg_color{40, 40, 41, 255};
            if (!overlay) alg_canvas_fill_rect(info->canvas, &b, canvas_bg);
            if ((!portable || overlay) && st->hbar && st->vbar &&
                (!st->theme_applied || st->theme_light != app.light_theme)) {
                apply_designer_scrollbar_theme(app, st);
            }
            if ((!portable || overlay) && st->hbar && st->vbar &&
                alg_widget_is_visible(st->hbar) && alg_widget_is_visible(st->vbar)) {
                const alg_color corner_bg = app.light_theme ? alg_color{226, 228, 234, 255}
                                                            : alg_color{34, 34, 36, 255};
                const alg_rect corner{b.x + st->view_w, b.y + st->view_h,
                                      std::max(0.0f, b.w - st->view_w),
                                      std::max(0.0f, (tray.visible ? (tray.band.y - b.y) : b.h) - st->view_h)};
                alg_canvas_fill_rect(info->canvas, &corner, corner_bg);
            }
            if (portable && !overlay) return 1;
            if (is_project_windowless(app)) return 1;

            struct CanvasClipGuard {
                alg_canvas* canvas = nullptr;
                ~CanvasClipGuard() {
                    if (canvas) alg_canvas_pop_clip(canvas);
                }
            } vp_clip;
            if (!portable || overlay) {
                const float vw = (st->view_w > 0.0f) ? st->view_w : b.w;
                const float vh = (st->view_h > 0.0f) ? st->view_h : b.h;
                const alg_rect vp_rect{b.x, b.y, vw, vh};
                alg_canvas_push_clip_rect(info->canvas, &vp_rect);
                vp_clip.canvas = info->canvas;
            }

            const alg_rect& dst = form_dst;
            const auto sel_list = active_sel_list();

            // 64 位 Skia 桥接模式：直接从 32 位沙盒共享内存生成的 alg_image 绘制窗体画面（零 HWND 接触）
            if (overlay || (canvas_editable && app.designer_frame_img != 0)) {
                if (!overlay) {
                    alg_canvas_draw_round_rect_shadow(
                        info->canvas, &dst, 4.0f, 0.0f, 6.0f, 16.0f, 0.0f,
                        app.light_theme ? alg_color{15, 23, 42, 42} : alg_color{0, 0, 0, 128});
                    alg_canvas_draw_round_rect_shadow(
                        info->canvas, &dst, 4.0f, 0.0f, 1.5f, 4.0f, 0.0f,
                        app.light_theme ? alg_color{15, 23, 42, 24} : alg_color{0, 0, 0, 72});
                    alg_canvas_draw_image(info->canvas, app.designer_frame_img, &dst, 255);
                }
                const auto& units = designer.units(app);
                std::unordered_map<uint32_t, size_t> paint_id_to_idx;
                const bool use_fast_map = (!units.empty() &&
                                           (sel_list.size() > 1u || st->drag_preview_rects.size() > 1u));
                if (use_fast_map) {
                    paint_id_to_idx.reserve(units.size());
                    for (size_t k = 1; k < units.size(); ++k) {
                        if (units[k].id != 0u) paint_id_to_idx.try_emplace(units[k].id, k);
                    }
                }
                const uint32_t paint_root_id = units.empty() ? 0u : units.front().id;
                auto paint_unit_origin = [&](size_t uidx, float& ox, float& oy) {
                    if (!use_fast_map) {
                        unit_origin_in_form_client(units, uidx, ox, oy);
                        return;
                    }
                    ox = 0.0f;
                    oy = 0.0f;
                    uint32_t pid = units[uidx].parent_id;
                    for (int hop = 0; hop < 16 && pid != 0u && pid != paint_root_id; ++hop) {
                        auto it = paint_id_to_idx.find(pid);
                        if (it == paint_id_to_idx.end() || it->second == uidx) break;
                        const auto& pu = units[it->second];
                        ox += static_cast<float>(pu.left);
                        oy += static_cast<float>(pu.top);
                        pid = pu.parent_id;
                    }
                };
                auto paint_unit_rect = [&](size_t uidx) -> alg_rect {
                    float ox = 0.0f, oy = 0.0f;
                    paint_unit_origin(uidx, ox, oy);
                    const auto& u = units[uidx];
                    return {form_client.x + ox + static_cast<float>(u.left),
                            form_client.y + oy + static_cast<float>(u.top),
                            static_cast<float>(u.width),
                            static_cast<float>(u.height)};
                };
                auto paint_parent_clip = [&](size_t uidx) -> alg_rect {
                    if (!use_fast_map) return unit_parent_clip_in_canvas(units, uidx, form_client);
                    const uint32_t pid = units[uidx].parent_id;
                    if (pid == 0u || pid == paint_root_id) return form_client;
                    auto it = paint_id_to_idx.find(pid);
                    if (it != paint_id_to_idx.end() && it->second != uidx) {
                        return intersect_rects(form_client, paint_unit_rect(it->second));
                    }
                    return form_client;
                };

                if (!sel_list.empty()) {
                    for (size_t si = 0; si < sel_list.size(); ++si) {
                        const size_t uidx = sel_list[si];
                        if (uidx >= units.size() || is_hosted_in_tray(units[uidx]) || !units[uidx].design_visible) continue;
                        const bool primary = (si == 0);
                        const bool locked = is_designer_unit_locked(app, uidx);
                        const alg_rect clip = paint_parent_clip(uidx);
                        if (clip.w <= 0.0f || clip.h <= 0.0f) continue;
                        const alg_rect ur = paint_unit_rect(uidx);
                        alg_rect uh[8];
                        unit_handle_rects(ur, uh);
                        alg_canvas_push_clip_rect(info->canvas, &clip);
                        // 锁定组件画空心框手柄（直观标示不可拖）；未锁定主选深蓝实心、次选白芯蓝框
                        draw_classic_tracker_handles(info->canvas, uh, locked ? 0u : 0xFFu,
                                                     primary, /*light_canvas=*/true);
                        alg_canvas_pop_clip(info->canvas);
                    }
                }

                // 原版虚线拖拉预览：组件移动(100) / 组件8手柄缩放(110..117)，逐项按父容器客户区严格裁剪(0x51BF4C)
                if (st->drag_active && (st->drag_handle == 100 || (st->drag_handle >= 110 && st->drag_handle <= 117)) &&
                    !st->drag_preview_rects.empty()) {
                    std::vector<alg_rect> root_clipped_rects;
                    root_clipped_rects.reserve(st->drag_preview_rects.size());
                    for (const auto& [uidx, pr] : st->drag_preview_rects) {
                        if (uidx >= units.size()) continue;
                        const uint32_t pid = units[uidx].parent_id;
                        const bool is_root_child = (pid == 0u || pid == paint_root_id);
                        float ox = 0.0f, oy = 0.0f;
                        if (!is_root_child) paint_unit_origin(uidx, ox, oy);
                        const alg_rect dr{form_client.x + ox + static_cast<float>(pr.left),
                                          form_client.y + oy + static_cast<float>(pr.top),
                                          static_cast<float>(pr.width),
                                          static_cast<float>(pr.height)};
                        if (is_root_child) {
                            root_clipped_rects.push_back(dr);
                        } else {
                            const alg_rect clip = paint_parent_clip(uidx);
                            if (clip.w <= 0.0f || clip.h <= 0.0f) continue;
                            alg_canvas_push_clip_rect(info->canvas, &clip);
                            draw_dotted_drag_rect(info->canvas, dr);
                            alg_canvas_pop_clip(info->canvas);
                        }
                    }
                    if (!root_clipped_rects.empty() && form_client.w > 0.0f && form_client.h > 0.0f) {
                        alg_canvas_push_clip_rect(info->canvas, &form_client);
                        draw_dotted_drag_rects_batched(info->canvas, root_clipped_rects);
                        alg_canvas_pop_clip(info->canvas);
                    }
                }

                // 原版虚线框选(200) & 组件箱虚线拖放放置(300)：
                // 窗体内起拖/组件箱放置裁剪在 form_client 内，画布外起拖不裁剪
                if ((st->drag_handle == 200 || st->drag_handle == 300) && st->drag_active) {
                    const float rx0 = b.x + std::min(st->drag_x0, st->cur_x);
                    const float ry0 = b.y + std::min(st->drag_y0, st->cur_y);
                    const float rw  = std::fabs(st->cur_x - st->drag_x0);
                    const float rh  = std::fabs(st->cur_y - st->drag_y0);
                    if (rw >= 2.0f || rh >= 2.0f) {
                        const alg_rect mr{rx0, ry0, rw, rh};
                        const bool clip_to_client = (st->drag_handle == 300 || st->drag_marquee_in_form);
                        if (clip_to_client) alg_canvas_push_clip_rect(info->canvas, &form_client);
                        draw_dotted_drag_rect(info->canvas, mr, /*with_translucent_fill=*/true);
                        if (clip_to_client) alg_canvas_pop_clip(info->canvas);
                    }
                }
            }

            // 仅当选中基底窗体自己（无子组件选中）时画主窗体 8 手柄（右/下/右下 3 实心深蓝 + 其余 5 空心白框，原版 0x64 掩码）
            if (sel_list.empty()) {
                alg_rect handles[8];
                designer_handle_rects(b, app, handles, sx, sy);
                draw_classic_tracker_handles(info->canvas, handles, app.debug_readonly ? 0u : kDesignerFormHandleMask,
                                             /*primary_solid=*/true, app.light_theme);
            }

            // 拖拽主窗体 E/SE/S 手柄时的 1px 虚线预览框（画布级不裁剪，支持向画布外拉大窗体）
            if (st->drag_active && st->drag_handle >= 0 && st->drag_handle < 8 &&
                st->preview_form_w > 0 && st->preview_form_h > 0) {
                const alg_rect fpr{dst.x, dst.y,
                                   static_cast<float>(st->preview_form_w),
                                   static_cast<float>(st->preview_form_h)};
                draw_dotted_drag_rect(info->canvas, fpr);
            }
            if (vp_clip.canvas) {
                alg_canvas_pop_clip(vp_clip.canvas);
                vp_clip.canvas = nullptr;
            }
            if (tray.visible) {
                paint_designer_tray(self, app, st, info->canvas, tray, sel_list);
            }
            return 1;
        }
        case ALG_WE_RESIZE:
            if (!overlay) {
                const bool is_active_vis =
                    is_active_tab_form(app) &&
                    (self == active_designer_canvas(app) || (portable && self == app.universal.canvas)) &&
                    alg_widget_is_visible(self) != 0;
                if (!is_active_vis) return 1;
                sync_designer_scrollbars(self);
                if (!portable && app.fne_host.is_bridged()) {
                    // Bridged Win32 forms live offscreen at independent geometry (app.form_w/h);
                    // viewport/dock resizes never need SyncForm/RenderForm/DSL IPC unless no frame exists yet.
                    if (!app.designer_frame_img && designer.is_ready(app)) {
                        sync_native_form(app);
                    } else {
                        alg_widget_invalidate(self);
                    }
                } else {
                    sync_native_form(app);
                }
            }
            return 1;
        case ALG_WE_WHEEL: {
            if ((portable && !overlay) || is_project_windowless(app) || !info || info->delta == 0.0f) {
                return 0;
            }
            sync_designer_scrollbars(self);
            const bool want_horiz = (info->shift != 0) ||
                                    (st->max_scroll_y <= 0.5f && st->max_scroll_x > 0.5f);
            const float step_px = (info->alt != 0) ? 180.0f : 48.0f;
            bool changed = false;
            if (want_horiz && st->max_scroll_x > 0.5f) {
                const float next_x = std::clamp(st->scroll_x - info->delta * step_px, 0.0f, st->max_scroll_x);
                if (std::fabs(next_x - st->scroll_x) > 0.05f) {
                    st->scroll_x = next_x;
                    changed = true;
                }
            } else if (!want_horiz && st->max_scroll_y > 0.5f) {
                const float next_y = std::clamp(st->scroll_y - info->delta * step_px, 0.0f, st->max_scroll_y);
                if (std::fabs(next_y - st->scroll_y) > 0.05f) {
                    st->scroll_y = next_y;
                    changed = true;
                }
            } else {
                return 0;
            }
            if (changed) {
                st->scroll_syncing = true;
                if (st->hbar) algui_scrollbar_set_value(st->hbar, st->scroll_x);
                if (st->vbar) algui_scrollbar_set_value(st->vbar, st->scroll_y);
                st->scroll_syncing = false;
                if (overlay) {
                    universal::apply_design_scroll(app, st->scroll_x, st->scroll_y, st->view_w, st->view_h);
                } else if (app.native_host && !app.fne_host.is_bridged()) {
                    const alg_rect host_r{b.x + static_cast<float>(app.form_x) - st->scroll_x,
                                          b.y + static_cast<float>(app.form_y) - st->scroll_y,
                                          static_cast<float>(app.form_w),
                                          static_cast<float>(app.form_h)};
                    alg_widget_set_bounds(app.native_host, &host_r);
                    if (app.window) alg_window_sync_native_hosts(app.window);
                }
                alg_widget_invalidate(self);
            }
            return 1;
        }
        case ALG_WE_CURSOR_QUERY: {
            if (app.debug_readonly || is_project_windowless(app)) return ALG_CURSOR_ARROW;
            const float wx = b.x + info->x, wy = b.y + info->y;
            if (tray.visible && pt_in_rect(wx, wy, tray.band)) {
                if (pt_in_rect(wx, wy, tray.toggle_btn) || hit_tray_chip(wx, wy) > 0) {
                    return ALG_CURSOR_HAND;
                }
                if (tray.armed_nonvisual) return designer_cross_cursor();
                return ALG_CURSOR_ARROW;
            }
            // 0) 组件箱已选定待放置工具：原版 0x51D940 返回十字准星 IDC_CROSS
            if (!app.armed_tool_name.empty() && pt_in_rect(wx, wy, form_client)) {
                return designer_cross_cursor();
            }
            const auto sel_list = active_sel_list();
            // 1) 选中子组件时查全部选中组件的 8 个外贴边手柄（已锁定组件保持箭头光标）
            if (canvas_editable && !sel_list.empty()) {
                size_t h_unit = 0;
                const int h = hit_selected_unit_handle(sel_list, wx, wy, h_unit);
                if (h >= 0 && !is_designer_unit_locked(app, h_unit)) {
                    return designer_handle_cursor(h);
                }
            }
            // 2) 仅在选中基底窗体时查 E/SE/S 3 个有效手柄
            if (sel_list.empty()) {
                alg_rect handles[8];
                designer_handle_rects(b, app, handles, sx, sy);
                for (int i = 0; i < 8; ++i) {
                    if ((kDesignerFormHandleMask & (1u << i)) == 0u) continue;
                    if (wx >= handles[i].x - 2.0f && wx <= handles[i].x + handles[i].w + 2.0f &&
                        wy >= handles[i].y - 2.0f && wy <= handles[i].y + handles[i].h + 2.0f) {
                        return designer_handle_cursor(i);
                    }
                }
            }
            return ALG_CURSOR_ARROW;
        }
        case ALG_WE_POINTER_DOWN: {
            if (is_project_windowless(app)) return 0;
            alg_widget_set_focus(self);
            const float wx = b.x + info->x, wy = b.y + info->y;
            const auto& units = designer.units(app);
            const auto sel_list = active_sel_list();

            if (tray.visible && pt_in_rect(wx, wy, tray.band)) {
                if (pt_in_rect(wx, wy, tray.toggle_btn)) {
                    toggle_nonvisual_tray_cmd(app);
                    return 1;
                }
                if (tray.armed_nonvisual && canvas_editable && app.fne_host.core_loaded() && !units.empty()) {
                    const int32_t idx_n = static_cast<int32_t>(tray.total_count);
                    const int32_t px = 16 + (idx_n % 8) * 36;
                    const int32_t py = 16 + (idx_n / 8) * 36;
                    const std::string tname = app.armed_tool_name;
                    const uint32_t ttype = app.armed_tool_data_type;
                    place_component_at_rect(app, tname.c_str(), ttype, px, py, 32, 32, true);
                    if (info->shift == 0) disarm_toolbox_tool(app, /*quiet=*/true);
                    sync_designer_scrollbars(self);
                    alg_widget_invalidate(self);
                    return 1;
                }
                const size_t hit_chip = hit_tray_chip(wx, wy);
                if (hit_chip > 0) {
                    if (info->ctrl != 0 || info->shift != 0) {
                        std::vector<size_t> sel = sel_list;
                        auto it = std::find(sel.begin(), sel.end(), hit_chip);
                        if (it != sel.end()) sel.erase(it);
                        else sel.push_back(hit_chip);
                        select_designer_units(app, std::move(sel), 0);
                    } else {
                        select_designer_units(app, {hit_chip}, hit_chip);
                    }
                } else {
                    select_designer_units(app, {}, 0);
                }
                alg_widget_invalidate(self);
                return 1;
            }

            // 0) 组件箱放置模式（原版 ⑨ m_placing）：窗体客户区内按下起虚线放置框
            if (!app.debug_readonly && !app.armed_tool_name.empty() && canvas_editable &&
                app.fne_host.core_loaded() && !units.empty() && pt_in_rect(wx, wy, form_client)) {
                st->drag_handle = 300;
                st->drag_active = false;
                st->drag_x0 = info->x; st->drag_y0 = info->y;
                st->cur_x = info->x;   st->cur_y = info->y;
                alg_widget_invalidate(self);
                return 1;
            }

            // 1) 命中选中集中任意子组件的 8 个缩放手柄（倒序优先，原版 0x51AEC0）
            if (canvas_editable && !sel_list.empty()) {
                size_t h_unit = 0;
                const int h = hit_selected_unit_handle(sel_list, wx, wy, h_unit);
                if (h >= 0 && h_unit > 0 && h_unit < units.size()) {
                    if (is_designer_unit_locked(app, h_unit)) {
                        select_designer_units(app, {h_unit}, h_unit);
                        sync_status_and_title(app, "组件已锁定，请先右键解除锁定后再调整大小");
                        alg_widget_invalidate(self);
                        return 1;
                    }
                    const auto& u = units[h_unit];
                    app.selected_live_unit = h_unit;
                    st->drag_handle = 110 + h;
                    st->drag_unit_idx = h_unit;
                    st->drag_active = false;
                    st->drag_x0 = info->x; st->drag_y0 = info->y;
                    st->cur_x = info->x;   st->cur_y = info->y;
                    st->start_x = u.left; st->start_y = u.top;
                    st->start_w = u.width; st->start_h = u.height;
                    st->drag_preview_rects.clear();
                    return 1;
                }
            }

            // 2) 选中基底窗体时，命中右/下/右下 3 个有效手柄（启动窗体虚线缩放预览）
            if (!app.debug_readonly && sel_list.empty()) {
                alg_rect handles[8];
                designer_handle_rects(b, app, handles, sx, sy);
                for (int i = 0; i < 8; ++i) {
                    if ((kDesignerFormHandleMask & (1u << i)) == 0u) continue;
                    if (wx >= handles[i].x - 2.0f && wx <= handles[i].x + handles[i].w + 2.0f &&
                        wy >= handles[i].y - 2.0f && wy <= handles[i].y + handles[i].h + 2.0f) {
                        st->drag_handle = i;
                        st->drag_active = false;
                        st->drag_x0 = info->x; st->drag_y0 = info->y;
                        st->cur_x = info->x;   st->cur_y = info->y;
                        st->start_x = app.form_x; st->start_y = app.form_y;
                        st->start_w = app.form_w; st->start_h = app.form_h;
                        st->preview_form_w = app.form_w;
                        st->preview_form_h = app.form_h;
                        return 1;
                    }
                }
            }

            // 2b) 若点击落在设计窗体非客户区菜单栏带内（标题栏下 20px），弹出对应顶层菜单预览并支持跳事件/打开菜单编辑器
            if (canvas_editable && app.fne_host.core_loaded() && !units.empty() &&
                app.armed_tool_name.empty() && cli_off_y >= 24.0f) {
                const alg_rect menu_bar_rc{form_client.x, form_client.y - 20.0f, form_client.w, 20.0f};
                if (pt_in_rect(wx, wy, menu_bar_rc) &&
                    handle_design_form_menubar_click(app, wx, form_client.x, form_client.y, false)) {
                    return 1;
                }
            }

            // 3) 桥接模式下点选 / 选择夹表头切页 / Ctrl+Shift 切换多选 / 虚线组拖动 / 虚线框选
            if (canvas_editable && app.fne_host.core_loaded() && !units.empty()) {
                const size_t hit_idx = hit_child_unit(wx, wy);
                if (hit_idx > 0) {
                    if (!portable && !app.debug_readonly && info->ctrl == 0 && info->shift == 0 &&
                        hit_idx < units.size() && app.fne_host.is_unit_type_tab(units[hit_idx].data_type)) {
                        const alg_rect ur = unit_rect_in_canvas_coord(units, hit_idx, form_client);
                        const int32_t lx = static_cast<int32_t>(std::lround(wx - ur.x));
                        const int32_t ly = static_cast<int32_t>(std::lround(wy - ur.y));
                        bool hit_header = false;
                        bool switched = false;
                        int32_t new_tab = -1;
                        if (app.fne_host.click_tab_header(hit_idx, lx, ly, hit_header, switched, &new_tab) &&
                            hit_header && switched) {
                            select_designer_units(app, {hit_idx}, hit_idx);
                            refresh_designer_frame(app);
                            const auto& live_after = designer.units(app);
                            if (hit_idx < live_after.size()) {
                                const std::string msg = "已切换 [" + live_after[hit_idx].name + "] 到子夹 " +
                                                        std::to_string(std::max<int32_t>(0, new_tab));
                                sync_status_and_title(app, msg.c_str());
                            }
                            alg_widget_invalidate(self);
                            return 1;
                        }
                    }
                    std::vector<size_t> sel = sel_list;
                    if (info->ctrl != 0 || info->shift != 0) {
                        auto it = std::find(sel.begin(), sel.end(), hit_idx);
                        if (it != sel.end()) sel.erase(it);
                        else sel.push_back(hit_idx);
                        select_designer_units(app, std::move(sel), 0);
                        alg_widget_invalidate(self);
                        return 1;
                    }
                    const bool was_in_sel = (std::find(sel.begin(), sel.end(), hit_idx) != sel.end());
                    if (!was_in_sel) {
                        sel = {hit_idx};
                        select_designer_units(app, sel, hit_idx);
                    }
                    // 检查选中集是否含已锁定组件（原版 SelectionHasLocked：仅选中，不起拖）
                    bool any_locked = false;
                    for (size_t uidx : sel) {
                        if (is_designer_unit_locked(app, uidx)) { any_locked = true; break; }
                    }
                    if (any_locked) {
                        if (was_in_sel && sel.size() > 1) select_designer_units(app, {hit_idx}, hit_idx);
                        sync_status_and_title(app, "所选组件包含已锁定项，仅选中不可拖动");
                        alg_widget_invalidate(self);
                        return 1;
                    }
                    st->drag_handle = 100;
                    st->drag_active = false;
                    st->clicked_unit_idx = hit_idx;
                    st->clicked_in_multi = (was_in_sel && sel.size() > 1);
                    st->drag_x0 = info->x; st->drag_y0 = info->y;
                    st->cur_x = info->x;   st->cur_y = info->y;
                    st->drag_group_start.clear();
                    st->drag_preview_rects.clear();
                    for (size_t uidx : sel) {
                        if (uidx > 0 && uidx < units.size() &&
                            !unit_has_ancestor_in_selection(units, uidx, sel)) {
                            st->drag_group_start.push_back({uidx, {units[uidx].left, units[uidx].top,
                                                                   units[uidx].width, units[uidx].height}});
                        }
                    }
                    alg_widget_invalidate(self);
                    return 1;
                }

                // 点在窗体/画布空白区域：启动虚线框选（<8×8 的单击在松开时落回选中主窗体 0）
                st->drag_handle = 200;
                st->drag_active = false;
                st->drag_additive = (info->shift != 0 || info->ctrl != 0);
                st->drag_marquee_in_form = pt_in_rect(wx, wy, form_client);
                st->drag_x0 = info->x; st->drag_y0 = info->y;
                st->cur_x = info->x;   st->cur_y = info->y;
                if (!st->drag_additive) {
                    select_designer_units(app, {}, 0);
                }
                alg_widget_invalidate(self);
                return 1;
            }
            return 0;
        }
        case ALG_WE_DOUBLE_CLICK: {
            if (st->drag_handle >= 0) cancel_active_drag();
            if (!app.armed_tool_name.empty()) { disarm_toolbox_tool(app); return 1; }
            if (!designer.is_ready(app)) return 0;
            const float wx = b.x + info->x, wy = b.y + info->y;
            if (tray.visible && pt_in_rect(wx, wy, tray.band)) {
                const size_t hit_chip = hit_tray_chip(wx, wy);
                if (hit_chip > 0) {
                    select_designer_units(app, {hit_chip}, hit_chip);
                    return open_default_unit_event(app, hit_chip) ? 1 : 0;
                }
                return 1;
            }
            if (canvas_editable && cli_off_y >= 24.0f) {
                const alg_rect menu_bar_rc{form_client.x, form_client.y - 20.0f, form_client.w, 20.0f};
                if (pt_in_rect(wx, wy, menu_bar_rc) &&
                    handle_design_form_menubar_click(app, wx, form_client.x, form_client.y, true)) {
                    return 1;
                }
            }
            const size_t hit_idx = hit_child_unit(wx, wy);
            if (hit_idx > 0) {
                select_designer_units(app, {hit_idx}, hit_idx);
                return open_default_unit_event(app, hit_idx) ? 1 : 0;
            }
            if (pt_in_rect(wx, wy, form_dst)) {
                select_designer_units(app, {}, 0);
                return open_default_unit_event(app, 0) ? 1 : 0;
            }
            return 0;
        }
        case ALG_WE_POINTER_MOVE: {
            if (st->drag_handle < 0) {
                if (tray.visible) {
                    const float wx = b.x + info->x, wy = b.y + info->y;
                    const bool next_tog = pt_in_rect(wx, wy, tray.toggle_btn);
                    const size_t next_chip = next_tog ? 0u : hit_tray_chip(wx, wy);
                    if (next_tog != st->tray_hover_toggle || next_chip != st->tray_hover_unit) {
                        st->tray_hover_toggle = next_tog;
                        st->tray_hover_unit = next_chip;
                        alg_widget_invalidate(self);
                    }
                } else if (st->tray_hover_toggle || st->tray_hover_unit != 0) {
                    st->tray_hover_toggle = false;
                    st->tray_hover_unit = 0;
                }
                return 0;
            }
            st->cur_x = info->x;
            st->cur_y = info->y;
            const int32_t dx = static_cast<int32_t>(std::round(info->x - st->drag_x0));
            const int32_t dy = static_cast<int32_t>(std::round(info->y - st->drag_y0));
            const int32_t gx = std::clamp(app.general_settings.grid_width, 2, 64);
            const int32_t gy = std::clamp(app.general_settings.grid_height, 2, 64);
            const bool snap = app.general_settings.snap_to_grid && (info->alt == 0);

            if (st->drag_handle == 300) {
                if (!st->drag_active && std::abs(dx) < 4 && std::abs(dy) < 4) return 1;
                st->drag_active = true;
                const float rx0 = b.x + std::min(st->drag_x0, st->cur_x) - form_client.x;
                const float ry0 = b.y + std::min(st->drag_y0, st->cur_y) - form_client.y;
                const int32_t px = std::max<int32_t>(0, static_cast<int32_t>(std::round(rx0)));
                const int32_t py = std::max<int32_t>(0, static_cast<int32_t>(std::round(ry0)));
                const int32_t pw = std::max<int32_t>(1, static_cast<int32_t>(std::round(std::fabs(st->cur_x - st->drag_x0))));
                const int32_t ph = std::max<int32_t>(1, static_cast<int32_t>(std::round(std::fabs(st->cur_y - st->drag_y0))));
                std::string sb = "放置 [" + app.armed_tool_name + "]: (" + std::to_string(px) + ", " +
                                 std::to_string(py) + ")  " + std::to_string(pw) + "×" + std::to_string(ph) +
                                 "  |  松开创建 · Esc 取消";
                sync_statusbar_drag_preview(app, sb.c_str(), nullptr);
                alg_widget_invalidate(self);
                return 1;
            }
            if (st->drag_handle == 200) {
                if (!st->drag_active && std::abs(dx) < 4 && std::abs(dy) < 4) return 1;
                st->drag_active = true;
                alg_widget_invalidate(self);
                return 1;
            }
            if (st->drag_handle == 100 && canvas_editable && !st->drag_group_start.empty()) {
                // 3px 拖拽防抖阈值：避免单击或双击打开事件时误拖歪控件
                if (!st->drag_active && std::abs(dx) < 3 && std::abs(dy) < 3) return 1;
                st->drag_active = true;
                const auto& primary_sr = st->drag_group_start.front().second;
                int32_t target_x0 = std::max<int32_t>(0, primary_sr.left + dx);
                int32_t target_y0 = std::max<int32_t>(0, primary_sr.top + dy);
                if (snap) {
                    target_x0 = std::max<int32_t>(0, snap_designer_grid(target_x0, gx));
                    target_y0 = std::max<int32_t>(0, snap_designer_grid(target_y0, gy));
                }
                const int32_t eff_dx = target_x0 - primary_sr.left;
                const int32_t eff_dy = target_y0 - primary_sr.top;
                st->drag_preview_rects.clear();
                st->drag_preview_rects.reserve(st->drag_group_start.size());
                for (const auto& [uidx, sr] : st->drag_group_start) {
                    core::DesignerRect pr = sr;
                    pr.left = std::max<int32_t>(0, sr.left + eff_dx);
                    pr.top  = std::max<int32_t>(0, sr.top + eff_dy);
                    st->drag_preview_rects.push_back({uidx, pr});
                }
                const auto& p0 = st->drag_preview_rects.front().second;
                const std::string ctx = "(" + std::to_string(p0.left) + ", " + std::to_string(p0.top) +
                                        ")  " + std::to_string(p0.width) + "×" + std::to_string(p0.height);
                std::string sb = "移动: (" + std::to_string(p0.left) + ", " + std::to_string(p0.top) +
                                 ")  尺寸: " + std::to_string(p0.width) + "×" + std::to_string(p0.height) +
                                 (snap ? "  |  按住 Alt 取消网格吸附 · Esc 取消" : "  |  1px 精调中 · Esc 取消");
                sync_statusbar_drag_preview(app, sb.c_str(), ctx.c_str());
                alg_widget_invalidate(self);
                return 1;
            }
            if (st->drag_handle >= 110 && st->drag_handle <= 117 &&
                canvas_editable && st->drag_unit_idx > 0) {
                if (!st->drag_active && std::abs(dx) < 2 && std::abs(dy) < 2) return 1;
                st->drag_active = true;
                const int h = st->drag_handle - 110;
                int32_t nl = st->start_x, nt = st->start_y, nw = st->start_w, nh = st->start_h;
                const int32_t right0  = st->start_x + st->start_w;
                const int32_t bottom0 = st->start_y + st->start_h;
                if (h == 2 || h == 3 || h == 4) {
                    int32_t nr = right0 + dx;
                    if (snap) nr = snap_designer_grid(nr, gx);
                    nw = std::max<int32_t>(12, nr - nl);
                }
                if (h == 4 || h == 5 || h == 6) {
                    int32_t nb = bottom0 + dy;
                    if (snap) nb = snap_designer_grid(nb, gy);
                    nh = std::max<int32_t>(12, nb - nt);
                }
                if (h == 0 || h == 6 || h == 7) {
                    int32_t cand_l = st->start_x + dx;
                    if (snap) cand_l = snap_designer_grid(cand_l, gx);
                    nl = std::clamp(cand_l, 0, right0 - 12);
                    nw = right0 - nl;
                }
                if (h == 0 || h == 1 || h == 2) {
                    int32_t cand_t = st->start_y + dy;
                    if (snap) cand_t = snap_designer_grid(cand_t, gy);
                    nt = std::clamp(cand_t, 0, bottom0 - 12);
                    nh = bottom0 - nt;
                }
                st->drag_preview_rects.assign(1, {st->drag_unit_idx, {nl, nt, nw, nh}});
                const std::string ctx = "(" + std::to_string(nl) + ", " + std::to_string(nt) +
                                        ")  " + std::to_string(nw) + "×" + std::to_string(nh);
                std::string sb = "调整大小: (" + std::to_string(nl) + ", " + std::to_string(nt) +
                                 ")  " + std::to_string(nw) + "×" + std::to_string(nh) +
                                 (snap ? "  |  按住 Alt 取消网格吸附 · Esc 取消" : "  |  1px 精调中 · Esc 取消");
                sync_statusbar_drag_preview(app, sb.c_str(), ctx.c_str());
                alg_widget_invalidate(self);
                return 1;
            }
            if (st->drag_handle >= 0 && st->drag_handle < 8) {
                if (!st->drag_active && std::abs(dx) < 2 && std::abs(dy) < 2) return 1;
                st->drag_active = true;
                int32_t pw = st->start_w;
                int32_t ph = st->start_h;
                const int32_t max_w = 4096;
                const int32_t max_h = 4096;
                if (st->drag_handle == 3 || st->drag_handle == 4) {
                    int32_t cand = st->start_w + dx;
                    if (snap) cand = snap_designer_grid(cand, gx);
                    pw = std::clamp(cand, 180, max_w);
                }
                if (st->drag_handle == 4 || st->drag_handle == 5) {
                    int32_t cand = st->start_h + dy;
                    if (snap) cand = snap_designer_grid(cand, gy);
                    ph = std::clamp(cand, 120, max_h);
                }
                st->preview_form_w = pw;
                st->preview_form_h = ph;
                const std::string ctx = app.form_title + "  " + std::to_string(pw) + "×" + std::to_string(ph);
                std::string sb = "调整窗体大小: " + std::to_string(pw) + "×" + std::to_string(ph) +
                                 "  |  松开确认 · Esc 取消";
                sync_statusbar_drag_preview(app, sb.c_str(), ctx.c_str());
                alg_widget_invalidate(self);
                return 1;
            }
            return 1;
        }
        case ALG_WE_POINTER_UP:
            if (st->drag_handle >= 0) {
                const int32_t prev = st->drag_handle;
                const bool was_active = st->drag_active;
                const bool additive = st->drag_additive;
                const size_t clicked_u = st->clicked_unit_idx;
                const bool clicked_multi = st->clicked_in_multi;
                auto committed_rects = std::move(st->drag_preview_rects);
                const int32_t next_fw = st->preview_form_w;
                const int32_t next_fh = st->preview_form_h;
                st->drag_handle = -1;
                st->drag_active = false;
                st->drag_additive = false;
                st->drag_marquee_in_form = false;
                st->drag_unit_idx = 0;
                st->clicked_unit_idx = 0;
                st->clicked_in_multi = false;
                st->drag_group_start.clear();
                st->drag_preview_rects.clear();

                if (app.debug_readonly && prev != 200) {
                    alg_widget_invalidate(self);
                    return 1;
                }
                if (prev == 300) {
                    // 组件箱虚线放置松手（原版 0x51B235：<8×8 放默认尺寸，否则按虚线框；无 Shift 弹回指针）
                    const float rx0 = b.x + std::min(st->drag_x0, st->cur_x);
                    const float ry0 = b.y + std::min(st->drag_y0, st->cur_y);
                    const float rx1 = b.x + std::max(st->drag_x0, st->cur_x);
                    const float ry1 = b.y + std::max(st->drag_y0, st->cur_y);
                    const bool use_default = (!was_active || (rx1 - rx0) < 8.0f || (ry1 - ry0) < 8.0f);
                    const int32_t gx = std::clamp(app.general_settings.grid_width, 2, 64);
                    const int32_t gy = std::clamp(app.general_settings.grid_height, 2, 64);
                    const bool snap = app.general_settings.snap_to_grid && (info->alt == 0);
                    int32_t px = std::max<int32_t>(0, static_cast<int32_t>(std::round(rx0 - form_client.x)));
                    int32_t py = std::max<int32_t>(0, static_cast<int32_t>(std::round(ry0 - form_client.y)));
                    int32_t pw = std::max<int32_t>(16, static_cast<int32_t>(std::round(rx1 - rx0)));
                    int32_t ph = std::max<int32_t>(16, static_cast<int32_t>(std::round(ry1 - ry0)));
                    if (snap) {
                        px = std::max<int32_t>(0, snap_designer_grid(px, gx));
                        py = std::max<int32_t>(0, snap_designer_grid(py, gy));
                        if (!use_default) {
                            pw = std::max<int32_t>(16, snap_designer_grid(pw, gx));
                            ph = std::max<int32_t>(16, snap_designer_grid(ph, gy));
                        }
                    }
                    const std::string tname = app.armed_tool_name;
                    const uint32_t ttype = app.armed_tool_data_type;
                    if (!tname.empty()) {
                        place_component_at_rect(app, tname.c_str(), ttype, px, py, pw, ph, use_default);
                    }
                    if (info->shift == 0) {
                        disarm_toolbox_tool(app, /*quiet=*/true);
                    }
                    alg_widget_invalidate(self);
                } else if (prev == 200) {
                    const float rx0 = b.x + std::min(st->drag_x0, st->cur_x);
                    const float ry0 = b.y + std::min(st->drag_y0, st->cur_y);
                    const float rx1 = b.x + std::max(st->drag_x0, st->cur_x);
                    const float ry1 = b.y + std::max(st->drag_y0, st->cur_y);
                    // 原版 0x51B165：小于 8×8 的框不算框选，落回选中基窗口
                    if (was_active && (rx1 - rx0) >= 8.0f && (ry1 - ry0) >= 8.0f) {
                        const auto& units = designer.units(app);
                        std::vector<size_t> boxed = additive ? active_sel_list() : std::vector<size_t>{};
                        for (size_t i = 1; i < units.size(); ++i) {
                            if (is_hosted_in_tray(units[i]) || !units[i].design_visible) continue;
                            const alg_rect ur = unit_rect_in_canvas_coord(units, i, form_client);
                            if (ur.x + ur.w >= rx0 && ur.x <= rx1 && ur.y + ur.h >= ry0 && ur.y <= ry1) {
                                auto it = std::find(boxed.begin(), boxed.end(), i);
                                if (additive && it != boxed.end()) boxed.erase(it);
                                else if (it == boxed.end()) boxed.push_back(i);
                            }
                        }
                        if (!boxed.empty()) {
                            select_designer_units(app, std::move(boxed), 0);
                        } else if (!additive) {
                            select_designer_units(app, {}, 0);
                        }
                    } else if (!additive) {
                        select_designer_units(app, {}, 0);
                    }
                    sync_status_and_title(app);
                    alg_widget_invalidate(self);
                } else if (prev == 100 || (prev >= 110 && prev <= 117)) {
                    if (was_active && !committed_rects.empty()) {
                        core::DesignerFormState before_st;
                        const bool has_before = capture_current_designer_state(
                            app, prev == 100 ? "移动组件" : "调整组件大小", before_st);
                        std::vector<IDesignerProvider::UnitMoveReq> batch;
                        batch.reserve(committed_rects.size());
                        for (const auto& [uidx, pr] : committed_rects) {
                            batch.push_back(IDesignerProvider::UnitMoveReq{uidx, pr.left, pr.top, pr.width, pr.height});
                        }
                        const bool moved_any = designer.move_units_batch(app, batch);
                        if (moved_any) {
                            if (has_before) push_captured_designer_undo(app, std::move(before_st));
                            mark_active_form_tab_unsaved(app);
                            refresh_designer_frame(app);
                            refresh_fne_property_grid_geometry(app);
                        }
                    } else if (prev == 100 && !was_active && clicked_multi && clicked_u > 0) {
                        // 多选状态下原地单击其中某一个已选组件（未拖动）：聚焦并单选它，刷新属性栏
                        select_designer_units(app, {clicked_u}, clicked_u);
                    }
                    sync_status_and_title(app);
                    alg_widget_invalidate(self);
                } else if (prev >= 0 && prev < 8) {
                    if (was_active && next_fw > 0 && next_fh > 0 &&
                        (next_fw != app.form_w || next_fh != app.form_h)) {
                        push_designer_undo_snapshot(app, "调整窗体大小");
                        designer.resize_form(app, next_fw, next_fh);
                        mark_active_form_tab_unsaved(app);
                        sync_native_form(app);
                        if (app.fne_host.core_loaded()) populate_fne_property_grid(app, 0);
                        else sync_props_from_form(app);
                        log_out(app, ALG_CONSOLE_INFO,
                                "设计窗体尺寸更新: " + std::to_string(app.form_w) + "×" + std::to_string(app.form_h));
                    }
                    sync_status_and_title(app);
                    alg_widget_invalidate(self);
                }
                return 1;
            }
            return 0;
        case ALG_WE_KEY_DOWN: {
            if (info->key == ALG_KEY_ESCAPE) {
                bool handled = false;
                if (st->drag_handle >= 0) { cancel_active_drag(); handled = true; }
                if (!app.armed_tool_name.empty()) { disarm_toolbox_tool(app); handled = true; }
                if (!handled && (!app.selected_live_units.empty() || app.selected_live_unit > 0)) {
                    select_designer_units(app, {}, 0);
                    handled = true;
                }
                if (handled) return 1;
            }
            if (!designer.is_ready(app)) return 0;
            // Tab / Shift+Tab：按组件创建/Tab 键序循环切换当前可见设计窗子组件焦点（不抢 Ctrl+Tab 文档切页）
            if (info->key == ALG_KEY_TAB && info->ctrl == 0 && info->alt == 0) {
                const auto& live = designer.units(app);
                std::vector<size_t> vis_kids;
                vis_kids.reserve(live.size());
                for (size_t i = 1; i < live.size(); ++i) {
                    if (live[i].design_visible) vis_kids.push_back(i);
                }
                if (!vis_kids.empty()) {
                    const size_t cur = app.selected_live_unit;
                    auto it = std::find(vis_kids.begin(), vis_kids.end(), cur);
                    size_t next = vis_kids.front();
                    if (info->shift != 0) {
                        if (it != vis_kids.end() && it != vis_kids.begin()) next = *std::prev(it);
                        else next = vis_kids.back();
                    } else {
                        if (it != vis_kids.end() && std::next(it) != vis_kids.end()) next = *std::next(it);
                        else next = vis_kids.front();
                    }
                    select_designer_units(app, {next}, next);
                    alg_widget_invalidate(self);
                } else {
                    select_designer_units(app, {}, 0);
                }
                return 1;
            }
            // Enter：快速打开/生成当前选中组件（或主窗体）的默认事件处理子程序
            if (info->key == ALG_KEY_ENTER && info->ctrl == 0 && info->alt == 0 && info->shift == 0) {
                const auto& live = designer.units(app);
                const size_t target = (app.selected_live_unit < live.size()) ? app.selected_live_unit : 0u;
                return open_default_unit_event(app, target) ? 1 : 0;
            }
            if (info->key == ALG_KEY_DELETE) {
                return delete_selected_designer_units(app) ? 1 : 0;
            }
            const int32_t step = (info->ctrl != 0) ? 8 : 1;
            if (info->key == ALG_KEY_LEFT)  return nudge_selected_designer_units(app, -step, 0, info->shift != 0) ? 1 : 0;
            if (info->key == ALG_KEY_RIGHT) return nudge_selected_designer_units(app,  step, 0, info->shift != 0) ? 1 : 0;
            if (info->key == ALG_KEY_UP)    return nudge_selected_designer_units(app, 0, -step, info->shift != 0) ? 1 : 0;
            if (info->key == ALG_KEY_DOWN)  return nudge_selected_designer_units(app, 0,  step, info->shift != 0) ? 1 : 0;
            if (info->ctrl != 0) {
                const int32_t vk = info->key_code;
                if (vk == 'A' || vk == 'a') {
                    const auto& live = designer.units(app);
                    std::vector<size_t> all_kids;
                    for (size_t i = 1; i < live.size(); ++i) {
                        if (live[i].design_visible) all_kids.push_back(i);
                    }
                    if (!all_kids.empty()) {
                        select_designer_units(app, std::move(all_kids), 1);
                        alg_widget_invalidate(self);
                        return 1;
                    }
                } else if (vk == 'C' || vk == 'c') {
                    return copy_selected_designer_units(app, false) ? 1 : 0;
                } else if (vk == 'X' || vk == 'x') {
                    return copy_selected_designer_units(app, true) ? 1 : 0;
                } else if (vk == 'V' || vk == 'v') {
                    return paste_designer_units(app) ? 1 : 0;
                } else if (vk == 'Z' || vk == 'z') {
                    return (info->shift != 0 ? designer_redo_cmd(app) : designer_undo_cmd(app)) ? 1 : 0;
                } else if (vk == 'Y' || vk == 'y') {
                    return designer_redo_cmd(app) ? 1 : 0;
                }
            }
            return 0;
        }
        case ALG_WE_POINTER_DOWN_RIGHT: {
            alg_widget_set_focus(self);
            const float wx = b.x + info->x;
            const float wy = b.y + info->y;
            if (canvas_editable && designer.is_ready(app)) {
                const size_t hit_idx = (tray.visible && pt_in_rect(wx, wy, tray.band))
                                           ? hit_tray_chip(wx, wy)
                                           : hit_child_unit(wx, wy);
                const auto cur_sel = active_sel_list();
                if (hit_idx > 0) {
                    if (std::find(cur_sel.begin(), cur_sel.end(), hit_idx) == cur_sel.end()) {
                        select_designer_units(app, {hit_idx}, hit_idx);
                    }
                } else {
                    select_designer_units(app, {}, 0);
                }
                alg_widget_invalidate(self);
            }
            show_designer_context_menu(app, wx, wy);
            return 1;
        }
        default:
            return 0;
    }
}


void attach_native_form(IdeApp& app) {
    if (app.fne_host.is_bridged()) {
        if (app.native_host) alg_widget_set_visible(app.native_host, 0);
        if (app.fne_host.core_loaded()) {
            std::string fne_err;
            app.fne_host.set_grid_options(app.show_grid,
                                          std::clamp(app.general_settings.grid_width, 2, 64),
                                          std::clamp(app.general_settings.grid_height, 2, 64));
            if (app.fne_host.create_demo_form(alg_native_handle{}, app.form_w, app.form_h, app.form_title, fne_err)) {
                refresh_designer_frame(app);
                return;
            }
            app.fne_init_error = fne_err;
        }
        return;
    }
    if (!app.native_host) return;
    if (app.fne_host.core_loaded()) {
        std::string fne_err;
        if (app.fne_host.create_demo_form(alg_native_host_handle(app.native_host),
                                          app.form_w, app.form_h, app.form_title, fne_err)) {
            return;
        }
        app.fne_init_error = fne_err;
    }
    ec_design_form_desc fd{};
    fd.title_utf8 = app.form_title.c_str();
    fd.width = app.form_w;
    fd.height = app.form_h;
    fd.bg_rgb = app.form_bg_rgb;
    fd.show_grid = app.show_grid ? 1 : 0;
    app.design_form = ec_design_form_create(alg_native_host_handle(app.native_host), &fd);
}


void populate_fne_property_grid(IdeApp& app, size_t unit_index) {
    auto& designer = active_designer(app);
    if (!app.prop_grid || !app.fne_host.core_loaded()) return;
    const auto& live = designer.units(app);
    if (unit_index >= live.size()) return;

    const std::string prev_unit_name =
        (!app.live_props.empty() && app.live_props.front().name == "名称")
            ? app.live_props.front().value_utf8
            : std::string{};
    const size_t prev_unit_index = app.selected_live_unit;
    const bool prev_multi_mode = app.prop_grid_multi_mode;
    const int32_t prev_scroll_row = algui_prop_grid_scroll_row(app.prop_grid);
    const int32_t prev_sel_row = algui_prop_grid_selected(app.prop_grid);
    const char* prev_sel_cstr = (prev_sel_row >= 0) ? algui_prop_grid_row_name(app.prop_grid, prev_sel_row) : nullptr;
    const std::string prev_sel_name = prev_sel_cstr ? std::string(prev_sel_cstr) : std::string{};

    app.selected_live_unit = unit_index;
    app.live_props.clear();
    app.live_prop_bindings.clear();

    // 收集当前多选有效子组件列表（>= 2 项时进入多选公共属性批量编辑模式）
    std::vector<size_t> multi_units;
    if (app.selected_live_units.size() >= 2u) {
        for (size_t idx : app.selected_live_units) {
            if (idx > 0 && idx < live.size() &&
                std::find(multi_units.begin(), multi_units.end(), idx) == multi_units.end()) {
                multi_units.push_back(idx);
            }
        }
    }
    app.prop_grid_multi_mode = (multi_units.size() >= 2u);

    if (app.prop_grid_multi_mode) {
        std::vector<std::vector<FnePropertyItem>> all_raw;
        if (designer.kind() == DesignerKind::Win32 && app.fne_host.is_bridged()) {
            if (!app.fne_host.read_units_properties_batch(multi_units, all_raw) ||
                all_raw.size() != multi_units.size()) {
                return;
            }
        } else {
            all_raw.reserve(multi_units.size());
            for (size_t uidx : multi_units) {
                std::vector<FnePropertyItem> props;
                if (!designer.read_properties(app, uidx, props)) return;
                all_raw.push_back(std::move(props));
            }
        }
        std::vector<std::vector<fne_codec::MultiPropInput>> all_in;
        all_in.reserve(all_raw.size());
        for (const auto& props : all_raw) {
            std::vector<fne_codec::MultiPropInput> in_row;
            in_row.reserve(props.size());
            for (const auto& p : props) {
                in_row.push_back(fne_codec::MultiPropInput{
                    p.index, p.kind, p.name, p.value_utf8, p.color_argb, p.is_customize, p.is_readonly
                });
            }
            all_in.push_back(std::move(in_row));
        }
        const auto common = fne_codec::intersect_multi_unit_properties(multi_units, all_in);
        app.live_props.reserve(common.size());
        app.live_prop_bindings.reserve(common.size());
        for (const auto& row : common) {
            FnePropertyItem disp = all_raw.front()[row.primary_prop_pos];
            // 仅当全部选中组件均为只读时才将公共行置只读
            disp.is_readonly = !row.any_editable;
            if (row.mixed) {
                disp.extra_utf8.clear();
            }
            PropGridRowBinding bind{};
            bind.item = disp;
            bind.mixed = row.mixed;
            bind.targets = row.targets;
            app.live_props.push_back(disp);
            app.live_prop_bindings.push_back(std::move(bind));
        }
    } else {
        std::vector<FnePropertyItem> props;
        if (!designer.read_properties(app, unit_index, props)) {
            algui_prop_grid_clear(app.prop_grid);
            return;
        }
        app.live_props.reserve(props.size());
        app.live_prop_bindings.reserve(props.size());
        for (auto& p : props) {
            PropGridRowBinding bind{};
            bind.item = p;
            bind.mixed = false;
            bind.targets.emplace_back(unit_index, p.index);
            app.live_props.push_back(std::move(p));
            app.live_prop_bindings.push_back(std::move(bind));
        }
    }

    namespace abi = edk::abi;
    algui_prop_grid_clear(app.prop_grid);
    for (const auto& bind : app.live_prop_bindings) {
        const auto& p = bind.item;
        algui_prop_row_desc rd{};
        rd.struct_size = sizeof(rd);
        rd.name_utf8 = p.name.c_str();
        std::string val_disp = p.value_utf8;
        rd.description_utf8 = p.description.c_str();
        std::string opts_joined;
        bool editable_kind = EdkFneHost::is_property_kind_editable(p.kind) ||
                             EdkFneHost::is_property_kind_blob_editable(p.kind);

        switch (p.kind) {
            case abi::PropertyKind::Customize:
                rd.kind = ALGUI_PROP_ELLIPSIS;
                editable_kind = true;
                break;
            case abi::PropertyKind::Font:
            case abi::PropertyKind::Pic:
            case abi::PropertyKind::Icon:
            case abi::PropertyKind::Music:
            case abi::PropertyKind::ImageList:
                rd.kind = ALGUI_PROP_ELLIPSIS;
                editable_kind = true;
                if (bind.mixed) val_disp = "(多个值)";
                break;
            case abi::PropertyKind::FileName:
                rd.kind = ALGUI_PROP_TEXT_ELLIPSIS;
                editable_kind = true;
                if (bind.mixed) val_disp.clear();
                break;
            case abi::PropertyKind::Cursor:
                if (!p.choices.empty()) {
                    for (size_t i = 0; i < p.choices.size(); ++i) {
                        if (i) opts_joined.push_back('\n');
                        opts_joined += p.choices[i];
                    }
                    rd.kind = ALGUI_PROP_ENUM;
                    rd.options_utf8 = opts_joined.c_str();
                    if (bind.mixed) val_disp.clear();
                } else {
                    rd.kind = ALGUI_PROP_ELLIPSIS;
                    if (bind.mixed) val_disp = "(多个值)";
                }
                editable_kind = true;
                break;
            case abi::PropertyKind::Bool:
                rd.kind = ALGUI_PROP_BOOL;
                if (bind.mixed) val_disp.clear();
                break;
            case abi::PropertyKind::Int:
                rd.kind = ALGUI_PROP_INT;
                if (bind.mixed) val_disp.clear();
                break;
            case abi::PropertyKind::Double:
            case abi::PropertyKind::DateTime:
                rd.kind = ALGUI_PROP_TEXT;
                if (bind.mixed) val_disp.clear();
                break;
            case abi::PropertyKind::PickInt:
            case abi::PropertyKind::PickSpecInt:
            case abi::PropertyKind::PickText:
            case abi::PropertyKind::EditPickText:
                if (!p.choices.empty()) {
                    for (size_t i = 0; i < p.choices.size(); ++i) {
                        if (i) opts_joined.push_back('\n');
                        opts_joined += p.choices[i];
                    }
                    rd.kind = ALGUI_PROP_ENUM;
                    rd.options_utf8 = opts_joined.c_str();
                    if (bind.mixed) val_disp.clear();
                } else if (is_prop_multiline_text_ellipsis(p)) {
                    const bool has_multiline_or_long = !bind.mixed &&
                        (p.value_utf8.find('\n') != std::string::npos ||
                         p.value_utf8.find('\r') != std::string::npos ||
                         p.value_utf8.size() > 512u);
                    rd.kind = has_multiline_or_long ? ALGUI_PROP_ELLIPSIS : ALGUI_PROP_TEXT_ELLIPSIS;
                    val_disp = bind.mixed ? std::string{} : format_prop_single_line_preview(p.value_utf8, 256u);
                } else {
                    rd.kind = ALGUI_PROP_TEXT;
                    if (bind.mixed) val_disp.clear();
                }
                break;
            case abi::PropertyKind::Color:
            case abi::PropertyKind::ColorTrans:
            case abi::PropertyKind::ColorBack:
                rd.kind = ALGUI_PROP_COLOR;
                rd.color_argb = bind.mixed ? ALGUI_PROP_COLOR_UNSET : p.color_argb;
                if (bind.mixed) val_disp = "(多个值)";
                if (p.kind == abi::PropertyKind::ColorTrans) {
                    rd.flags |= ALGUI_PROP_FLAG_COLOR_ALLOW_DEFAULT | ALGUI_PROP_FLAG_COLOR_TRANSPARENT;
                } else if (p.kind == abi::PropertyKind::ColorBack) {
                    rd.flags |= ALGUI_PROP_FLAG_COLOR_ALLOW_DEFAULT;
                }
                break;
            case abi::PropertyKind::Text:
            case abi::PropertyKind::QueryText:
            case abi::PropertyKind::QuerySql:
                if (is_prop_multiline_text_ellipsis(p)) {
                    const bool has_multiline_or_long = !bind.mixed &&
                        (p.value_utf8.find('\n') != std::string::npos ||
                         p.value_utf8.find('\r') != std::string::npos ||
                         p.value_utf8.size() > 512u);
                    rd.kind = has_multiline_or_long ? ALGUI_PROP_ELLIPSIS : ALGUI_PROP_TEXT_ELLIPSIS;
                    val_disp = bind.mixed ? std::string{} : format_prop_single_line_preview(p.value_utf8, 256u);
                } else {
                    rd.kind = ALGUI_PROP_TEXT;
                    val_disp = bind.mixed ? std::string{} : format_prop_single_line_preview(p.value_utf8, 256u);
                }
                break;
            default:
                rd.kind = ALGUI_PROP_TEXT;
                if (bind.mixed) val_disp.clear();
                else val_disp = format_prop_single_line_preview(p.value_utf8, 256u);
                break;
        }

        rd.value_utf8 = val_disp.c_str();
        if (app.debug_readonly || p.is_readonly || !editable_kind) rd.flags |= ALGUI_PROP_FLAG_READ_ONLY;
        if (abi::HasFlag(p.state, abi::PropertyState::HasIndent)) rd.indent = 1;
        if (abi::HasFlag(p.state, abi::PropertyState::GroupLine)) rd.flags |= ALGUI_PROP_FLAG_GROUP_LINE;
        algui_prop_grid_add_row(app.prop_grid, &rd);
    }
    const bool same_target_refresh =
        (prev_unit_index == unit_index && prev_multi_mode == app.prop_grid_multi_mode &&
         (app.prop_grid_multi_mode || (!prev_unit_name.empty() && prev_unit_name == live[unit_index].name)));
    if (same_target_refresh) {
        int32_t restore_sel = -1;
        if (!prev_sel_name.empty()) {
            for (size_t i = 0; i < app.live_prop_bindings.size(); ++i) {
                if (app.live_prop_bindings[i].item.name == prev_sel_name) {
                    restore_sel = static_cast<int32_t>(i);
                    break;
                }
            }
        }
        if (restore_sel >= 0) {
            algui_prop_grid_set_selected(app.prop_grid, restore_sel);
        }
        if (prev_scroll_row > 0) {
            algui_prop_grid_set_scroll_row(app.prop_grid, prev_scroll_row);
        }
    }
    refresh_prop_event_combo(app);
}


void refresh_fne_property_grid_geometry(IdeApp& app) {
    if (!app.prop_grid || !app.fne_host.core_loaded() || app.live_prop_bindings.empty()) {
        populate_fne_property_grid(app, app.selected_live_unit);
        return;
    }
    const auto& live = active_designer(app).units(app);
    bool updated_any = false;
    for (size_t row = 0; row < app.live_prop_bindings.size(); ++row) {
        auto& bind = app.live_prop_bindings[row];
        const int32_t pidx = bind.item.index;
        if (pidx < 0 || pidx > 3 || bind.targets.empty()) continue;
        bool valid_all = true;
        bool mixed = false;
        int32_t first_val = 0;
        for (size_t ti = 0; ti < bind.targets.size(); ++ti) {
            const size_t uidx = bind.targets[ti].first;
            if (uidx >= live.size()) {
                valid_all = false;
                break;
            }
            const auto& u = live[uidx];
            const int32_t val = (pidx == 0) ? u.left
                              : (pidx == 1) ? u.top
                              : (pidx == 2) ? u.width
                                            : u.height;
            if (ti == 0) first_val = val;
            else if (val != first_val) mixed = true;
        }
        if (!valid_all) {
            populate_fne_property_grid(app, app.selected_live_unit);
            return;
        }
        bind.mixed = mixed;
        const std::string text = mixed ? std::string() : std::to_string(first_val);
        if (!mixed) {
            bind.item.value_utf8 = text;
            if (row < app.live_props.size()) app.live_props[row].value_utf8 = text;
        }
        algui_prop_grid_set_value(app.prop_grid, static_cast<int32_t>(row), text.c_str());
        updated_any = true;
    }
    if (!updated_any) {
        populate_fne_property_grid(app, app.selected_live_unit);
    }
}


CompIcon guess_extra_unit_icon(const std::string& name) {
    if (name.find("容器") != std::string::npos || name.find("画板") != std::string::npos) return CompIcon::Canvas;
    if (name.find("分组") != std::string::npos) return CompIcon::GroupBox;
    if (name.find("选择框") != std::string::npos || name.find("复选") != std::string::npos) return CompIcon::CheckBox;
    if (name.find("开关") != std::string::npos) return CompIcon::HScroll;
    if (name.find("单选") != std::string::npos) return CompIcon::Radio;
    if (name.find("组合") != std::string::npos) return CompIcon::ComboBox;
    if (name.find("数字") != std::string::npos) return CompIcon::VScroll;
    if (name.find("树") != std::string::npos) return CompIcon::LibCatFlow;
    if (name.find("工具条") != std::string::npos || name.find("菜单") != std::string::npos) return CompIcon::Button;
    if (name.find("状态条") != std::string::npos) return CompIcon::HScroll;
    if (name.find("停靠") != std::string::npos || name.find("工作区") != std::string::npos || name.find("选择夹") != std::string::npos) return CompIcon::Tab;
    if (name.find("表格") != std::string::npos) return CompIcon::CheckList;
    if (name.find("列表") != std::string::npos) return CompIcon::ListBox;
    if (name.find("标签") != std::string::npos || name.find("链接") != std::string::npos) return CompIcon::Label;
    if (name.find("按钮") != std::string::npos) return CompIcon::Button;
    if (name.find("编辑") != std::string::npos) return CompIcon::EditBox;
    if (name.find("进度") != std::string::npos) return CompIcon::Progress;
    if (name.find("滑块") != std::string::npos) return CompIcon::Slider;
    if (name.find("调节") != std::string::npos || name.find("滚动") != std::string::npos) return CompIcon::VScroll;
    if (name.find("对话框") != std::string::npos || name.find("打印") != std::string::npos) return CompIcon::FileBox;
    if (name.find("时钟") != std::string::npos) return CompIcon::LibCatTime;
    if (name.find("日") != std::string::npos || name.find("月") != std::string::npos) return CompIcon::DatePicker;
    if (name.find("数据") != std::string::npos || name.find("提供者") != std::string::npos) return CompIcon::LibDbCat;
    if (name.find("客户") != std::string::npos || name.find("服务") != std::string::npos || name.find("端口") != std::string::npos || name.find("数据报") != std::string::npos) return CompIcon::LibCatNet;
    if (name.find("媒体") != std::string::npos || name.find("影像") != std::string::npos) return CompIcon::Video;
    if (name.find("图") != std::string::npos || name.find("动画") != std::string::npos) return CompIcon::PictureBox;
    if (name.find("颜色") != std::string::npos) return CompIcon::ColorPicker;
    if (name.find("外形") != std::string::npos) return CompIcon::Shape;
    return CompIcon::Tab;
}


// ---- 窗体设计器核心联动：事件下拉框、双击生成事件、多选、删除、复制粘贴、微调与 14 键对齐 ----

alg_widget resolve_active_form_code_editor(IdeApp& app, bool activate_tab,
                                           int32_t* out_asm_idx,
                                           bool create_if_missing) {
    if (out_asm_idx) *out_asm_idx = -1;
    int32_t asm_idx = -1;
    const bool has_valid_form =
        app.project_doc.loaded && app.active_form_index >= 0 &&
        static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size();
    if (app.project_doc.loaded && !has_valid_form) return 0;
    if (has_valid_form) {
        const auto& raw = app.project_doc.raw;
        const auto index = core::assembly_index_for_form(raw, raw.resource.forms[app.active_form_index]);
        if (index != std::string::npos) asm_idx = static_cast<int32_t>(index);
        if (asm_idx < 0) {
            if (!create_if_missing || app.safe_view_only || app.debug_readonly) {
                return 0;
            }
            size_t created_idx = std::string::npos;
            bool created_now = false;
            if (!core::ensure_form_assembly(app.project_doc.raw,
                                            static_cast<size_t>(app.active_form_index),
                                            created_idx, &created_now)) {
                return 0;
            }
            asm_idx = static_cast<int32_t>(created_idx);
            if (created_now) {
                app.project_doc.dirty = true;
                if (created_idx == 0) {
                    (void)sync_code_main_tab_from_project(app);
                }
                populate_program_tree(app);
                if (created_idx < app.project_doc.raw.program.assemblies.size()) {
                    log_out(app, ALG_CONSOLE_INFO,
                            "已自动创建窗口程序集: " +
                                app.project_doc.raw.program.assemblies[created_idx].name);
                }
            }
        }
    }
    if (out_asm_idx) *out_asm_idx = asm_idx;
    const std::string want_key = (asm_idx > 0)
                                     ? ("code:asm:" + std::to_string(asm_idx))
                                     : std::string("code:main");
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind == DocTabInfo::Kind::Code &&
            (app.doc_list[i].key == want_key || (asm_idx >= 0 && app.doc_list[i].asm_index == asm_idx))) {
            if (asm_idx == 0 && app.has_loaded_project && app.doc_list[i].asm_index < 0) {
                (void)sync_code_main_tab_from_project(app);
            }
            if (activate_tab) reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
            return app.doc_list[i].editor;
        }
    }
    if (activate_tab) {
        if (asm_idx > 0) open_doc_by_key(app, want_key, asm_idx);
        else open_doc_by_key(app, "code:main");
        return app.active_code_editor();
    }
    if (has_valid_form && asm_idx >= 0) {
        // 对应窗口程序集尚未打开为文档页签时返回 0，交由 active_form_assembly_source_utf8 按真实程序集格式化
        return 0;
    }
    // 仅在无已加载工程的演示模式下回退到主编辑器
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.editor != 0) return d.editor;
    }
    return app.code_editor;
}


std::string active_form_assembly_source_utf8(IdeApp& app) {
    int32_t assembly = -1;
    if (alg_widget ed = resolve_active_form_code_editor(app, false, &assembly, false)) {
        return export_code_editor_source_utf8(ed);
    }
    if (assembly >= 0)
        return ec::core::format_assembly_source(app.project_doc.raw, assembly, &app.sdk_meta);
    return {};
}


void refresh_prop_event_combo(IdeApp& app) {
    auto& designer = active_designer(app);
    const bool portable = (designer.kind() == DesignerKind::Universal);
    if (portable) universal::refresh_source(app);
    if (!app.prop_event) return;
    if (designer.kind() == DesignerKind::MobileNative) {
        app.prop_event_syncing = true;
        app.prop_event_labels.clear();
        app.prop_event_options.clear();
        alg_widget_set_style_number(app.prop_event, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        app.prop_event_labels.push_back("双击画布控件跳转 .win.ez 事件");
        const alg_item_model m = make_string_vec_model(&app.prop_event_labels);
        algui_combo_box_set_model(app.prop_event, &m);
        algui_combo_box_set_selected(app.prop_event, 0);
        app.prop_event_syncing = false;
        return;
    }
    app.prop_event_syncing = true;
    app.prop_event_labels.clear();
    app.prop_event_options.clear();
    if (is_project_windowless(app)) {
        alg_widget_set_style_number(app.prop_event, "combo-event-badges", 0.0f, ALG_STYLE_ANY_STATE);
        app.prop_event_labels.push_back(app.empty_workspace ? "(未打开工程)" : "(当前工程无窗口组件)");
        const alg_item_model m = make_string_vec_model(&app.prop_event_labels);
        algui_combo_box_set_model(app.prop_event, &m);
        algui_combo_box_set_selected(app.prop_event, 0);
        app.prop_event_syncing = false;
        return;
    }
    alg_widget_set_style_number(app.prop_event, "combo-event-badges", 1.0f, ALG_STYLE_ANY_STATE);
    if (app.prop_grid_multi_mode) {
        app.prop_event_labels.push_back("多选状态（请单选组件编辑事件）");
        const alg_item_model m = make_string_vec_model(&app.prop_event_labels);
        algui_combo_box_set_model(app.prop_event, &m);
        algui_combo_box_set_selected(app.prop_event, 0);
        app.prop_event_syncing = false;
        return;
    }
    const auto& units = designer.units(app);
    size_t handled_count = 0;
    if ((portable || app.fne_host.core_loaded()) && app.selected_live_unit < units.size()) {
        app.prop_event_options = designer.unit_events(app, app.selected_live_unit);
        for (const auto& ev : app.prop_event_options) {
            if (!ev.is_separator && ev.handled) ++handled_count;
        }
    }
    if (handled_count > 0) {
        app.prop_event_labels.push_back(
            "选择加入事件 (已存在 " + std::to_string(handled_count) + ")");
    } else {
        app.prop_event_labels.push_back("选择加入事件处理子程序...");
    }
    for (const auto& ev : app.prop_event_options) {
        if (ev.is_separator) {
            app.prop_event_labels.push_back(ev.name);
        } else {
            app.prop_event_labels.push_back((ev.handled ? "√ " : "   ") + ev.name);
        }
    }
    const alg_item_model m = make_string_vec_model(&app.prop_event_labels);
    algui_combo_box_set_model(app.prop_event, &m);
    algui_combo_box_set_selected(app.prop_event, 0);
    app.prop_event_syncing = false;
}


void select_designer_units(IdeApp& app, std::vector<size_t> units, size_t fallback_primary) {
    auto& designer = active_designer(app);
    const auto& live = designer.units(app);
    std::vector<size_t> clean;
    clean.reserve(units.size());
    for (size_t idx : units) {
        if (idx > 0 && idx < live.size() && std::find(clean.begin(), clean.end(), idx) == clean.end()) {
            clean.push_back(idx);
        }
    }
    app.selected_live_units = std::move(clean);
    const size_t primary = !app.selected_live_units.empty()
        ? app.selected_live_units.front()
        : (fallback_primary < live.size() ? fallback_primary : 0u);
    refresh_prop_target_combo(app, primary);
    if (primary < live.size()) {
        show_unit_type_hint(app, live[primary].data_type, live[primary].type_name);
    }
    if (is_active_tab_form(app)) refresh_locate_toolbar(app);
    if (designer.kind() == DesignerKind::Universal) universal::highlight_selected_in_source(app);
    sync_toolbar_state(app);
    sync_statusbar_context_only(app);
    if (auto canvas = active_designer_canvas(app)) alg_widget_invalidate(canvas);
}


int32_t find_sub_first_body_row(alg_widget ed, int32_t sub_row) {
    if (!ed || sub_row < 0) return -1;
    const int32_t rows = algui_code_editor_row_count(ed);
    for (int32_t k = sub_row + 1; k < rows; ++k) {
        const int32_t kind = algui_code_editor_row_decl_kind(ed, k);
        if (kind == ALGUI_CODE_DECL_PARAM || kind == ALGUI_CODE_DECL_LOCAL) continue;
        if (kind == ALGUI_CODE_DECL_NONE) return k;
        break;
    }
    return -1;
}


bool focus_or_append_event_handler(IdeApp& app, const std::string& handler_name, const std::string& decl_block) {
    if (handler_name.empty()) return false;
    int32_t asm_idx = -1;
    alg_widget ed = resolve_active_form_code_editor(app, /*activate_tab=*/true, &asm_idx,
                                                    /*create_if_missing=*/!decl_block.empty());
    if (!ed) return false;

    auto focus_handler_body = [&](int32_t sub_row) {
        int32_t body_r = find_sub_first_body_row(ed, sub_row);
        if (body_r < 0 && !app.debug_readonly) {
            // 若旧子程序缺少可编辑代码行，自动在其参数/局部变量后补一行空白语句
            algui_code_editor_focus_cell(ed, sub_row, 0, 0);
            (void)algui_code_editor_exec_action(ed, ALGUI_CODE_ACT_INSERT_LINE_BELOW, 0);
            body_r = find_sub_first_body_row(ed, sub_row);
        }
        const int32_t focus_r = (body_r >= 0) ? body_r : sub_row;
        algui_code_editor_scroll_to_row(ed, sub_row);
        if (focus_r != sub_row) algui_code_editor_scroll_to_row(ed, focus_r);
        algui_code_editor_focus_cell(ed, focus_r, 0, 1);
    };

    // 1) 若已存在该事件处理子程序，直接滚动并定位到函数体首行进入可输入状态（不重复创建）
    const int32_t rows = algui_code_editor_row_count(ed);
    for (int32_t r = 0; r < rows; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_SUB) continue;
        const char* cname = algui_code_editor_cell_text(ed, r, 0);
        if (cname && handler_name == cname) {
            focus_handler_body(r);
            refresh_locate_toolbar(app);
            refresh_prop_event_combo(app);
            sync_status_and_title(app, ("已转到事件子程序: " + handler_name).c_str());
            return true;
        }
    }

    // 2) 不存在则追加新事件处理子程序，并直接落光标到函数体首行可编辑状态
    if (decl_block.empty() || app.debug_readonly) return false;
    if (!append_decl_row_in_editor(app, ed, decl_block, ALGUI_CODE_DECL_SUB, /*start_edit_name=*/false)) {
        return false;
    }
    const int32_t new_rows = algui_code_editor_row_count(ed);
    for (int32_t r = new_rows - 1; r >= 0; --r) {
        if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) {
            const char* cname = algui_code_editor_cell_text(ed, r, 0);
            if (cname && handler_name == cname) {
                focus_handler_body(r);
                break;
            }
        }
    }
    refresh_locate_toolbar(app);
    refresh_prop_event_combo(app);
    log_out(app, ALG_CONSOLE_INFO, "已生成事件处理子程序: " + handler_name);
    sync_status_and_title(app, ("已生成事件子程序: " + handler_name).c_str());
    return true;
}


bool open_or_create_unit_event(IdeApp& app, size_t unit_index, const core::UnitEventOption& ev) {
    if (ev.is_separator || ev.name.empty()) return false;
    auto& designer = active_designer(app);
    const auto& units = designer.units(app);
    const bool portable = (designer.kind() == DesignerKind::Universal);
    if ((!portable && !app.fne_host.core_loaded()) || unit_index >= units.size()) return false;
    if (portable && app.universal.source_dirty) {
        sync_status_and_title(app, "请先应用或重置源码面板中的修改");
        return false;
    }
    const auto& unit = units[unit_index];
    const auto name = core::event_handler_name(unit.name, ev.name);
    auto source = core::build_event_handler_sub_source(unit.name, ev, app.sdk_meta);
    if (portable && unit_index == 0 && ev.return_type == edk::abi::sdt_bool) source += "返回 (真)\n";
    return focus_or_append_event_handler(app, name, source);
}


bool open_default_unit_event(IdeApp& app, size_t unit_index) {
    auto& designer = active_designer(app);
    const auto& units = designer.units(app);
    if (unit_index >= units.size()) return false;
    const bool portable = (designer.kind() == DesignerKind::Universal);
    if (portable && unit_index == 0) {
        const auto options = designer.unit_events(app, 0);
        return !options.empty() && open_or_create_unit_event(app, 0, options.front());
    }
    if (!portable && !app.fne_host.core_loaded()) return false;
    const auto& u = units[unit_index];
    core::UnitEventOption ev;
    if (!core::find_default_unit_event(app.sdk_meta, u.data_type, u.name, ev)) {
        return false;
    }
    return open_or_create_unit_event(app, unit_index, ev);
}


bool open_or_create_menu_click_event(IdeApp& app, const std::string& menu_name) {
    if (menu_name.empty()) return false;
    core::UnitEventOption ev;
    ev.name = "被选择";
    const std::string hname = core::event_handler_name(menu_name, ev.name);
    const std::string block = core::build_event_handler_sub_source(menu_name, ev, app.sdk_meta);
    return focus_or_append_event_handler(app, hname, block);
}


std::vector<size_t> current_designer_child_selection(const IdeApp& app) {
    const auto& units = active_designer(app).units(app);
    std::vector<size_t> sel;
    for (size_t idx : app.selected_live_units) {
        if (idx > 0 && idx < units.size() && std::find(sel.begin(), sel.end(), idx) == sel.end()) {
            sel.push_back(idx);
        }
    }
    if (sel.empty() && app.selected_live_unit > 0 && app.selected_live_unit < units.size()) {
        sel.push_back(app.selected_live_unit);
    }
    return sel;
}


bool delete_selected_designer_units(IdeApp& app) {
    return active_designer(app).erase_selected(app);
}


bool copy_selected_designer_units(IdeApp& app, bool cut) {
    return active_designer(app).copy_selected(app, cut);
}


bool paste_designer_units(IdeApp& app) {
    return active_designer(app).paste(app);
}


void set_selected_units_locked(IdeApp& app, bool lock_state) {
    if (app.debug_readonly) return;
    const auto sel = current_designer_child_selection(app);
    const auto& units = active_designer(app).units(app);
    if (sel.empty()) return;
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, lock_state ? "锁定组件" : "解除锁定", before_st);
    size_t changed = 0;
    for (size_t idx : sel) {
        if (idx == 0 || idx >= units.size()) continue;
        const uint32_t uid = units[idx].id;
        if (lock_state) {
            if (app.locked_unit_ids.insert(uid).second) ++changed;
        } else {
            if (app.locked_unit_ids.erase(uid) > 0) ++changed;
        }
    }
    if (changed > 0) {
        if (has_before) push_captured_designer_undo(app, std::move(before_st));
        mark_active_form_tab_unsaved(app);
    }
    sync_toolbar_state(app);
    if (alg_widget c = active_designer_canvas(app)) alg_widget_invalidate(c);
    sync_status_and_title(app, lock_state ? "已锁定选中的组件（空心手柄，不可拖动/改尺寸）"
                                          : "已解除选中组件的锁定状态");
}


bool nudge_selected_designer_units(IdeApp& app, int32_t dx, int32_t dy, bool resize_mode) {
    if (app.debug_readonly) return false;
    const auto sel = current_designer_child_selection(app);
    if (sel.empty()) return false;
    auto& designer = active_designer(app);
    const auto units = designer.units(app);
    std::vector<IDesignerProvider::UnitMoveReq> batch;
    batch.reserve(sel.size());
    std::vector<uint32_t> moved_ids;
    moved_ids.reserve(sel.size());
    for (size_t idx : sel) {
        if (idx == 0 || idx >= units.size() || is_designer_unit_locked(app, idx)) continue;
        if (!resize_mode && unit_has_ancestor_in_selection(units, idx, sel)) continue;
        const auto& u = units[idx];
        int32_t nl = u.left, nt = u.top, nw = u.width, nh = u.height;
        if (resize_mode) {
            nw = std::max<int32_t>(12, nw + dx);
            nh = std::max<int32_t>(12, nh + dy);
        } else {
            nl = std::max<int32_t>(0, nl + dx);
            nt = std::max<int32_t>(0, nt + dy);
        }
        if (nl == u.left && nt == u.top && nw == u.width && nh == u.height) continue;
        batch.push_back(IDesignerProvider::UnitMoveReq{idx, nl, nt, nw, nh});
        moved_ids.push_back(u.id);
    }
    if (batch.empty()) return false;

    // 连续按住方向键微调（450ms 内同一批组件与模式）合并为单条撤销记录，避免每次按键都触发整窗体 72+ 控件 ExportSnapshot IPC
    static uint32_t s_last_nudge_form = 0;
    static bool s_last_nudge_resize = false;
    static std::vector<uint32_t> s_last_nudge_ids;
    static std::chrono::steady_clock::time_point s_last_nudge_at{};
    const uint32_t cur_fid = active_designer_form_id(app);
    const auto now = std::chrono::steady_clock::now();
    bool can_coalesce_undo = false;
    if (cur_fid != 0u && cur_fid == s_last_nudge_form && resize_mode == s_last_nudge_resize &&
        moved_ids == s_last_nudge_ids && s_last_nudge_at.time_since_epoch().count() != 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - s_last_nudge_at).count() <= 450) {
        if (auto it = app.designer_undo.find(cur_fid); it != app.designer_undo.end() && it->second.can_undo()) {
            can_coalesce_undo = true;
        }
    }

    core::DesignerFormState before_st;
    const bool has_before = !can_coalesce_undo &&
        capture_current_designer_state(app, resize_mode ? "调整组件尺寸" : "移动组件", before_st);
    const bool changed = designer.move_units_batch(app, batch);
    if (changed) {
        if (has_before) push_captured_designer_undo(app, std::move(before_st));
        s_last_nudge_form = cur_fid;
        s_last_nudge_resize = resize_mode;
        s_last_nudge_ids = std::move(moved_ids);
        s_last_nudge_at = now;
        mark_active_form_tab_unsaved(app);
        refresh_designer_frame(app);
        refresh_fne_property_grid_geometry(app);
        sync_status_and_title(app);
    }
    return changed;
}


bool apply_designer_alignment(IdeApp& app, core::DesignerAlignOp op) {
    if (app.debug_readonly) return false;
    const auto raw_sel = current_designer_child_selection(app);
    std::vector<size_t> sel;
    for (size_t idx : raw_sel) {
        if (!is_designer_unit_locked(app, idx)) sel.push_back(idx);
    }
    if (sel.empty()) {
        sync_status_and_title(app, raw_sel.empty() ? "请先在设计窗中选中至少一个子组件"
                                                   : "所选组件已锁定，无法对齐布局");
        return false;
    }
    auto& designer = active_designer(app);
    const auto units = designer.units(app);
    std::vector<core::DesignerRect> rects;
    rects.reserve(units.size());
    for (const auto& u : units) rects.push_back({u.left, u.top, u.width, u.height});

    const DesignerClientSize cli = designer.client_size(app);
    const int32_t client_w = (cli.width > 0) ? cli.width : std::max<int32_t>(60, app.form_w - 16);
    const int32_t client_h = (cli.height > 0) ? cli.height : std::max<int32_t>(40, app.form_h - 39);
    if (!core::compute_designer_alignment(op, client_w, client_h, rects, sel, 8, 8)) {
        sync_status_and_title(app, sel.size() < 2 ? "该对齐/等尺寸操作需要同时选中 2 个以上组件（Ctrl+点选或框选）"
                                                  : "当前组件已对齐，无需调整");
        return false;
    }
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, "对齐布局", before_st);
    std::vector<IDesignerProvider::UnitMoveReq> batch;
    batch.reserve(sel.size());
    for (size_t idx : sel) {
        if (idx == 0 || idx >= rects.size()) continue;
        const auto& r = rects[idx];
        batch.push_back(IDesignerProvider::UnitMoveReq{idx, r.left, r.top, r.width, r.height});
    }
    const bool any = designer.move_units_batch(app, batch);
    if (any) {
        if (has_before) push_captured_designer_undo(app, std::move(before_st));
        mark_active_form_tab_unsaved(app);
        refresh_designer_frame(app);
        refresh_fne_property_grid_geometry(app);
        sync_status_and_title(app, ("已对选中的 " + std::to_string(sel.size()) + " 个组件执行布局对齐").c_str());
    }
    return any;
}


bool reorder_selected_designer_units_zorder(IdeApp& app, bool bring_to_front) {
    if (app.debug_readonly || app.safe_view_only) return false;
    auto& designer = active_designer(app);
    if (!designer.is_ready(app) || !designer.is_editable(app)) return false;
    const auto raw_sel = current_designer_child_selection(app);
    std::vector<size_t> sel;
    sel.reserve(raw_sel.size());
    for (size_t idx : raw_sel) {
        if (!is_designer_unit_locked(app, idx)) sel.push_back(idx);
    }
    if (sel.empty()) {
        sync_status_and_title(app, raw_sel.empty() ? "请先在设计窗中选中至少一个子组件"
                                                   : "所选组件已锁定，无法调整层次");
        return false;
    }
    const char* action_label = bring_to_front ? "移到最顶层" : "移到最底层";
    core::DesignerFormState before_st;
    const bool has_before = capture_current_designer_state(app, action_label, before_st);
    if (!designer.set_units_zorder(app, sel, bring_to_front)) {
        return false;
    }
    if (has_before) push_captured_designer_undo(app, std::move(before_st));
    mark_active_form_tab_unsaved(app);
    if (designer.kind() == DesignerKind::Win32) {
        refresh_designer_frame(app);
    }
    if (alg_widget c = active_designer_canvas(app)) alg_widget_invalidate(c);
    sync_status_and_title(app, bring_to_front ? "已将选中的组件移到最顶层"
                                              : "已将选中的组件移到最底层");
    return true;
}


// 编辑命令只作用于当前可见页。
const DocTabInfo* current_editor_tab(const IdeApp& app) {
    if (app.empty_workspace || !app.doc_tabs) return nullptr;
    const int i = algui_tab_selected(app.doc_tabs);
    if (i < 0 || static_cast<size_t>(i) >= app.doc_list.size() || is_doc_tab_hidden(app, i)) return nullptr;
    const auto& tab = app.doc_list[static_cast<size_t>(i)];
    return tab.kind == DocTabInfo::Kind::Code && tab.editor ? &tab : nullptr;
}

void edit_clipboard_copy(IdeApp& app) {
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            (void)algui_edit_box_copy(focused);
            return;
        }
        if (focused != 0 && focused == app.prop_grid) {
            (void)copy_prop_grid_row_value(app, algui_prop_grid_selected(app.prop_grid));
            return;
        }
    }
    const auto* tab = current_editor_tab(app);
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) { (void)copy_selected_designer_units(app, false); return; }
    const alg_widget ce = tab->editor;
    if (algui_code_editor_copy_selection(ce)) {
        const int32_t nsel = algui_code_editor_selected_row_count(ce);
        if (nsel > 0) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "已复制选中的 %d 行代码到剪贴板", nsel);
            sync_status_and_title(app, buf);
        } else {
            sync_status_and_title(app, "已复制代码文本到剪贴板");
        }
    }
}


void edit_clipboard_cut(IdeApp& app) {
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            (void)algui_edit_box_cut(focused);
            return;
        }
    }
    if (app.debug_readonly || app.safe_view_only) return;
    const auto* tab = current_editor_tab(app);
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) { (void)copy_selected_designer_units(app, true); return; }
    const alg_widget ce = tab->editor;
    const int32_t nsel = algui_code_editor_selected_row_count(ce);
    if (algui_code_editor_cut_selection(ce)) {
        mark_code_editor_unsaved(app, ce);
        if (nsel > 0) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "已剪切选中的 %d 行代码", nsel);
            sync_status_and_title(app, buf);
        } else {
            sync_status_and_title(app, "已剪切代码文本");
        }
    }
}


void edit_clipboard_paste(IdeApp& app) {
    const auto* tab = current_editor_tab(app);
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            bool in_code_editor = false;
            if (tab && tab->editor) {
                for (alg_widget cur = focused; cur != 0; cur = alg_widget_parent(cur)) {
                    if (cur == tab->editor) {
                        in_code_editor = true;
                        break;
                    }
                }
            }
            if (!in_code_editor) {
                (void)algui_edit_box_paste(focused);
                return;
            }
        }
    }
    if (app.debug_readonly || app.safe_view_only) return;
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) { (void)paste_designer_units(app); return; }
    const alg_widget ce = tab->editor;
    if (try_smart_paste_in_editor(app, ce)) return;
    if (algui_code_editor_paste_selection(ce)) {
        mark_code_editor_unsaved(app, ce);
        sync_status_and_title(app, "已粘贴剪贴板代码");
    }
}


void edit_select_all(IdeApp& app) {
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            (void)algui_edit_box_select_all(focused);
            return;
        }
    }
    const auto* tab = current_editor_tab(app);
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) {
        const auto& live = active_designer(app).units(app);
        std::vector<size_t> all_kids;
        for (size_t i = 1; i < live.size(); ++i) {
            if (live[i].design_visible) all_kids.push_back(i);
        }
        if (!all_kids.empty()) {
            select_designer_units(app, std::move(all_kids), 1);
            sync_status_and_title(app, ("已全选设计窗中的 " + std::to_string(app.selected_live_units.size()) + " 个组件").c_str());
        }
        return;
    }
    const alg_widget ce = tab->editor;
    algui_code_editor_select_all(ce);
    const int32_t nsel = algui_code_editor_selected_row_count(ce);
    char buf[96];
    std::snprintf(buf, sizeof(buf), "已全选当前代码页（共 %d 行）", nsel);
    sync_status_and_title(app, buf);
}


void edit_delete_selection(IdeApp& app) {
    if (app.window) {
        alg_widget focused = alg_window_focused_widget(app.window);
        if (focused != 0 && alg_widget_kind_of(focused) == ALG_WIDGET_EDIT_BOX) {
            (void)algui_edit_box_delete(focused);
            return;
        }
    }
    if (app.debug_readonly || app.safe_view_only) return;
    const auto* tab = current_editor_tab(app);
    if (!tab && !is_active_tab_form(app)) return;
    if (!tab) { (void)delete_selected_designer_units(app); return; }
    const alg_widget ce = tab->editor;
    if (algui_code_editor_delete_selection(ce)) {
        mark_code_editor_unsaved(app, ce);
        sync_status_and_title(app, "已删除选中的代码行");
    }
}


} // namespace easycore_ide
