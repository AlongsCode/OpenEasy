#include "ide_designer_provider.hpp"
#include "ide_designer_internal.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace easycore_ide {

bool is_nonvisual_unit_type(const IdeApp& app, uint32_t data_type) {
    if (data_type == 0u) return false;
    if (app.fne_host.is_unit_type_function_provider(data_type)) return true;
    if (const auto* tm = app.sdk_meta.find_type_by_id(data_type)) {
        const auto dstate = static_cast<edk::abi::DataTypeState>(tm->state);
        if (edk::abi::HasFlag(dstate, edk::abi::DataTypeState::FunctionProvider)) return true;
    }
    return false;
}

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
    out.armed_nonvisual = (!is_debug_readonly(app) && !app.armed_tool_name.empty() &&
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

DesignerTrayLayout compute_designer_tray_layout_cached(alg_widget self, const IdeApp& app,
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
    const bool armed_nv = (!is_debug_readonly(app) && !app.armed_tool_name.empty() &&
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

void paint_designer_tray(alg_widget self, const IdeApp& app, const DesignerCanvasState* st,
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

} // namespace easycore_ide
