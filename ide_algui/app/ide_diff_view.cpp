#include "ide_diff_view.hpp"

#include "ide_app.hpp"
#include "ide_core/ide_diff_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>

namespace easycore_ide {

namespace {

constexpr float kDiffRowH       = 22.0f;
constexpr float kDiffHeaderH    = 24.0f;
constexpr float kDiffGutterW    = 52.0f;
constexpr float kDiffScrollW    = 14.0f;
constexpr float kDiffFontSize   = 12.5f;

struct DiffViewModel {
    IdeApp*            app = nullptr;
    alg_widget         page = 0;
    alg_widget         toolbar = 0;
    alg_widget         lbl_stats = 0;
    alg_widget         btn_mode = 0;
    alg_widget         btn_prev = 0;
    alg_widget         btn_next = 0;
    alg_widget         btn_revert_hunk = 0;
    alg_widget         btn_revert_all = 0;
    alg_widget         canvas = 0;

    std::string        left_label;
    std::string        right_label;
    std::string        left_text;
    std::string        right_text;
    core::DiffDocument doc;
    bool               side_by_side = true;
    int32_t            active_hunk = 0;
    float              scroll_y = 0.0f;
    float              scroll_x = 0.0f;
    bool               dragging_sb = false;
    float              drag_start_y = 0.0f;
    float              drag_start_scroll = 0.0f;

    std::function<bool(const std::string&)> on_apply_right_text;
    std::function<void()>                   on_revert_whole_file;

    int32_t total_rows() const noexcept {
        return static_cast<int32_t>(side_by_side ? doc.sbs_rows.size() : doc.uni_rows.size());
    }
};

struct DiffCanvasUser {
    std::shared_ptr<DiffViewModel>* ptr = nullptr;
};

std::unordered_map<alg_widget, std::shared_ptr<DiffViewModel>>& diff_models() {
    static std::unordered_map<alg_widget, std::shared_ptr<DiffViewModel>> map;
    return map;
}

void style_diff_btn(alg_widget btn, bool lt, bool accent = false, bool danger = false) {
    if (!btn) return;
    alg_color bg, hbg, pbg, fg, bd;
    if (accent) {
        bg  = lt ? alg_color{104, 88, 224, 255} : alg_color{124, 108, 236, 255};
        hbg = lt ? alg_color{90, 74, 212, 255}  : alg_color{140, 126, 246, 255};
        pbg = lt ? alg_color{76, 60, 196, 255}  : alg_color{108, 92, 218, 255};
        fg  = alg_color{255, 255, 255, 255};
        bd  = alg_color{0, 0, 0, 0};
    } else if (danger) {
        bg  = lt ? alg_color{252, 236, 238, 255} : alg_color{78, 36, 44, 255};
        hbg = lt ? alg_color{248, 218, 222, 255} : alg_color{104, 44, 54, 255};
        pbg = lt ? alg_color{240, 196, 204, 255} : alg_color{122, 50, 62, 255};
        fg  = lt ? alg_color{172, 34, 48, 255}   : alg_color{255, 178, 188, 255};
        bd  = lt ? alg_color{236, 186, 194, 255} : alg_color{124, 58, 68, 255};
    } else {
        bg  = lt ? alg_color{244, 245, 250, 255} : alg_color{46, 48, 56, 255};
        hbg = lt ? alg_color{232, 234, 244, 255} : alg_color{58, 60, 72, 255};
        pbg = lt ? alg_color{218, 222, 236, 255} : alg_color{70, 72, 86, 255};
        fg  = lt ? alg_color{34, 38, 52, 255}    : alg_color{228, 232, 244, 255};
        bd  = lt ? alg_color{204, 208, 222, 255} : alg_color{74, 76, 90, 255};
    }
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, accent ? 0.0f : 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void clamp_diff_scroll(DiffViewModel& m) {
    if (!m.canvas) return;
    const alg_rect b = alg_widget_get_bounds(m.canvas);
    const float view_h = std::max(1.0f, b.h - kDiffHeaderH);
    const float content_h = static_cast<float>(m.total_rows()) * kDiffRowH;
    const float max_y = std::max(0.0f, content_h - view_h);
    m.scroll_y = std::clamp(m.scroll_y, 0.0f, max_y);
    m.scroll_x = std::max(0.0f, m.scroll_x);
}

void scroll_diff_to_hunk(DiffViewModel& m, int32_t hunk_idx) {
    if (m.doc.hunks.empty()) {
        m.active_hunk = -1;
        return;
    }
    const int32_t n = static_cast<int32_t>(m.doc.hunks.size());
    m.active_hunk = ((hunk_idx % n) + n) % n;
    const auto& h = m.doc.hunks[static_cast<size_t>(m.active_hunk)];
    const int32_t row = m.side_by_side ? h.first_sbs_row : h.first_uni_row;
    const float target_y = std::max(0.0f, (static_cast<float>(row) - 3.0f) * kDiffRowH);
    m.scroll_y = target_y;
    clamp_diff_scroll(m);
    if (m.canvas) alg_widget_invalidate(m.canvas);
}

void update_diff_toolbar(DiffViewModel& m) {
    if (m.lbl_stats) {
        char buf[160];
        if (m.doc.identical) {
            std::snprintf(buf, sizeof(buf), "内容完全一致（0 处差异）");
        } else {
            const int32_t hcur = m.doc.hunks.empty() ? 0 : (m.active_hunk + 1);
            std::snprintf(buf, sizeof(buf), "+%d  -%d   ·   差异块 %d / %d",
                          m.doc.added_lines, m.doc.removed_lines,
                          hcur, static_cast<int32_t>(m.doc.hunks.size()));
        }
        alg_widget_set_text(m.lbl_stats, buf);
    }
    if (m.btn_mode) {
        alg_widget_set_text(m.btn_mode, m.side_by_side ? "视图：并排对比" : "视图：行内对比");
    }
    const bool has_hunks = !m.doc.hunks.empty();
    if (m.btn_prev) alg_widget_set_enabled(m.btn_prev, has_hunks ? 1 : 0);
    if (m.btn_next) alg_widget_set_enabled(m.btn_next, has_hunks ? 1 : 0);
    if (m.btn_revert_hunk) {
        const bool can = has_hunks && static_cast<bool>(m.on_apply_right_text);
        alg_widget_set_visible(m.btn_revert_hunk, m.on_apply_right_text ? 1 : 0);
        alg_widget_set_enabled(m.btn_revert_hunk, can ? 1 : 0);
    }
    if (m.btn_revert_all) {
        const bool can = !m.doc.identical && static_cast<bool>(m.on_revert_whole_file);
        alg_widget_set_visible(m.btn_revert_all, m.on_revert_whole_file ? 1 : 0);
        alg_widget_set_enabled(m.btn_revert_all, can ? 1 : 0);
    }
}

void apply_diff_theme(DiffViewModel& m) {
    const bool lt = m.app ? m.app->light_theme : false;
    if (m.page) {
        alg_widget_set_style_color_all(m.page, ALG_STYLE_BACKGROUND,
                                       lt ? alg_color{250, 250, 253, 255} : alg_color{24, 24, 28, 255});
    }
    if (m.toolbar) {
        alg_widget_set_style_color_all(m.toolbar, ALG_STYLE_BACKGROUND,
                                       lt ? alg_color{240, 242, 248, 255} : alg_color{34, 35, 42, 255});
        alg_widget_set_style_color_all(m.toolbar, ALG_STYLE_BORDER_COLOR,
                                       lt ? alg_color{214, 218, 230, 255} : alg_color{54, 56, 68, 255});
    }
    if (m.lbl_stats) {
        alg_widget_set_style_color_all(m.lbl_stats, ALG_STYLE_TEXT_COLOR,
                                       lt ? alg_color{46, 52, 70, 255} : alg_color{214, 218, 234, 255});
    }
    style_diff_btn(m.btn_mode, lt, false, false);
    style_diff_btn(m.btn_prev, lt, false, false);
    style_diff_btn(m.btn_next, lt, false, false);
    style_diff_btn(m.btn_revert_hunk, lt, true, false);
    style_diff_btn(m.btn_revert_all, lt, false, true);
    if (m.canvas) alg_widget_invalidate(m.canvas);
}

void draw_code_text_with_spans(alg_canvas* cv, alg_widget self,
                               const alg_rect& clip,
                               float x, float y, float h,
                               const std::string& text,
                               const std::vector<core::DiffInlineSpan>& spans,
                               alg_color fg, alg_color span_bg) {
    if (clip.w <= 2.0f) return;
    alg_canvas_push_clip_rect(cv, &clip);

    // 绘制行内差异高亮块
    for (const auto& sp : spans) {
        if (sp.byte_len == 0 || sp.byte_start >= text.size()) continue;
        const size_t end = std::min<size_t>(text.size(), static_cast<size_t>(sp.byte_start) + sp.byte_len);
        const std::string pre = text.substr(0, sp.byte_start);
        const std::string mid = text.substr(sp.byte_start, end - sp.byte_start);
        const float px = pre.empty() ? 0.0f : alg_canvas_measure_text(cv, self, pre.c_str(), 0.0f).w;
        const float pw = std::max(4.0f, alg_canvas_measure_text(cv, self, mid.c_str(), 0.0f).w);
        const alg_rect sr{x + px, y + 2.0f, pw, std::max(4.0f, h - 4.0f)};
        alg_canvas_fill_rect(cv, &sr, span_bg);
    }

    if (!text.empty()) {
        const alg_rect tr{x, y, std::max(clip.w + 2000.0f, 4000.0f), h};
        alg_canvas_draw_text_sized(cv, self, text.c_str(), &tr, fg,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, kDiffFontSize);
    }
    alg_canvas_pop_clip(cv);
}

void paint_diff_canvas(alg_widget self, DiffViewModel& m, alg_canvas* cv) {
    if (!cv) return;
    const alg_rect b = alg_widget_get_bounds(self);
    if (b.w <= 2.0f || b.h <= 2.0f) return;

    clamp_diff_scroll(m);
    const bool lt = m.app ? m.app->light_theme : false;

    const alg_color bg_base    = lt ? alg_color{255, 255, 255, 255} : alg_color{24, 25, 30, 255};
    const alg_color bg_hdr     = lt ? alg_color{244, 246, 251, 255} : alg_color{32, 34, 41, 255};
    const alg_color bg_gutter  = lt ? alg_color{248, 249, 253, 255} : alg_color{28, 29, 36, 255};
    const alg_color bg_empty   = lt ? alg_color{242, 244, 249, 255} : alg_color{30, 31, 38, 255};
    const alg_color border_col = lt ? alg_color{218, 222, 234, 255} : alg_color{50, 52, 64, 255};
    const alg_color fg_text    = lt ? alg_color{32, 36, 48, 255}    : alg_color{226, 230, 242, 255};
    const alg_color fg_muted   = lt ? alg_color{124, 130, 148, 255} : alg_color{122, 128, 146, 255};
    const alg_color accent     = lt ? alg_color{104, 88, 224, 255}  : alg_color{145, 132, 238, 255};

    const alg_color bg_add     = lt ? alg_color{226, 248, 232, 255} : alg_color{28, 66, 44, 190};
    const alg_color bg_add_hi  = lt ? alg_color{166, 234, 184, 255} : alg_color{48, 128, 76, 210};
    const alg_color fg_add_bar = lt ? alg_color{34, 152, 74, 255}   : alg_color{78, 206, 122, 255};

    const alg_color bg_del     = lt ? alg_color{254, 228, 232, 255} : alg_color{86, 32, 40, 195};
    const alg_color bg_del_hi  = lt ? alg_color{248, 178, 188, 255} : alg_color{158, 52, 66, 215};
    const alg_color fg_del_bar = lt ? alg_color{204, 52, 68, 255}   : alg_color{242, 108, 122, 255};

    alg_canvas_fill_rect(cv, &b, bg_base);

    const float content_w = std::max(10.0f, b.w - kDiffScrollW);
    const alg_rect hdr_r{b.x, b.y, content_w, kDiffHeaderH};
    alg_canvas_fill_rect(cv, &hdr_r, bg_hdr);
    const alg_rect hdr_line{b.x, b.y + kDiffHeaderH - 1.0f, b.w, 1.0f};
    alg_canvas_fill_rect(cv, &hdr_line, border_col);

    if (m.side_by_side) {
        const float half = std::floor(content_w * 0.5f);
        const alg_rect lh{b.x + 12.0f, b.y, std::max(0.0f, half - 18.0f), kDiffHeaderH};
        const alg_rect rh{b.x + half + 12.0f, b.y, std::max(0.0f, content_w - half - 18.0f), kDiffHeaderH};
        alg_canvas_draw_text_sized(cv, self, m.left_label.c_str(), &lh, fg_del_bar,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
        alg_canvas_draw_text_sized(cv, self, m.right_label.c_str(), &rh, fg_add_bar,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
        const alg_rect mid{b.x + half, b.y, 1.0f, b.h};
        alg_canvas_fill_rect(cv, &mid, border_col);
    } else {
        const std::string title = m.left_label + "   →   " + m.right_label;
        const alg_rect uh{b.x + 12.0f, b.y, std::max(0.0f, content_w - 20.0f), kDiffHeaderH};
        alg_canvas_draw_text_sized(cv, self, title.c_str(), &uh, fg_muted,
                                   ALG_ALIGN_LEFT, ALG_VALIGN_MIDDLE, 11.5f);
    }

    const float body_y = b.y + kDiffHeaderH;
    const float body_h = std::max(1.0f, b.h - kDiffHeaderH);
    const int32_t total = m.total_rows();

    const alg_rect body_clip{b.x, body_y, content_w, body_h};
    alg_canvas_push_clip_rect(cv, &body_clip);

    if (total == 0) {
        const alg_rect empty_r{b.x, body_y + 24.0f, content_w, 28.0f};
        alg_canvas_draw_text_sized(cv, self, "两侧均为空文件", &empty_r, fg_muted,
                                   ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 12.5f);
    } else {
        const int32_t first = std::max<int32_t>(0, static_cast<int32_t>(std::floor(m.scroll_y / kDiffRowH)));
        const int32_t last = std::min<int32_t>(total - 1,
            static_cast<int32_t>(std::ceil((m.scroll_y + body_h) / kDiffRowH)));

        if (m.side_by_side) {
            const float half = std::floor(content_w * 0.5f);
            for (int32_t r = first; r <= last; ++r) {
                const auto& row = m.doc.sbs_rows[static_cast<size_t>(r)];
                const float y = body_y + static_cast<float>(r) * kDiffRowH - m.scroll_y;
                const bool is_active = (row.hunk_index >= 0 && row.hunk_index == m.active_hunk);

                // 左半区
                const alg_rect l_full{b.x, y, half, kDiffRowH};
                const alg_rect l_gut{b.x, y, kDiffGutterW, kDiffRowH};
                const alg_rect l_txt{b.x + kDiffGutterW + 6.0f, y, std::max(0.0f, half - kDiffGutterW - 10.0f), kDiffRowH};
                if (row.left_kind == core::DiffLineKind::Removed || row.left_kind == core::DiffLineKind::Modified) {
                    alg_canvas_fill_rect(cv, &l_full, bg_del);
                    const alg_rect bar{b.x, y, 3.0f, kDiffRowH};
                    alg_canvas_fill_rect(cv, &bar, is_active ? accent : fg_del_bar);
                } else if (row.left_kind == core::DiffLineKind::Empty) {
                    alg_canvas_fill_rect(cv, &l_full, bg_empty);
                } else {
                    alg_canvas_fill_rect(cv, &l_gut, bg_gutter);
                }
                if (row.left_line > 0) {
                    char lno[16];
                    std::snprintf(lno, sizeof(lno), "%d", row.left_line);
                    const alg_rect lr{b.x + 4.0f, y, kDiffGutterW - 10.0f, kDiffRowH};
                    alg_canvas_draw_text_sized(cv, self, lno, &lr, fg_muted,
                                               ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.0f);
                }
                if (row.left_kind != core::DiffLineKind::Empty) {
                    draw_code_text_with_spans(cv, self, l_txt, l_txt.x - m.scroll_x, y, kDiffRowH,
                                              row.left_text, row.left_spans, fg_text, bg_del_hi);
                }

                // 右半区
                const float rx = b.x + half + 1.0f;
                const float rw = std::max(0.0f, content_w - half - 1.0f);
                const alg_rect r_full{rx, y, rw, kDiffRowH};
                const alg_rect r_gut{rx, y, kDiffGutterW, kDiffRowH};
                const alg_rect r_txt{rx + kDiffGutterW + 6.0f, y, std::max(0.0f, rw - kDiffGutterW - 10.0f), kDiffRowH};
                if (row.right_kind == core::DiffLineKind::Added || row.right_kind == core::DiffLineKind::Modified) {
                    alg_canvas_fill_rect(cv, &r_full, bg_add);
                    const alg_rect bar{rx, y, 3.0f, kDiffRowH};
                    alg_canvas_fill_rect(cv, &bar, is_active ? accent : fg_add_bar);
                } else if (row.right_kind == core::DiffLineKind::Empty) {
                    alg_canvas_fill_rect(cv, &r_full, bg_empty);
                } else {
                    alg_canvas_fill_rect(cv, &r_gut, bg_gutter);
                }
                if (row.right_line > 0) {
                    char rno[16];
                    std::snprintf(rno, sizeof(rno), "%d", row.right_line);
                    const alg_rect rr{rx + 4.0f, y, kDiffGutterW - 10.0f, kDiffRowH};
                    alg_canvas_draw_text_sized(cv, self, rno, &rr, fg_muted,
                                               ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.0f);
                }
                if (row.right_kind != core::DiffLineKind::Empty) {
                    draw_code_text_with_spans(cv, self, r_txt, r_txt.x - m.scroll_x, y, kDiffRowH,
                                              row.right_text, row.right_spans, fg_text, bg_add_hi);
                }
            }
            const alg_rect mid{b.x + half, body_y, 1.0f, body_h};
            alg_canvas_fill_rect(cv, &mid, border_col);
        } else {
            const float uni_gut_w = kDiffGutterW * 1.85f;
            for (int32_t r = first; r <= last; ++r) {
                const auto& row = m.doc.uni_rows[static_cast<size_t>(r)];
                const float y = body_y + static_cast<float>(r) * kDiffRowH - m.scroll_y;
                const bool is_active = (row.hunk_index >= 0 && row.hunk_index == m.active_hunk);
                const alg_rect full{b.x, y, content_w, kDiffRowH};
                const alg_rect gut{b.x, y, uni_gut_w, kDiffRowH};
                const alg_rect txt{b.x + uni_gut_w + 18.0f, y, std::max(0.0f, content_w - uni_gut_w - 24.0f), kDiffRowH};

                alg_color span_bg = bg_add_hi;
                const char* sign = " ";
                alg_color sign_col = fg_muted;
                if (row.kind == core::DiffLineKind::Added) {
                    alg_canvas_fill_rect(cv, &full, bg_add);
                    const alg_rect bar{b.x, y, 3.0f, kDiffRowH};
                    alg_canvas_fill_rect(cv, &bar, is_active ? accent : fg_add_bar);
                    sign = "+";
                    sign_col = fg_add_bar;
                    span_bg = bg_add_hi;
                } else if (row.kind == core::DiffLineKind::Removed) {
                    alg_canvas_fill_rect(cv, &full, bg_del);
                    const alg_rect bar{b.x, y, 3.0f, kDiffRowH};
                    alg_canvas_fill_rect(cv, &bar, is_active ? accent : fg_del_bar);
                    sign = "-";
                    sign_col = fg_del_bar;
                    span_bg = bg_del_hi;
                } else {
                    alg_canvas_fill_rect(cv, &gut, bg_gutter);
                }

                if (row.old_line > 0) {
                    char no[16];
                    std::snprintf(no, sizeof(no), "%d", row.old_line);
                    const alg_rect r1{b.x + 4.0f, y, kDiffGutterW - 10.0f, kDiffRowH};
                    alg_canvas_draw_text_sized(cv, self, no, &r1, fg_muted, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.0f);
                }
                if (row.new_line > 0) {
                    char no[16];
                    std::snprintf(no, sizeof(no), "%d", row.new_line);
                    const alg_rect r2{b.x + kDiffGutterW - 2.0f, y, kDiffGutterW - 10.0f, kDiffRowH};
                    alg_canvas_draw_text_sized(cv, self, no, &r2, fg_muted, ALG_ALIGN_RIGHT, ALG_VALIGN_MIDDLE, 11.0f);
                }
                const alg_rect sr{b.x + uni_gut_w + 2.0f, y, 14.0f, kDiffRowH};
                alg_canvas_draw_text_sized(cv, self, sign, &sr, sign_col, ALG_ALIGN_CENTER, ALG_VALIGN_MIDDLE, 12.0f);
                draw_code_text_with_spans(cv, self, txt, txt.x - m.scroll_x, y, kDiffRowH,
                                          row.text, row.spans, fg_text, span_bg);
            }
        }
    }
    alg_canvas_pop_clip(cv);

    // 右侧差异缩略图 + 滚动条轨道
    const alg_rect sb_track{b.x + content_w, body_y, kDiffScrollW, body_h};
    alg_canvas_fill_rect(cv, &sb_track, bg_gutter);
    const alg_rect sb_div{b.x + content_w, body_y, 1.0f, body_h};
    alg_canvas_fill_rect(cv, &sb_div, border_col);

    if (total > 0) {
        const float denom = static_cast<float>(std::max<int32_t>(1, total));
        for (const auto& h : m.doc.hunks) {
            const int32_t r0 = m.side_by_side ? h.first_sbs_row : h.first_uni_row;
            const int32_t rc = m.side_by_side ? h.sbs_row_count : h.uni_row_count;
            const float my = body_y + (static_cast<float>(r0) / denom) * body_h;
            const float mh = std::max(3.0f, (static_cast<float>(rc) / denom) * body_h);
            const alg_color mc = (h.new_count >= h.old_count) ? fg_add_bar : fg_del_bar;
            const alg_rect mr{sb_track.x + 3.0f, my, sb_track.w - 6.0f, mh};
            alg_canvas_fill_rect(cv, &mr, mc);
        }

        const float content_h = static_cast<float>(total) * kDiffRowH;
        if (content_h > body_h) {
            const float thumb_h = std::max(24.0f, (body_h / content_h) * body_h);
            const float max_y = content_h - body_h;
            const float thumb_y = body_y + (m.scroll_y / std::max(1.0f, max_y)) * (body_h - thumb_h);
            const alg_rect thumb{sb_track.x + 2.0f, thumb_y, sb_track.w - 4.0f, thumb_h};
            alg_canvas_fill_rect(cv, &thumb, lt ? alg_color{120, 126, 148, 120} : alg_color{168, 174, 198, 115});
        }
    }
}

int32_t ALG_CALL diff_canvas_proc(alg_widget self, int32_t event,
                                  const alg_widget_event_info* info, void*) {
    auto* u = static_cast<DiffCanvasUser*>(alg_widget_user_data(self));
    if (event == ALG_WE_DESTROY) {
        if (u && u->ptr) {
            delete u->ptr;
            u->ptr = nullptr;
        }
        return 1;
    }
    if (!info || !u || !u->ptr || !(*u->ptr)) return 0;
    DiffViewModel& m = *(*u->ptr);

    if (event == ALG_WE_PAINT) {
        paint_diff_canvas(self, m, info->canvas);
        return 1;
    }
    if (event == ALG_WE_WHEEL) {
        const bool horiz = (info->shift != 0);
        if (horiz) {
            m.scroll_x = std::max(0.0f, m.scroll_x - info->delta * 48.0f);
        } else {
            m.scroll_y -= info->delta * (kDiffRowH * 3.0f);
        }
        clamp_diff_scroll(m);
        alg_widget_invalidate(self);
        return 1;
    }
    if (event == ALG_WE_POINTER_DOWN && (info->buttons & ALG_MOUSE_BUTTON_LEFT) != 0u) {
        alg_widget_set_focus(self);
        const alg_rect b = alg_widget_get_bounds(self);
        const float content_w = std::max(10.0f, b.w - kDiffScrollW);
        const float body_h = std::max(1.0f, b.h - kDiffHeaderH);
        if (info->x >= content_w && info->y >= kDiffHeaderH) {
            // 点击或拖拽右侧缩略图/滚动条
            const float content_h = static_cast<float>(m.total_rows()) * kDiffRowH;
            if (content_h > body_h) {
                const float ratio = std::clamp((info->y - kDiffHeaderH) / body_h, 0.0f, 1.0f);
                m.scroll_y = ratio * (content_h - body_h);
                clamp_diff_scroll(m);
                m.dragging_sb = true;
                m.drag_start_y = info->y;
                m.drag_start_scroll = m.scroll_y;
                alg_widget_invalidate(self);
            }
            return 1;
        }
        if (info->y >= kDiffHeaderH) {
            const int32_t row = static_cast<int32_t>(std::floor((info->y - kDiffHeaderH + m.scroll_y) / kDiffRowH));
            if (row >= 0 && row < m.total_rows()) {
                const int32_t hi = m.side_by_side
                    ? m.doc.sbs_rows[static_cast<size_t>(row)].hunk_index
                    : m.doc.uni_rows[static_cast<size_t>(row)].hunk_index;
                if (hi >= 0) {
                    m.active_hunk = hi;
                    update_diff_toolbar(m);
                    alg_widget_invalidate(self);
                }
            }
        }
        return 1;
    }
    if (event == ALG_WE_POINTER_MOVE && m.dragging_sb) {
        const alg_rect b = alg_widget_get_bounds(self);
        const float body_h = std::max(1.0f, b.h - kDiffHeaderH);
        const float content_h = static_cast<float>(m.total_rows()) * kDiffRowH;
        if (content_h > body_h) {
            const float dy = info->y - m.drag_start_y;
            m.scroll_y = m.drag_start_scroll + (dy / body_h) * content_h;
            clamp_diff_scroll(m);
            alg_widget_invalidate(self);
        }
        return 1;
    }
    if (event == ALG_WE_POINTER_UP && m.dragging_sb) {
        m.dragging_sb = false;
        return 1;
    }
    if (event == ALG_WE_KEY_DOWN) {
        if (info->key_code == 0x76) { // VK_F7
            const bool prev = (info->shift != 0);
            scroll_diff_to_hunk(m, m.active_hunk + (prev ? -1 : 1));
            update_diff_toolbar(m);
            return 1;
        }
        if (info->key == ALG_KEY_PAGE_DOWN) {
            const alg_rect b = alg_widget_get_bounds(self);
            m.scroll_y += std::max(kDiffRowH, b.h - kDiffHeaderH - kDiffRowH);
            clamp_diff_scroll(m);
            alg_widget_invalidate(self);
            return 1;
        }
        if (info->key == ALG_KEY_PAGE_UP) {
            const alg_rect b = alg_widget_get_bounds(self);
            m.scroll_y -= std::max(kDiffRowH, b.h - kDiffHeaderH - kDiffRowH);
            clamp_diff_scroll(m);
            alg_widget_invalidate(self);
            return 1;
        }
    }
    return 0;
}

void ensure_diff_canvas_registered(alg_engine engine) {
    static alg_engine s_engine = 0;
    if (!engine || s_engine == engine) return;
    alg_widget_class cls{};
    cls.struct_size = sizeof(cls);
    cls.class_name_utf8 = "easycore.diff_canvas";
    cls.user_data_size = sizeof(DiffCanvasUser);
    cls.flags = ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE;
    cls.cursor = ALG_CURSOR_ARROW;
    cls.proc = diff_canvas_proc;
    if (alg_widget_class_register(engine, &cls)) {
        s_engine = engine;
    }
}

void populate_diff_model(DiffViewModel& m, DiffTabRequest&& req) {
    m.left_label = std::move(req.left_label);
    m.right_label = std::move(req.right_label);
    m.left_text = std::move(req.left_text);
    m.right_text = std::move(req.right_text);
    m.side_by_side = req.side_by_side;
    m.on_apply_right_text = std::move(req.on_apply_right_text);
    m.on_revert_whole_file = std::move(req.on_revert_whole_file);
    m.doc = core::compute_text_diff(m.left_text, m.right_text);
    m.scroll_x = 0.0f;
    m.active_hunk = m.doc.hunks.empty() ? -1 : 0;
    if (!m.doc.hunks.empty()) {
        scroll_diff_to_hunk(m, 0);
    } else {
        m.scroll_y = 0.0f;
    }
    update_diff_toolbar(m);
    if (m.canvas) alg_widget_invalidate(m.canvas);
}

} // namespace

void open_or_update_diff_tab(IdeApp& app, DiffTabRequest req) {
    if (!app.doc_tabs || !app.engine) return;
    ensure_diff_canvas_registered(app.engine);

    // 若同 key 对比页签已打开，就地刷新并激活
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind == DocTabInfo::Kind::Diff && app.doc_list[i].key == req.key) {
            auto it = diff_models().find(app.doc_list[i].page);
            if (it != diff_models().end() && it->second) {
                populate_diff_model(*it->second, std::move(req));
                apply_diff_theme(*it->second);
            }
            reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
            return;
        }
    }

    algui::Tab tab(app.doc_tabs);
    const std::string title = req.tab_title.empty() ? "差异对比" : req.tab_title;
    alg_widget page = tab.add_page(title.c_str(), app.icon(CompIcon::CodeFile), 0u);
    algui::Column(page).gap(0.0f);

    auto model = std::make_shared<DiffViewModel>();
    model->app = &app;
    model->page = page;

    // 顶部对比操作栏
    alg_widget bar = alg_container_create(page, &kZeroRect);
    algui::Row(bar).gap(6.0f).padding(8.0f, 4.0f, 8.0f, 4.0f).align_items(ALGUI_ALIGN_CENTER);
    algui::layout_item(bar).height(34.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(bar, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    model->toolbar = bar;

    model->lbl_stats = alg_label_create(bar, &kZeroRect, "");
    alg_widget_set_font_size(model->lbl_stats, 12.0f);
    algui::layout_item(model->lbl_stats).flex_grow(1.0f).height(24.0f);

    auto make_btn = [&](const char* txt, float w) -> alg_widget {
        alg_widget b = alg_button_create(bar, &kZeroRect, txt);
        alg_widget_set_font_size(b, 11.5f);
        alg_widget_set_focusable(b, 0);
        algui::layout_item(b).width(w).height(24.0f).flex_shrink(0.0f);
        return b;
    };
    model->btn_mode = make_btn("视图：并排对比", 104.0f);
    model->btn_prev = make_btn("↑ 上一处", 68.0f);
    model->btn_next = make_btn("↓ 下一处", 68.0f);
    model->btn_revert_hunk = make_btn("撤回当前块", 82.0f);
    model->btn_revert_all = make_btn("还原整文件", 82.0f);

    alg_widget cv = alg_widget_create_ex(page, "easycore.diff_canvas", &kZeroRect);
    algui::layout_item(cv).flex_grow(1.0f);
    if (auto* cu = static_cast<DiffCanvasUser*>(alg_widget_user_data(cv))) {
        cu->ptr = new std::shared_ptr<DiffViewModel>(model);
    }
    model->canvas = cv;

    alg_widget_on_click(model->btn_mode, [](alg_widget, void* u) {
        auto* raw = static_cast<DiffViewModel*>(u);
        if (!raw) return;
        raw->side_by_side = !raw->side_by_side;
        if (raw->active_hunk >= 0 && !raw->doc.hunks.empty()) {
            scroll_diff_to_hunk(*raw, raw->active_hunk);
        }
        update_diff_toolbar(*raw);
        if (raw->canvas) alg_widget_invalidate(raw->canvas);
    }, model.get());

    alg_widget_on_click(model->btn_prev, [](alg_widget, void* u) {
        auto* raw = static_cast<DiffViewModel*>(u);
        if (!raw || raw->doc.hunks.empty()) return;
        scroll_diff_to_hunk(*raw, raw->active_hunk - 1);
        update_diff_toolbar(*raw);
    }, model.get());

    alg_widget_on_click(model->btn_next, [](alg_widget, void* u) {
        auto* raw = static_cast<DiffViewModel*>(u);
        if (!raw || raw->doc.hunks.empty()) return;
        scroll_diff_to_hunk(*raw, raw->active_hunk + 1);
        update_diff_toolbar(*raw);
    }, model.get());

    alg_widget_on_click(model->btn_revert_hunk, [](alg_widget, void* u) {
        auto* raw = static_cast<DiffViewModel*>(u);
        if (!raw || !raw->on_apply_right_text || raw->doc.hunks.empty()) return;
        if (raw->active_hunk < 0 || static_cast<size_t>(raw->active_hunk) >= raw->doc.hunks.size()) return;
        const std::string next_right = core::revert_diff_hunk(
            raw->left_text, raw->right_text, static_cast<size_t>(raw->active_hunk));
        if (raw->on_apply_right_text(next_right)) {
            raw->right_text = next_right;
            raw->doc = core::compute_text_diff(raw->left_text, raw->right_text);
            raw->active_hunk = raw->doc.hunks.empty()
                ? -1
                : std::min<int32_t>(raw->active_hunk, static_cast<int32_t>(raw->doc.hunks.size()) - 1);
            clamp_diff_scroll(*raw);
            update_diff_toolbar(*raw);
            if (raw->canvas) alg_widget_invalidate(raw->canvas);
        }
    }, model.get());

    alg_widget_on_click(model->btn_revert_all, [](alg_widget, void* u) {
        auto* raw = static_cast<DiffViewModel*>(u);
        if (!raw || !raw->on_revert_whole_file) return;
        raw->on_revert_whole_file();
    }, model.get());

    const std::string saved_key = req.key;
    populate_diff_model(*model, std::move(req));
    apply_diff_theme(*model);
    diff_models()[page] = model;

    DocTabInfo info{};
    info.kind = DocTabInfo::Kind::Diff;
    info.key = saved_key;
    info.title = title;
    info.page = page;
    app.doc_list.push_back(std::move(info));

    sync_docs_empty_view(app);
    select_doc_tab(app, static_cast<int32_t>(app.doc_list.size() - 1));
}

void refresh_all_diff_tabs_theme(IdeApp& app) {
    for (const auto& d : app.doc_list) {
        if (d.kind != DocTabInfo::Kind::Diff) continue;
        auto it = diff_models().find(d.page);
        if (it != diff_models().end() && it->second) {
            apply_diff_theme(*it->second);
        }
    }
}

void release_diff_tab_state(alg_widget page) {
    diff_models().erase(page);
}

} // namespace easycore_ide
