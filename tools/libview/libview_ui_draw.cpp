#include "libview_ui_paint_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace libview::ui::detail {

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
                       edk::platform::os_mask_t mask, const Palette& p, bool on_dark_surface) {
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
                         bool primary, alg_color tint,
                         float font_pt) {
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

std::string collapse_single_line(std::string_view sv, std::size_t max_bytes) {
    std::string out;
    out.reserve(std::min(sv.size(), max_bytes));
    bool prev_ws = false;
    std::size_t i = 0;
    while (i < sv.size()) {
        const unsigned char c = static_cast<unsigned char>(sv[i]);
        if (c == '\r' || c == '\n' || c == '\t') {
            if (!prev_ws && !out.empty()) out.push_back(' ');
            prev_ws = true;
            ++i;
            continue;
        }
        std::size_t clen = 1;
        if ((c & 0xE0u) == 0xC0u) clen = 2;
        else if ((c & 0xF0u) == 0xE0u) clen = 3;
        else if ((c & 0xF8u) == 0xF0u) clen = 4;
        clen = std::min(clen, sv.size() - i);
        if (out.size() + clen > max_bytes) {
            out += "…";
            break;
        }
        out.append(sv.data() + i, clen);
        prev_ws = (c == ' ');
        i += clen;
    }
    return out;
}

std::string format_ec_ver(const std::string& ver) {
    if (ver.empty()) return {};
    if (ver[0] == 'v' || ver[0] == 'V') return ver;
    return "v" + ver;
}

float draw_ec_action_btn(alg_canvas* cv, alg_widget owner, float x, float y, float h,
                         const char* label, int icon_kind, int32_t hit_id,
                         std::string payload, int32_t hover_hit_id,
                         std::vector<HitButton>& hits, const Palette& p,
                         bool primary, alg_color tint,
                         float font_pt) {
    const float text_w = std::ceil(estimate_utf8_text_width(label ? label : "", font_pt));
    const float icon_pad = (icon_kind >= 0) ? 18.0f : 0.0f;
    const float w = std::max(66.0f, text_w + icon_pad + 22.0f);
    const alg_rect r{x, y, w, h};
    hits.push_back(HitButton{r, hit_id, std::move(payload)});
    const bool hov = (hover_hit_id == hit_id);

    const alg_color ac = (tint.a > 0) ? tint : p.emerald;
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

} // namespace libview::ui::detail

namespace libview::ui {
using namespace detail;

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

} // namespace libview::ui
