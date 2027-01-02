#include "ide_launcher_internal.hpp"
#include "../../branding/product.h"
#include "ide_core/ide_settings.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>

#ifdef _WIN32
#include <windows.h>
#endif

namespace easycore_ide::launcher_detail {

struct TimeBucket {
    int32_t     group = 3; // 0=今天, 1=本周, 2=本月, 3=更早
    std::string formatted;
};

TimeBucket probe_file_time_bucket(const std::string& path_utf8) {
    TimeBucket tb{};
    std::error_code ec;
    const fs::path p = core::utf8_to_fs_path(path_utf8);
    if (!fs::exists(p, ec)) return tb;
    const auto ftime = fs::last_write_time(p, ec);
    if (ec) return tb;
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ftime - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t tt = std::chrono::system_clock::to_time_t(sctp);
    std::tm lt{};
#ifdef _WIN32
    ::localtime_s(&lt, &tt);
#else
    ::localtime_r(&tt, &lt);
#endif
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%04d/%02d/%02d %02d:%02d",
                  lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min);
    tb.formatted = buf;

    const std::time_t now_tt = std::time(nullptr);
    std::tm now_lt{};
#ifdef _WIN32
    ::localtime_s(&now_lt, &now_tt);
#else
    ::localtime_r(&now_tt, &now_lt);
#endif
    const double diff_sec = std::difftime(now_tt, tt);
    if (lt.tm_year == now_lt.tm_year && lt.tm_yday == now_lt.tm_yday) {
        tb.group = 0;
    } else if (diff_sec >= 0.0 && diff_sec < 7.0 * 86400.0) {
        tb.group = 1;
    } else if (lt.tm_year == now_lt.tm_year && lt.tm_mon == now_lt.tm_mon) {
        tb.group = 2;
    } else {
        tb.group = 3;
    }
    return tb;
}

void style_button(alg_widget btn, const LauncherPalette& pal, bool primary, bool subtle) {
    if (!btn) return;
    alg_widget_set_font_size(btn, 12.5f);
    alg_widget_set_font_weight(btn, primary ? 600 : 500);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    if (primary) {
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.accent, ALG_STATE_NORMAL);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.accent_hover, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.accent, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, pal.accent_text);
        alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    } else if (subtle) {
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, {0, 0, 0, 0}, ALG_STATE_NORMAL);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card_hover, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card_selected, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, pal.text_sub);
        alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, pal.border);
    } else {
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card, ALG_STATE_NORMAL);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card_hover, ALG_STATE_HOVER);
        alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pal.card_selected, ALG_STATE_PRESSED);
        alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, pal.text);
        alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, pal.border);
    }
}

void style_input(alg_widget ed, const LauncherPalette& pal) {
    if (!ed) return;
    alg_widget_set_font_size(ed, 12.5f);
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND, pal.surface);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR, pal.text);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, pal.border, ALG_STATE_NORMAL);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR, pal.border_focus, ALG_STATE_FOCUSED);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
}

void style_combo(alg_widget cb, const LauncherPalette& pal) {
    if (!cb) return;
    alg_widget_set_font_size(cb, 12.0f);
    alg_widget_set_style_color_all(cb, ALG_STYLE_BACKGROUND, pal.surface);
    alg_widget_set_style_color_all(cb, ALG_STYLE_TEXT_COLOR, pal.text);
    alg_widget_set_style_color_all(cb, ALG_STYLE_BORDER_COLOR, pal.border);
    alg_widget_set_style_number(cb, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
}

void style_listview(alg_widget lv, const LauncherPalette& pal, float row_h, bool border) {
    if (!lv) return;
    alg_widget_set_style_color_all(lv, ALG_STYLE_BACKGROUND, pal.surface);
    alg_widget_set_style_color_all(lv, ALG_STYLE_BORDER_COLOR, pal.border);
    alg_widget_set_style_number(lv, ALG_STYLE_BORDER_WIDTH, border ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(lv, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(lv, ALGUI_STYLE_LIST_ROW_HEIGHT, row_h, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(lv, ALGUI_STYLE_LIST_HEADER_HEIGHT, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(lv, ALGUI_STYLE_LIST_TEXT_COLOR, pal.text);
    alg_widget_set_style_color_all(lv, ALGUI_STYLE_LIST_HOVER_COLOR, pal.card_hover);
    alg_widget_set_style_color_all(lv, ALGUI_STYLE_LIST_SELECT_COLOR, pal.card_selected);
    alg_widget_set_style_number(lv, ALGUI_STYLE_SCROLLBAR_WIDTH, 5.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(lv, ALGUI_STYLE_SCROLLBAR_COLOR, pal.scroll_thumb);
}

// ---- 页 0：刷新最近打开工程列表 ------------------------------------------------

void rebuild_recent_projects(LauncherCtx& ctx) {
    ctx.recent_rows.clear();
    const char* raw_q = ctx.recent_search ? alg_widget_get_text(ctx.recent_search) : nullptr;
    const std::string q = to_lower_ascii(raw_q ? raw_q : "");

    std::array<std::vector<RecentRowItem>, 4> buckets;
    for (const std::string& p : ctx.app.recent_files) {
        if (p.empty()) continue;
        const fs::path fp = core::utf8_to_fs_path(p);
        const std::string name = core::fs_path_to_utf8(fp.filename());
        const std::string parent = core::fs_path_to_utf8(fp.parent_path());
        if (!q.empty() && !contains_ci(name, q) && !contains_ci(p, q)) continue;
        const TimeBucket tb = probe_file_time_bucket(p);
        RecentRowItem item{};
        item.is_header = false;
        item.title = name.empty() ? p : name;
        item.path = p;
        item.dir_text = parent.empty() ? p : parent;
        item.time_text = tb.formatted;
        const std::string ext = to_lower_ascii(core::fs_path_to_utf8(fp.extension()));
        item.is_easy_proj = (ext == ".eproj" || ext == ".ez");
        buckets[static_cast<size_t>(std::clamp(tb.group, 0, 3))].push_back(std::move(item));
    }

    static constexpr const char* kGroupNames[4] = {"今天", "本周", "本月", "更早"};
    for (size_t g = 0; g < 4; ++g) {
        if (buckets[g].empty()) continue;
        RecentRowItem hdr{};
        hdr.is_header = true;
        hdr.title = kGroupNames[g];
        ctx.recent_rows.push_back(std::move(hdr));
        for (auto& it : buckets[g]) ctx.recent_rows.push_back(std::move(it));
    }

    algui_list_view_clear_rows(ctx.recent_list);
    if (ctx.recent_rows.empty()) {
        RecentRowItem empty{};
        empty.is_header = true;
        empty.title = q.empty() ? "暂无最近打开的工程，请从右侧「创建新工程」或「打开已有工程」开始"
                                : "没有匹配搜索条件的最近工程";
        ctx.recent_rows.push_back(std::move(empty));
    }
    for (const auto& r : ctx.recent_rows) {
        const char* cell = r.title.c_str();
        (void)algui_list_view_add_row(ctx.recent_list, &cell, 1);
    }
    // 自动选中第一个非分组行
    for (int32_t i = 0; i < static_cast<int32_t>(ctx.recent_rows.size()); ++i) {
        if (!ctx.recent_rows[static_cast<size_t>(i)].is_header) {
            algui_list_view_set_selected(ctx.recent_list, i);
            break;
        }
    }
}

int32_t ALG_CALL draw_recent_project_row(alg_widget self, alg_canvas* c, int32_t id,
                                         const alg_rect* rr, void* user) {
    auto* ctx = static_cast<LauncherCtx*>(user);
    if (!ctx || !c || !rr || id < 0 || static_cast<size_t>(id) >= ctx->recent_rows.size()) return 0;
    const RecentRowItem& item = ctx->recent_rows[static_cast<size_t>(id)];
    const LauncherPalette pal = make_launcher_palette(ctx->light);

    if (item.is_header) {
        // 分组头覆盖行底色，避免被选中高亮
        alg_canvas_fill_rect(c, rr, pal.surface);
        const alg_rect hr{rr->x + 12.0f, rr->y + rr->h - 24.0f, rr->w - 24.0f, 20.0f};
        const std::string label = (ctx->recent_rows.size() == 1u) ? item.title : ("▾  " + item.title);
        draw_text_px(c, self, label.c_str(), hr, pal.text_muted, 12.0f, 600,
                     ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
        return 1;
    }

    // 左侧工程格式徽章
    const alg_rect ib{rr->x + 14.0f, rr->y + (rr->h - 32.0f) * 0.5f, 32.0f, 32.0f};
    const alg_color badge_c = item.is_easy_proj ? pal.accent : alg_color{56, 146, 224, 255};
    alg_canvas_fill_round_rect(c, &ib, 6.0f, with_alpha(badge_c, ctx->light ? 0.14f : 0.22f));
    draw_text_px(c, self, item.is_easy_proj ? "Easy" : ".e", ib, badge_c, 10.5f, 700,
                 ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);

    const float tx = ib.x + ib.w + 12.0f;
    const float time_w = item.time_text.empty() ? 0.0f : 118.0f;
    const float name_w = std::max(60.0f, rr->x + rr->w - tx - time_w - 14.0f);
    const alg_rect nr{tx, rr->y + 8.0f, name_w, 19.0f};
    draw_text_px(c, self, item.title.c_str(), nr, pal.text, 13.0f, 600,
                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    if (!item.time_text.empty()) {
        const alg_rect tm_r{rr->x + rr->w - time_w - 12.0f, rr->y + 8.0f, time_w, 19.0f};
        draw_text_px(c, self, item.time_text.c_str(), tm_r, pal.text_muted, 11.0f, 400,
                     ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE);
    }

    const alg_rect dr{tx, rr->y + 28.0f, std::max(60.0f, rr->x + rr->w - tx - 14.0f), 17.0f};
    draw_text_px(c, self, item.dir_text.c_str(), dr, pal.text_muted, 11.5f, 400,
                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    return 1;
}

// ---- 页 1：刷新最近模板与筛选模板富卡片 ---------------------------------------

void rebuild_recent_templates(LauncherCtx& ctx) {
    ctx.recent_tpl_indices.clear();
    for (const std::string& key : ctx.app.general_settings.recent_templates) {
        const int32_t idx = find_template_index_by_key(key);
        if (idx >= 0 &&
            std::find(ctx.recent_tpl_indices.begin(), ctx.recent_tpl_indices.end(), idx) ==
                ctx.recent_tpl_indices.end()) {
            ctx.recent_tpl_indices.push_back(idx);
        }
    }
    // 首次使用时预置常用模板，避免左侧列表为空
    static constexpr const char* kDefaults[] = {
        "WinForm", "UniversalApp", "AndroidNativeApp", "HarmonyNativeApp", "WinConsole", "WinDll"
    };
    for (const char* k : kDefaults) {
        if (ctx.recent_tpl_indices.size() >= 6u) break;
        const int32_t idx = find_template_index_by_key(k);
        if (idx >= 0 &&
            std::find(ctx.recent_tpl_indices.begin(), ctx.recent_tpl_indices.end(), idx) ==
                ctx.recent_tpl_indices.end()) {
            ctx.recent_tpl_indices.push_back(idx);
        }
    }

    algui_list_view_clear_rows(ctx.recent_tpl_list);
    for (int32_t idx : ctx.recent_tpl_indices) {
        const char* cell = kTemplates[idx].title;
        (void)algui_list_view_add_row(ctx.recent_tpl_list, &cell, 1);
    }
}

void rebuild_filtered_templates(LauncherCtx& ctx) {
    ctx.filtered_tpls.clear();
    const char* raw_q = ctx.tpl_search ? alg_widget_get_text(ctx.tpl_search) : nullptr;
    const std::string q = to_lower_ascii(raw_q ? raw_q : "");

    const int32_t p_sel = ctx.cb_platform ? algui_combo_box_selected(ctx.cb_platform) : 0;
    const int32_t c_sel = ctx.cb_category ? algui_combo_box_selected(ctx.cb_category) : 0;
    const int32_t s_sel = ctx.cb_status ? algui_combo_box_selected(ctx.cb_status) : 0;

    const std::string_view p_want = (p_sel > 0 && static_cast<size_t>(p_sel) < ctx.platform_items.size())
                                        ? std::string_view(ctx.platform_items[static_cast<size_t>(p_sel)])
                                        : std::string_view();
    const std::string_view c_want = (c_sel > 0 && static_cast<size_t>(c_sel) < ctx.category_items.size())
                                        ? std::string_view(ctx.category_items[static_cast<size_t>(c_sel)])
                                        : std::string_view();

    for (int32_t i = 0; i < kTemplateCount; ++i) {
        const auto& tpl = kTemplates[i];
        if (!p_want.empty() && p_want != tpl.platform) continue;
        if (!c_want.empty() && c_want != tpl.category) continue;
        if (s_sel == 1 && tpl.experimental) continue;
        if (s_sel == 2 && !tpl.experimental) continue;
        if (!q.empty()) {
            bool hit = contains_ci(tpl.title, q) || contains_ci(tpl.desc, q) ||
                       contains_ci(tpl.platform, q) || contains_ci(tpl.category, q) ||
                       contains_ci(tpl.key, q);
            for (int32_t ti = 0; !hit && ti < tpl.tag_count; ++ti) {
                if (tpl.tags[static_cast<size_t>(ti)]) hit = contains_ci(tpl.tags[static_cast<size_t>(ti)], q);
            }
            if (!hit) continue;
        }
        ctx.filtered_tpls.push_back(i);
    }

    algui_list_view_clear_rows(ctx.tpl_list);
    int32_t sel_row = -1;
    for (int32_t row = 0; row < static_cast<int32_t>(ctx.filtered_tpls.size()); ++row) {
        const int32_t idx = ctx.filtered_tpls[static_cast<size_t>(row)];
        const char* cell = kTemplates[idx].title;
        (void)algui_list_view_add_row(ctx.tpl_list, &cell, 1);
        if (idx == ctx.selected_tpl) sel_row = row;
    }
    if (sel_row < 0 && !ctx.filtered_tpls.empty()) {
        sel_row = 0;
        ctx.selected_tpl = ctx.filtered_tpls[0];
    }
    if (sel_row >= 0) {
        algui_list_view_set_selected(ctx.tpl_list, sel_row);
    }
    if (ctx.btn_next) {
        alg_widget_set_enabled(ctx.btn_next, ctx.filtered_tpls.empty() ? 0 : 1);
    }
    if (ctx.footer_hint && ctx.page == LauncherPage::Templates) {
        if (!ctx.filtered_tpls.empty()) {
            const std::string tip = std::string("已选模板：") + kTemplates[ctx.selected_tpl].title;
            alg_widget_set_text(ctx.footer_hint, tip.c_str());
        } else {
            alg_widget_set_text(ctx.footer_hint, "没有匹配的模板，请调整搜索词或筛选条件");
        }
    }
}

int32_t ALG_CALL draw_recent_tpl_row(alg_widget self, alg_canvas* c, int32_t id,
                                     const alg_rect* rr, void* user) {
    auto* ctx = static_cast<LauncherCtx*>(user);
    if (!ctx || !c || !rr || id < 0 || static_cast<size_t>(id) >= ctx->recent_tpl_indices.size()) return 0;
    const int32_t tidx = ctx->recent_tpl_indices[static_cast<size_t>(id)];
    const auto& tpl = kTemplates[tidx];
    const LauncherPalette pal = make_launcher_palette(ctx->light);

    const bool is_sel = (algui_list_view_selected(self) == id);
    if (is_sel) {
        const alg_rect br{rr->x + 1.0f, rr->y + 1.0f, rr->w - 2.0f, rr->h - 2.0f};
        alg_canvas_stroke_round_rect(c, &br, 4.0f, pal.border_focus, 1.25f);
    }

    const alg_rect ib{rr->x + 10.0f, rr->y + (rr->h - 24.0f) * 0.5f, 24.0f, 24.0f};
    alg_canvas_fill_round_rect(c, &ib, 5.0f, with_alpha(tpl.accent, ctx->light ? 0.14f : 0.22f));
    if (alg_image ico = ctx->app.icon(tpl.icon)) {
        const alg_rect ir{ib.x + 4.0f, ib.y + 4.0f, 16.0f, 16.0f};
        alg_canvas_draw_image_rect(c, ico, &ir, nullptr, 255);
    }

    const float tag_w = std::max(44.0f, approx_text_width_px(c, self, tpl.short_tag, 10.5f) + 14.0f);
    const alg_rect tag_r{rr->x + rr->w - tag_w - 10.0f, rr->y + (rr->h - 20.0f) * 0.5f, tag_w, 20.0f};
    alg_canvas_fill_round_rect(c, &tag_r, 4.0f, pal.pill_bg);
    alg_canvas_stroke_round_rect(c, &tag_r, 4.0f, pal.pill_border, 1.0f);
    draw_text_px(c, self, tpl.short_tag, tag_r, pal.pill_text, 10.5f, 500,
                 ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);

    const float tx = ib.x + ib.w + 10.0f;
    const alg_rect tr{tx, rr->y, std::max(40.0f, tag_r.x - tx - 8.0f), rr->h};
    draw_text_px(c, self, tpl.title, tr, pal.text, 12.5f, is_sel ? 600 : 500,
                 ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);
    return 1;
}

int32_t ALG_CALL draw_template_card_row(alg_widget self, alg_canvas* c, int32_t id,
                                        const alg_rect* rr, void* user) {
    auto* ctx = static_cast<LauncherCtx*>(user);
    if (!ctx || !c || !rr || id < 0 || static_cast<size_t>(id) >= ctx->filtered_tpls.size()) return 0;
    const int32_t tidx = ctx->filtered_tpls[static_cast<size_t>(id)];
    const auto& tpl = kTemplates[tidx];
    const LauncherPalette pal = make_launcher_palette(ctx->light);

    const bool is_sel = (algui_list_view_selected(self) == id);
    const alg_rect card{rr->x + 6.0f, rr->y + 4.0f, rr->w - 14.0f, rr->h - 8.0f};
    if (is_sel) {
        alg_canvas_fill_round_rect(c, &card, 6.0f, pal.card_selected);
        alg_canvas_stroke_round_rect(c, &card, 6.0f, pal.border_focus, 1.5f);
    } else {
        // 细分割底线
        const alg_rect sep{card.x + 48.0f, rr->y + rr->h - 1.0f, std::max(0.0f, card.w - 48.0f), 1.0f};
        alg_canvas_fill_rect(c, &sep, with_alpha(pal.border, 0.45f));
    }

    // 左侧图标容器
    const alg_rect ib{card.x + 12.0f, card.y + 12.0f, 38.0f, 38.0f};
    alg_canvas_fill_round_rect(c, &ib, 8.0f, with_alpha(tpl.accent, ctx->light ? 0.14f : 0.22f));
    if (alg_image ico = ctx->app.icon(tpl.icon)) {
        const alg_rect ir{ib.x + 8.0f, ib.y + 8.0f, 22.0f, 22.0f};
        alg_canvas_draw_image_rect(c, ico, &ir, nullptr, 255);
    }

    const float tx = ib.x + ib.w + 14.0f;
    const float right_edge = card.x + card.w - 12.0f;
    float title_right = right_edge;
    if (tpl.badge && *tpl.badge) {
        const float bw = 54.0f;
        const alg_rect br{right_edge - bw, card.y + 10.0f, bw, 20.0f};
        alg_canvas_fill_round_rect(c, &br, 4.0f, tpl.experimental ? pal.badge_exp_bg : pal.badge_rec_bg);
        draw_text_px(c, self, tpl.badge, br, tpl.experimental ? pal.badge_exp_text : pal.badge_rec_text,
                     10.5f, 600, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        title_right = br.x - 8.0f;
    }

    const alg_rect tr{tx, card.y + 9.0f, std::max(40.0f, title_right - tx), 21.0f};
    draw_text_px(c, self, tpl.title, tr, pal.text, 13.5f, 700, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    const alg_rect dr{tx, card.y + 31.0f, std::max(40.0f, right_edge - tx), 20.0f};
    draw_text_px(c, self, tpl.desc, dr, pal.text_sub, 11.5f, 400, ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE);

    // 底部标签胶囊行
    float px = tx;
    const float py = card.y + card.h - 24.0f;
    for (int32_t i = 0; i < tpl.tag_count; ++i) {
        const char* tag = tpl.tags[static_cast<size_t>(i)];
        if (!tag || !*tag) continue;
        const float w = std::max(36.0f, approx_text_width_px(c, self, tag, 10.5f) + 14.0f);
        if (px + w > right_edge) break;
        const alg_rect pr{px, py, w, 19.0f};
        alg_canvas_fill_round_rect(c, &pr, 4.0f, pal.pill_bg);
        alg_canvas_stroke_round_rect(c, &pr, 4.0f, pal.pill_border, 1.0f);
        draw_text_px(c, self, tag, pr, pal.pill_text, 10.5f, 500, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE);
        px += w + 6.0f;
    }
    return 1;
}

// ---- 页 2：配置页状态刷新 -----------------------------------------------------

void refresh_configure_page(LauncherCtx& ctx) {
    const int32_t idx = std::clamp(ctx.selected_tpl, 0, kTemplateCount - 1);
    const auto& tpl = kTemplates[idx];
    if (ctx.cfg_banner) {
        if (auto* bs = static_cast<LauncherBannerState*>(alg_widget_user_data(ctx.cfg_banner))) {
            bs->template_index = idx;
            bs->light_theme = ctx.light;
        }
        alg_widget_invalidate(ctx.cfg_banner);
    }
    const bool is_mobile = (tpl.kind == core::ProjectTemplateKind::AndroidNativeApp ||
                            tpl.kind == core::ProjectTemplateKind::HarmonyNativeApp);
    if (ctx.cfg_pkg_row) {
        alg_widget_set_visible(ctx.cfg_pkg_row, is_mobile ? 1 : 0);
    }

    const char* raw_name = ctx.cfg_name ? alg_widget_get_text(ctx.cfg_name) : nullptr;
    const char* raw_dir  = ctx.cfg_dir ? alg_widget_get_text(ctx.cfg_dir) : nullptr;
    std::string name = raw_name ? raw_name : "";
    std::string dir  = raw_dir ? raw_dir : "";
    while (!name.empty() && (name.front() == ' ' || name.front() == '\t')) name.erase(name.begin());
    while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.pop_back();
    while (!dir.empty() && (dir.front() == ' ' || dir.front() == '\t')) dir.erase(dir.begin());
    while (!dir.empty() && (dir.back() == ' ' || dir.back() == '\t')) dir.pop_back();

    if (ctx.cfg_preview) {
        if (dir.empty()) {
            alg_widget_set_text(
                ctx.cfg_preview,
                is_mobile
                    ? "位置留空：将先在内存新建临时移动原生工程，保存时可选择磁盘目录生成 .eproj 与 src/*.ui.ez。"
                    : "位置留空：将直接新建内存临时工程，随时可按 Ctrl+S 保存到磁盘。");
        } else {
            const std::string eff_name = name.empty() ? "新建程序" : name;
            const std::string msg = "将在目标目录生成：" + dir + "  (" + eff_name + ".eproj)";
            alg_widget_set_text(ctx.cfg_preview, msg.c_str());
        }
    }
    if (ctx.cfg_warn) {
        alg_widget_set_text(ctx.cfg_warn, name.empty() ? "工程名称不能为空（默认使用“新建程序”）" : "");
    }
}

// ---- 页面切换与横向滑入缓动 ---------------------------------------------------

alg_widget page_widget_of(const LauncherCtx& ctx, LauncherPage p) noexcept {
    switch (p) {
        case LauncherPage::Start:     return ctx.page_start;
        case LauncherPage::Templates: return ctx.page_templates;
        case LauncherPage::Configure: return ctx.page_configure;
    }
    return ctx.page_start;
}

void layout_launcher_pages(LauncherCtx& ctx, float slide_offset_x) {
    if (!ctx.page_host) return;
    alg_widget cur = page_widget_of(ctx, ctx.page);
    if (!cur) return;
    const bool settled = (std::fabs(slide_offset_x) <= 0.25f);
    alg_widget_set_style_number(cur, ALGUI_STYLE_FILL_PARENT, settled ? 1.0f : 0.0f, ALG_STYLE_ANY_STATE);
    const alg_rect host = alg_widget_get_bounds(ctx.page_host);
    if (host.w <= 1.0f || host.h <= 1.0f) return;
    const alg_rect active_r{host.x + slide_offset_x, host.y, host.w, host.h};
    alg_widget_set_bounds(cur, &active_r);
}

void sync_launcher_chrome(LauncherCtx& ctx) {
    const bool is_start = (ctx.page == LauncherPage::Start);
    const bool is_tpl   = (ctx.page == LauncherPage::Templates);
    const bool is_cfg   = (ctx.page == LauncherPage::Configure);

    if (ctx.page_start)     alg_widget_set_visible(ctx.page_start, is_start ? 1 : 0);
    if (ctx.page_templates) alg_widget_set_visible(ctx.page_templates, is_tpl ? 1 : 0);
    if (ctx.page_configure) alg_widget_set_visible(ctx.page_configure, is_cfg ? 1 : 0);

    if (ctx.header_title) {
        alg_widget_set_text(ctx.header_title,
                            is_start ? OE_PRODUCT
                            : is_tpl ? "创建新工程"
                                     : "配置新工程");
    }
    if (ctx.header_sub) {
        alg_widget_set_text(ctx.header_sub,
                            is_start ? (OE_VERSION_LABEL "  ·  快速打开最近工程或开始新项目")
                            : is_tpl ? "步骤 1 / 2  ·  筛选并选择适合目标平台的工程模板"
                                     : "步骤 2 / 2  ·  设置工程名称、存放位置与目标参数");
    }

    if (ctx.btn_continue) alg_widget_set_visible(ctx.btn_continue, is_start ? 1 : 0);
    if (ctx.btn_back)     alg_widget_set_visible(ctx.btn_back, (is_cfg || (is_tpl && ctx.has_start_page)) ? 1 : 0);
    if (ctx.btn_next)     alg_widget_set_visible(ctx.btn_next, is_tpl ? 1 : 0);
    if (ctx.btn_create)   alg_widget_set_visible(ctx.btn_create, is_cfg ? 1 : 0);

    if (ctx.footer_hint) {
        if (is_start) {
            alg_widget_set_text(ctx.footer_hint, "双击左侧工程立即打开  ·  支持 .eproj 与传统 .e 工程");
        } else if (is_tpl) {
            const std::string tip = ctx.filtered_tpls.empty()
                ? std::string("没有匹配的模板，请调整搜索词或筛选条件")
                : (std::string("已选模板：") + kTemplates[ctx.selected_tpl].title);
            alg_widget_set_text(ctx.footer_hint, tip.c_str());
        } else {
            alg_widget_set_text(ctx.footer_hint, "按 Enter 快速创建  ·  按 Esc 返回上一步");
        }
    }
    if (is_cfg) refresh_configure_page(ctx);
}

void switch_launcher_page(LauncherCtx& ctx, LauncherPage target, bool animate) {
    if (target == ctx.page && !animate) {
        sync_launcher_chrome(ctx);
        layout_launcher_pages(ctx, 0.0f);
        return;
    }
    ctx.anim_dir = (static_cast<int32_t>(target) >= static_cast<int32_t>(ctx.page)) ? 1 : -1;
    ctx.page = target;
    sync_launcher_chrome(ctx);
    if (animate) {
        ctx.anim_active = true;
        ctx.anim_elapsed_ms = 0.0f;
        layout_launcher_pages(ctx, static_cast<float>(ctx.anim_dir) * 56.0f);
    } else {
        ctx.anim_active = false;
        layout_launcher_pages(ctx, 0.0f);
    }
    if (ctx.page_host) alg_widget_invalidate(ctx.page_host);
}

void apply_launcher_theme(LauncherCtx& ctx) {
    const LauncherPalette pal = make_launcher_palette(ctx.light);
    alg_window_set_background_color(ctx.win, pal.bg);
#ifdef _WIN32
    apply_win32_window_polish(ctx.win, !ctx.light, true);
#endif
    if (ctx.root_col)   alg_widget_set_style_color_all(ctx.root_col, ALG_STYLE_BACKGROUND, pal.bg);
    if (ctx.header_row) alg_widget_set_style_color_all(ctx.header_row, ALG_STYLE_BACKGROUND, pal.bg);
    if (ctx.footer_row) {
        alg_widget_set_style_color_all(ctx.footer_row, ALG_STYLE_BACKGROUND, pal.surface_alt);
        alg_widget_set_style_color_all(ctx.footer_row, ALG_STYLE_BORDER_COLOR, pal.border);
        alg_widget_set_style_number(ctx.footer_row, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    }
    if (ctx.header_title) alg_widget_set_style_color_all(ctx.header_title, ALG_STYLE_TEXT_COLOR, pal.text);
    if (ctx.header_sub)   alg_widget_set_style_color_all(ctx.header_sub, ALG_STYLE_TEXT_COLOR, pal.text_muted);
    if (ctx.footer_hint)  alg_widget_set_style_color_all(ctx.footer_hint, ALG_STYLE_TEXT_COLOR, pal.text_muted);
    if (ctx.btn_theme) {
        alg_widget_set_text(ctx.btn_theme, ctx.light ? "暗色主题" : "亮色主题");
        style_button(ctx.btn_theme, pal, false, true);
    }

    style_button(ctx.btn_continue, pal, false, true);
    style_button(ctx.btn_back, pal, false, false);
    style_button(ctx.btn_next, pal, true, false);
    style_button(ctx.btn_create, pal, true, false);
    style_button(ctx.cfg_browse, pal, false, false);

    style_input(ctx.recent_search, pal);
    style_input(ctx.tpl_search, pal);
    style_input(ctx.cfg_name, pal);
    style_input(ctx.cfg_dir, pal);
    style_input(ctx.cfg_pkg, pal);

    style_combo(ctx.cb_platform, pal);
    style_combo(ctx.cb_category, pal);
    style_combo(ctx.cb_status, pal);

    style_listview(ctx.recent_list, pal, 54.0f, true);
    style_listview(ctx.recent_tpl_list, pal, 46.0f, true);
    style_listview(ctx.tpl_list, pal, 88.0f, true);

    for (alg_widget act : {ctx.act_create, ctx.act_open_file, ctx.act_open_dir, ctx.act_clone}) {
        if (!act) continue;
        if (auto* st = static_cast<LauncherActionState*>(alg_widget_user_data(act))) {
            st->light_theme = ctx.light;
        }
        alg_widget_invalidate(act);
    }
    if (ctx.cfg_banner) {
        if (auto* bs = static_cast<LauncherBannerState*>(alg_widget_user_data(ctx.cfg_banner))) {
            bs->light_theme = ctx.light;
        }
        alg_widget_invalidate(ctx.cfg_banner);
    }
    if (ctx.cfg_preview) alg_widget_set_style_color_all(ctx.cfg_preview, ALG_STYLE_TEXT_COLOR, pal.text_sub);
    if (ctx.cfg_warn)    alg_widget_set_style_color_all(ctx.cfg_warn, ALG_STYLE_TEXT_COLOR, {226, 94, 86, 255});

    // 同步页面内所有普通标签文本色
    std::function<void(alg_widget)> recolor_labels = [&](alg_widget w) {
        if (!w) return;
        const int32_t kind = alg_widget_kind_of(w);
        if (kind == ALG_WIDGET_LABEL && w != ctx.header_title && w != ctx.header_sub &&
            w != ctx.footer_hint && w != ctx.cfg_preview && w != ctx.cfg_warn) {
            alg_widget_set_style_color_all(w, ALG_STYLE_TEXT_COLOR, pal.text);
        }
        const int32_t n = alg_widget_child_count(w);
        for (int32_t i = 0; i < n; ++i) recolor_labels(alg_widget_child_at(w, i));
    };
    recolor_labels(ctx.page_host);
    alg_widget_invalidate(alg_window_root(ctx.win));
}

void finish_create_project(LauncherCtx& ctx) {
    const int32_t idx = std::clamp(ctx.selected_tpl, 0, kTemplateCount - 1);
    const char* raw_name = ctx.cfg_name ? alg_widget_get_text(ctx.cfg_name) : nullptr;
    const char* raw_dir  = ctx.cfg_dir ? alg_widget_get_text(ctx.cfg_dir) : nullptr;
    const char* raw_pkg  = ctx.cfg_pkg ? alg_widget_get_text(ctx.cfg_pkg) : nullptr;

    std::string name = raw_name ? raw_name : "";
    std::string dir  = raw_dir ? raw_dir : "";
    std::string pkg  = raw_pkg ? raw_pkg : "";
    auto trim = [](std::string& s) {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    };
    trim(name);
    trim(dir);
    trim(pkg);
    if (name.empty()) name = "新建程序";

    ctx.result.action = LauncherAction::CreateProject;
    ctx.result.template_kind = kTemplates[idx].kind;
    ctx.result.project_name = std::move(name);
    ctx.result.project_dir = std::move(dir);
    ctx.result.mobile_package = std::move(pkg);
    ctx.running = false;
}

} // namespace easycore_ide::launcher_detail
