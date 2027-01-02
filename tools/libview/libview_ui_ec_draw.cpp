#include "libview_ui_paint_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace libview::ui {
using namespace detail;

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
    y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(2), w, "模块基本信息与语言编码", mrows, p) + 14.0f;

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
        y += draw_kv_grid_card(cv, canvas_w, x, y + card_enter_offset(3), w, "嵌套引用的子模块", nrows, p) + 14.0f;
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

} // namespace libview::ui
