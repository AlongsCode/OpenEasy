#include "libview_ui_paint_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace libview::ui {
using namespace detail;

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

} // namespace libview::ui
