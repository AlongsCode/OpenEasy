#include "ide_hint_table_internal.hpp"
#include "ide_app.hpp"
#include "ide_core/ide_settings.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace easycore_ide::hint_detail {

namespace {

alg_color ht_hex_color(const std::string& hex, alg_color fallback) {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    if (!core::parse_ide_hex_color(hex, r, g, b, a)) return fallback;
    return alg_color{r, g, b, 255};
}

alg_color ht_light_theme_ink(alg_color c) {
    // 亮色主题下把默认的亮色文字压暗，保证可读
    return alg_color{static_cast<uint8_t>(c.r * 0.62f), static_cast<uint8_t>(c.g * 0.62f),
                     static_cast<uint8_t>(c.b * 0.68f), 255};
}

void ht_fill_seg(alg_canvas* cv, bool horiz, float x, float y, float len, float thick, alg_color c) {
    if (len <= 0.01f) return;
    alg_rect r = horiz ? alg_rect{x, y - thick * 0.5f, len, thick}
                       : alg_rect{x - thick * 0.5f, y, thick, len};
    alg_canvas_fill_rect(cv, &r, c);
}

void ht_draw_line(alg_canvas* cv, float x1, float y1, float x2, float y2,
                  alg_color c, float thick, int style) {
    const bool horiz = std::fabs(y2 - y1) < 0.01f;
    const float len = horiz ? std::fabs(x2 - x1) : std::fabs(y2 - y1);
    if (len <= 0.01f) return;
    const float x = std::min(x1, x2);
    const float y = std::min(y1, y2);
    if (style <= 0) {
        ht_fill_seg(cv, horiz, x, y, len, thick, c);
        return;
    }
    float pat[4] = {0, 0, 0, 0};
    int pn = 2;
    if (style == 1) { pat[0] = 6.0f; pat[1] = 4.0f; pn = 2; }        // 虚线
    else if (style == 2) { pat[0] = 1.5f; pat[1] = 3.0f; pn = 2; }   // 点线
    else { pat[0] = 8.0f; pat[1] = 3.0f; pat[2] = 1.5f; pat[3] = 3.0f; pn = 4; } // 点划线
    const float k = std::max(1.0f, thick);
    float pos = 0.0f;
    int idx = 0;
    int guard = 0;
    while (pos < len && guard++ < 20000) {
        const float end = std::min(len, pos + pat[idx % pn] * k);
        if ((idx % 2) == 0) {
            if (horiz) ht_fill_seg(cv, true, x + pos, y, end - pos, thick, c);
            else ht_fill_seg(cv, false, x, y + pos, end - pos, thick, c);
        }
        pos = end;
        ++idx;
    }
}

void ht_draw_cell_border(alg_canvas* cv, const alg_rect& r, alg_color c, float thick, int style) {
    ht_draw_line(cv, r.x, r.y, r.x + r.w, r.y, c, thick, style);
    ht_draw_line(cv, r.x, r.y + r.h, r.x + r.w, r.y + r.h, c, thick, style);
    ht_draw_line(cv, r.x, r.y, r.x, r.y + r.h, c, thick, style);
    ht_draw_line(cv, r.x + r.w, r.y, r.x + r.w, r.y + r.h, c, thick, style);
}

void ht_layout(HintTableState& st, alg_canvas* cv, alg_widget self, float width) {
    st.rows.clear();
    float y = 0.0f;
    const float usable = std::max(60.0f, width - kHintScrollTrackW - 1.0f);

    // 固定列宽：前 fixed_cols 列按内容（表头/名称/类型文字实测宽度）定宽，列结构相同的各段同列等宽对齐；
    // 其余列再按权重分掉剩余宽度（原版易语言提示表格的做法）。
    const int fixed_n = st.doc.fixed_cols;
    const HintSeg* primary = st.doc.segs.empty() ? nullptr : &st.doc.segs[0];
    std::vector<float> fixed_w;
    if (fixed_n > 0 && primary && !primary->weights.empty()) {
        const size_t pcols = primary->weights.size();
        fixed_w.assign(pcols, 0.0f);
        for (size_t c = 0; c < pcols && static_cast<int>(c) < fixed_n; ++c) fixed_w[c] = 26.0f;
        for (const auto& sg : st.doc.segs) {
            if (sg.weights != primary->weights) continue;
            const int ncols = static_cast<int>(sg.weights.size());
            for (const auto& row : sg.rows) {
                if (row.kind == 4) continue;
                int col = 0;
                for (const auto& cell : row.cells) {
                    if (col >= ncols) break;
                    const int span = std::clamp(cell.span, 1, ncols - col);
                    if (span == 1 && col < fixed_n && !cell.text.empty()) {
                        const alg_size sz = alg_canvas_measure_text(cv, self, cell.text.c_str(), 4000.0f);
                        fixed_w[static_cast<size_t>(col)] = std::max(
                            fixed_w[static_cast<size_t>(col)], sz.w + 2.0f * kHintCellPadX + 3.0f);
                    }
                    col += span;
                }
            }
        }
        float sum_fixed = 0.0f;
        for (size_t c = 0; c < pcols && static_cast<int>(c) < fixed_n; ++c) sum_fixed += fixed_w[c];
        const float cap = usable * 0.62f; // 给末列留足空间
        if (sum_fixed > cap && sum_fixed > 1.0f) {
            const float k = cap / sum_fixed;
            for (size_t c = 0; c < pcols && static_cast<int>(c) < fixed_n; ++c) fixed_w[c] *= k;
        }
    }

    // 末列（备注列）自然宽度：按真实备注文字实测，备注短/为空时表格不铺满整行；超出面板宽度再按面板宽度换行
    float last_col_w = -1.0f; // <0 表示未启用（全部按权重铺满）
    float table_w = usable;
    if (fixed_n > 0 && primary && !primary->weights.empty()) {
        const int ncols_p = static_cast<int>(primary->weights.size());
        if (fixed_n < ncols_p) {
            float fixed_sum = 0.0f;
            for (int c = 0; c < fixed_n && c < static_cast<int>(fixed_w.size()); ++c) fixed_sum += fixed_w[static_cast<size_t>(c)];
            float natural = 0.0f;
            for (const auto& sg : st.doc.segs) {
                if (sg.weights != primary->weights) continue;
                for (const auto& row : sg.rows) {
                    if (row.kind == 1 || row.kind == 4 || row.cells.empty()) continue;
                    int startcol = 0;
                    for (size_t k = 0; k + 1 < row.cells.size(); ++k) {
                        startcol += std::max(1, row.cells[k].span);
                    }
                    if (startcol >= ncols_p) continue;
                    const HintCell& last = row.cells.back();
                    if (last.text.empty()) continue;
                    const alg_size sz = alg_canvas_measure_text(cv, self, last.text.c_str(), 4000.0f);
                    const float need = sz.w + 2.0f * kHintCellPadX + 3.0f;
                    float fixed_in = 0.0f;
                    for (int c = startcol; c < fixed_n && c < static_cast<int>(fixed_w.size()); ++c) {
                        fixed_in += fixed_w[static_cast<size_t>(c)];
                    }
                    natural = std::max(natural, need - fixed_in);
                }
            }
            const alg_size min_sz = alg_canvas_measure_text(cv, self, "备注", 4000.0f);
            const float min_last = min_sz.w + 2.0f * kHintCellPadX + 4.0f;
            natural = std::max(natural, min_last);
            const float rest = std::max(40.0f, usable - fixed_sum);
            last_col_w = std::min(rest, natural);
            table_w = fixed_sum + last_col_w;
        }
    }
    st.table_w = table_w;

    for (int si = 0; si < static_cast<int>(st.doc.segs.size()); ++si) {
        const HintSeg& sg = st.doc.segs[static_cast<size_t>(si)];
        const int ncols = std::max<int>(1, static_cast<int>(sg.weights.size()));
        float sum = 0.0f;
        for (float w : sg.weights) sum += std::max(0.0f, w);
        if (sum <= 0.0f) sum = 1.0f;
        std::vector<float> cw(static_cast<size_t>(ncols), 0.0f);
        std::vector<float> cx(static_cast<size_t>(ncols), 0.0f);
        float acc = kHintPadX;
        const bool use_fixed = fixed_n > 0 && !fixed_w.empty() && primary &&
                               sg.weights == primary->weights &&
                               static_cast<int>(fixed_w.size()) == ncols;
        if (use_fixed) {
            const int fn = std::min(fixed_n, ncols);
            float fixed_sum = 0.0f;
            for (int c = 0; c < fn; ++c) fixed_sum += fixed_w[static_cast<size_t>(c)];
            float rest_weight = 0.0f;
            for (int c = fn; c < ncols; ++c) rest_weight += std::max(0.0f, sg.weights[static_cast<size_t>(c)]);
            const float rest = std::max(40.0f, usable - fixed_sum);
            float rest_total = rest;
            if (last_col_w >= 0.0f && ncols - fn == 1) rest_total = last_col_w;
            for (int c = 0; c < ncols; ++c) {
                if (c < fn) cw[static_cast<size_t>(c)] = fixed_w[static_cast<size_t>(c)];
                else cw[static_cast<size_t>(c)] = rest_weight > 0.0f
                    ? rest_total * std::max(0.0f, sg.weights[static_cast<size_t>(c)]) / rest_weight
                    : rest_total / std::max(1, ncols - fn);
                cx[static_cast<size_t>(c)] = acc;
                acc += cw[static_cast<size_t>(c)];
            }
        } else {
            for (int c = 0; c < ncols; ++c) {
                const float wt = c < static_cast<int>(sg.weights.size()) ? std::max(0.0f, sg.weights[static_cast<size_t>(c)]) : 0.0f;
                cw[static_cast<size_t>(c)] = usable * wt / sum;
                cx[static_cast<size_t>(c)] = acc;
                acc += cw[static_cast<size_t>(c)];
            }
        }
        for (int ri = 0; ri < static_cast<int>(sg.rows.size()); ++ri) {
            const HintRow& row = sg.rows[static_cast<size_t>(ri)];
            if (row.kind == 4) { y += 10.0f; continue; }
            HintTableState::LaidRow lr;
            lr.seg = si;
            lr.row = ri;
            lr.y = y;
            float maxh = 18.0f;
            int col = 0;
            for (const HintCell& cell : row.cells) {
                if (col >= ncols) break;
                const int span = std::clamp(cell.span, 1, ncols - col);
                float w = 0.0f;
                for (int k = 0; k < span && col + k < ncols; ++k) w += cw[static_cast<size_t>(col + k)];
                HintTableState::LaidCell lc;
                lc.col = col;
                lc.span = span;
                lc.x = cx[static_cast<size_t>(col)];
                lc.w = w;
                lr.cells.push_back(lc);
                if (!cell.text.empty()) {
                    const float maxw = std::max(12.0f, w - 2.0f * kHintCellPadX);
                    const alg_size sz = alg_canvas_measure_text(cv, self, cell.text.c_str(), maxw);
                    maxh = std::max(maxh, sz.h + 2.0f * kHintCellPadY);
                }
                col += span;
            }
            lr.h = std::max(18.0f, maxh);
            y += lr.h;
            st.rows.push_back(std::move(lr));
        }
        y += kHintSegGap;
    }
    st.content_h = y;
    st.laid_out = true;
    st.lay_w = width;
}

alg_size measure_classic_info(IdeApp& app, alg_widget w, HintTableState& st, float maxw, float maxh) {
    st.rows.clear(); st.content_h=0;
    const auto& src = st.doc.segs.front().rows;
    const float cap = std::max(32.f, maxw - 28.f);
    auto measure = [&](const std::string& s, float wrap = 16384.f) { return alg_window_measure_text(app.window, w, s.c_str(), wrap); };
    const float line = std::ceil(measure("国Ag").h) + 4.f;
    float width = std::min(210.f, cap), col[3]{}, ac[3]{};
    auto& rows = st.doc.segs.front().rows;
    const bool has_notes = std::any_of(rows.begin(),rows.end(),[](const auto& r){ return r.kind == 2 && !r.cells[2].text.empty(); });
    float check_width[3]{}, checks = 0;
    const char* names[] = {"参考","可空","数组"};
    for (int i=0;i<3;++i) {
        if (std::none_of(rows.begin(),rows.end(),[i](const auto& r){return !r.cells[i+3].text.empty();})) continue;
        check_width[i] = std::ceil(measure(names[i]).w)+6;
        checks += check_width[i]+12;
        for (auto& r: rows) if (r.kind == 4) r.cells[i+3].text=names[i];
    }
    if (has_notes) for (auto& r : rows) if (r.kind == 4) r.cells[2].text = "备注";
    for (const auto& r : src) {
        float total = 0;
        for (int i = 0; i < 3; ++i) {
            const auto& s = r.cells[i].text;
            const float n = s.empty() ? 0.f : std::ceil(measure(s).w * (r.kind == 1 ? 1.08f : 1.f)) + 4.f;
            if (r.kind == 2 || r.kind == 4) col[i] = std::max(col[i], n);
            if (r.kind == 6 || r.kind == 7) ac[i] = std::max(ac[i], n);
            if (n) total += n + (total ? 16.f : 0.f);
        }
        width = std::max(width, total + (r.kind == 7 ? 20.f : 0.f));
    }
    width = std::max(width, ac[0]+ac[1]+ac[2]+40);
    width = std::min(cap, std::max(width, col[0] + col[1] + col[2] + checks + 32.f));
    float y = 10;
    for (size_t j = 0; j < src.size(); ++j) {
        const auto& r = src[j];
        HintTableState::LaidRow row; row.row = static_cast<int>(j); row.y = y; row.h = line;
        const bool grid = r.kind == 2 || r.kind == 4;
        float start[6]{}, end[6]{width,width,width,width,width,width};
        if (r.kind == 6 || r.kind == 7) {
            end[0] = std::min(width*.30f,ac[0]);
            start[1] = ac[0] ? end[0]+20 : 0;
            end[1] = start[1] + std::min(ac[1],width*.36f);
            start[2] = end[1]+20;
        }
        if (grid) {
            const float room = std::max(64.f,width-checks-32.f);
            end[0] = std::min(col[0],room*.45f);
            start[1] = end[0]+16;
            end[1] = start[1]+std::min(col[1], (room-end[0])*(col[2] ? .65f : 1.f));
            float cursor = end[1]+12;
            for(int i=0;i<3;++i) if(check_width[i]) {
                start[i+3]=cursor; end[i+3]=cursor+check_width[i]; cursor=end[i+3]+12;
            }
            start[2]=cursor+4;
        } else if (r.kind == 1) {
            const auto& values = r.cells;
            const auto natural = [&](int i){return values[i].text.empty()?0.f:std::ceil(measure(values[i].text).w*1.08f)+4;};
            const float tail = std::min(natural(2),width*.46f);
            start[2] = width-tail;
            end[1] = start[2]-(tail>0?16:0);
            end[0] = natural(1)>0 ? std::min(natural(0),std::max(24.f,end[1]-natural(1)-16)) : end[1];
            start[1] = end[0]+16;
        }
        if ((r.kind == 4 || r.kind == 5 || r.kind == 6) && j>0) row.y += 11;
        if (r.kind == 7 && j && src[j-1].kind == 7 && !r.cells[0].text.empty()) row.y += 4;
        for (int i = 0; i < 6; ++i) {
            const auto& s = r.cells[i].text; if (s.empty()) continue;
            const float avail = std::max(8.f, end[i] - start[i]);
            row.h = std::max(row.h, std::ceil(measure(s, avail).h) + 4.f);
            row.cells.push_back({i, 1, 14.f + start[i], avail});
        }
        if (row.y + row.h + 10 > maxh && !st.rows.empty()) { st.content_h=maxh+1; break; }
        y = row.y + row.h + (r.kind == 1 ? 4.f : 1.f);
        st.rows.push_back(std::move(row));
    }
    st.laid_out = true;
    return {width + 28, std::min(maxh, y + 8)};
}

void paint_classic_info(alg_canvas* cv, alg_widget w, const HintTableState& st, alg_rect b, bool light) {
    const alg_color bg = light ? kLightTipBg : alg_color{35,37,42,255};
    const alg_color ink = light ? kLightTipText : alg_color{237,238,241,255};
    const alg_color muted = light ? kLightTipSecondary : alg_color{183,189,200,255};
    const alg_color edge = light ? alg_color{178,195,215,255} : alg_color{72,76,84,255};
    alg_canvas_fill_round_rect(cv, &b, 7.f, bg);
    alg_canvas_stroke_round_rect(cv, &b, 7.f, light ? kLightTipOutline : edge, 1.f);
    alg_canvas_push_clip_rect(cv, &b);
    for (const auto& lr : st.rows) {
        const auto& r = st.doc.segs.front().rows[lr.row];
        if ((r.kind == 4 || r.kind == 5 || r.kind == 6) && lr.row>0) {
            const alg_rect rule{b.x+14,b.y+lr.y-7,b.w-28,1};
            alg_canvas_fill_rect(cv, &rule, edge);
        }
        for (const auto& cell : lr.cells) {
            const alg_rect area{b.x+cell.x,b.y+lr.y,cell.w,lr.h};
            const bool strong = r.kind == 1 && cell.col == 0;
            const bool secondary = (r.kind >= 3 && r.kind != 7) || (cell.col == 2 && r.kind != 7);
            alg_canvas_draw_text_weighted(cv,w,r.cells[cell.col].text.c_str(),&area,
                secondary ? muted : ink,cell.col >= 3 ? ALG_ALIGN_CENTER : ALG_ALIGN_LEFT,ALG_VALIGN_TOP,strong ? 600 : 400);
        }
    }
    alg_canvas_pop_clip(cv);
}

} // namespace

HintScrollGeo ht_scroll_geo(const HintTableState& st, const alg_rect& b) {
    HintScrollGeo g{};
    if (st.content_h <= b.h + 0.5f || b.h <= 16.0f) return g;
    g.visible = true;
    g.max_scroll = std::max(1.0f, st.content_h - b.h);
    g.track_y = kHintScrollPadY;
    g.track_h = std::max(16.0f, b.h - 2.0f * kHintScrollPadY);
    g.thumb_h = std::clamp(g.track_h * (b.h / st.content_h), 24.0f, g.track_h);
    const float ratio = std::clamp(st.scroll / g.max_scroll, 0.0f, 1.0f);
    g.thumb_y = g.track_y + (g.track_h - g.thumb_h) * ratio;
    return g;
}

const HintCell* ht_cell_at(const HintTableState& st, int row_idx, int cell_idx) {
    if (row_idx < 0 || row_idx >= static_cast<int>(st.rows.size())) return nullptr;
    const auto& lr = st.rows[static_cast<size_t>(row_idx)];
    if (lr.seg < 0 || lr.seg >= static_cast<int>(st.doc.segs.size())) return nullptr;
    const auto& sg = st.doc.segs[static_cast<size_t>(lr.seg)];
    if (lr.row < 0 || lr.row >= static_cast<int>(sg.rows.size())) return nullptr;
    const auto& row = sg.rows[static_cast<size_t>(lr.row)];
    if (cell_idx < 0 || cell_idx >= static_cast<int>(row.cells.size())) return nullptr;
    return &row.cells[static_cast<size_t>(cell_idx)];
}

void ht_paint(alg_canvas* cv, alg_widget self, HintTableState& st, IdeApp& app, const alg_rect& b) {
    const auto& g = app.general_settings;
    if (st.doc_dirty) {
        st.doc = build_hint_table_doc(st.source_text);
        st.doc_dirty = false;
        st.laid_out = false;
        st.sel_seg = st.sel_row = st.sel_col = -1;
    }
    if (!st.laid_out || std::fabs(st.lay_w - b.w) > 0.5f) ht_layout(st, cv, self, b.w);

    const alg_rect clip = b;
    alg_canvas_push_clip_rect(cv, &clip);

    st.scroll = std::clamp(st.scroll, 0.0f, std::max(0.0f, st.content_h - b.h));
    const float off = st.scroll;
    const bool lt = app.light_theme;
    alg_color line_col = ht_hex_color(g.hint_table_line_color, alg_color{82, 91, 104, 255});
    float line_w = static_cast<float>(std::clamp(g.hint_table_line_width, 1, 4));
    int style = (g.hint_table_line_style == "dashed") ? 1
              : (g.hint_table_line_style == "dotted") ? 2
              : (g.hint_table_line_style == "dashdot") ? 3 : 0;

    for (const auto& lr : st.rows) {
        const float ry = b.y + lr.y - off;
        if (ry + lr.h < b.y - 1.0f || ry > b.y + b.h + 1.0f) continue;
        if (lr.seg < 0 || lr.seg >= static_cast<int>(st.doc.segs.size())) continue;
        const HintSeg& sg = st.doc.segs[static_cast<size_t>(lr.seg)];
        if (lr.row < 0 || lr.row >= static_cast<int>(sg.rows.size())) continue;
        const HintRow& row = sg.rows[static_cast<size_t>(lr.row)];

        // 表头行（kind 1）默认透明无底色（字色保持）；摘要/强调行（kind 3）：浅底色高亮
        if (row.kind == 3) {
            const float band_w = (st.table_w > 0.0f && st.table_w < b.w) ? st.table_w : std::max(8.0f, b.w - 2.0f * kHintPadX);
            const alg_rect band{b.x + kHintPadX, ry, std::max(8.0f, band_w), lr.h};
            const alg_color bandc = lt ? alg_color{99, 82, 220, 16} : alg_color{156, 143, 250, 22};
            alg_canvas_fill_rect(cv, &band, bandc);
        }

        for (size_t ci = 0; ci < lr.cells.size() && ci < row.cells.size(); ++ci) {
            const HintCell& cell = row.cells[ci];
            const auto& lc = lr.cells[ci];
            const alg_rect cr{b.x + lc.x, ry, lc.w, lr.h};
            if (st.sel_seg == lr.seg && st.sel_row == lr.row && st.sel_col == static_cast<int>(ci)) {
                const alg_color sel = lt ? alg_color{99, 82, 220, 34} : alg_color{156, 143, 250, 48};
                alg_canvas_fill_rect(cv, &cr, sel);
            }
            int32_t role = cell.role;
            if (role < 0) role = row.role;
            if (role < 0 && lc.col < static_cast<int>(sg.col_roles.size()))
                role = sg.col_roles[static_cast<size_t>(lc.col)];
            if (role < 0 || role >= core::kIdeHintRoleCount) role = kHintRoleText;
            const std::string& hex = g.hint_table_colors[static_cast<size_t>(role)];
            alg_color ink = ht_hex_color(hex, alg_color{154, 164, 178, 255});
            if (lt) ink = ht_light_theme_ink(ink);
            if (row.kind == 1 && cell.role < 0) {
                ink = lt ? alg_color{44, 95, 158, 255} : alg_color{110, 168, 250, 255};
            }
            if (!cell.text.empty()) {
                const alg_rect tr{cr.x + kHintCellPadX, cr.y + kHintCellPadY,
                                  std::max(8.0f, cr.w - 2.0f * kHintCellPadX),
                                  std::max(8.0f, cr.h - 2.0f * kHintCellPadY)};
                const int weight = (row.kind >= 1 && row.kind <= 3) ? (g.hint_table_font_bold ? 700 : 600) : 400;
                alg_canvas_draw_text_weighted(cv, self, cell.text.c_str(), &tr, ink,
                                              ALG_ALIGN_LEFT, ALG_VALIGN_TOP, weight);
            }
            ht_draw_cell_border(cv, cr, line_col, line_w, style);
        }
    }

    // 右侧可交互竖向滚动条
    const HintScrollGeo sg = ht_scroll_geo(st, b);
    if (sg.visible) {
        const alg_rect track{b.x + b.w - kHintScrollTrackW, b.y, kHintScrollTrackW, b.h};
        const alg_color track_c = lt ? alg_color{0, 0, 0, 10} : alg_color{255, 255, 255, 10};
        alg_canvas_fill_rect(cv, &track, track_c);
        const bool active = st.sb_dragging || st.sb_hover;
        const float thumb_w = active ? 7.0f : 5.0f;
        const float thumb_x = b.x + b.w - kHintScrollTrackW + (kHintScrollTrackW - thumb_w) * 0.5f;
        const alg_rect thumb{thumb_x, b.y + sg.thumb_y, thumb_w, sg.thumb_h};
        const alg_color tc = st.sb_dragging
            ? (lt ? alg_color{90, 96, 118, 225} : alg_color{180, 186, 208, 220})
            : (st.sb_hover
                ? (lt ? alg_color{105, 110, 132, 195} : alg_color{166, 172, 194, 185})
                : (lt ? alg_color{120, 120, 140, 140} : alg_color{150, 155, 175, 130}));
        alg_canvas_fill_round_rect(cv, &thumb, thumb_w * 0.5f, tc);
    }

    alg_canvas_pop_clip(cv);
}

bool ht_hit_cell(const HintTableState& st, const alg_rect&, float lx, float ly,
                 int* out_row, int* out_cell) {
    const float cy = ly + st.scroll;
    for (int i = 0; i < static_cast<int>(st.rows.size()); ++i) {
        const auto& lr = st.rows[static_cast<size_t>(i)];
        if (cy < lr.y || cy >= lr.y + lr.h) continue;
        for (int c = 0; c < static_cast<int>(lr.cells.size()); ++c) {
            const auto& lc = lr.cells[static_cast<size_t>(c)];
            if (lx >= lc.x && lx <= lc.x + lc.w) {
                *out_row = i;
                *out_cell = c;
                return true;
            }
        }
    }
    return false;
}

bool qi_check(const std::string& h) {
    return h=="公开" || h=="可空" || h=="数组" || h=="参考" || h=="静态" || h=="传址";
}

bool qi_note(const std::string& h) {
    return h=="备注" || h=="注释" || h=="说明";
}

alg_size measure_quick_info(IdeApp& app, alg_widget w, HintTableState& st, float maxw, float maxh) {
    if (!st.attribute_grid) return measure_classic_info(app,w,st,maxw,maxh);
    const auto& src=st.doc.segs.front().rows;
    st.rows.clear();
    const auto measure=[&](const std::string& s,float max=65536.f){return alg_window_measure_text(app.window,w,s.c_str(),max);};
    const float line=std::ceil(measure("国Ag").h), step=std::max(16.f,line+1), pad=5, margin=5;
    struct Band { std::vector<float> widths; int attr=-1, note=-1; float prefix=0; };
    std::vector<Band> bands(src.size());
    std::vector<int> head(src.size());
    float prefix=0,ak=0,av=0,note=0,other=0;
    int group=0;
    for (size_t i=0;i<src.size();++i) {
        const auto& r=src[i];
        if (r.kind==1 || r.kind>=5) group=static_cast<int>(i);
        head[i]=group;
        auto& m=bands[group];
        const auto& h=src[group].cells;
        if (r.kind==5) {other=std::max(other,measure(r.cells[0].text).w+2*pad);continue;}
        m.widths.resize(h.size());
        for (size_t j=0;j<r.cells.size();++j) {
            const auto& label=h[j].text;
            if (label=="属性名" && j+1<h.size() && h[j+1].text=="属性值") m.attr=static_cast<int>(j);
            if (qi_note(label) && j+1==h.size()) m.note=static_cast<int>(j);
            const auto& text=r.cells[j].text;
            if (!text.empty()) m.widths[j]=std::max(m.widths[j],std::ceil(measure(text).w*(j==0?1.09f:1.f))+(qi_check(label)?8.f:2*pad)+3.f);
        }
    }
    for (auto& m:bands) {
        for (int j=0;j<static_cast<int>(m.widths.size());++j) {
            const float size=m.widths[j];
            if (j==m.note) note=std::max(note,size);
            else if (j==m.attr) ak=std::max(ak,size);
            else if (m.attr>=0 && j==m.attr+1) av=std::max(av,size);
            else m.prefix+=size;
        }
        prefix=std::max(prefix,m.prefix);
    }
    const float fixed=prefix+ak+av;
    const float cap=maxw-2*margin;
    const float width=std::ceil(std::max({other,fixed+std::min(note,std::max(64.f,cap-fixed)),130.f}));
    for(auto& m:bands) {
        if(m.widths.empty()) continue;
        if(m.attr>=0){m.widths[m.attr]=ak;m.widths[m.attr+1]=av;}
        const float left=m.attr>=0 ? prefix : fixed;
        m.widths[0]+=left-m.prefix;
        if(m.note>=0) m.widths[m.note]=width-fixed;
        else m.widths.back()+=width-fixed;
    }
    float y=4,block=0;
    for (size_t i=0;i<src.size();++i) {
        const auto& r=src[i]; const auto& m=bands[head[i]];
        HintTableState::LaidRow lr; lr.seg=head[i]; lr.row=static_cast<int>(i); lr.y=y;
        if (r.kind==5) {lr.h=line+6;lr.cells.push_back({0,1,margin,width});}
        else {
            size_t end=i+1;
            if (r.kind==2) {
                const auto next=std::find_if(src.begin()+end,src.end(),[](const auto& row){return row.kind!=3;});
                end=static_cast<size_t>(next-src.begin());
            }
            const float stack=step*static_cast<float>(end-i);
            lr.h=r.kind==1 ? line+5 : stack+4;
            if (r.kind==3) {lr.h=step;lr.y=block;block+=step;}
            else {
                if (m.note>=0 && r.kind!=1 && !r.cells[m.note].text.empty())
                    lr.h=std::max(lr.h,std::ceil(measure(r.cells[m.note].text,m.widths[m.note]-2*pad).h)+4);
                block=y+(lr.h-stack)*.5f+step;
            }
            float x=margin;
            for(int j=0;j<static_cast<int>(m.widths.size());++j) {
                if(r.kind!=3 || j==m.attr || (m.attr>=0 && j==m.attr+1)) lr.cells.push_back({j,1,x,m.widths[j]});
                x+=m.widths[j];
            }
        }
        if (r.kind!=3) y+=lr.h;
        st.rows.push_back(std::move(lr));
    }
    st.content_h=y; st.laid_out=true;
    return {width+2*margin,std::min(maxh,y)};
}

void paint_quick_info(alg_canvas* cv, alg_widget w, const HintTableState& st, alg_rect b, bool light) {
    if (!st.attribute_grid) { paint_classic_info(cv,w,st,b,light); return; }
    const alg_color bg=light?kLightTipBg:alg_color{35,37,42,255};
    const alg_color ink=light?kLightTipText:alg_color{232,234,238,255};
    const alg_color text=light?alg_color{51,57,65,255}:alg_color{217,220,226,255};
    const alg_color muted=light?kLightTipSecondary:alg_color{179,186,197,255};
    const alg_color index=light?alg_color{217,229,245,255}:alg_color{40,42,48,255};
    const alg_color title=light?alg_color{202,218,238,255}:alg_color{48,51,58,255};
    const alg_color rule=light?alg_color{190,205,224,255}:alg_color{52,55,62,255};
    const alg_color minor=light?alg_color{202,215,232,255}:alg_color{48,51,58,255};
    const alg_color major=light?alg_color{164,185,211,255}:alg_color{68,72,80,255};
    alg_canvas_fill_round_rect(cv,&b,6.f,bg);
    alg_canvas_stroke_round_rect(cv,&b,6.f,light?kLightTipOutline:major,1.f);
    alg_canvas_push_clip_rect(cv,&b);
    auto fill=[&](float x,float y,float width,float height,alg_color col){const alg_rect box{b.x+x,b.y+y,width,height};alg_canvas_fill_rect(cv,&box,col);};
    const auto& src=st.doc.segs.front().rows;
    for (const auto& lr:st.rows) {
        const auto& r=src[lr.row];const auto& h=src[lr.seg].cells;
        const bool header=r.kind==1,footer=r.kind==5,cont=r.kind==3;
        const auto* next=static_cast<size_t>(lr.row+1)<st.rows.size()?&st.rows[lr.row+1]:nullptr;
        const bool more=next && src[next->row].kind==3;
        if (!footer && !cont && !lr.cells.empty()) fill(5,lr.y,lr.cells.front().w,lr.h,header?title:index);
        if (cont && lr.cells.size()==2) fill(lr.cells.front().x+9,lr.y,lr.cells.front().w+lr.cells.back().w-18,.7f,rule);
        else if(lr.row>0 && !cont) fill(5,lr.y,b.w-10,1,header||src[lr.row-1].kind==1?major:rule);
        for (const auto& cell:lr.cells) {
            const int j=cell.col; const auto& label=h[j].text;
            if (!cont && j>0) fill(cell.x,lr.y+4,1,lr.h-8,minor);
            const auto& value=r.cells[j].text;
            if (value.empty()) continue;
            const bool attr=label=="属性名" || label=="属性值";
            const bool check=qi_check(label);
            const float pad=check?3.f:5.f;
            const bool firstPart=attr && more && !cont;
            const float y=firstPart ? next->y-next->h : lr.y;
            const float height=firstPart ? next->h : lr.h;
            const alg_rect area{b.x+cell.x+pad,b.y+y,cell.w-2*pad,height};
            const bool name=j==0 && !footer;
            alg_canvas_draw_text_weighted(cv,w,value.c_str(),&area,name?ink:(footer||header||qi_note(label)?muted:text),
                footer?ALG_ALIGN_RIGHT:check?ALG_ALIGN_CENTER:ALG_ALIGN_LEFT,ALG_VALIGN_MIDDLE,name?600:400);
        }
    }
    alg_canvas_pop_clip(cv);
}

} // namespace easycore_ide::hint_detail
