#include "libview_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace libview::ui {

namespace {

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

std::string collapse_single_line(std::string_view sv, std::size_t max_bytes = 120) {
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
                         bool primary = false, alg_color tint = rgba(0, 0, 0, 0),
                         float font_pt = 11.8f) {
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

float draw_ec_kv_card(alg_canvas* cv, alg_widget owner, float x, float y, float w,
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

// EcModule Detail Dispatch

void LibViewApp::paint_ec_detail(alg_canvas* cv, const TreeNode& node, const Palette& p) {
    switch (node.kind) {
        case TreeNodeKind::EcInfo:
            paint_ec_overview(cv, p);
            break;
        case TreeNodeKind::EcDepsOverview:
            paint_ec_deps_overview(cv, p);
            break;
        case TreeNodeKind::EcClassGroup:
            paint_ec_type_list(cv, /*classes_only=*/true, p);
            break;
        case TreeNodeKind::EcDatatypeGroup:
            paint_ec_type_list(cv, /*classes_only=*/false, p);
            break;
        case TreeNodeKind::EcTypeItem:
            paint_ec_type_detail(cv, node.item_index, p);
            break;
        case TreeNodeKind::EcSubGroup:
            paint_ec_sub_list(cv, -1, p);
            break;
        case TreeNodeKind::EcAssemblyBranch:
            paint_ec_sub_list(cv, node.item_index, p);
            break;
        case TreeNodeKind::EcSubItem:
            paint_ec_sub_detail(cv, node.item_index, p);
            break;
        case TreeNodeKind::EcConstGroup:
            paint_ec_const_list(cv, EcConstantItem::Kind::Constant, "模块常量", p);
            break;
        case TreeNodeKind::EcGlobalGroup:
            paint_ec_const_list(cv, EcConstantItem::Kind::Global, "全局变量", p);
            break;
        case TreeNodeKind::EcDllGroup:
            paint_ec_const_list(cv, EcConstantItem::Kind::DllCommand, "全部导入 DLL 命令", p);
            break;
        case TreeNodeKind::EcDllLibBranch:
            paint_ec_dll_lib_funcs(cv, node.item_index, p);
            break;
        case TreeNodeKind::EcResourceGroup:
            paint_ec_const_list(cv, EcConstantItem::Kind::Picture, "图片与声音资源", p);
            break;
        case TreeNodeKind::EcConstItem:
            paint_ec_const_detail(cv, node.item_index, p);
            break;
        case TreeNodeKind::EcSectionsJson:
            paint_ec_sections(cv, p);
            break;
        default:
            paint_ec_overview(cv, p);
            break;
    }
}

// EcModule Overview (Generous Typography + Staggered Spring Entrance Wave)

void LibViewApp::paint_ec_overview(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    // 1. Matte Pine-Slate 3D Hero Card (132px, slot 0)
    const float hero_h = 132.0f;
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
    const alg_color ec_h1 = p.dark ? rgba(0x16, 0x22, 0x24) : rgba(0x18, 0x2E, 0x30);
    const alg_color ec_h2 = p.dark ? rgba(0x1B, 0x2B, 0x2D) : rgba(0x21, 0x3D, 0x40);
    alg_canvas_fill_round_rect_gradient(cv, &hero_rect, 14.0f, ec_h1, ec_h2, 1);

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

    const std::string ver_disp = format_ec_ver(ec_mod.version_str);
    const std::string title = (ec_mod.name.empty() ? ec_mod.file_stem : ec_mod.name) +
                              (ver_disp.empty() ? "" : (" " + ver_disp));
    const float tw = std::min(w - 270.0f, std::ceil(estimate_utf8_text_width(title, 19.0f)) + 10.0f);
    const alg_rect htr{x + 20.0f, hy + 14.0f, std::max(100.0f, tw), 28.0f};
    alg_canvas_push_clip_rect(cv, &htr);
    alg_canvas_draw_text_sized(cv, canvas_w, title.c_str(), &htr, p.hero_text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    alg_canvas_pop_clip(cv);

    float bx = x + 20.0f + tw + 8.0f;
    if (bx < x + w - 236.0f) {
        const std::string enc = ec_mod.charset_name.empty() ? "GBK" : ec_mod.charset_name;
        bx += draw_pill_badge(cv, canvas_w, bx, hy + 17.0f, 22.0f, enc.c_str(),
                              rgba(255, 255, 255, 20), rgba(241, 245, 249, 238),
                              rgba(255, 255, 255, 34), 10.8f, 8.0f) + 6.0f;
    }
    if ((ec_mod.protected_module || ec_mod.was_encrypted) && bx < x + w - 180.0f) {
        draw_pill_badge(cv, canvas_w, bx, hy + 17.0f, 22.0f,
                        ec_mod.protected_module ? "WTLE 保护" : "加密",
                        rgba(224, 159, 62, 55), rgba(253, 230, 138, 245),
                        rgba(224, 159, 62, 95), 10.8f, 8.0f);
    }

    if (!ec_mod.sha256_hex.empty()) {
        const alg_rect sb{x + w - 130.0f, hy + 14.0f, 110.0f, 28.0f};
        hit_buttons.push_back(HitButton{sb, HIT_HERO_COPY_GUID, ec_mod.sha256_hex});
        const bool sh = (hover_hit_id == HIT_HERO_COPY_GUID);
        alg_canvas_fill_round_rect(cv, &sb, 7.0f, rgba(255, 255, 255, sh ? 38 : 20));
        alg_canvas_stroke_round_rect(cv, &sb, 7.0f, rgba(255, 255, 255, 42), 1.0f);
        draw_copy_icon(cv, sb.x + 13.0f, sb.y + 14.0f, 11.0f, rgba(255, 255, 255, 235));
        const alg_rect str{sb.x + 21.0f, sb.y, sb.w - 26.0f, sb.h};
        alg_canvas_draw_text_sized(cv, canvas_w, "复制 SHA256", &str, rgba(255, 255, 255, 240),
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 11.0f);
    }

    const std::string desc = ec_mod.description.empty() ? "无模块备注说明" : collapse_single_line(ec_mod.description, 220);
    const auto dlines = wrap_utf8_lines(cv, canvas_w, desc, w - 40.0f, 12.4f, 2);
    for (std::size_t i = 0; i < dlines.size(); ++i) {
        const alg_rect dr{x + 20.0f, hy + 49.0f + static_cast<float>(i) * 20.0f, w - 40.0f, 19.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, dlines[i].c_str(), &dr, p.hero_subtext,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
    }

    char foot[160];
    std::snprintf(foot, sizeof(foot), "零执行静态解析  ·  %s  ·  %zu 段  ·  %.1f ms",
                  format_byte_size(ec_mod.file_bytes).c_str(), ec_mod.sections.size(), ec_mod.load_ms);
    const alg_rect ftr{x + 20.0f, hy + hero_h - 30.0f, w - 40.0f, 20.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, foot, &ftr, rgba(203, 213, 225, 205),
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.0f);
    if (tilted) alg_canvas_pop_transform(cv);
    y += hero_h + 14.0f;

    // 2. 4 Responsive Stat Cards (78px tall, staggered wave slot 1)
    const float gap = 12.0f;
    const int cols = (w >= 580.0f) ? 4 : 2;
    const float cw = (w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    const float ch = 78.0f;
    struct StatCard { const char* title; std::string val; std::string sub; float ratio; alg_color col; };
    const StatCard stats[4] = {
        {"公开子程序", std::to_string(ec_mod.public_sub_count),
         "共 " + std::to_string(ec_mod.total_sub_count) + " 个",
         ec_mod.total_sub_count > 0 ? clampf(static_cast<float>(ec_mod.public_sub_count) / static_cast<float>(ec_mod.total_sub_count), 0.12f, 1.0f) : 0.0f,
         p.emerald},
        {"类与类型", std::to_string(ec_mod.public_class_count + ec_mod.public_datatype_count),
         std::to_string(ec_mod.public_class_count) + " 类 · " + std::to_string(ec_mod.public_datatype_count) + " 类型",
         ec_mod.types_and_classes.empty() ? 0.0f : 0.78f, p.accent_violet},
        {"导入 DLL", std::to_string(ec_dll_groups.size()) + " 库",
         std::to_string(ec_mod.public_dll_count) + " 个 API 函数",
         ec_dll_groups.empty() ? 0.0f : 0.80f, p.rose},
        {"依赖支持库", std::to_string(ec_mod.installed_lib_count) + " / " + std::to_string(ec_mod.required_libs.size()),
         ec_mod.installed_lib_count == static_cast<int>(ec_mod.required_libs.size()) ? "全部就绪" : "有缺失",
         ec_mod.required_libs.empty() ? 1.0f : clampf(static_cast<float>(ec_mod.installed_lib_count) / static_cast<float>(ec_mod.required_libs.size()), 0.15f, 1.0f),
         p.accent},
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

    // 3. Complete Module Metadata & Language Encoding Card (slot 2)
    std::vector<std::pair<std::string, std::string>> mrows;
    mrows.emplace_back("模块名称", ec_mod.name.empty() ? ec_mod.file_stem : ec_mod.name);
    mrows.emplace_back("模块版本", ver_disp.empty() ? "-" : ver_disp);
    mrows.emplace_back("语言与编码", ec_mod.charset_name.empty() ? "GBK (简体中文)" : ec_mod.charset_name);
    mrows.emplace_back("文件类型", ec_mod.file_type_name.empty() ? "易模块" : ec_mod.file_type_name);
    mrows.emplace_back("编译目标", ec_mod.target_name.empty() ? "Windows" : ec_mod.target_name);
    mrows.emplace_back("安全保护", ec_mod.protected_module ? "WTLE 加固保护" : (ec_mod.was_encrypted ? "加密存储" : "标准明文模块"));
    if (!ec_mod.author.empty())    mrows.emplace_back("作者", collapse_single_line(ec_mod.author, 56));
    if (!ec_mod.email.empty())     mrows.emplace_back("电子邮箱", collapse_single_line(ec_mod.email, 56));
    if (!ec_mod.homepage.empty())  mrows.emplace_back("主页地址", collapse_single_line(ec_mod.homepage, 56));
    if (!ec_mod.copyright.empty()) mrows.emplace_back("版权信息", collapse_single_line(ec_mod.copyright, 68));
    if (!ec_mod.sha256_hex.empty()) {
        mrows.emplace_back("SHA-256", ec_mod.sha256_hex.substr(0, std::min<size_t>(28, ec_mod.sha256_hex.size())) + "…");
    }
    mrows.emplace_back("文件路径", edk::pkg::path_to_utf8(ec_mod.opened_path));
    y += draw_ec_kv_card(cv, canvas_w, x, y + card_enter_offset(2), w, "模块基本信息与语言编码", mrows, p) + 14.0f;

    // 4. Required Support Libraries + Top Imported DLLs Preview Card (slot 3)
    if (!ec_mod.required_libs.empty() || !ec_dll_groups.empty()) {
        const float dy = y + card_enter_offset(3);
        const size_t shown_dlls = std::min<size_t>(ec_dll_groups.size(), 6);
        const float rh = 36.0f;
        const float lh = 46.0f + static_cast<float>(ec_mod.required_libs.size() + (shown_dlls > 0 ? 1 : 0)) * rh + 10.0f;
        const alg_rect lc{x, dy, w, lh};
        draw_elevated_card(cv, lc, 12.0f, p);
        const alg_rect lhr{x + 16.0f, dy + 11.0f, w - 140.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "模块依赖摘要（支持库 & 导入 DLL/SO）", &lhr, p.text,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.0f);
        draw_ec_action_btn(cv, canvas_w, x + w - 114.0f, dy + 7.0f, 26.0f, "全部依赖 →", -1,
                           HIT_SELECT_TREE_KEY, "ec:deps", hover_hit_id, hit_buttons, p, false, rgba(0, 0, 0, 0), 11.4f);
        const alg_rect lsep{x + 16.0f, dy + 38.0f, w - 32.0f, 1.0f};
        alg_canvas_fill_rect(cv, &lsep, p.hairline);

        float ly = dy + 44.0f;
        for (const auto& rl : ec_mod.required_libs) {
            const alg_rect rr{x + 12.0f, ly, w - 24.0f, rh - 3.0f};
            if (rl.installed && !rl.installed_pkg_dir.empty()) {
                hit_buttons.push_back(HitButton{rr, HIT_EC_OPEN_LIB, edk::pkg::path_to_utf8(rl.installed_pkg_dir)});
                if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
            }
            const std::string nm = "支持库 · " + (rl.display_name.empty() ? rl.file_stem : rl.display_name) +
                                   " (" + rl.file_stem + " " + rl.version_str + ")";
            const alg_rect nr{x + 16.0f, ly, w - 134.0f, rh - 3.0f};
            alg_canvas_push_clip_rect(cv, &nr);
            alg_canvas_draw_text_sized(cv, canvas_w, nm.c_str(), &nr, p.text,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            const alg_color sc = rl.installed ? p.emerald : p.rose;
            draw_pill_badge(cv, canvas_w, x + w - 96.0f, ly + 6.5f, 20.0f,
                            rl.installed ? "已安装 ↗" : "未安装",
                            badge_fill(sc, p.dark), badge_fg(sc, p.dark),
                            badge_border(sc, p.dark), 10.6f, 7.5f);
            ly += rh;
        }
        if (shown_dlls > 0) {
            float dx = x + 16.0f;
            const alg_rect dlb{dx, ly, 86.0f, rh - 3.0f};
            alg_canvas_draw_text_sized(cv, canvas_w, "导入动态库:", &dlb, p.text_muted,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            dx += 84.0f;
            for (std::size_t i = 0; i < shown_dlls; ++i) {
                const auto& dg = ec_dll_groups[i];
                const std::string lbl = dg.dll_name + " (" + std::to_string(dg.item_indices.size()) + ")";
                if (dx > x + w - 138.0f) break;
                const float pw = draw_pill_badge(cv, canvas_w, dx, ly + 6.5f, 20.0f, lbl.c_str(),
                                                 badge_fill(p.rose, p.dark), badge_fg(p.rose, p.dark),
                                                 badge_border(p.rose, p.dark), 10.6f, 7.5f);
                hit_buttons.push_back(HitButton{alg_rect{dx, ly + 6.5f, pw, 20.0f},
                                                HIT_SELECT_TREE_KEY, "ec:dll:" + std::to_string(i)});
                dx += pw + 6.0f;
            }
        }
        y += lh + 14.0f;
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

// EcModule Unified Dependencies Overview (Support Libs + Grouped DLLs/SOs)

void LibViewApp::paint_ec_deps_overview(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "模块依赖项总览（支持库 / DLL / SO / 嵌套模块）", &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    // 1. Required Support Libraries (slot 1)
    {
        const float cy = y + card_enter_offset(1);
        const float rh = 38.0f;
        const float lh = 46.0f + std::max<size_t>(1, ec_mod.required_libs.size()) * rh + 8.0f;
        const alg_rect lc{x, cy, w, lh};
        draw_elevated_card(cv, lc, 12.0f, p);
        const std::string t = "依赖支持库 (" + std::to_string(ec_mod.required_libs.size()) + ") — 点击已安装库可直接检查其二进制导入表";
        const alg_rect lhr{x + 16.0f, cy + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, t.c_str(), &lhr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.0f);
        const alg_rect lsep{x + 16.0f, cy + 37.0f, w - 32.0f, 1.0f};
        alg_canvas_fill_rect(cv, &lsep, p.hairline);

        float ly = cy + 44.0f;
        if (ec_mod.required_libs.empty()) {
            const alg_rect er{x + 16.0f, ly, w - 32.0f, rh};
            alg_canvas_draw_text_sized(cv, canvas_w, "无额外支持库依赖", &er, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.2f);
        } else {
            for (const auto& rl : ec_mod.required_libs) {
                const alg_rect rr{x + 12.0f, ly, w - 24.0f, rh - 3.0f};
                if (rl.installed && !rl.installed_pkg_dir.empty()) {
                    hit_buttons.push_back(HitButton{rr, HIT_EC_OPEN_LIB, edk::pkg::path_to_utf8(rl.installed_pkg_dir)});
                    if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
                }
                const std::string nm = (rl.display_name.empty() ? rl.file_stem : rl.display_name) +
                                       " (" + rl.file_stem + " " + rl.version_str + ")";
                const alg_rect nr{x + 16.0f, ly, 260.0f, rh - 3.0f};
                alg_canvas_push_clip_rect(cv, &nr);
                alg_canvas_draw_text_sized(cv, canvas_w, nm.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
                alg_canvas_pop_clip(cv);
                const alg_rect gr{x + 282.0f, ly, std::max(60.0f, w - 392.0f), rh - 3.0f};
                alg_canvas_push_clip_rect(cv, &gr);
                alg_canvas_draw_text_sized(cv, canvas_w, rl.guid.c_str(), &gr, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
                alg_canvas_pop_clip(cv);
                const alg_color sc = rl.installed ? p.emerald : p.rose;
                draw_pill_badge(cv, canvas_w, x + w - 96.0f, ly + 7.0f, 20.0f,
                                rl.installed ? "已安装 ↗" : "未安装",
                                badge_fill(sc, p.dark), badge_fg(sc, p.dark),
                                badge_border(sc, p.dark), 10.6f, 7.5f);
                ly += rh;
            }
        }
        y += lh + 16.0f;
    }

    // 2. Imported External DLL / SO Libraries (grouped, slot 2)
    {
        const float list_off = card_enter_offset(2);
        size_t total_dll_decls = 0;
        for (const auto& dg : ec_dll_groups) total_dll_decls += dg.item_indices.size();
        const std::string dh = "导入的外部动态库 DLL / SO (" + std::to_string(ec_dll_groups.size()) +
                               " 个库 · 共 " + std::to_string(total_dll_decls) +
                               " 处导入 / " + std::to_string(ec_mod.public_dll_count) + " 公开) — 点击展开函数表";
        const alg_rect dhr{x, y + list_off, w, 24.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, dh.c_str(), &dhr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.4f);
        y += 32.0f;

        if (ec_dll_groups.empty()) {
            const alg_rect em{x, y + list_off, w, 46.0f};
            draw_elevated_card(cv, em, 11.0f, p);
            const alg_rect et{x + 16.0f, y + list_off, w - 32.0f, 46.0f};
            alg_canvas_draw_text_sized(cv, canvas_w, "该模块未声明任何外部 DLL / SO 导入命令", &et, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.2f);
            y += 58.0f;
        } else {
            const float row_h = 40.0f;
            for (std::size_t gi = 0; gi < ec_dll_groups.size(); ++gi) {
                const auto& dg = ec_dll_groups[gi];
                const float ry = y + list_off;
                const alg_rect rr{x, ry, w, row_h - 4.0f};
                hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:dll:" + std::to_string(gi)});
                draw_elevated_card(cv, rr, 9.0f, p, pt_in_rect(pointer_x, pointer_y, rr) ? 0.7f : 0.0f);

                const alg_rect nr{x + 14.0f, ry, 186.0f, row_h - 4.0f};
                alg_canvas_push_clip_rect(cv, &nr);
                alg_canvas_draw_text_sized(cv, canvas_w, dg.dll_name.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.6f);
                alg_canvas_pop_clip(cv);

                const alg_color tag_c = dg.is_unix_so ? p.emerald : p.accent;
                draw_pill_badge(cv, canvas_w, x + 206.0f, ry + 8.0f, 20.0f, dg.is_unix_so ? "ELF .so" : "Win32 DLL",
                                badge_fill(tag_c, p.dark), badge_fg(tag_c, p.dark),
                                badge_border(tag_c, p.dark), 10.4f, 7.0f);

                std::string apiprev;
                for (std::size_t k = 0; k < dg.item_indices.size() && k < 4; ++k) {
                    const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(dg.item_indices[k])];
                    if (k > 0) apiprev += ", ";
                    apiprev += it.dll_api.empty() ? it.name : it.dll_api;
                }
                if (dg.item_indices.size() > 4) apiprev += " …";
                const alg_rect pr{x + 296.0f, ry, std::max(50.0f, w - 404.0f), row_h - 4.0f};
                alg_canvas_push_clip_rect(cv, &pr);
                alg_canvas_draw_text_sized(cv, canvas_w, apiprev.c_str(), &pr, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.6f);
                alg_canvas_pop_clip(cv);

                const std::string cnt = std::to_string(dg.item_indices.size()) + " 函数 ↗";
                const alg_rect cr{x + w - 98.0f, ry, 84.0f, row_h - 4.0f};
                alg_canvas_draw_text_sized(cv, canvas_w, cnt.c_str(), &cr, p.rose, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.8f);
                y += row_h;
            }
        }
    }

    // 3. Nested Modules (if any, slot 3)
    if (!ec_mod.nested_modules.empty()) {
        y += 12.0f;
        std::vector<std::pair<std::string, std::string>> nrows;
        for (std::size_t i = 0; i < ec_mod.nested_modules.size(); ++i) {
            nrows.emplace_back("嵌套模块 #" + std::to_string(i + 1), ec_mod.nested_modules[i]);
        }
        y += draw_ec_kv_card(cv, canvas_w, x, y + card_enter_offset(3), w, "嵌套引用的子模块", nrows, p) + 14.0f;
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

// EcModule Per-DLL Imported Functions Table (`ec:dll:<group_idx>`)

void LibViewApp::paint_ec_dll_lib_funcs(alg_canvas* cv, int32_t dll_group_idx, const Palette& p) {
    if (dll_group_idx < 0 || static_cast<size_t>(dll_group_idx) >= ec_dll_groups.size()) return;
    const auto& dg = ec_dll_groups[static_cast<size_t>(dll_group_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    std::vector<int32_t> vis_items;
    for (int32_t idx : dg.item_indices) {
        if (!ec_public_only || ec_mod.consts_and_dlls[static_cast<size_t>(idx)].is_public) {
            vis_items.push_back(idx);
        }
    }

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_ec_action_btn(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const std::string heading = dg.dll_name + "  (" + std::to_string(vis_items.size()) + " 个导入函数)";
    const alg_rect hr{bx, y + s0, std::max(140.0f, x + w - bx - 144.0f), 30.0f};
    alg_canvas_push_clip_rect(cv, &hr);
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    alg_canvas_pop_clip(cv);

    if (!vis_items.empty()) {
        std::ostringstream all;
        for (int32_t idx : vis_items) {
            const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(idx)];
            all << (it.dll_api.empty() ? it.name : it.dll_api) << "  // " << it.name << "\n";
        }
        draw_ec_action_btn(cv, canvas_w, x + w - 134.0f, y + s0, 30.0f, "复制全部 API", 0, HIT_COPY_TEXT,
                           "已复制 " + dg.dll_name + " 全部导入函数\n" + all.str(),
                           hover_hit_id, hit_buttons, p, true, p.rose);
    }
    y += 40.0f;

    const float list_off = card_enter_offset(1);
    const alg_rect th{x, y + list_off, w, 30.0f};
    alg_canvas_fill_round_rect(cv, &th, 8.0f, p.surface);
    const alg_rect c1{x + 12.0f, y + list_off, 196.0f, 30.0f};
    const alg_rect c2{x + 212.0f, y + list_off, 204.0f, 30.0f};
    const alg_rect c3{x + 420.0f, y + list_off, 86.0f, 30.0f};
    const alg_rect c4{x + 510.0f, y + list_off, std::max(50.0f, w - 522.0f), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "模块命令名", &c1, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "库中导出函数 (API)", &c2, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "返回值", &c3, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "参数 / 说明", &c4, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    y += 35.0f;

    const float row_h = 36.0f;
    const float list_top = y;
    const float vis_top = detail_pane_rect.y - row_h;
    const float vis_bot = detail_pane_rect.y + detail_pane_rect.h + row_h;

    for (std::size_t k = 0; k < vis_items.size(); ++k) {
        const float ry = list_top + static_cast<float>(k) * row_h + list_off;
        if (ry + row_h < vis_top || ry > vis_bot) continue;
        const int32_t ci = vis_items[k];
        const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(ci)];
        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:const:" + std::to_string(ci)});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (k % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 192.0f, row_h - 2.0f};
        const alg_rect r2{x + 212.0f, ry, 200.0f, row_h - 2.0f};
        const alg_rect r3{x + 420.0f, ry, 82.0f, row_h - 2.0f};
        const alg_rect r4{x + 510.0f, ry, std::max(50.0f, w - 522.0f), row_h - 2.0f};
        alg_canvas_push_clip_rect(cv, &r1);
        alg_canvas_draw_text_sized(cv, canvas_w, it.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, it.dll_api.empty() ? "-" : it.dll_api.c_str(), &r2, p.rose, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
        alg_canvas_pop_clip(cv);
        alg_canvas_push_clip_rect(cv, &r3);
        alg_canvas_draw_text_sized(cv, canvas_w, it.type_label.c_str(), &r3, p.emerald, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.6f);
        alg_canvas_pop_clip(cv);
        const std::string info = std::to_string(it.dll_args.size()) + " 参" +
                                 (it.remark.empty() ? "" : (" · " + collapse_single_line(it.remark, 60)));
        alg_canvas_push_clip_rect(cv, &r4);
        alg_canvas_draw_text_sized(cv, canvas_w, info.c_str(), &r4, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.6f);
        alg_canvas_pop_clip(cv);
    }

    const float total_h = (list_top + sy - (detail_pane_rect.y + 18.0f)) +
                          static_cast<float>(vis_items.size()) * row_h + 22.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

// EcModule Subroutine / Class / Constant / Section Views

void LibViewApp::paint_ec_sub_list(alg_canvas* cv, int32_t asm_idx, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    std::vector<int32_t> indices;
    std::string heading;
    if (asm_idx >= 0 && static_cast<size_t>(asm_idx) < ec_assemblies.size()) {
        const auto& ag = ec_assemblies[static_cast<size_t>(asm_idx)];
        for (int32_t sid : ag.sub_indices) {
            if (!ec_public_only || ec_mod.subroutines[static_cast<size_t>(sid)].is_public) indices.push_back(sid);
        }
        heading = "程序集 · " + ag.name + " (" + std::to_string(indices.size()) + ")";
    } else {
        for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.subroutines.size()); ++i) {
            const auto& s = ec_mod.subroutines[static_cast<size_t>(i)];
            if (s.is_class_method) continue;
            if (!ec_public_only || s.is_public) indices.push_back(i);
        }
        heading = std::string(ec_public_only ? "公开子程序 (" : "全部子程序 (") + std::to_string(indices.size()) + ")";
    }

    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const alg_rect th{x, y + list_off, w, 30.0f};
    alg_canvas_fill_round_rect(cv, &th, 8.0f, p.surface);
    const alg_rect c1{x + 12.0f, y + list_off, 210.0f, 30.0f};
    const alg_rect c2{x + 226.0f, y + list_off, 96.0f, 30.0f};
    const alg_rect c3{x + 326.0f, y + list_off, std::max(60.0f, w - 338.0f), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "子程序名", &c1, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "返回值", &c2, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    alg_canvas_draw_text_sized(cv, canvas_w, "备注说明（点击查看参数）", &c3, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.4f);
    y += 35.0f;

    const float row_h = 36.0f;
    const float list_top = y;
    const float vis_top = detail_pane_rect.y - row_h;
    const float vis_bot = detail_pane_rect.y + detail_pane_rect.h + row_h;

    for (std::size_t k = 0; k < indices.size(); ++k) {
        const float ry = list_top + static_cast<float>(k) * row_h + list_off;
        if (ry + row_h < vis_top || ry > vis_bot) continue;
        const int32_t sid = indices[k];
        const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:sub:" + std::to_string(sid)});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (k % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 206.0f, row_h - 2.0f};
        const alg_rect r2{x + 226.0f, ry, 92.0f, row_h - 2.0f};
        const alg_rect r3{x + 326.0f, ry, std::max(60.0f, w - 338.0f), row_h - 2.0f};
        alg_canvas_push_clip_rect(cv, &r1);
        alg_canvas_draw_text_sized(cv, canvas_w, sub.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, sub.return_type.c_str(), &r2, p.emerald, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
        const std::string rem = sub.remark.empty() ? "-" : collapse_single_line(sub.remark, 84);
        alg_canvas_push_clip_rect(cv, &r3);
        alg_canvas_draw_text_sized(cv, canvas_w, rem.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
    }

    const float total_h = (list_top + sy - (detail_pane_rect.y + 18.0f)) +
                          static_cast<float>(indices.size()) * row_h + 22.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_sub_detail(alg_canvas* cv, int32_t sub_idx, const Palette& p) {
    if (sub_idx < 0 || static_cast<size_t>(sub_idx) >= ec_mod.subroutines.size()) return;
    const auto& sub = ec_mod.subroutines[static_cast<size_t>(sub_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_ec_action_btn(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const std::string title = (sub.is_class_method && !sub.assembly_name.empty())
                                  ? (sub.assembly_name + "." + sub.name) : sub.name;
    const alg_rect tr{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, title.c_str(), &tr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 36.0f;

    float tx = x;
    const std::string ret_lbl = "返回: " + sub.return_type + (sub.return_type_index >= 0 ? " →" : "");
    const float ret_w = draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, ret_lbl.c_str(),
                                        badge_fill(p.emerald, p.dark), badge_fg(p.emerald, p.dark),
                                        badge_border(p.emerald, p.dark), 11.0f, 8.5f);
    if (sub.return_type_index >= 0) {
        hit_buttons.push_back(HitButton{alg_rect{tx, y + s0, ret_w, 22.0f},
                                        HIT_SELECT_TREE_KEY, "ec:type:" + std::to_string(sub.return_type_index)});
    }
    tx += ret_w + 6.0f;
    tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, sub.is_public ? "公开" : "私有",
                          badge_fill(sub.is_public ? p.accent : p.amber, p.dark),
                          badge_fg(sub.is_public ? p.accent : p.amber, p.dark),
                          badge_border(sub.is_public ? p.accent : p.amber, p.dark), 10.8f, 8.0f) + 6.0f;
    if (!sub.assembly_name.empty()) {
        const std::string own = std::string(sub.is_class_method ? "类: " : "程序集: ") + sub.assembly_name;
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, own.c_str(),
                              p.surface, p.text_secondary, p.card_border, 10.8f, 8.0f) + 6.0f;
    }
    {
        char mbuf[64];
        std::snprintf(mbuf, sizeof(mbuf), "%d 局部 · %d 语句", sub.local_count, sub.statement_count);
        draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, mbuf, p.surface, p.text_muted, p.card_border, 10.6f, 7.5f);
    }
    y += 32.0f;

    const float s1 = card_enter_offset(1);
    float cx = x;
    cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制调用代码", 0, HIT_COPY_TEXT,
                             "已复制调用代码\n" + format_ec_sub_call(sub, false),
                             hover_hit_id, hit_buttons, p, true) + 8.0f;
    cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制带参说明", 0, HIT_COPY_TEXT,
                             "已复制带参调用格式\n" + format_ec_sub_call(sub, true),
                             hover_hit_id, hit_buttons, p) + 8.0f;
    draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制 .子程序 声明", 0, HIT_COPY_TEXT,
                       "已复制子程序声明代码\n" + format_ec_sub_decl(sub),
                       hover_hit_id, hit_buttons, p);
    y += 40.0f;

    const auto sig_lines = wrap_utf8_lines(cv, canvas_w, sub.signature, w - 28.0f, 12.4f, 6);
    const float sig_h = std::max(44.0f, 22.0f + static_cast<float>(sig_lines.size()) * 20.0f);
    const alg_rect sig_box{x, y + s1, w, sig_h};
    alg_canvas_fill_round_rect(cv, &sig_box, 10.0f, p.code_bg);
    alg_canvas_stroke_round_rect(cv, &sig_box, 10.0f, p.card_border, 1.0f);
    for (std::size_t i = 0; i < sig_lines.size(); ++i) {
        const alg_rect lr{x + 14.0f, y + s1 + 11.0f + static_cast<float>(i) * 20.0f, w - 28.0f, 19.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, sig_lines[i].c_str(), &lr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
    }
    y += sig_h + 14.0f;

    const float s2 = card_enter_offset(2);
    if (!sub.remark.empty()) {
        const auto rlines = wrap_utf8_lines(cv, canvas_w, sub.remark, w - 32.0f, 12.4f, 14);
        const float rh = 40.0f + static_cast<float>(rlines.size()) * 20.0f + 10.0f;
        const alg_rect rc{x, y + s2, w, rh};
        draw_elevated_card(cv, rc, 12.0f, p);
        const alg_rect rhr{x + 16.0f, y + s2 + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "子程序备注", &rhr, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
        for (std::size_t i = 0; i < rlines.size(); ++i) {
            const alg_rect lr{x + 16.0f, y + s2 + 36.0f + static_cast<float>(i) * 20.0f, w - 32.0f, 19.0f};
            alg_canvas_draw_text_sized(cv, canvas_w, rlines[i].c_str(), &lr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        }
        y += rh + 14.0f;
    }

    const float s3 = card_enter_offset(3);
    if (sub.args.empty()) {
        const alg_rect ac{x, y + s3, w, 46.0f};
        draw_elevated_card(cv, ac, 12.0f, p);
        const alg_rect ar{x + 16.0f, y + s3, w - 32.0f, 46.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "参数列表：无参数", &ar, p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        y += 58.0f;
    } else {
        const float exp_w = std::max(140.0f, w - 300.0f);
        std::vector<std::vector<std::string>> wraps;
        std::vector<std::string> arg_flags;
        std::vector<float> hs;
        float tot_h = 0.0f;
        for (const auto& a : sub.args) {
            auto wl = wrap_utf8_lines(cv, canvas_w, a.remark.empty() ? "-" : a.remark, exp_w, 12.0f, 6);
            if (wl.empty()) wl.emplace_back("-");
            std::string flags;
            if (a.by_ref)   flags += "参考 ";
            if (a.optional) flags += "可空 ";
            if (a.is_array) flags += "数组 ";
            const float min_h = flags.empty() ? 38.0f : 48.0f;
            const float rh = std::max(min_h, 16.0f + static_cast<float>(wl.size()) * 19.0f);
            hs.push_back(rh);
            wraps.push_back(std::move(wl));
            arg_flags.push_back(std::move(flags));
            tot_h += rh;
        }
        const float card_h = 44.0f + tot_h + 10.0f;
        const alg_rect ac{x, y + s3, w, card_h};
        draw_elevated_card(cv, ac, 12.0f, p);
        const std::string ptitle = "参数列表 (" + std::to_string(sub.args.size()) + ")";
        const alg_rect phr{x + 16.0f, y + s3 + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, ptitle.c_str(), &phr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.2f);
        const alg_rect psep{x + 16.0f, y + s3 + 37.0f, w - 32.0f, 1.0f};
        alg_canvas_fill_rect(cv, &psep, p.hairline);

        float py = y + s3 + 43.0f;
        for (std::size_t i = 0; i < sub.args.size(); ++i) {
            const auto& a = sub.args[i];
            const float rh = hs[i];
            if (i > 0) {
                const alg_rect hl{x + 16.0f, py, w - 32.0f, 1.0f};
                alg_canvas_fill_rect(cv, &hl, with_alpha(p.hairline, 0.60f));
            }
            const std::string nm = std::to_string(i + 1) + ". " + a.name;
            const alg_rect nr{x + 16.0f, py + 7.0f, 136.0f, 20.0f};
            alg_canvas_push_clip_rect(cv, &nr);
            alg_canvas_draw_text_sized(cv, canvas_w, nm.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);

            const std::string tp = a.type_name + (a.is_array ? "[]" : "") + (a.target_type_index >= 0 ? " →" : "");
            const alg_rect tpr{x + 158.0f, py + 7.0f, 118.0f, 20.0f};
            if (a.target_type_index >= 0) {
                hit_buttons.push_back(HitButton{tpr, HIT_SELECT_TREE_KEY,
                                                "ec:type:" + std::to_string(a.target_type_index)});
                if (pt_in_rect(pointer_x, pointer_y, tpr)) {
                    const alg_rect pill{tpr.x - 4.0f, tpr.y - 1.0f, tpr.w + 4.0f, tpr.h + 2.0f};
                    alg_canvas_fill_round_rect(cv, &pill, 5.0f, badge_fill(p.accent_violet, p.dark));
                }
            }
            alg_canvas_push_clip_rect(cv, &tpr);
            alg_canvas_draw_text_sized(cv, canvas_w, tp.c_str(), &tpr,
                                       a.target_type_index >= 0 ? p.accent_violet : p.emerald,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
            alg_canvas_pop_clip(cv);

            if (!arg_flags[i].empty()) {
                const alg_rect flr{x + 158.0f, py + 27.0f, 118.0f, 16.0f};
                alg_canvas_draw_text_sized(cv, canvas_w, arg_flags[i].c_str(), &flr, p.amber, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 10.6f);
            }
            const auto& wl = wraps[i];
            for (std::size_t li = 0; li < wl.size(); ++li) {
                const alg_rect er{x + 282.0f, py + 7.0f + static_cast<float>(li) * 19.0f, exp_w, 19.0f};
                alg_canvas_draw_text_sized(cv, canvas_w, wl[li].c_str(), &er, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.0f);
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

void LibViewApp::paint_ec_type_list(alg_canvas* cv, bool classes_only, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    std::vector<int32_t> indices;
    for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.types_and_classes.size()); ++i) {
        const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(i)];
        if (classes_only && tc.kind != EcTypeOrClass::Kind::Class) continue;
        if (!classes_only && tc.kind == EcTypeOrClass::Kind::Class) continue;
        if (ec_public_only && tc.kind != EcTypeOrClass::Kind::Form && !tc.is_public) continue;
        indices.push_back(i);
    }

    const std::string heading = std::string(classes_only ? "类模块 (" : "自定义数据类型与窗口 (") +
                                std::to_string(indices.size()) + ")";
    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const float row_h = 42.0f;
    for (std::size_t k = 0; k < indices.size(); ++k) {
        const float ry = y + static_cast<float>(k) * row_h + list_off;
        if (ry + row_h < detail_pane_rect.y - 42.0f || ry > detail_pane_rect.y + detail_pane_rect.h + 42.0f) continue;
        const int32_t ti = indices[k];
        const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(ti)];
        const alg_rect rr{x, ry, w, row_h - 4.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:type:" + std::to_string(ti)});
        draw_elevated_card(cv, rr, 9.0f, p, pt_in_rect(pointer_x, pointer_y, rr) ? 0.7f : 0.0f);

        const alg_rect nr{x + 14.0f, ry, 210.0f, row_h - 4.0f};
        alg_canvas_push_clip_rect(cv, &nr);
        alg_canvas_draw_text_sized(cv, canvas_w, tc.name.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.6f);
        alg_canvas_pop_clip(cv);
        std::string meta = std::to_string(tc.members.size()) + " 成员";
        if (tc.kind == EcTypeOrClass::Kind::Class) meta += " · " + std::to_string(tc.method_indices.size()) + " 方法";
        if (!tc.base_name.empty()) meta += " · 基类: " + tc.base_name;
        const alg_rect mr{x + 228.0f, ry, std::max(60.0f, w - 242.0f), row_h - 4.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, meta.c_str(), &mr, p.text_secondary, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.8f);
    }

    const float total_h = 56.0f + static_cast<float>(indices.size()) * row_h + 20.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_type_detail(alg_canvas* cv, int32_t type_idx, const Palette& p) {
    if (type_idx < 0 || static_cast<size_t>(type_idx) >= ec_mod.types_and_classes.size()) return;
    const auto& tc = ec_mod.types_and_classes[static_cast<size_t>(type_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_ec_action_btn(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const alg_rect tr{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, tc.name.c_str(), &tr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 36.0f;

    float tx = x;
    const char* kind_lbl = tc.kind == EcTypeOrClass::Kind::Class ? "类模块"
                           : (tc.kind == EcTypeOrClass::Kind::Form ? "窗口" : "自定义数据类型");
    tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, kind_lbl,
                          badge_fill(p.accent_violet, p.dark), badge_fg(p.accent_violet, p.dark),
                          badge_border(p.accent_violet, p.dark), 11.0f, 8.5f) + 6.0f;
    if (tc.name_stripped) {
        char idbuf[32];
        std::snprintf(idbuf, sizeof(idbuf), "0x%08X", static_cast<unsigned>(tc.id));
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, "私有 · .ec 编译已剥离原名",
                              badge_fill(p.amber, p.dark), badge_fg(p.amber, p.dark),
                              badge_border(p.amber, p.dark), 10.6f, 8.0f) + 6.0f;
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, idbuf,
                              p.surface, p.text_muted, p.card_border, 10.4f, 7.5f) + 6.0f;
    } else if (!tc.is_public && tc.kind != EcTypeOrClass::Kind::Form) {
        tx += draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, "私有",
                              badge_fill(p.amber, p.dark), badge_fg(p.amber, p.dark),
                              badge_border(p.amber, p.dark), 10.6f, 8.0f) + 6.0f;
    }
    if (!tc.base_name.empty()) {
        const std::string blbl = "基类: " + tc.base_name + (tc.base_type_index >= 0 ? " →" : "");
        const float bw = draw_pill_badge(cv, canvas_w, tx, y + s0, 22.0f, blbl.c_str(),
                                         p.surface, tc.base_type_index >= 0 ? p.accent_violet : p.text_secondary,
                                         p.card_border, 10.8f, 8.0f);
        if (tc.base_type_index >= 0) {
            hit_buttons.push_back(HitButton{alg_rect{tx, y + s0, bw, 22.0f},
                                            HIT_SELECT_TREE_KEY, "ec:type:" + std::to_string(tc.base_type_index)});
        }
        tx += bw + 6.0f;
    }
    if (!tc.name_stripped) {
        draw_ec_action_btn(cv, canvas_w, tx + 4.0f, y - 3.0f + s0, 28.0f, "复制变量声明", 0, HIT_COPY_TEXT,
                           "已复制类/类型变量声明\n.局部变量 变量1, " + tc.name,
                           hover_hit_id, hit_buttons, p);
    }
    y += 36.0f;

    if (tc.kind == EcTypeOrClass::Kind::Class) {
        std::size_t vis_methods = 0;
        for (int32_t sid : tc.method_indices) {
            if (sid < 0 || static_cast<size_t>(sid) >= ec_mod.subroutines.size()) continue;
            if (ec_public_only && !ec_mod.subroutines[static_cast<size_t>(sid)].is_public) continue;
            ++vis_methods;
        }
        const std::string lbls[2] = {
            "类方法 (" + std::to_string(vis_methods) + ")",
            "内部成员变量 (" + std::to_string(tc.members.size()) + ")",
        };
        float sx = x;
        for (int i = 0; i < 2; ++i) {
            const float btn_w = (i == 0) ? 124.0f : 148.0f;
            const alg_rect sr{sx, y, btn_w, 31.0f};
            hit_buttons.push_back(HitButton{sr, HIT_EC_TYPE_SUBTAB_BASE + i, {}});
            const bool sel = (ec_type_subtab == i);
            alg_canvas_fill_round_rect(cv, &sr, 8.0f, sel ? badge_fill(p.emerald, p.dark) : p.surface);
            alg_canvas_stroke_round_rect(cv, &sr, 8.0f, sel ? badge_border(p.emerald, p.dark) : p.card_border, 1.0f);
            alg_canvas_draw_text_sized(cv, canvas_w, lbls[i].c_str(), &sr,
                                       sel ? badge_fg(p.emerald, p.dark) : p.text_secondary,
                                       ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 12.0f);
            sx += btn_w + 8.0f;
        }
        y += 42.0f;
    }

    const float list_off = card_enter_offset(1);
    const bool show_members = (tc.kind != EcTypeOrClass::Kind::Class) || (ec_type_subtab == 1);
    if (show_members) {
        std::string note_text;
        if (tc.kind == EcTypeOrClass::Kind::Class && !tc.members.empty()) {
            bool has_stripped_ref = false;
            for (const auto& m : tc.members) {
                if (m.target_type_index >= 0 &&
                    static_cast<size_t>(m.target_type_index) < ec_mod.types_and_classes.size() &&
                    ec_mod.types_and_classes[static_cast<size_t>(m.target_type_index)].name_stripped) {
                    has_stripped_ref = true;
                    break;
                }
            }
            note_text = has_stripped_ref
                            ? "说明：类成员变量仅类内部使用；「私有结构#N」原名已被 .ec 编译器剥离，点击可查看其字段布局"
                            : "说明：类成员变量仅类内部使用，点击带箭头的类型名可跳转查看定义";
        } else if (tc.name_stripped && !tc.members.empty()) {
            note_text = "说明：该私有自定义类型的原名已被 .ec 编译器剥离，以下为模块中保留的真实字段类型布局";
        }
        if (!note_text.empty()) {
            const auto nlines = wrap_utf8_lines(cv, canvas_w, note_text, w - 4.0f, 11.2f, 2);
            for (std::size_t ni = 0; ni < nlines.size(); ++ni) {
                const alg_rect note{x + 2.0f, y + list_off - 4.0f + static_cast<float>(ni) * 17.0f, w - 4.0f, 17.0f};
                alg_canvas_draw_text_sized(cv, canvas_w, nlines[ni].c_str(), &note,
                                           p.text_muted, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.2f);
            }
            y += 6.0f + static_cast<float>(nlines.size()) * 17.0f;
        }
        for (const auto& m : tc.members) {
            const float ry = y + list_off;
            const alg_rect rr{x, ry, w, 38.0f};
            const bool clickable = (m.target_type_index >= 0);
            if (clickable) {
                hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY,
                                                "ec:type:" + std::to_string(m.target_type_index)});
            }
            const bool hovered = clickable && pt_in_rect(pointer_x, pointer_y, rr);
            draw_elevated_card(cv, rr, 9.0f, p, hovered ? 0.7f : 0.0f);
            const alg_rect r1{x + 14.0f, ry, 174.0f, 38.0f};
            const alg_rect r2{x + 192.0f, ry, 156.0f, 38.0f};
            const alg_rect r3{x + 354.0f, ry, std::max(50.0f, w - 368.0f), 38.0f};
            std::string tp = m.type_name + m.array_dims + (m.by_ref ? " (传址)" : "");
            if (clickable) tp += " →";
            alg_canvas_push_clip_rect(cv, &r1);
            alg_canvas_draw_text_sized(cv, canvas_w, m.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r2);
            alg_canvas_draw_text_sized(cv, canvas_w, tp.c_str(), &r2,
                                       clickable ? p.accent_violet : p.emerald,
                                       ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r3);
            alg_canvas_draw_text_sized(cv, canvas_w, m.remark.empty() ? "-" : m.remark.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            y += 42.0f;
        }
    } else {
        for (int32_t sid : tc.method_indices) {
            if (sid < 0 || static_cast<size_t>(sid) >= ec_mod.subroutines.size()) continue;
            const auto& sub = ec_mod.subroutines[static_cast<size_t>(sid)];
            if (ec_public_only && !sub.is_public) continue;
            const float ry = y + list_off;
            const alg_rect rr{x, ry, w, 38.0f};
            hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:sub:" + std::to_string(sid)});
            draw_elevated_card(cv, rr, 9.0f, p, pt_in_rect(pointer_x, pointer_y, rr) ? 0.7f : 0.0f);
            const alg_rect r1{x + 14.0f, ry, 194.0f, 38.0f};
            const alg_rect r2{x + 212.0f, ry, 96.0f, 38.0f};
            const alg_rect r3{x + 312.0f, ry, std::max(50.0f, w - 326.0f), 38.0f};
            alg_canvas_push_clip_rect(cv, &r1);
            alg_canvas_draw_text_sized(cv, canvas_w, sub.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
            alg_canvas_pop_clip(cv);
            alg_canvas_push_clip_rect(cv, &r2);
            alg_canvas_draw_text_sized(cv, canvas_w, sub.return_type.c_str(), &r2, p.emerald, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            const std::string rem = sub.remark.empty() ? "-" : collapse_single_line(sub.remark, 78);
            alg_canvas_push_clip_rect(cv, &r3);
            alg_canvas_draw_text_sized(cv, canvas_w, rem.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
            alg_canvas_pop_clip(cv);
            y += 42.0f;
        }
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_const_list(alg_canvas* cv, EcConstantItem::Kind filter_kind,
                                     const char* title, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    std::vector<int32_t> indices;
    for (int32_t i = 0; i < static_cast<int32_t>(ec_mod.consts_and_dlls.size()); ++i) {
        const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(i)];
        const bool kind_ok = (filter_kind == EcConstantItem::Kind::Picture)
                                 ? (it.kind == EcConstantItem::Kind::Picture || it.kind == EcConstantItem::Kind::Sound)
                                 : (it.kind == filter_kind);
        if (!kind_ok) continue;
        if (ec_public_only && !it.is_public &&
            it.kind != EcConstantItem::Kind::Picture && it.kind != EcConstantItem::Kind::Sound) continue;
        indices.push_back(i);
    }

    const std::string heading = std::string(title) + " (" + std::to_string(indices.size()) + ")";
    const alg_rect hr{x, y + card_enter_offset(0), w, 28.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &hr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    y += 38.0f;

    const float list_off = card_enter_offset(1);
    const float row_h = 36.0f;
    const float list_top = y;
    for (std::size_t k = 0; k < indices.size(); ++k) {
        const float ry = list_top + static_cast<float>(k) * row_h + list_off;
        if (ry + row_h < detail_pane_rect.y - row_h || ry > detail_pane_rect.y + detail_pane_rect.h + row_h) continue;
        const int32_t ci = indices[k];
        const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(ci)];
        const alg_rect rr{x, ry, w, row_h - 2.0f};
        hit_buttons.push_back(HitButton{rr, HIT_SELECT_TREE_KEY, "ec:const:" + std::to_string(ci)});
        if (pt_in_rect(pointer_x, pointer_y, rr)) alg_canvas_fill_round_rect(cv, &rr, 7.0f, p.card_hover);
        else if (k % 2 == 1) alg_canvas_fill_round_rect(cv, &rr, 7.0f, with_alpha(p.surface, 0.45f));

        const alg_rect r1{x + 12.0f, ry, 194.0f, row_h - 2.0f};
        const alg_rect r2{x + 210.0f, ry, 126.0f, row_h - 2.0f};
        const alg_rect r3{x + 340.0f, ry, std::max(60.0f, w - 352.0f), row_h - 2.0f};
        alg_canvas_push_clip_rect(cv, &r1);
        alg_canvas_draw_text_sized(cv, canvas_w, it.name.c_str(), &r1, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.4f);
        alg_canvas_pop_clip(cv);
        const std::string mid = (it.kind == EcConstantItem::Kind::DllCommand && !it.dll_library.empty())
                                    ? it.dll_library : it.type_label;
        alg_canvas_push_clip_rect(cv, &r2);
        alg_canvas_draw_text_sized(cv, canvas_w, mid.c_str(), &r2,
                                   it.kind == EcConstantItem::Kind::DllCommand ? p.rose : p.amber,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
        const std::string val = collapse_single_line(
            it.kind == EcConstantItem::Kind::DllCommand ? it.dll_api : (it.value_or_sig.empty() ? it.remark : it.value_or_sig), 84);
        alg_canvas_push_clip_rect(cv, &r3);
        alg_canvas_draw_text_sized(cv, canvas_w, val.empty() ? "-" : val.c_str(), &r3, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
        alg_canvas_pop_clip(cv);
    }

    const float total_h = 56.0f + static_cast<float>(indices.size()) * row_h + 20.0f;
    detail_max_scroll = std::max(0.0f, total_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_const_detail(alg_canvas* cv, int32_t const_idx, const Palette& p) {
    if (const_idx < 0 || static_cast<size_t>(const_idx) >= ec_mod.consts_and_dlls.size()) return;
    const auto& it = ec_mod.consts_and_dlls[static_cast<size_t>(const_idx)];
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    float bx = x;
    const float s0 = card_enter_offset(0);
    if (!nav_history.empty()) {
        bx += draw_ec_action_btn(cv, canvas_w, bx, y + s0, 30.0f, "返回", 1, HIT_NAV_BACK, {},
                                 hover_hit_id, hit_buttons, p) + 12.0f;
    }
    const std::string heading = (it.kind == EcConstantItem::Kind::Constant ? "#" : "") + it.name;
    const alg_rect tr{bx, y - 1.0f + s0, std::max(140.0f, x + w - bx), 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, heading.c_str(), &tr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 19.0f);
    y += 40.0f;

    float cx = x;
    const float s1 = card_enter_offset(1);
    if (it.kind == EcConstantItem::Kind::DllCommand) {
        cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制 .DLL命令 声明", 0, HIT_COPY_TEXT,
                                 "已复制 .DLL命令 完整声明\n" + format_ec_dll_decl(it),
                                 hover_hit_id, hit_buttons, p, true, p.rose) + 8.0f;
        if (!it.dll_api.empty()) {
            cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制 API 名", 0, HIT_COPY_TEXT,
                                     "已复制导出函数名\n" + it.dll_api, hover_hit_id, hit_buttons, p) + 8.0f;
        }
    } else {
        cx += draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制名称", 0, HIT_COPY_TEXT,
                                 "已复制名称\n" + heading, hover_hit_id, hit_buttons, p, true) + 8.0f;
    }
    if (!it.value_or_sig.empty()) {
        draw_ec_action_btn(cv, canvas_w, cx, y + s1, 30.0f, "复制值 / 签名", 0, HIT_COPY_TEXT,
                           "已复制值/签名\n" + it.value_or_sig, hover_hit_id, hit_buttons, p);
    }
    y += 44.0f;

    std::vector<std::pair<std::string, std::string>> rows;
    rows.emplace_back("名称", it.name);
    rows.emplace_back("返回/类型", it.type_label);
    rows.emplace_back("可见性", it.is_public ? "公开" : "私有");
    if (!it.dll_library.empty())  rows.emplace_back("导入库文件", it.dll_library);
    if (!it.dll_api.empty())      rows.emplace_back("库中导出 API", it.dll_api);
    if (it.byte_size > 0)         rows.emplace_back("资源体积", format_byte_size(it.byte_size));
    if (!it.value_or_sig.empty()) rows.emplace_back("值 / 签名", collapse_single_line(it.value_or_sig, 140));
    if (!it.remark.empty())       rows.emplace_back("备注", collapse_single_line(it.remark, 140));
    y += draw_ec_kv_card(cv, canvas_w, x, y + card_enter_offset(2), w,
                         it.kind == EcConstantItem::Kind::DllCommand ? "DLL 导入函数信息" : "项目详情", rows, p) + 14.0f;

    if (!it.dll_args.empty()) {
        std::vector<std::pair<std::string, std::string>> arows;
        for (std::size_t i = 0; i < it.dll_args.size(); ++i) {
            const auto& a = it.dll_args[i];
            arows.emplace_back(std::to_string(i + 1) + ". " + a.name,
                               a.type_name + (a.by_ref ? " (传址)" : "") + (a.is_array ? "[]" : "") +
                               (a.remark.empty() ? "" : (" · " + collapse_single_line(a.remark, 48))));
        }
        y += draw_ec_kv_card(cv, canvas_w, x, y + card_enter_offset(3), w, "DLL 参数表", arows, p) + 14.0f;
    }

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

void LibViewApp::paint_ec_sections(alg_canvas* cv, const Palette& p) {
    const float pad = 20.0f;
    const float x = detail_pane_rect.x + pad;
    const float w = std::max(340.0f, detail_pane_rect.w - pad * 2.0f - 6.0f);
    const float sy = detail_scroll.value;
    float y = detail_pane_rect.y + 18.0f - sy;

    const float s0 = card_enter_offset(0);
    const alg_rect hr{x, y + s0, w - 226.0f, 30.0f};
    alg_canvas_draw_text_sized(cv, canvas_w, "归档段结构与模块 JSON", &hr, p.text,
                               ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 16.5f);
    draw_ec_action_btn(cv, canvas_w, x + w - 216.0f, y + s0, 30.0f, "复制 JSON", 0, HIT_JSON_COPY, {},
                       hover_hit_id, hit_buttons, p);
    draw_ec_action_btn(cv, canvas_w, x + w - 104.0f, y + s0, 30.0f, "导出文件", 2, HIT_JSON_SAVE, {},
                       hover_hit_id, hit_buttons, p, true);
    y += 42.0f;

    if (!ec_mod.sections.empty()) {
        const float cy = y + card_enter_offset(1);
        uint64_t max_b = 1;
        for (const auto& s : ec_mod.sections) max_b = std::max(max_b, s.bytes);
        const float rh = 32.0f;
        const float sh = 44.0f + static_cast<float>(ec_mod.sections.size()) * rh + 8.0f;
        const alg_rect sc{x, cy, w, sh};
        draw_elevated_card(cv, sc, 12.0f, p);
        const alg_rect shr{x + 16.0f, cy + 11.0f, w - 32.0f, 20.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, "二进制归档段清单", &shr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 13.0f);
        const alg_rect ssep{x + 16.0f, cy + 37.0f, w - 32.0f, 1.0f};
        alg_canvas_fill_rect(cv, &ssep, p.hairline);

        float ry = cy + 43.0f;
        for (const auto& s : ec_mod.sections) {
            char hexbuf[32];
            std::snprintf(hexbuf, sizeof(hexbuf), "0x%08X", s.id);
            const float bw = draw_pill_badge(cv, canvas_w, x + 16.0f, ry + 6.0f, 20.0f, hexbuf,
                                             p.surface, p.accent, p.card_border, 10.4f, 7.0f);
            const alg_rect nr{x + 26.0f + bw, ry, 162.0f, rh};
            alg_canvas_push_clip_rect(cv, &nr);
            alg_canvas_draw_text_sized(cv, canvas_w, s.name.c_str(), &nr, p.text, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 12.2f);
            alg_canvas_pop_clip(cv);

            const float bar_x = x + 194.0f + bw;
            const float bar_w = std::max(50.0f, w - (194.0f + bw) - 96.0f);
            const alg_rect track{bar_x, ry + 13.0f, bar_w, 6.0f};
            alg_canvas_fill_round_rect(cv, &track, 3.0f, p.surface);
            const float fill_w = std::max(4.0f, bar_w * static_cast<float>(s.bytes) / static_cast<float>(max_b));
            const alg_rect fill{bar_x, ry + 13.0f, fill_w, 6.0f};
            alg_canvas_fill_round_rect(cv, &fill, 3.0f, p.emerald);

            const std::string sz = format_byte_size(s.bytes);
            const alg_rect szr{x + w - 92.0f, ry, 76.0f, rh};
            alg_canvas_draw_text_sized(cv, canvas_w, sz.c_str(), &szr, p.text_secondary, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.4f);
            ry += rh;
        }
        y += sh + 14.0f;
    }

    const float s2 = card_enter_offset(2);
    const std::string preview = ec_mod.summary_json.size() > 6400
                                    ? (ec_mod.summary_json.substr(0, 6400) + "\n...（完整 JSON 请点击右上角复制/导出）")
                                    : ec_mod.summary_json;
    const auto lines = wrap_utf8_lines(cv, canvas_w, preview, w - 28.0f, 11.8f, 90);
    const float jh = 26.0f + static_cast<float>(lines.size()) * 18.0f;
    const alg_rect jb{x, y + s2, w, jh};
    alg_canvas_fill_round_rect(cv, &jb, 12.0f, p.code_bg);
    alg_canvas_stroke_round_rect(cv, &jb, 12.0f, p.card_border, 1.0f);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const alg_rect lr{x + 14.0f, y + s2 + 13.0f + static_cast<float>(i) * 18.0f, w - 28.0f, 17.0f};
        alg_canvas_draw_text_sized(cv, canvas_w, lines[i].c_str(), &lr, p.text_secondary, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.8f);
    }
    y += jh + 16.0f;

    const float content_h = (y + sy) - (detail_pane_rect.y + 18.0f) + 20.0f;
    detail_max_scroll = std::max(0.0f, content_h - detail_pane_rect.h);
    draw_slim_scrollbar(cv, detail_pane_rect.x + detail_pane_rect.w - 6.0f,
                        detail_pane_rect.y + 6.0f, detail_pane_rect.h - 12.0f, sy, detail_max_scroll, p);
}

} // namespace libview::ui
