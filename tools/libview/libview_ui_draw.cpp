#include "libview_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace libview::ui {

namespace {

constexpr float kHeaderH    = 54.0f;
constexpr float kTreePaneW  = 274.0f;
constexpr float kTreeRowH   = 33.0f;
constexpr float kDrawerW    = 312.0f;
constexpr float kDrawerRowH = 52.0f;

void draw_slim_scrollbar(alg_canvas* cv, float track_x, float track_y, float track_h,
                         float scroll_y, float max_scroll, const Palette& p) {
    if (max_scroll <= 2.0f || track_h < 30.0f) return;
    const float view_ratio = clampf(track_h / (track_h + max_scroll), 0.08f, 1.0f);
    const float thumb_h = std::max(30.0f, track_h * view_ratio);
    const float pos_ratio = clampf(scroll_y / max_scroll, 0.0f, 1.0f);
    const alg_rect thumb{track_x, track_y + (track_h - thumb_h) * pos_ratio, 4.0f, thumb_h};
    alg_canvas_fill_round_rect(cv, &thumb, 2.0f, with_alpha(p.text_muted, p.dark ? 0.38f : 0.30f));
}

alg_color badge_fill(alg_color base, bool dark) {
    return with_alpha(base, dark ? 0.16f : 0.10f);
}

alg_color badge_border(alg_color base, bool dark) {
    return with_alpha(base, dark ? 0.34f : 0.24f);
}

alg_color badge_fg(alg_color base, bool dark) {
    return dark ? lerp_color(base, rgba(255, 255, 255), 0.24f)
                : lerp_color(base, rgba(15, 23, 42), 0.20f);
}

alg_color accent_for_tag(uint8_t tag, const Palette& p) {
    switch (tag) {
        case 1: return p.emerald;
        case 2: return p.accent_2;
        case 3: return p.amber;
        case 4: return p.accent_violet;
        case 5: return p.rose;
        default: return p.accent;
    }
}

int icon_for_node(TreeNodeKind k) {
    switch (k) {
        case TreeNodeKind::LibInfo:
        case TreeNodeKind::EcInfo:
        case TreeNodeKind::BinOverview:        return 0;
        case TreeNodeKind::LibCmdGroup:
        case TreeNodeKind::LibCmdCategory:
        case TreeNodeKind::EcSubGroup:
        case TreeNodeKind::EcAssemblyBranch:   return 1;
        case TreeNodeKind::LibCmdItem:
        case TreeNodeKind::EcSubItem:          return 2;
        case TreeNodeKind::LibTypeGroup:
        case TreeNodeKind::LibTypeItem:
        case TreeNodeKind::EcClassGroup:
        case TreeNodeKind::EcTypeItem:         return 3;
        case TreeNodeKind::EcDatatypeGroup:    return 4;
        case TreeNodeKind::LibConstGroup:
        case TreeNodeKind::LibConstItem:
        case TreeNodeKind::EcConstGroup:
        case TreeNodeKind::EcGlobalGroup:
        case TreeNodeKind::EcResourceGroup:
        case TreeNodeKind::EcConstItem:        return 5;
        case TreeNodeKind::LibDepsGroup:
        case TreeNodeKind::LibBinaryBranch:
        case TreeNodeKind::LibBinaryImportLib:
        case TreeNodeKind::EcDepsOverview:
        case TreeNodeKind::EcDllGroup:
        case TreeNodeKind::EcDllLibBranch:
        case TreeNodeKind::BinImportLib:       return 6;
        case TreeNodeKind::LibBinaryExports:
        case TreeNodeKind::BinExports:
        case TreeNodeKind::LibExtJson:
        case TreeNodeKind::EcSectionsJson:
        default:                               return 7;
    }
}

void draw_os_pills_row(alg_canvas* cv, alg_widget owner, float x, float y, float max_x,
                       edk::platform::os_mask_t mask, const Palette& p, bool on_dark_surface = true) {
    struct OsDef { edk::platform::ExtOs os; const char* label; alg_color col; };
    const OsDef defs[] = {
        {edk::platform::ExtOs::Windows,   "Windows",   p.accent},
        {edk::platform::ExtOs::Linux,     "Linux",     p.emerald},
        {edk::platform::ExtOs::Unix,      "Unix",      p.accent_2},
        {edk::platform::ExtOs::Android,   "Android",   p.amber},
        {edk::platform::ExtOs::HarmonyOS, "HarmonyOS", p.accent_violet},
        {edk::platform::ExtOs::iOS,       "iOS",       p.rose},
        {edk::platform::ExtOs::macOS,     "macOS",     rgba(0xB8, 0x52, 0x8A)},
    };
    float cx = x;
    for (const auto& d : defs) {
        if (!edk::platform::HasOs(mask, d.os)) continue;
        const float w = draw_pill_badge(
            cv, owner, cx, y, 22.0f, d.label,
            badge_fill(d.col, on_dark_surface), badge_fg(d.col, on_dark_surface),
            badge_border(d.col, on_dark_surface), 10.8f, 8.0f);
        cx += w + 6.0f;
        if (cx > max_x - 42.0f) break;
    }
}

float draw_action_button(alg_canvas* cv, alg_widget owner, float x, float y, float h,
                         const char* label, int icon_kind, int32_t hit_id,
                         std::string payload, int32_t hover_hit_id,
                         std::vector<HitButton>& hits, const Palette& p,
                         bool primary = false, alg_color tint = rgba(0, 0, 0, 0),
                         float font_pt = 11.8f) {
    const float text_w = std::ceil(estimate_utf8_text_width(label ? label : "", font_pt));
    const float icon_pad = (icon_kind >= 0) ? 18.0f : 0.0f;
    const float w = std::max(66.0f, text_w + icon_pad + 22.0f);
    const alg_rect r{x, y, w, h};
    hits.push_back(HitButton{r, hit_id, std::move(payload)});
    const bool hov = (hover_hit_id == hit_id);

    const alg_color ac = (tint.a > 0) ? tint : p.accent;
    if (primary) {
        alg_canvas_fill_round_rect(cv, &r, 8.0f,
                                   hov ? lerp_color(ac, rgba(255, 255, 255), 0.12f) : ac);
        const alg_color fg = rgba(255, 255, 255);
        if (icon_kind == 0)      draw_copy_icon(cv, r.x + 14.0f, r.y + h * 0.5f, 11.5f, fg);
        else if (icon_kind == 1) draw_back_arrow_icon(cv, r.x + 14.0f, r.y + h * 0.5f, 11.5f, fg);
        else if (icon_kind == 2) draw_export_icon(cv, r.x + 14.0f, r.y + h * 0.5f, 11.5f, fg);
        const alg_rect tr{r.x + (icon_kind >= 0 ? 22.0f : 6.0f), r.y,
                          r.w - (icon_kind >= 0 ? 28.0f : 12.0f), h};
        alg_canvas_draw_text_sized(cv, owner, label, &tr, fg, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, font_pt);
    } else {
        const alg_color bg = (tint.a > 0)
                                 ? with_alpha(ac, hov ? (p.dark ? 0.24f : 0.16f) : (p.dark ? 0.14f : 0.09f))
                                 : (hov ? p.card_hover : p.surface);
        const alg_color bd = (tint.a > 0)
                                 ? badge_border(ac, p.dark)
                                 : (hov ? p.card_border_hover : p.card_border);
        const alg_color fg = (tint.a > 0) ? badge_fg(ac, p.dark) : p.text;
        alg_canvas_fill_round_rect(cv, &r, 8.0f, bg);
        alg_canvas_stroke_round_rect(cv, &r, 8.0f, bd, 1.0f);
        if (icon_kind == 0)      draw_copy_icon(cv, r.x + 14.0f, r.y + h * 0.5f, 11.5f, fg);
        else if (icon_kind == 1) draw_back_arrow_icon(cv, r.x + 14.0f, r.y + h * 0.5f, 11.5f, fg);
        else if (icon_kind == 2) draw_export_icon(cv, r.x + 14.0f, r.y + h * 0.5f, 11.5f, fg);
        const alg_rect tr{r.x + (icon_kind >= 0 ? 22.0f : 6.0f), r.y,
                          r.w - (icon_kind >= 0 ? 28.0f : 12.0f), h};
        alg_canvas_draw_text_sized(cv, owner, label, &tr, fg, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, font_pt);
    }
    return w;
}

// Clean 2-column key-value info card renderer (comfortable 32px rows, 11.8pt/12.2pt typography)
float draw_kv_grid_card(alg_canvas* cv, alg_widget owner, float x, float y, float w,
                        const char* title,
                        const std::vector<std::pair<std::string, std::string>>& rows,
                        const Palette& p) {
    if (rows.empty()) return 0.0f;
    const int cols = (w >= 620.0f && rows.size() >= 4) ? 2 : 1;
    const int num_lines = (static_cast<int>(rows.size()) + cols - 1) / cols;
    const float row_h = 32.0f;
    const float card_h = 44.0f + static_cast<float>(num_lines) * row_h + 10.0f;

    const alg_rect card{x, y, w, card_h};
    draw_elevated_card(cv, card, 12.0f, p);

    const alg_rect hdr{x + 16.0f, y + 11.0f, w - 32.0f, 20.0f};
    alg_canvas_draw_text_sized(cv, owner, title, &hdr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.2f);
    const alg_rect sep{x + 16.0f, y + 37.0f, w - 32.0f, 1.0f};
    alg_canvas_fill_rect(cv, &sep, p.hairline);

    const float col_w = (w - 32.0f - (cols == 2 ? 22.0f : 0.0f)) / static_cast<float>(cols);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const int r = static_cast<int>(i) / cols;
        const int c = static_cast<int>(i) % cols;
        const float rx = x + 16.0f + static_cast<float>(c) * (col_w + 22.0f);
        const float ry = y + 43.0f + static_cast<float>(r) * row_h;

        const alg_rect kr{rx, ry, 96.0f, row_h};
        alg_canvas_push_clip_rect(cv, &kr);
        alg_canvas_draw_text_sized(cv, owner, rows[i].first.c_str(), &kr, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);

        const alg_rect vr{rx + 102.0f, ry, std::max(44.0f, col_w - 102.0f), row_h};
        alg_canvas_push_clip_rect(cv, &vr);
        alg_canvas_draw_text_sized(cv, owner, rows[i].second.c_str(), &vr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.2f);
        alg_canvas_pop_clip(cv);

        if (r + 1 < num_lines) {
            const alg_rect hl{rx, ry + row_h - 1.0f, col_w, 1.0f};
            alg_canvas_fill_rect(cv, &hl, with_alpha(p.hairline, 0.50f));
        }
    }
    return card_h;
}

} // namespace

// Master Paint Entry (Zero Offscreen SaveLayer Allocation During Transitions!)

void LibViewApp::paint(alg_canvas* cv, const alg_rect& bounds) {
    hit_buttons.clear();
    const Palette p = make_palette(night_t.value);

    alg_canvas_fill_rect(cv, &bounds, p.bg);

    if (!has_document()) {
        paint_welcome_empty(cv, bounds, p);
    } else {
        {
            alg_canvas_push_clip_rect(cv, &detail_pane_rect);
            if (const TreeNode* sel = find_selected_node()) {
                if (doc_mode == DocMode::EcModule) {
                    paint_ec_detail(cv, *sel, p);
                } else if (doc_mode == DocMode::BinaryFile) {
                    if (sel->kind == TreeNodeKind::BinImportLib) {
                        paint_binary_import_funcs(cv, bin_file, sel->item_index, p);
                    } else if (sel->kind == TreeNodeKind::BinExports) {
                        paint_binary_exports(cv, bin_file, p);
                    } else {
                        paint_binary_overview(cv, bin_file, "bin", p);
                    }
                } else {
                    paint_lib_detail(cv, *sel, p);
                }
            }
            alg_canvas_pop_clip(cv);
        }

        paint_tree_pane(cv, p);
    }

    if (drawer_anim.value > 0.008f) {
        paint_drawer_overlay(cv, bounds, p);
    }

    paint_header(cv, bounds, p);

    if (drop_flash.value > 0.02f) {
        const alg_rect fr{2.0f, 2.0f, std::max(1.0f, bounds.w - 4.0f), std::max(1.0f, bounds.h - 4.0f)};
        alg_canvas_stroke_round_rect(cv, &fr, 8.0f,
                                     with_alpha(p.emerald, drop_flash.value * 0.78f), 2.0f);
    }

    const alg_rect frame_r{0.5f, 0.5f, std::max(1.0f, bounds.w - 1.0f), std::max(1.0f, bounds.h - 1.0f)};
    alg_canvas_stroke_rect(cv, &frame_r, p.hairline, 1.0f);
}

// 54px Precision Header Bar (Conditional Frosted Backdrop Only While Scrolled)

void LibViewApp::paint_header(alg_canvas* cv, const alg_rect& bounds, const Palette& p) {
    alg_canvas_fill_rect(cv, &header_rect,
                         with_alpha(p.header_glass, p.dark ? 0.97f : 0.98f));

    const float scroll_elev = clampf(std::max(detail_scroll.value, tree_scroll.value) / 28.0f, 0.0f, 1.0f);
    if (scroll_elev > 0.02f) {
        const alg_rect sh{0.0f, kHeaderH, bounds.w, 8.0f};
        alg_canvas_fill_round_rect_gradient(
            cv, &sh, 0.0f,
            rgba(0, 0, 0, static_cast<uint8_t>(std::lround((p.dark ? 44.0f : 16.0f) * scroll_elev))),
            rgba(0, 0, 0, 0), 0);
    }

    const alg_rect hline{0.0f, kHeaderH - 1.0f, bounds.w, 1.0f};
    alg_canvas_fill_rect(cv, &hline, p.hairline);

    const bool is_ec = (doc_mode == DocMode::EcModule && has_ec);
    const bool is_bin = (doc_mode == DocMode::BinaryFile && has_bin);
    draw_brand_prism_icon(cv, 26.0f, kHeaderH * 0.5f, 12.5f, time_s, p, is_ec);

    const float tx = 48.0f;
    const float max_title_end = std::max(280.0f, bounds.w - 494.0f);
    if (!has_document()) {
        const alg_rect tr{tx, 8.0f, 300.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "EasyLibView", &tr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 14.6f);
        const alg_rect sub{tx, 30.0f, 360.0f, 16.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "易码灵枢 · 支持库 / 模块 / DLL 查看器", &sub,
                                   p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.2f);
    } else if (is_bin) {
        const float tw = std::min(max_title_end - tx - 104.0f,
                                  std::ceil(estimate_utf8_text_width(bin_file.filename, 14.6f)) + 8.0f);
        const alg_rect tr{tx, 8.0f, std::max(64.0f, tw), 20.0f};
        alg_canvas_push_clip_rect(cv, &tr);
        alg_canvas_draw_text_sized(cv, canvas_w, bin_file.filename.c_str(), &tr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 14.6f);
        alg_canvas_pop_clip(cv);
        draw_pill_badge(cv, canvas_w, tx + tw + 8.0f, 8.0f, 20.0f, bin_file.format_label.c_str(),
                        badge_fill(p.accent_2, p.dark), badge_fg(p.accent_2, p.dark),
                        badge_border(p.accent_2, p.dark), 10.6f, 7.5f);
        const std::string sub = edk::pkg::path_to_utf8(bin_file.path);
        const alg_rect sr{tx, 30.0f, std::max(100.0f, max_title_end - tx), 16.0f};
        alg_canvas_push_clip_rect(cv, &sr);
        alg_canvas_draw_text_sized(cv, canvas_w, sub.c_str(), &sr, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
        alg_canvas_pop_clip(cv);
    } else if (is_ec) {
        const std::string title = ec_mod.name.empty() ? ec_mod.file_stem : ec_mod.name;
        const float tw = std::min(240.0f, std::ceil(estimate_utf8_text_width(title, 14.6f)) + 8.0f);
        const alg_rect tr{tx, 8.0f, tw, 20.0f};
        alg_canvas_push_clip_rect(cv, &tr);
        alg_canvas_draw_text_sized(cv, canvas_w, title.c_str(), &tr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 14.6f);
        alg_canvas_pop_clip(cv);
        float bx = tx + tw + 8.0f;
        bx += draw_pill_badge(cv, canvas_w, bx, 8.0f, 20.0f, ".ec",
                              badge_fill(p.emerald, p.dark), badge_fg(p.emerald, p.dark),
                              badge_border(p.emerald, p.dark), 10.6f, 7.0f) + 6.0f;
        if (!ec_mod.version_str.empty() && bx < max_title_end - 80.0f) {
            const std::string ver_s = (ec_mod.version_str[0] == 'v' || ec_mod.version_str[0] == 'V')
                                          ? ec_mod.version_str : ("v" + ec_mod.version_str);
            bx += draw_pill_badge(cv, canvas_w, bx, 8.0f, 20.0f, ver_s.c_str(),
                                  p.surface, p.text_secondary, p.card_border, 10.6f, 7.0f) + 6.0f;
        }
        if (!ec_mod.charset_name.empty() && bx < max_title_end - 110.0f) {
            draw_pill_badge(cv, canvas_w, bx, 8.0f, 20.0f, ec_mod.charset_name.c_str(),
                            p.surface, p.text_muted, p.card_border, 10.4f, 7.0f);
        }
        const std::string sub = edk::pkg::path_to_utf8(ec_mod.opened_path);
        const alg_rect sr{tx, 30.0f, std::max(100.0f, max_title_end - tx), 16.0f};
        alg_canvas_push_clip_rect(cv, &sr);
        alg_canvas_draw_text_sized(cv, canvas_w, sub.c_str(), &sr, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
        alg_canvas_pop_clip(cv);
    } else {
        const std::string title = lib.meta.name.empty() ? lib.meta.file_stem : lib.meta.name;
        const float tw = std::min(240.0f, std::ceil(estimate_utf8_text_width(title, 14.6f)) + 8.0f);
        const alg_rect tr{tx, 8.0f, tw, 20.0f};
        alg_canvas_push_clip_rect(cv, &tr);
        alg_canvas_draw_text_sized(cv, canvas_w, title.c_str(), &tr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 14.6f);
        alg_canvas_pop_clip(cv);
        float bx = tx + tw + 8.0f;
        const std::string ver = "v" + std::to_string(lib.meta.version.major) + "." +
                                std::to_string(lib.meta.version.minor);
        bx += draw_pill_badge(cv, canvas_w, bx, 8.0f, 20.0f, ".fne",
                              badge_fill(p.accent, p.dark), badge_fg(p.accent, p.dark),
                              badge_border(p.accent, p.dark), 10.6f, 7.0f) + 6.0f;
        bx += draw_pill_badge(cv, canvas_w, bx, 8.0f, 20.0f, ver.c_str(),
                              p.surface, p.text_secondary, p.card_border, 10.6f, 7.0f) + 6.0f;
        if (bx < max_title_end - 110.0f) {
            const std::string lang = decode_language_name(lib.meta.language);
            draw_pill_badge(cv, canvas_w, bx, 8.0f, 20.0f, lang.c_str(),
                            p.surface, p.text_muted, p.card_border, 10.4f, 7.0f);
        }
        const std::string sub = edk::pkg::path_to_utf8(lib.opened_path);
        const alg_rect sr{tx, 30.0f, std::max(100.0f, max_title_end - tx), 16.0f};
        alg_canvas_push_clip_rect(cv, &sr);
        alg_canvas_draw_text_sized(cv, canvas_w, sub.c_str(), &sr, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
        alg_canvas_pop_clip(cv);
    }

    // Right-side controls (aligned pixel-perfect with layout_chrome theme_switch at bounds.w - 174)
    float rx = bounds.w - 14.0f;
    const int win_ids[3] = {HIT_WIN_CLOSE, HIT_WIN_MAX, HIT_WIN_MIN};
    const int win_kinds[3] = {2, 1, 0};
    for (int k = 0; k < 3; ++k) {
        rx -= 28.0f;
        const alg_rect wr{rx, 13.0f, 28.0f, 28.0f};
        hit_buttons.push_back(HitButton{wr, win_ids[k], {}});
        const bool hov = (hover_hit_id == win_ids[k]);
        if (hov) {
            alg_canvas_fill_round_rect(cv, &wr, 7.0f,
                                       k == 0 ? p.rose : with_alpha(p.text, p.dark ? 0.11f : 0.08f));
        }
        draw_win_control_icon(cv, win_kinds[k], wr.x + 14.0f, wr.y + 14.0f,
                              (hov && k == 0) ? rgba(255, 255, 255) : p.text_secondary);
        rx -= 4.0f;
    }

    rx -= 74.0f; // 8px gap + 56px ALGUI_SWITCH_DAY_NIGHT + 10px gap

    auto draw_hdr_btn = [&](int32_t id, float w, const char* label, int icon_kind,
                            bool emerald_active, bool accent_active) {
        rx -= w;
        const alg_rect br{rx, 12.0f, w, 30.0f};
        hit_buttons.push_back(HitButton{br, id, {}});
        const bool hov = (hover_hit_id == id);

        if (emerald_active) {
            alg_canvas_fill_round_rect(cv, &br, 8.0f,
                                       with_alpha(p.emerald, p.dark ? (hov ? 0.22f : 0.15f) : (hov ? 0.14f : 0.09f)));
            alg_canvas_stroke_round_rect(cv, &br, 8.0f, badge_border(p.emerald, p.dark), 1.0f);
        } else if (accent_active) {
            alg_canvas_fill_round_rect(cv, &br, 8.0f,
                                       with_alpha(p.accent, p.dark ? (hov ? 0.24f : 0.16f) : (hov ? 0.14f : 0.09f)));
            alg_canvas_stroke_round_rect(cv, &br, 8.0f, badge_border(p.accent, p.dark), 1.0f);
        } else {
            alg_canvas_fill_round_rect(cv, &br, 8.0f, hov ? p.card_hover : p.surface);
            alg_canvas_stroke_round_rect(cv, &br, 8.0f, hov ? p.card_border_hover : p.card_border, 1.0f);
        }

        const alg_color fg = emerald_active ? badge_fg(p.emerald, p.dark)
                                            : (accent_active ? badge_fg(p.accent, p.dark) : p.text);
        const float icx = br.x + 13.0f;
        const float icy = br.y + br.h * 0.5f;
        if (icon_kind == 0)      draw_link_icon(cv, icx, icy, 11.5f, fg);
        else if (icon_kind == 1) draw_library_shelf_icon(cv, icx, icy, 11.5f, fg);
        else                     draw_folder_open_icon(cv, icx, icy, 11.5f, fg);

        const alg_rect lr{br.x + 21.0f, br.y, br.w - 26.0f, br.h};
        alg_canvas_draw_text_sized(cv, canvas_w, label, &lr, fg,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 11.6f);
        rx -= 8.0f;
    };

    draw_hdr_btn(HIT_BTN_ASSOC, fne_associated ? 118.0f : 108.0f,
                 fne_associated ? "已关联 .fne/.ec" : "关联 .fne/.ec", 0, fne_associated, false);
    if (!installed.empty()) {
        draw_hdr_btn(HIT_BTN_DRAWER, 82.0f, "本机库", 1, false, drawer_open);
    }
    draw_hdr_btn(HIT_BTN_OPEN, 74.0f, "打开", 2, false, false);
}

// Clean Single-File Welcome Drop-Zone

void LibViewApp::paint_welcome_empty(alg_canvas* cv, const alg_rect& bounds, const Palette& p) {
    const float cw = std::min(510.0f, bounds.w - 56.0f);
    const float ch = 264.0f;
    const float cx = (bounds.w - cw) * 0.5f;
    const float cy = kHeaderH + std::max(36.0f, (bounds.h - kHeaderH - ch) * 0.44f) + card_enter_offset(0);
    const alg_rect card{cx, cy, cw, ch};
    draw_elevated_card(cv, card, 16.0f, p);

    const alg_rect inner{cx + 16.0f, cy + 16.0f, cw - 32.0f, ch - 32.0f};
    alg_canvas_stroke_round_rect(cv, &inner, 12.0f, with_alpha(p.card_border, 0.9f), 1.0f);

    draw_brand_prism_icon(cv, cx + cw * 0.5f, cy + 62.0f, 22.0f, time_s, p, false);

    const alg_rect tr{cx + 28.0f, cy + 98.0f, cw - 56.0f, 26.0f};
    const char* title = last_error.empty() ? "拖入 .fne / .ec / .dll / .so 开始查看" : "无法加载目标文件";
    alg_canvas_draw_text_sized(cv, canvas_w, title, &tr, p.text,
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 16.2f);

    const char* sub = last_error.empty()
                          ? "支持支持库沙盒探针、易模块静态解析与 PE/ELF 导入导出表分析"
                          : last_error.c_str();
    const auto sub_lines = wrap_utf8_lines(cv, canvas_w, sub, cw - 60.0f, 11.8f, 2);
    for (std::size_t i = 0; i < sub_lines.size(); ++i) {
        const alg_rect sr{cx + 30.0f, cy + 126.0f + static_cast<float>(i) * 19.0f, cw - 60.0f, 19.0f};
        alg_canvas_push_clip_rect(cv, &sr);
        alg_canvas_draw_text_sized(cv, canvas_w, sub_lines[i].c_str(), &sr,
                                   last_error.empty() ? p.text_secondary : p.rose,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
    }

    const float btn_y = cy + 174.0f;
    const float open_w = 132.0f;
    const float lib_w = installed.empty() ? 0.0f : 166.0f;
    const float total_bw = open_w + (lib_w > 0.0f ? (12.0f + lib_w) : 0.0f);
    float bx = cx + (cw - total_bw) * 0.5f;

    const alg_rect ob{bx, btn_y, open_w, 36.0f};
    hit_buttons.push_back(HitButton{ob, HIT_BTN_OPEN, {}});
    const bool oh = (hover_hit_id == HIT_BTN_OPEN);
    alg_canvas_fill_round_rect(cv, &ob, 9.0f,
                               oh ? lerp_color(p.accent, rgba(255, 255, 255), 0.12f) : p.accent);
    alg_canvas_draw_text_sized(cv, canvas_w, "打开文件…", &ob, rgba(255, 255, 255),
                               ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 12.6f);
    bx += open_w + 12.0f;

    if (lib_w > 0.0f) {
        const alg_rect lb{bx, btn_y, lib_w, 36.0f};
        hit_buttons.push_back(HitButton{lb, HIT_BTN_DRAWER, {}});
        const bool lh = (hover_hit_id == HIT_BTN_DRAWER);
        alg_canvas_fill_round_rect(cv, &lb, 9.0f, lh ? p.card_hover : p.surface);
        alg_canvas_stroke_round_rect(cv, &lb, 9.0f, lh ? p.card_border_hover : p.card_border, 1.0f);
        const std::string ltxt = "本机支持库 (" + std::to_string(installed.size()) + ")";
        alg_canvas_draw_text_sized(cv, canvas_w, ltxt.c_str(), &lb, p.text,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 12.4f);
    }
}

// Left Single-Document Structure Tree (274px / 33px Rows + Liquid Spring Bar)

void LibViewApp::paint_tree_pane(alg_canvas* cv, const Palette& p) {
    alg_canvas_fill_rect(cv, &tree_pane_rect, p.sidebar_bg);
    const alg_rect vline{kTreePaneW - 1.0f, kHeaderH, 1.0f, tree_pane_rect.h};
    alg_canvas_fill_rect(cv, &vline, p.hairline);

    const float tb_y = kHeaderH + 50.0f;
    float tx = 12.0f;
    auto draw_mini_chip = [&](int32_t id, const char* lbl, float w, bool active, alg_color col) {
        const alg_rect cr{tx, tb_y, w, 24.0f};
        hit_buttons.push_back(HitButton{cr, id, {}});
        const bool hov = (hover_hit_id == id);
        if (active) {
            alg_canvas_fill_round_rect(cv, &cr, 6.0f, badge_fill(col, p.dark));
            alg_canvas_stroke_round_rect(cv, &cr, 6.0f, badge_border(col, p.dark), 1.0f);
        } else {
            alg_canvas_fill_round_rect(cv, &cr, 6.0f, hov ? p.card_hover : p.surface);
            alg_canvas_stroke_round_rect(cv, &cr, 6.0f, hov ? p.card_border_hover : p.card_border, 1.0f);
        }
        alg_canvas_draw_text_sized(cv, canvas_w, lbl, &cr,
                                   active ? badge_fg(col, p.dark) : p.text_secondary,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 11.2f);
        tx += w + 6.0f;
    };

    if (doc_mode != DocMode::BinaryFile) {
        draw_mini_chip(HIT_TREE_EXPAND_ALL, "展开", 48.0f, false, p.accent);
        draw_mini_chip(HIT_TREE_COLLAPSE_ALL, "折叠", 48.0f, false, p.accent);
    }
    if (doc_mode == DocMode::EcModule) {
        draw_mini_chip(HIT_TREE_PUBLIC_TOGGLE, ec_public_only ? "仅公开 ✓" : "含私有", 72.0f,
                       ec_public_only, p.emerald);
    }
    if (!tree_query.empty()) {
        const std::string cnt = std::to_string(tree_match_leaves) + " 项";
        const alg_rect mr{tx, tb_y, std::max(30.0f, kTreePaneW - tx - 12.0f), 24.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, cnt.c_str(), &mr, p.accent,
                                   ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.0f);
    }

    const alg_rect tsep{0.0f, kHeaderH + 82.0f, kTreePaneW - 1.0f, 1.0f};
    alg_canvas_fill_rect(cv, &tsep, with_alpha(p.hairline, 0.85f));

    alg_canvas_push_clip_rect(cv, &tree_list_rect);

    const float sy = tree_scroll.value;
    const alg_color theme_ac = (doc_mode == DocMode::EcModule) ? p.emerald
                               : (doc_mode == DocMode::BinaryFile ? p.accent_2 : p.accent);

    // 1. Magnetic hover spring pill
    if (tree_hover_alpha.value > 0.02f && !tree_nodes.empty()) {
        const float hy = tree_list_rect.y + tree_hover_y.value - sy;
        const alg_rect hr{7.0f, hy + 1.5f, kTreePaneW - 16.0f, kTreeRowH - 3.0f};
        alg_canvas_fill_round_rect(cv, &hr, 7.0f,
                                   with_alpha(p.text, (p.dark ? 0.06f : 0.048f) * clampf(tree_hover_alpha.value, 0.0f, 1.0f)));
    }

    // 2. Physics-gliding active selection pill + liquid velocity-stretching indicator bar
    const int32_t sel_row = find_tree_row_by_key(selected_key);
    if (sel_row >= 0) {
        const float ay = tree_list_rect.y + tree_sel_y.value - sy;
        const alg_rect ar{7.0f, ay + 1.5f, kTreePaneW - 16.0f, kTreeRowH - 3.0f};
        alg_canvas_fill_round_rect(cv, &ar, 7.0f, with_alpha(theme_ac, p.dark ? 0.16f : 0.11f));
        alg_canvas_stroke_round_rect(cv, &ar, 7.0f, with_alpha(theme_ac, p.dark ? 0.30f : 0.22f), 1.0f);

        const float vel_stretch = clampf(std::fabs(tree_sel_y.velocity) * 0.012f, 0.0f, 11.0f);
        const float bar_h = (kTreeRowH - 14.0f) + vel_stretch;
        const alg_rect bar{10.5f, ay + (kTreeRowH - bar_h) * 0.5f, 3.0f, bar_h};
        alg_canvas_fill_round_rect(cv, &bar, 1.5f, theme_ac);
    }

    const float expand_slide = (1.0f - clampf(tree_expand_anim.value, 0.0f, 1.0f)) * 5.0f;
    const int32_t first_row = std::max<int32_t>(0, static_cast<int32_t>(std::floor(sy / kTreeRowH)) - 1);
    const int32_t last_row = std::min<int32_t>(
        static_cast<int32_t>(tree_nodes.size()),
        static_cast<int32_t>(std::ceil((sy + tree_list_rect.h) / kTreeRowH)) + 2);

    for (int32_t r = first_row; r < last_row; ++r) {
        const auto& n = tree_nodes[static_cast<size_t>(r)];
        const float ry = tree_list_rect.y + static_cast<float>(r) * kTreeRowH - sy +
                         (n.depth > 0 ? expand_slide : 0.0f);
        const bool is_sel = (r == sel_row);
        const float indent = 14.0f + static_cast<float>(n.depth) * 15.0f;

        for (int d = 1; d <= n.depth; ++d) {
            const float gx = 14.0f + static_cast<float>(d - 1) * 15.0f + 5.0f;
            const alg_rect gl{gx, ry, 1.0f, kTreeRowH};
            alg_canvas_fill_rect(cv, &gl, with_alpha(p.hairline, 0.72f));
        }

        if (n.expandable) {
            float open_t = n.expanded ? 1.0f : 0.0f;
            auto it = chevron_springs.find(n.key);
            if (it != chevron_springs.end()) open_t = it->second.value;
            draw_tree_chevron(cv, indent + 4.5f, ry + kTreeRowH * 0.5f, 8.5f, open_t,
                              is_sel ? theme_ac : p.text_muted);
        }

        const alg_color ic_col = is_sel ? theme_ac
                                        : with_alpha(accent_for_tag(n.accent_tag, p), p.dark ? 0.88f : 0.82f);
        const float ix = indent + 18.0f;
        draw_tree_node_icon(cv, icon_for_node(n.kind), ix, ry + kTreeRowH * 0.5f, 11.5f, ic_col);

        float right_pad = 12.0f;
        if (!n.badge.empty()) {
            const float bw = std::clamp(std::ceil(estimate_utf8_text_width(n.badge, 10.5f)) + 12.0f,
                                        22.0f, 76.0f);
            const alg_rect br{kTreePaneW - 12.0f - bw, ry + 7.5f, bw, 18.0f};
            alg_canvas_fill_round_rect(cv, &br, 9.0f,
                                       is_sel ? with_alpha(theme_ac, p.dark ? 0.24f : 0.15f) : p.surface);
            alg_canvas_draw_text_sized(cv, canvas_w, n.badge.c_str(), &br,
                                       is_sel ? badge_fg(theme_ac, p.dark) : p.text_muted,
                                       ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.5f);
            right_pad = bw + 18.0f;
        }

        const float lx = ix + 11.0f;
        const alg_rect lr{lx, ry, std::max(28.0f, kTreePaneW - lx - right_pad), kTreeRowH};
        alg_canvas_push_clip_rect(cv, &lr);
        alg_canvas_draw_text_sized(cv, canvas_w, n.label.c_str(), &lr,
                                   is_sel ? p.text : (n.depth == 0 ? p.text : p.text_secondary),
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, n.depth == 0 ? 12.8f : 12.3f);
        alg_canvas_pop_clip(cv);
    }

    draw_slim_scrollbar(cv, kTreePaneW - 6.0f, tree_list_rect.y + 4.0f, tree_list_rect.h - 8.0f,
                        sy, tree_max_scroll, p);
    alg_canvas_pop_clip(cv);

    const alg_rect fsep{0.0f, tree_pane_rect.y + tree_pane_rect.h - 28.0f, kTreePaneW - 1.0f, 1.0f};
    alg_canvas_fill_rect(cv, &fsep, with_alpha(p.hairline, 0.85f));
    const alg_rect ft{10.0f, tree_pane_rect.y + tree_pane_rect.h - 27.0f, kTreePaneW - 20.0f, 26.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "↑↓ 导航 · ←→ 折叠 · Ctrl+F 搜索", &ft,
                               p.text_muted, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 10.6f);
}

// Optional Spring Slide-Over Local Library Drawer

void LibViewApp::paint_drawer_overlay(alg_canvas* cv, const alg_rect& bounds, const Palette& p) {
    const float t = clampf(drawer_anim.value, 0.0f, 1.0f);
    const alg_rect scrim{0.0f, kHeaderH, bounds.w, std::max(0.0f, bounds.h - kHeaderH)};
    alg_canvas_fill_rect(cv, &scrim, rgba(0, 0, 0, static_cast<uint8_t>(std::lround((p.dark ? 115.0f : 65.0f) * t))));

    const float sx = lerpf(-kDrawerW, 0.0f, t);
    const alg_rect panel{sx, kHeaderH, kDrawerW, std::max(0.0f, bounds.h - kHeaderH)};
    const alg_rect sh_strip{sx + kDrawerW, kHeaderH, 18.0f, panel.h};
    alg_canvas_fill_round_rect_gradient(
        cv, &sh_strip, 0.0f,
        rgba(0, 0, 0, static_cast<uint8_t>(std::lround((p.dark ? 82.0f : 38.0f) * t))),
        rgba(0, 0, 0, 0), 1);
    alg_canvas_fill_rect(cv, &panel, p.sidebar_bg);
    const alg_rect border{sx + kDrawerW - 1.0f, kHeaderH, 1.0f, panel.h};
    alg_canvas_fill_rect(cv, &border, p.hairline);

    const std::string hdr = "本机已安装支持库 (" + std::to_string(installed.size()) + ")";
    const alg_rect hr{sx + 14.0f, kHeaderH + 10.0f, kDrawerW - 54.0f, 26.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, hdr.c_str(), &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.2f);

    const alg_rect cb{sx + kDrawerW - 38.0f, kHeaderH + 10.0f, 26.0f, 26.0f};
    hit_buttons.push_back(HitButton{cb, HIT_DRAWER_CLOSE, {}});
    if (hover_hit_id == HIT_DRAWER_CLOSE) alg_canvas_fill_round_rect(cv, &cb, 6.0f, p.surface);
    draw_win_control_icon(cv, 2, cb.x + 13.0f, cb.y + 13.0f, p.text_secondary);

    const float chip_y = kHeaderH + 82.0f;
    const char* labels[3] = {"全部", "跨平台", "含扩展"};
    float cx = sx + 14.0f;
    for (int i = 0; i < 3; ++i) {
        const float w = (i == 0) ? 56.0f : 68.0f;
        const alg_rect cr{cx, chip_y, w, 24.0f};
        hit_buttons.push_back(HitButton{cr, HIT_DRAWER_FILTER_BASE + i, {}});
        const bool sel = (drawer_filter_mode == i);
        alg_canvas_fill_round_rect(cv, &cr, 6.0f, sel ? badge_fill(p.accent, p.dark) : p.surface);
        alg_canvas_stroke_round_rect(cv, &cr, 6.0f, sel ? badge_border(p.accent, p.dark) : p.card_border, 1.0f);
        alg_canvas_draw_text_sized(cv, canvas_w, labels[i], &cr,
                                   sel ? badge_fg(p.accent, p.dark) : p.text_secondary,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 11.2f);
        cx += w + 6.0f;
    }

    const alg_rect list_r{sx, kHeaderH + 112.0f, kDrawerW - 1.0f, std::max(0.0f, panel.h - 116.0f)};
    alg_canvas_push_clip_rect(cv, &list_r);
    const float sy = drawer_scroll.value;
    const int32_t first = std::max<int32_t>(0, static_cast<int32_t>(std::floor(sy / kDrawerRowH)) - 1);
    const int32_t last = std::min<int32_t>(
        static_cast<int32_t>(filtered_drawer.size()),
        static_cast<int32_t>(std::ceil((sy + list_r.h) / kDrawerRowH)) + 2);

    for (int32_t r = first; r < last; ++r) {
        const auto& e = installed[static_cast<size_t>(filtered_drawer[static_cast<size_t>(r)])];
        const float ry = list_r.y + static_cast<float>(r) * kDrawerRowH - sy;
        const alg_rect row_r{sx + 8.0f, ry + 2.0f, kDrawerW - 18.0f, kDrawerRowH - 4.0f};
        if (r == hover_drawer_row) {
            alg_canvas_fill_round_rect(cv, &row_r, 8.0f, p.card_hover);
            alg_canvas_stroke_round_rect(cv, &row_r, 8.0f, p.card_border, 1.0f);
        }
        const alg_rect nr{row_r.x + 10.0f, row_r.y + 6.0f, row_r.w - 72.0f, 18.0f};
        alg_canvas_push_clip_rect(cv, &nr);
        alg_canvas_draw_text_sized(cv, canvas_w, e.display_name.c_str(), &nr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.8f);
        alg_canvas_pop_clip(cv);
        const alg_rect vr{row_r.x + row_r.w - 60.0f, row_r.y + 6.0f, 50.0f, 18.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, e.version_str.c_str(), &vr, p.text_muted,
                                   ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.0f);
        const std::string sub = e.stem + " · " + std::to_string(e.cmd_count) + " 命令 · " +
                                std::to_string(e.type_count) + " 类型";
        const alg_rect sr{row_r.x + 10.0f, row_r.y + 26.0f, row_r.w - 20.0f, 17.0f};
        alg_canvas_push_clip_rect(cv, &sr);
        alg_canvas_draw_text_sized(cv, canvas_w, sub.c_str(), &sr, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.2f);
        alg_canvas_pop_clip(cv);
    }

    draw_slim_scrollbar(cv, sx + kDrawerW - 6.0f, list_r.y + 4.0f, list_r.h - 8.0f,
                        sy, drawer_max_scroll, p);
    alg_canvas_pop_clip(cv);
}

// SupportLib Detail Dispatch

void LibViewApp::paint_lib_detail(alg_canvas* cv, const TreeNode& node, const Palette& p) {
    switch (node.kind) {
        case TreeNodeKind::LibInfo:
            paint_lib_overview(cv, p);
            break;
        case TreeNodeKind::LibCmdGroup:
            paint_lib_cmd_list(cv, -1, p);
            break;
        case TreeNodeKind::LibCmdCategory:
            paint_lib_cmd_list(cv, node.item_index, p);
            break;
        case TreeNodeKind::LibCmdItem:
            paint_lib_cmd_detail(cv, node.item_index, p);
            break;
        case TreeNodeKind::LibTypeGroup:
            paint_lib_type_list(cv, p);
            break;
        case TreeNodeKind::LibTypeItem:
            paint_lib_type_detail(cv, node.item_index, p);
            break;
        case TreeNodeKind::LibConstGroup:
            paint_lib_const_list(cv, p);
            break;
        case TreeNodeKind::LibConstItem:
            paint_lib_const_detail(cv, node.item_index, p);
            break;
        case TreeNodeKind::LibDepsGroup:
            paint_lib_deps_overview(cv, p);
            break;
        case TreeNodeKind::LibBinaryBranch:
            if (node.item_index >= 0 && static_cast<size_t>(node.item_index) < lib.binary_deps.size()) {
                paint_binary_overview(cv, lib.binary_deps[static_cast<size_t>(node.item_index)],
                                      "lib:bin:" + std::to_string(node.item_index), p);
            }
            break;
        case TreeNodeKind::LibBinaryImportLib:
            if (node.item_index >= 0 && static_cast<size_t>(node.item_index) < lib.binary_deps.size()) {
                paint_binary_import_funcs(cv, lib.binary_deps[static_cast<size_t>(node.item_index)],
                                          node.sub_index, p);
            }
            break;
        case TreeNodeKind::LibBinaryExports:
            if (node.item_index >= 0 && static_cast<size_t>(node.item_index) < lib.binary_deps.size()) {
                paint_binary_exports(cv, lib.binary_deps[static_cast<size_t>(node.item_index)], p);
            }
            break;
        case TreeNodeKind::LibExtJson:
            paint_lib_extensions(cv, p);
            break;
        default:
            paint_lib_overview(cv, p);
            break;
    }
}

// SupportLib Overview (Generous Typography + Staggered Spring Entrance Wave)

void LibViewApp::paint_lib_overview(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    // 1. Matte Precision 3D-Tilt Hero Card (134px, slot 0)
    const float hero_h = 134.0f;
    const float hy = y + card_enter_offset(0);
    hero_rect = alg_rect{x, hy, w, hero_h};
    const bool tilted = std::abs(hero_rx.value) > 0.04f || std::abs(hero_ry.value) > 0.04f;
    if (tilted) {
        alg_transform_3d t3d{};
        t3d.struct_size = sizeof(t3d);
        t3d.cx = hero_rect.x + hero_rect.w * 0.5f;
        t3d.cy = hero_rect.y + hero_rect.h * 0.5f;
        t3d.perspective = 1400.0f;
        t3d.rotate_x_deg = hero_rx.value;
        t3d.rotate_y_deg = hero_ry.value;
        alg_canvas_push_perspective_3d(cv, &t3d);
    }

    draw_hero_soft_shadow(cv, hero_rect, 14.0f, p.dark);
    alg_canvas_fill_round_rect_gradient(cv, &hero_rect, 14.0f, p.hero_start, p.hero_end, 1);

    if (hero_hover.value > 0.02f) {
        const float sx = hero_rect.x + hero_rect.w * hero_mx;
        const float sgy = hero_rect.y + hero_rect.h * hero_my;
        const alg_rect spec{sx - 170.0f, sgy - 110.0f, 340.0f, 220.0f};
        alg_canvas_push_clip_rect(cv, &hero_rect);
        alg_canvas_fill_ellipse_gradient(cv, &spec,
                                         rgba(255, 255, 255, static_cast<uint8_t>(std::lround(20.0f * hero_hover.value))),
                                         rgba(255, 255, 255, 0));
        alg_canvas_pop_clip(cv);
    }
    alg_canvas_stroke_round_rect(cv, &hero_rect, 14.0f, rgba(255, 255, 255, 24), 1.0f);

    // Row 1 inside hero: Title (19pt) + language badge + Copy GUID button
    const std::string htitle = (lib.meta.name.empty() ? lib.meta.file_stem : lib.meta.name) +
                               " v" + std::to_string(lib.meta.version.major) + "." +
                               std::to_string(lib.meta.version.minor) +
                               (lib.meta.version.build > 0 ? ("." + std::to_string(lib.meta.version.build)) : "");
    const float htw = std::min(w - 260.0f, std::ceil(estimate_utf8_text_width(htitle, 19.0f)) + 10.0f);
    const alg_rect htr{x + 20.0f, hy + 14.0f, std::max(100.0f, htw), 28.0f};
    alg_canvas_push_clip_rect(cv, &htr);
    alg_canvas_draw_text_sized(cv, canvas_w, htitle.c_str(), &htr, p.hero_text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    alg_canvas_pop_clip(cv);

    float bx = x + 20.0f + htw + 8.0f;
    if (bx < x + w - 230.0f) {
        const std::string lang_lbl = decode_language_name(lib.meta.language);
        bx += draw_pill_badge(cv, canvas_w, bx, hy + 17.0f, 22.0f, lang_lbl.c_str(),
                              rgba(255, 255, 255, 20), rgba(241, 245, 249, 238),
                              rgba(255, 255, 255, 36), 10.8f, 8.0f) + 6.0f;
    }

    if (!lib.meta.guid.empty()) {
        const alg_rect gb{x + w - 122.0f, hy + 14.0f, 102.0f, 28.0f};
        hit_buttons.push_back(HitButton{gb, HIT_HERO_COPY_GUID, lib.meta.guid});
        const bool gh = (hover_hit_id == HIT_HERO_COPY_GUID);
        alg_canvas_fill_round_rect(cv, &gb, 7.0f, rgba(255, 255, 255, gh ? 38 : 20));
        alg_canvas_stroke_round_rect(cv, &gb, 7.0f, rgba(255, 255, 255, 42), 1.0f);
        draw_copy_icon(cv, gb.x + 13.0f, gb.y + 14.0f, 11.0f, rgba(255, 255, 255, 235));
        const alg_rect gtr{gb.x + 21.0f, gb.y, gb.w - 26.0f, gb.h};
        alg_canvas_draw_text_sized(cv, canvas_w, "复制 GUID", &gtr, rgba(255, 255, 255, 240),
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 11.2f);
    }

    // Row 2: Description (2 lines, comfortable 12.4pt)
    const std::string desc = lib.meta.explain.empty() ? "无支持库说明" : lib.meta.explain;
    const auto dlines = wrap_utf8_lines(cv, canvas_w, desc, w - 40.0f, 12.4f, 2);
    for (std::size_t i = 0; i < dlines.size(); ++i) {
        const alg_rect dr{x + 20.0f, hy + 49.0f + static_cast<float>(i) * 20.0f, w - 40.0f, 19.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, dlines[i].c_str(), &dr, p.hero_subtext,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
    }

    // Row 3: OS pills + source badge
    draw_os_pills_row(cv, canvas_w, x + 20.0f, hy + hero_h - 32.0f, x + w - 210.0f, lib.os_mask, p, true);
    const std::string src_s = format_load_source_label(lib.source);
    const alg_rect srcr{x + w - 215.0f, hy + hero_h - 32.0f, 195.0f, 22.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, src_s.c_str(), &srcr, rgba(203, 213, 225, 205),
                               ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.0f);

    if (tilted) alg_canvas_pop_transform(cv);
    y += hero_h + 14.0f;

    // 2. 4 Responsive Stat Cards (78px tall, staggered wave slot 1)
    const float gap = 12.0f;
    const int cols = (w >= 580.0f) ? 4 : 2;
    const float cw = (w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    const float ch = 78.0f;
    size_t total_imp_libs = 0;
    for (const auto& bd : lib.binary_deps) total_imp_libs += bd.imports.size();

    struct StatCard { const char* title; std::string val; std::string sub; float ratio; alg_color col; };
    const StatCard stats[4] = {
        {"支持库命令", std::to_string(lib.meta.commands.size()),
         std::to_string(cmd_categories.size()) + " 个分类",
         lib.meta.commands.empty() ? 0.0f : 0.82f, p.accent},
        {"类型与组件", std::to_string(lib.meta.types.size()),
         std::to_string(lib.ui_unit_count) + " 个组件",
         lib.meta.types.empty() ? 0.0f : 0.68f, p.accent_violet},
        {"支持库常量", std::to_string(lib.meta.constants.size()),
         std::to_string(lib.enum_type_count) + " 个枚举",
         lib.meta.constants.empty() ? 0.0f : 0.72f, p.amber},
        {"二进制依赖", std::to_string(lib.binary_deps.size()) + " 制品",
         std::to_string(total_imp_libs) + " 项导入表",
         lib.binary_deps.empty() ? 0.20f : 0.85f, p.rose},
    };
    const float rprog = clampf(ring_anim.value, 0.0f, 1.0f);
    const float base_s1 = card_enter_offset(1);
    for (int i = 0; i < 4; ++i) {
        const int row = i / cols;
        const int col = i % cols;
        const float ripple = base_s1 * (1.0f + static_cast<float>(i) * 0.14f);
        const alg_rect cr{x + static_cast<float>(col) * (cw + gap),
                          y + static_cast<float>(row) * (ch + gap) + ripple, cw, ch};
        hit_buttons.push_back(HitButton{cr, HIT_METRIC_CARD_BASE + i, {}});
        const float lift = clampf(metric_hover[static_cast<size_t>(i)].value, 0.0f, 1.0f);
        draw_elevated_card(cv, cr, 12.0f, p, lift);
        draw_clean_ring_gauge(cv, cr.x + 30.0f, cr.y + ch * 0.5f - lift * 2.0f, 18.0f, 3.5f,
                              stats[i].ratio * rprog, p.surface, stats[i].col);
        const alg_rect vr{cr.x + 58.0f, cr.y + 11.0f, cw - 66.0f, 24.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, stats[i].val.c_str(), &vr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 17.5f);
        const alg_rect tr{cr.x + 58.0f, cr.y + 36.0f, cw - 66.0f, 18.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, stats[i].title, &tr, p.text_secondary,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
        const alg_rect sr{cr.x + 58.0f, cr.y + 54.0f, cw - 66.0f, 16.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, stats[i].sub.c_str(), &sr, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 10.8f);
    }
    y += static_cast<float>(cols == 4 ? 1 : 2) * (ch + gap) + 2.0f;

    // 3. Complete Support Library Info & Language Encoding Card (slot 2)
    std::vector<std::pair<std::string, std::string>> info_rows;
    info_rows.emplace_back("支持库名称", lib.meta.name.empty() ? "-" : lib.meta.name);
    info_rows.emplace_back("库文件名", lib.meta.file_stem.empty() ? "-" : lib.meta.file_stem);
    info_rows.emplace_back("语言与编码", decode_language_name(lib.meta.language));
    {
        char fbuf[64];
        std::snprintf(fbuf, sizeof(fbuf), "%u (Schema v%u)", lib.meta.format_version, lib.meta.schema_version);
        info_rows.emplace_back("ABI 版本", fbuf);
    }
    {
        char rbuf[96];
        std::snprintf(rbuf, sizeof(rbuf), "系统 >= %d.%d · 核心库 >= %d.%d",
                      lib.meta.requirements.sys_major, lib.meta.requirements.sys_minor,
                      lib.meta.requirements.core_major, lib.meta.requirements.core_minor);
        info_rows.emplace_back("最低要求", rbuf);
    }
    {
        const auto tags = decode_lib_state_tags(lib.meta.state);
        std::string ts;
        for (std::size_t i = 0; i < tags.size(); ++i) {
            if (i > 0) ts += " · ";
            ts += tags[i];
        }
        info_rows.emplace_back("库状态", ts.empty() ? "标准支持库" : ts);
    }
    info_rows.emplace_back("GUID", lib.meta.guid.empty() ? "-" : lib.meta.guid);
    {
        char mbuf[96];
        std::snprintf(mbuf, sizeof(mbuf), "%s · %.1f ms",
                      format_byte_size(lib.file_bytes).c_str(), lib.load_ms);
        info_rows.emplace_back("体积与耗时", mbuf);
    }
    if (!lib.sha256_hex.empty()) {
        info_rows.emplace_back("SHA-256", lib.sha256_hex.substr(0, std::min<size_t>(28, lib.sha256_hex.size())) + "…");
    }
    info_rows.emplace_back("文件路径", edk::pkg::path_to_utf8(lib.opened_path));
    y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(2), w, "支持库详细信息与语言编码", info_rows, p) + 14.0f;

    // 4. Author Card (if present, slot 3)
    std::vector<std::pair<std::string, std::string>> author_rows;
    if (!lib.meta.author.name.empty())     author_rows.emplace_back("作者", lib.meta.author.name);
    if (!lib.meta.author.email.empty())    author_rows.emplace_back("电子邮箱", lib.meta.author.email);
    if (!lib.meta.author.homepage.empty()) author_rows.emplace_back("主页地址", lib.meta.author.homepage);
    if (!lib.meta.author.phone.empty())    author_rows.emplace_back("联系电话", lib.meta.author.phone);
    if (!lib.meta.author.fax.empty())      author_rows.emplace_back("传真号码", lib.meta.author.fax);
    if (!lib.meta.author.address.empty())  author_rows.emplace_back("联系地址", lib.meta.author.address);
    if (!lib.meta.author.zip_code.empty()) author_rows.emplace_back("邮政编码", lib.meta.author.zip_code);
    if (!lib.meta.author.other.empty())    author_rows.emplace_back("其他信息", lib.meta.author.other);
    if (!author_rows.empty()) {
        y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(3), w, "作者与发布信息", author_rows, p) + 14.0f;
    }

    // 5. Binary Dependencies & Sandbox Quick-Access Card (slot 4)
    if (!lib.binary_deps.empty()) {
        const float by = y + card_enter_offset(4);
        const float rh = 36.0f;
        const float ph = 46.0f + static_cast<float>(lib.binary_deps.size()) * rh + 8.0f;
        const alg_rect pc{x, by, w, ph};
        draw_elevated_card(cv, pc, 12.0f, p);
        const alg_rect phr{x + 16.0f, by + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "二进制制品与 PE/ELF 导入表（点击查看导入 DLL / SO 与函数）",
                                   &phr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.0f);
        const alg_rect psep{x + 16.0f, by + 37.0f, w - 32.0f, 1.0f};
        alg_canvas_fill_rect(cv, &psep, p.hairline);

        float py = by + 44.0f;
        for (std::size_t bi = 0; bi < lib.binary_deps.size(); ++bi) {
            const auto& bd = lib.binary_deps[bi];
            const bool is_fne = edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(bd.path.extension()), ".fne") ||
                                edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(bd.path.extension()), ".fnl");
            const alg_rect rr{x + 12.0f, py, w - (is_fne ? 120.0f : 24.0f), rh - 3.0f};
            hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "lib:bin:" + std::to_string(bi)});
            if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);

            const alg_rect lr{x + 16.0f, py, 214.0f, rh - 3.0f};
            alg_canvas_push_clip_rect(cv, &lr);
            alg_canvas_draw_text_sized(cv, canvas_w, bd.target_label.c_str(), &lr, p.text,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            draw_pill_badge(cv, canvas_w, x + 234.0f, py + 6.5f, 20.0f, bd.format_label.c_str(),
                            p.surface, p.accent_2, p.card_border, 10.6f, 7.0f);
            const std::string sum = std::to_string(bd.imports.size()) + " 导入库 · " +
                                    std::to_string(bd.total_imported_functions()) + " 函数 · " +
                                    std::to_string(bd.exports.size()) + " 导出";
            const alg_rect sr{x + 340.0f, py, std::max(60.0f, rr.w - 336.0f), rh - 3.0f};
            alg_canvas_draw_text_sized(cv, canvas_w, sum.c_str(), &sr, p.text_secondary,
                                       ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.8f);

            if (is_fne) {
                draw_action_button(cv, canvas_w, x + w - 102.0f, py + 3.0f, 27.0f,
                                   "沙盒探针", -1, HIT_PKG_FNE_PROBE, edk::pkg::path_to_utf8(bd.path),
                                   hover_hit_id, hit_buttons, p, false, p.emerald, 11.4f);
            }
            py += rh;
        }
        y += ph + 14.0f;
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

// SupportLib Dependencies Overview & PE/ELF Binary Import/Export Views

void LibViewApp::paint_lib_deps_overview(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "支持库依赖与二进制导入表", &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    std::vector<std::pair<std::string, std::string>> drows;
    if (!lib.meta.depend_files.empty()) {
        std::string ds;
        for (std::size_t i = 0; i < lib.meta.depend_files.size(); ++i) {
            if (i > 0) ds += ", ";
            ds += lib.meta.depend_files[i];
        }
        drows.emplace_back("声明依赖文件", ds);
    }
    if (!lib.meta.static_link.notify_symbol.empty()) {
        drows.emplace_back("静态通知函数", lib.meta.static_link.notify_symbol);
    }
    if (!lib.meta.static_link.dependent_libs.empty()) {
        std::string ls;
        for (std::size_t i = 0; i < lib.meta.static_link.dependent_libs.size(); ++i) {
            if (i > 0) ls += ", ";
            ls += lib.meta.static_link.dependent_libs[i];
        }
        drows.emplace_back("静态依赖库", ls);
    }
    if (!drows.empty()) {
        y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(1), w, "EDK 声明依赖与静态链接", drows, p) + 14.0f;
    }

    const float list_off = card_enter_offset(2);
    for (std::size_t bi = 0; bi < lib.binary_deps.size(); ++bi) {
        const auto& bd = lib.binary_deps[bi];
        const float ch = 66.0f;
        const float cy = y + list_off;
        const alg_rect rc{x, cy, w, ch};
        hit_buttons.push_back(HitButton{rc, HIT_SELECT_TREE_KEY, "lib:bin:" + std::to_string(bi)});
        draw_elevated_card(cv, rc, 11.0f, p, pt_in_rect(pointer_x, pointer_y, rc) ? 0.7f : 0.0f);

        const alg_rect nr{x + 16.0f, cy + 10.0f, 250.0f, 20.0f};
        alg_canvas_push_clip_rect(cv, &nr);
        alg_canvas_draw_text_sized(cv, canvas_w, bd.target_label.c_str(), &nr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.4f);
        alg_canvas_pop_clip(cv);
        draw_pill_badge(cv, canvas_w, x + 272.0f, cy + 10.0f, 20.0f, bd.format_label.c_str(),
                        badge_fill(p.accent_2, p.dark), badge_fg(p.accent_2, p.dark),
                        badge_border(p.accent_2, p.dark), 10.6f, 7.0f);

        std::string preview_libs;
        for (std::size_t j = 0; j < bd.imports.size() && j < 5; ++j) {
            if (j > 0) preview_libs += " · ";
            preview_libs += bd.imports[j].name;
        }
        if (bd.imports.size() > 5) preview_libs += " …";
        const alg_rect pr{x + 16.0f, cy + 36.0f, w - 32.0f, 20.0f};
        alg_canvas_push_clip_rect(cv, &pr);
        alg_canvas_draw_text_sized(cv, canvas_w, preview_libs.empty() ? "无动态导入" : preview_libs.c_str(),
                                   &pr, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);

        const std::string stat = std::to_string(bd.imports.size()) + " 库 / " +
                                 std::to_string(bd.total_imported_functions()) + " 导入 / " +
                                 std::to_string(bd.exports.size()) + " 导出";
        const alg_rect sr{x + w - 210.0f, cy + 10.0f, 194.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, stat.c_str(), &sr, p.text_secondary,
                                   ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.6f);
        y += ch + 10.0f;
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_binary_overview(alg_canvas* cv, const BinaryDepsInfo& bin,
                                       const std::string& key_prefix, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float h_off = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_action_button(cv, canvas_w, bx, y + h_off, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const alg_rect hr{bx, y + h_off, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, bin.target_label.c_str(), &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 17.5f);
    y += 42.0f;

    std::vector<std::pair<std::string, std::string>> mrows;
    mrows.emplace_back("文件名", bin.filename);
    mrows.emplace_back("二进制格式", bin.format_label);
    mrows.emplace_back("子系统", bin.subsystem);
    mrows.emplace_back("文件体积", format_byte_size(bin.file_bytes));
    mrows.emplace_back("导入统计", std::to_string(bin.imports.size()) + " 个库 · " +
                                   std::to_string(bin.total_imported_functions()) + " 个导入函数");
    mrows.emplace_back("导出符号", std::to_string(bin.exports.size()) + " 个导出函数");
    if (!bin.soname.empty())  mrows.emplace_back("SONAME / 导出名", bin.soname);
    if (!bin.runpath.empty()) mrows.emplace_back("RPATH / RUNPATH", bin.runpath);
    mrows.emplace_back("文件路径", edk::pkg::path_to_utf8(bin.path));
    y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(1), w, "二进制静态头部信息（零执行）", mrows, p) + 16.0f;

    const float list_off = card_enter_offset(2);
    const std::string ihdr = "导入的动态库 DLL / SO (" + std::to_string(bin.imports.size()) + ") — 点击查看全部导入函数";
    const alg_rect ihr{x, y + list_off, w, 24.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, ihdr.c_str(), &ihr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.6f);
    y += 32.0f;

    const bool is_standalone = (key_prefix == "bin");
    const float row_h = 40.0f;
    for (std::size_t i = 0; i < bin.imports.size(); ++i) {
        const auto& il = bin.imports[i];
        const float ry = y + list_off;
        const alg_rect rr{x, ry, w, row_h - 4.0f};
        const std::string tkey = is_standalone
                                     ? ("bin:imp:" + std::to_string(i))
                                     : ("lib:binimp:" + key_prefix.substr(8) + ":" + std::to_string(i));
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, tkey});
        draw_elevated_card(cv, rr, 9.0f, p, pt_in_rect(pointer_x, pointer_y, rr) ? 0.7f : 0.0f);

        const alg_rect nr{x + 14.0f, ry, 232.0f, row_h - 4.0f};
        alg_canvas_push_clip_rect(cv, &nr);
        alg_canvas_draw_text_sized(cv, canvas_w, il.name.c_str(), &nr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.6f);
        alg_canvas_pop_clip(cv);
        if (il.delay_load) {
            draw_pill_badge(cv, canvas_w, x + 250.0f, ry + 8.0f, 20.0f, "延迟加载",
                            badge_fill(p.amber, p.dark), badge_fg(p.amber, p.dark),
                            badge_border(p.amber, p.dark), 10.4f, 7.0f);
        }

        std::string fprev;
        for (std::size_t k = 0; k < il.functions.size() && k < 4; ++k) {
            if (k > 0) fprev += ", ";
            fprev += il.functions[k].name;
        }
        if (il.functions.size() > 4) fprev += " …";
        const float px = il.delay_load ? (x + 330.0f) : (x + 250.0f);
        const alg_rect fr{px, ry, std::max(50.0f, (x + w - 104.0f) - px), row_h - 4.0f};
        alg_canvas_push_clip_rect(cv, &fr);
        alg_canvas_draw_text_sized(cv, canvas_w, fprev.empty() ? "DT_NEEDED 共享库" : fprev.c_str(),
                                   &fr, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.6f);
        alg_canvas_pop_clip(cv);

        const std::string cnt = std::to_string(il.functions.size()) + " 函数 ↗";
        const alg_rect cr{x + w - 98.0f, ry, 84.0f, row_h - 4.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, cnt.c_str(), &cr, p.rose,
                                   ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.8f);
        y += row_h;
    }

    if (!bin.exports.empty()) {
        y += 10.0f;
        const std::string ekey = is_standalone ? "bin:exports" : ("lib:binexp:" + key_prefix.substr(8));
        draw_action_button(cv, canvas_w, x, y + list_off, 32.0f,
                           ("查看导出符号表 (" + std::to_string(bin.exports.size()) + ") →").c_str(),
                           -1, HIT_SELECT_TREE_KEY, ekey, hover_hit_id, hit_buttons, p, false, p.emerald);
        y += 44.0f;
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_binary_import_funcs(alg_canvas* cv, const BinaryDepsInfo& bin,
                                           int32_t imp_idx, const Palette& p) {
    if (imp_idx < 0 || static_cast<size_t>(imp_idx) >= bin.imports.size()) return;
    const auto& il = bin.imports[static_cast<size_t>(imp_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float h_off = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_action_button(cv, canvas_w, bx, y + h_off, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const std::string heading = il.name + "  (" + std::to_string(il.functions.size()) + " 个导入函数)";
    const alg_rect hr{bx, y + h_off, std::max(140.0f, x + w - bx - 144.0f), 30.0f};
    alg_canvas_push_clip_rect(cv, &hr);
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    alg_canvas_pop_clip(cv);

    if (!il.functions.empty()) {
        std::ostringstream all;
        for (const auto& fn : il.functions) {
            all << fn.name;
            if (!fn.version.empty()) all << "@" << fn.version;
            all << "\n";
        }
        draw_action_button(cv, canvas_w, x + w - 134.0f, y + h_off, 30.0f, "复制全部函数", 0, HIT_COPY_TEXT,
                           "已复制 " + il.name + " 的全部导入函数\n" + all.str(),
                           hover_hit_id, hit_buttons, p, true);
    }
    y += 38.0f;

    const std::string sub = "来源二进制: " + bin.target_label + "  ·  " + bin.format_label +
                            (il.delay_load ? "  ·  延迟加载 (Delay-Load)" : "");
    const alg_rect subr{x, y + h_off, w, 20.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, sub.c_str(), &subr, p.text_muted,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
    y += 28.0f;

    const float list_off = card_enter_offset(1);
    if (il.functions.empty()) {
        const alg_rect em{x, y + list_off, w, 52.0f};
        draw_elevated_card(cv, em, 11.0f, p);
        const alg_rect et{x + 16.0f, y + list_off, w - 32.0f, 52.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "该共享库通过 DT_NEEDED 声明依赖，符号未绑定独立版本号（请查看「未绑定版本动态符号」节点）",
                                   &et, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.2f);
        detail_max_scroll = 0.0f;
        return;
    }

    const alg_rect th{x, y + list_off, w, 30.0f};
    alg_canvas_fill_round_rect(cv, &th, 8.0f, p.surface);
    const alg_rect c1{x + 12.0f, y + list_off, 52.0f, 30.0f};
    const alg_rect c2{x + 68.0f, y + list_off, std::max(140.0f, w - 230.0f), 30.0f};
    const alg_rect c3{x + w - 156.0f, y + list_off, 144.0f, 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "#", &c1, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "导入函数名（点击单行即可复制）", &c2, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "Hint / 序号 / 版本", &c3, p.text_muted, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.4f);
    y += 35.0f;

    const float row_h = 35.0f;
    const float list_top = y;
    const float vis_top = detail_pane_rect.y - row_h;
    const float vis_bot = detail_pane_rect.y + detail_pane_rect.h + row_h;

    for (std::size_t i = 0; i < il.functions.size(); ++i) {
        const float ry = list_top + static_cast<float>(i) * row_h + list_off;
        if (ry + row_h < vis_top || ry > vis_bot) continue;
        const auto& fn = il.functions[i];
        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_COPY_TEXT, "已复制函数名 " + fn.name + "\n" + fn.name});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (i % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 52.0f, row_h - 2.0f};
        const alg_rect r2{x + 68.0f, ry, std::max(140.0f, w - 230.0f), row_h - 2.0f};
        const alg_rect r3{x + w - 156.0f, ry, 144.0f, row_h - 2.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, std::to_string(i + 1).c_str(), &r1, p.text_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, fn.name.c_str(), &r2, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        std::string meta = !fn.version.empty()
                               ? fn.version
                               : (fn.by_ordinal ? ("序号 #" + std::to_string(fn.ordinal))
                                                : ("Hint " + std::to_string(fn.ordinal)));
        alg_canvas_draw_text_sized(cv, canvas_w, meta.c_str(), &r3, p.text_muted,
                                   ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.4f);
    }

    const float total_h = (list_top + sy - (detail_pane_rect.y + 18.0f)) +
                          static_cast<float>(il.functions.size()) * row_h + 24.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_binary_exports(alg_canvas* cv, const BinaryDepsInfo& bin, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float h_off = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_action_button(cv, canvas_w, bx, y + h_off, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const std::string heading = bin.filename + " 导出符号表 (" + std::to_string(bin.exports.size()) + ")";
    const alg_rect hr{bx, y + h_off, std::max(140.0f, x + w - bx - 144.0f), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);

    if (!bin.exports.empty()) {
        std::ostringstream all;
        for (const auto& ex : bin.exports) all << ex.name << "\n";
        draw_action_button(cv, canvas_w, x + w - 134.0f, y + h_off, 30.0f, "复制全部导出", 0, HIT_COPY_TEXT,
                           "已复制全部导出符号\n" + all.str(),
                           hover_hit_id, hit_buttons, p, true, p.emerald);
    }
    y += 42.0f;

    const float list_off = card_enter_offset(1);
    const float row_h = 35.0f;
    const float list_top = y;
    const float vis_top = detail_pane_rect.y - row_h;
    const float vis_bot = detail_pane_rect.y + detail_pane_rect.h + row_h;
    for (std::size_t i = 0; i < bin.exports.size(); ++i) {
        const float ry = list_top + static_cast<float>(i) * row_h + list_off;
        if (ry + row_h < vis_top || ry > vis_bot) continue;
        const auto& ex = bin.exports[i];
        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_COPY_TEXT, "已复制导出符号 " + ex.name + "\n" + ex.name});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (i % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 54.0f, row_h - 2.0f};
        const alg_rect r2{x + 70.0f, ry, std::max(140.0f, w - 168.0f), row_h - 2.0f};
        const alg_rect r3{x + w - 90.0f, ry, 78.0f, row_h - 2.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, std::to_string(i + 1).c_str(), &r1, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, ex.name.c_str(), &r2, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        alg_canvas_draw_text_sized(cv, canvas_w, ("#" + std::to_string(ex.ordinal)).c_str(), &r3, p.emerald, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.4f);
    }

    const float total_h = (list_top + sy - (detail_pane_rect.y + 18.0f)) +
                          static_cast<float>(bin.exports.size()) * row_h + 24.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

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
