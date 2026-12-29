#include "html.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>

#pragma comment(lib, "msimg32")

namespace iext5 {
namespace {

HFONT create_style_font(const TextStyle &s) {
    return CreateFontW(std::max(6, s.height), 0, 0, 0, s.weight, s.italic ? TRUE : FALSE,
                       s.underline ? TRUE : FALSE, s.strike ? TRUE : FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH,
                       s.face.empty() ? L"Verdana" : s.face.c_str());
}

SIZE natural_image_size(const Part &p, Icons &icons, Icons &pictures, std::wstring_view root, HBITMAP *out_bmp) {
    if (out_bmp)
        *out_bmp = nullptr;
    auto &images = p.icon ? icons : pictures;
    if (p.image >= 0) {
        if (!images.handle || p.image >= ImageList_GetImageCount(images.handle))
            return {};
        return images.size();
    }
    if (!p.image_path.empty()) {
        std::filesystem::path fpath(p.image_path);
        if (fpath.is_relative() && !root.empty())
            fpath = std::filesystem::path(root) / fpath;
        auto bmp = static_cast<HBITMAP>(
            LoadImageW(nullptr, fpath.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION));
        if (bmp) {
            BITMAP info{};
            GetObjectW(bmp, sizeof(info), &info);
            if (out_bmp)
                *out_bmp = bmp;
            else
                DeleteObject(bmp);
            return {info.bmWidth, info.bmHeight};
        }
    }
    return {};
}

SIZE resolved_image_size(const Part &p, SIZE nat) {
    if (nat.cx <= 0 || nat.cy <= 0)
        return {};
    LONG w = p.width > 0 ? p.width : (p.width < 0 ? std::max(1L, nat.cx * (-p.width) / 100) : nat.cx);
    LONG h = p.height > 0 ? p.height : (p.height < 0 ? std::max(1L, nat.cy * (-p.height) / 100) : nat.cy);
    return {w, h};
}

HBITMAP create_dib32(HDC dc, int w, int h, DWORD **bits_out) {
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits{};
    HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bits_out)
        *bits_out = static_cast<DWORD *>(bits);
    return bmp;
}

void draw_image_part(HDC dc, const Part &p, int x, int y, int dst_w, int dst_h, Icons &icons, Icons &pictures,
                     std::wstring_view root, bool hovered) {
    HBITMAP file_bmp{};
    SIZE nat = natural_image_size(p, icons, pictures, root, &file_bmp);
    if (nat.cx <= 0 || nat.cy <= 0)
        return;

    const ImageEffects fx = (hovered && p.has_hot_effects) ? p.hot_effects : p.effects;
    auto &images = p.icon ? icons : pictures;

    // 快速路径：无特效、无自定义透明色、无需缩放。
    if (!fx.any() && p.mask_color == CLR_NONE && dst_w == nat.cx && dst_h == nat.cy) {
        if (file_bmp) {
            HDC mem = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(mem, file_bmp);
            BitBlt(dc, x, y, dst_w, dst_h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteDC(mem);
            DeleteObject(file_bmp);
        } else {
            images.draw(dc, p.image, x, y);
        }
        return;
    }

    // 通用特效 / 透明色 / 缩放路径：分别绘制在黑底和白底 32 位 DIB 上恢复精确透明通道。
    DWORD *black_px{};
    DWORD *white_px{};
    HBITMAP black_bmp = create_dib32(dc, nat.cx, nat.cy, &black_px);
    HBITMAP white_bmp = create_dib32(dc, nat.cx, nat.cy, &white_px);
    if (!black_bmp || !white_bmp || !black_px || !white_px) {
        if (black_bmp)
            DeleteObject(black_bmp);
        if (white_bmp)
            DeleteObject(white_bmp);
        if (file_bmp)
            DeleteObject(file_bmp);
        return;
    }

    const size_t total = size_t(nat.cx) * size_t(nat.cy);
    std::fill_n(black_px, total, 0x00000000u);
    std::fill_n(white_px, total, 0x00FFFFFFu);

    HDC black_dc = CreateCompatibleDC(dc);
    HDC white_dc = CreateCompatibleDC(dc);
    HGDIOBJ old_b = SelectObject(black_dc, black_bmp);
    HGDIOBJ old_w = SelectObject(white_dc, white_bmp);

    if (file_bmp) {
        HDC src_dc = CreateCompatibleDC(dc);
        HGDIOBJ old_s = SelectObject(src_dc, file_bmp);
        BitBlt(black_dc, 0, 0, nat.cx, nat.cy, src_dc, 0, 0, SRCCOPY);
        BitBlt(white_dc, 0, 0, nat.cx, nat.cy, src_dc, 0, 0, SRCCOPY);
        SelectObject(src_dc, old_s);
        DeleteDC(src_dc);
    } else if (images.handle && p.image >= 0) {
        ImageList_DrawEx(images.handle, p.image, black_dc, 0, 0, nat.cx, nat.cy, CLR_NONE, CLR_NONE,
                         ILD_TRANSPARENT);
        ImageList_DrawEx(images.handle, p.image, white_dc, 0, 0, nat.cx, nat.cy, CLR_NONE, CLR_NONE,
                         ILD_TRANSPARENT);
    }

    const bool has_mask = p.mask_color != CLR_NONE;
    const int mr = GetRValue(p.mask_color), mg = GetGValue(p.mask_color), mb = GetBValue(p.mask_color);

    for (size_t i = 0; i < total; ++i) {
        DWORD cb = black_px[i];
        DWORD cw = white_px[i];
        int bb = int(cb & 0xFF), gb = int((cb >> 8) & 0xFF), rb = int((cb >> 16) & 0xFF);
        int bw = int(cw & 0xFF), gw = int((cw >> 8) & 0xFF), rw = int((cw >> 16) & 0xFF);
        int diff = ((rw - rb) + (gw - gb) + (bw - bb)) / 3;
        int alpha = std::clamp(255 - diff, 0, 255);
        int r = 0, g = 0, b = 0;
        if (alpha > 0) {
            r = std::min(255, rb * 255 / alpha);
            g = std::min(255, gb * 255 / alpha);
            b = std::min(255, bb * 255 / alpha);
            if (has_mask && r == mr && g == mg && b == mb)
                alpha = 0;
        }
        if (alpha > 0) {
            if (fx.grayscale) {
                int yv = (r * 30 + g * 59 + b * 11) / 100;
                r = g = b = yv;
            }
            if (fx.darken) {
                r = r * 165 / 255;
                g = g * 165 / 255;
                b = b * 165 / 255;
            }
            if (fx.lighten) {
                r = r + (255 - r) * 95 / 255;
                g = g + (255 - g) * 95 / 255;
                b = b + (255 - b) * 95 / 255;
            }
            int pr = (r * alpha + 127) / 255;
            int pg = (g * alpha + 127) / 255;
            int pb = (b * alpha + 127) / 255;
            black_px[i] = (DWORD(alpha) << 24) | (DWORD(pr) << 16) | (DWORD(pg) << 8) | DWORD(pb);
            if (fx.shadow) {
                int sa = (alpha * 110) / 255;
                white_px[i] = DWORD(sa) << 24; // premultiplied black shadow
            }
        } else {
            black_px[i] = 0;
            white_px[i] = 0;
        }
    }

    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (fx.shadow) {
        AlphaBlend(dc, x + 2, y + 2, dst_w, dst_h, white_dc, 0, 0, nat.cx, nat.cy, bf);
        AlphaBlend(dc, x - 1, y - 1, dst_w, dst_h, black_dc, 0, 0, nat.cx, nat.cy, bf);
    } else {
        AlphaBlend(dc, x, y, dst_w, dst_h, black_dc, 0, 0, nat.cx, nat.cy, bf);
    }

    SelectObject(black_dc, old_b);
    SelectObject(white_dc, old_w);
    DeleteDC(black_dc);
    DeleteDC(white_dc);
    DeleteObject(black_bmp);
    DeleteObject(white_bmp);
    if (file_bmp)
        DeleteObject(file_bmp);
}

struct LayoutBlock;
struct LayoutTable;

struct LayoutItem {
    enum class Kind { Text, Image, Table };
    Kind kind{Kind::Text};
    LONG x{};
    LONG w{};
    LONG h{};
    LONG ascent{};
    const Part *part{};
    std::wstring text;
    std::shared_ptr<LayoutTable> table;
};

struct LayoutLine {
    LONG y{};
    LONG width{};
    LONG height{};
    LONG max_ascent{};
    HAlign align{HAlign::Left};
    bool is_hr{};
    const Part *hr_part{};
    std::vector<LayoutItem> items;
};

struct LayoutBlock {
    std::vector<LayoutLine> lines;
    SIZE total_size{};
};

struct PlacedCell {
    const TableCell *cell{};
    int row{};
    int col{};
    int colspan{1};
    int rowspan{1};
    COLORREF bg_color{CLR_NONE};
    COLORREF border_color{CLR_NONE};
    int border{};
    int padding{};
    HAlign align{HAlign::Left};
    VAlign valign{VAlign::Middle};
    std::shared_ptr<LayoutBlock> layout;
};

struct LayoutTable {
    const Table *table{};
    std::vector<LONG> col_widths;
    std::vector<LONG> row_heights;
    std::vector<PlacedCell> cells;
    SIZE total_size{};
};

LayoutBlock layout_block(HDC dc, const Document &doc, LONG max_width, Icons &icons, Icons &pictures,
                         std::wstring_view root, int hover_link);

std::shared_ptr<LayoutTable> layout_table(HDC dc, const Table &tbl, LONG max_width, Icons &icons,
                                          Icons &pictures, std::wstring_view root, int hover_link) {
    auto lt = std::make_shared<LayoutTable>();
    lt->table = &tbl;
    if (tbl.rows.empty())
        return lt;

    // 1. 构建带 rowspan/colspan 占位的网格映射。
    std::vector<std::vector<bool>> occupied;
    int num_rows = int(tbl.rows.size());
    int num_cols = 0;

    for (int r = 0; r < num_rows; ++r) {
        if (int(occupied.size()) <= r)
            occupied.resize(r + 1);
        int c = 0;
        const auto &row = tbl.rows[r];
        for (const auto &cell : row.cells) {
            while (c < int(occupied[r].size()) && occupied[r][c])
                ++c;
            int cs = std::max(1, cell.colspan);
            int rs = std::max(1, cell.rowspan);
            num_cols = std::max(num_cols, c + cs);
            for (int rr = r; rr < r + rs; ++rr) {
                if (int(occupied.size()) <= rr)
                    occupied.resize(rr + 1);
                if (int(occupied[rr].size()) < c + cs)
                    occupied[rr].resize(c + cs, false);
                for (int cc = c; cc < c + cs; ++cc)
                    occupied[rr][cc] = true;
            }
            PlacedCell pc;
            pc.cell = &cell;
            pc.row = r;
            pc.col = c;
            pc.colspan = cs;
            pc.rowspan = rs;
            pc.bg_color = cell.bg_color != CLR_NONE
                              ? cell.bg_color
                              : (row.bg_color != CLR_NONE ? row.bg_color : tbl.bg_color);
            pc.border = cell.border >= 0 ? cell.border : tbl.border;
            pc.border_color = cell.border_color != CLR_NONE
                                  ? cell.border_color
                                  : (row.border_color != CLR_NONE ? row.border_color : tbl.border_color);
            pc.padding = cell.padding >= 0 ? cell.padding : tbl.cellpadding;
            pc.align = cell.align.value_or(row.align.value_or(HAlign::Left));
            pc.valign = cell.valign.value_or(row.valign.value_or(tbl.valign));
            lt->cells.push_back(std::move(pc));
            c += cs;
        }
    }
    num_rows = std::max(num_rows, int(occupied.size()));
    if (num_cols <= 0)
        return lt;

    lt->col_widths.assign(num_cols, 0);
    lt->row_heights.assign(num_rows, 0);

    const LONG border = tbl.border;
    const LONG spacing = tbl.cellspacing;
    const LONG inner_gap = (spacing > 0) ? spacing : (border > 0 ? 1 : 0);

    // 2. 测量每个单元格的自然尺寸。
    const LONG cell_measure_max = std::max(40L, max_width - 2 * border - 2 * spacing);
    for (auto &pc : lt->cells) {
        LONG avail = cell_measure_max;
        if (pc.cell->width > 0)
            avail = std::max(10L, LONG(pc.cell->width) - 2 * pc.padding);
        pc.layout = std::make_shared<LayoutBlock>(
            layout_block(dc, pc.cell->content, avail, icons, pictures, root, hover_link));
        LONG need_w = pc.layout->total_size.cx + 2 * pc.padding;
        if (pc.cell->width > 0)
            need_w = std::max(need_w, LONG(pc.cell->width));
        if (pc.colspan == 1)
            lt->col_widths[pc.col] = std::max(lt->col_widths[pc.col], need_w);
    }

    // 3. 分配跨列（colspan > 1）单元格所需额外宽度。
    for (auto &pc : lt->cells) {
        if (pc.colspan <= 1)
            continue;
        LONG need_w = pc.layout->total_size.cx + 2 * pc.padding;
        if (pc.cell->width > 0)
            need_w = std::max(need_w, LONG(pc.cell->width));
        LONG span_w = 0;
        for (int c = pc.col; c < pc.col + pc.colspan; ++c)
            span_w += lt->col_widths[c];
        span_w += inner_gap * (pc.colspan - 1);
        if (need_w > span_w) {
            LONG extra = need_w - span_w;
            LONG per = extra / pc.colspan;
            LONG rem = extra % pc.colspan;
            for (int c = pc.col; c < pc.col + pc.colspan; ++c)
                lt->col_widths[c] += per + ((c - pc.col) < rem ? 1 : 0);
        }
    }

    // 处理显式 table width。
    LONG desired_table_w = 0;
    if (tbl.width > 0)
        desired_table_w = tbl.width;
    else if (tbl.width < 0)
        desired_table_w = max_width * (-tbl.width) / 100;

    auto calc_total_w = [&] {
        LONG sum = 2 * border + 2 * spacing;
        for (auto w : lt->col_widths)
            sum += w;
        if (num_cols > 1)
            sum += inner_gap * (num_cols - 1);
        return sum;
    };

    LONG cur_total_w = calc_total_w();
    if (desired_table_w > cur_total_w) {
        LONG extra = desired_table_w - cur_total_w;
        LONG per = extra / num_cols;
        LONG rem = extra % num_cols;
        for (int c = 0; c < num_cols; ++c)
            lt->col_widths[c] += per + (c < rem ? 1 : 0);
    } else if (cur_total_w > max_width && max_width > 40) {
        // 如果超出容器上限，按比例收缩列宽。
        LONG chrome = 2 * border + 2 * spacing + (num_cols > 1 ? inner_gap * (num_cols - 1) : 0);
        LONG avail_cols = std::max(LONG(num_cols * 12), max_width - chrome);
        LONG cur_cols = std::max(1L, cur_total_w - chrome);
        for (int c = 0; c < num_cols; ++c)
            lt->col_widths[c] = std::max(12L, lt->col_widths[c] * avail_cols / cur_cols);
    }

    // 4. 在最终列宽下重新计算单元格高度与行高。
    for (auto &pc : lt->cells) {
        LONG span_w = 0;
        for (int c = pc.col; c < pc.col + pc.colspan; ++c)
            span_w += lt->col_widths[c];
        span_w += inner_gap * (pc.colspan - 1);
        LONG inner_w = std::max(1L, span_w - 2 * pc.padding);
        if (pc.layout->total_size.cx > inner_w) {
            pc.layout = std::make_shared<LayoutBlock>(
                layout_block(dc, pc.cell->content, inner_w, icons, pictures, root, hover_link));
        }
        LONG need_h = std::max(pc.layout->total_size.cy + 2 * pc.padding, LONG(pc.cell->height));
        if (pc.rowspan == 1)
            lt->row_heights[pc.row] = std::max(lt->row_heights[pc.row], need_h);
    }
    for (auto &pc : lt->cells) {
        if (pc.rowspan <= 1)
            continue;
        LONG need_h = std::max(pc.layout->total_size.cy + 2 * pc.padding, LONG(pc.cell->height));
        LONG span_h = 0;
        for (int r = pc.row; r < pc.row + pc.rowspan; ++r)
            span_h += lt->row_heights[r];
        span_h += inner_gap * (pc.rowspan - 1);
        if (need_h > span_h) {
            LONG extra = need_h - span_h;
            LONG per = extra / pc.rowspan;
            LONG rem = extra % pc.rowspan;
            for (int r = pc.row; r < pc.row + pc.rowspan; ++r)
                lt->row_heights[r] += per + ((r - pc.row) < rem ? 1 : 0);
        }
    }

    LONG total_w = calc_total_w();
    LONG total_h = 2 * border + 2 * spacing;
    for (auto h : lt->row_heights)
        total_h += h;
    if (num_rows > 1)
        total_h += inner_gap * (num_rows - 1);
    lt->total_size = {total_w, total_h};
    return lt;
}

LayoutBlock layout_block(HDC dc, const Document &doc, LONG max_width, Icons &icons, Icons &pictures,
                         std::wstring_view root, int hover_link) {
    LayoutBlock block;
    max_width = std::max(1L, max_width);
    LONG y = 0;
    LONG max_x = 0;
    LONG x = 0;
    LayoutLine cur;
    bool has_content = false;
    bool just_emitted_hr = false;
    const LONG empty_line_h = std::max(LONG(doc.default_line_height), 12L);

    auto commit_line = [&] {
        cur.y = y;
        cur.width = x;
        cur.height = std::max(cur.height, empty_line_h);
        max_x = std::max(max_x, cur.width);
        y += cur.height;
        block.lines.push_back(std::move(cur));
        cur = {};
        x = 0;
        has_content = false;
    };

    for (const auto &p : doc.parts) {
        if (p.kind == Part::Kind::LineBreak) {
            for (int k = 0; k < p.repeat; ++k) {
                if (just_emitted_hr) {
                    // <hr> 后紧跟的单个 <br> 仅用于结束水平线所在行，不产生多余大空行。
                    just_emitted_hr = false;
                } else if (has_content) {
                    commit_line();
                } else {
                    LayoutLine blank;
                    blank.y = y;
                    blank.height = std::max(LONG(p.style.height), empty_line_h);
                    y += blank.height;
                    block.lines.push_back(std::move(blank));
                }
            }
            continue;
        }

        if (p.kind == Part::Kind::Hr) {
            if (has_content)
                commit_line();
            LayoutLine hrl;
            hrl.y = y;
            hrl.height = std::max(LONG(p.hr_size) + 6, 7L);
            hrl.align = p.style.align;
            hrl.is_hr = true;
            hrl.hr_part = &p;
            if (p.hr_width > 0) {
                hrl.width = std::min(LONG(p.hr_width), max_width);
                max_x = std::max(max_x, hrl.width);
            }
            y += hrl.height;
            block.lines.push_back(std::move(hrl));
            just_emitted_hr = true;
            continue;
        }

        just_emitted_hr = false;

        if (p.kind == Part::Kind::Tab) {
            constexpr LONG tab_stop = 32;
            for (int k = 0; k < p.repeat; ++k) {
                LONG next = ((x / tab_stop) + 1) * tab_stop;
                if (next - x < 8)
                    next += tab_stop;
                x = std::min(next, max_width);
            }
            if (!has_content) {
                cur.align = p.style.align;
                has_content = true;
            }
            continue;
        }

        if (p.kind == Part::Kind::Table && p.table) {
            if (has_content)
                commit_line();
            auto lt = layout_table(dc, *p.table, max_width, icons, pictures, root, hover_link);
            if (lt->total_size.cx > 0 || lt->total_size.cy > 0) {
                LayoutLine tl;
                tl.y = y;
                tl.width = lt->total_size.cx;
                tl.height = lt->total_size.cy;
                tl.max_ascent = lt->total_size.cy;
                tl.align = p.table->align;
                LayoutItem item;
                item.kind = LayoutItem::Kind::Table;
                item.x = 0;
                item.w = lt->total_size.cx;
                item.h = lt->total_size.cy;
                item.ascent = lt->total_size.cy;
                item.part = &p;
                item.table = std::move(lt);
                tl.items.push_back(std::move(item));
                max_x = std::max(max_x, tl.width);
                y += tl.height;
                block.lines.push_back(std::move(tl));
            }
            continue;
        }

        if (p.kind == Part::Kind::Image) {
            SIZE nat = natural_image_size(p, icons, pictures, root, nullptr);
            SIZE sz = resolved_image_size(p, nat);
            if (sz.cx <= 0 || sz.cy <= 0)
                continue;
            if (has_content && x + sz.cx > max_width)
                commit_line();
            if (!has_content) {
                cur.align = p.style.align;
                has_content = true;
            }
            LayoutItem item;
            item.kind = LayoutItem::Kind::Image;
            item.x = x;
            item.w = sz.cx;
            item.h = sz.cy;
            item.ascent = sz.cy;
            item.part = &p;
            cur.items.push_back(std::move(item));
            x += sz.cx;
            cur.height = std::max(cur.height, sz.cy);
            cur.max_ascent = std::max(cur.max_ascent, sz.cy);
            continue;
        }

        if (p.kind == Part::Kind::Text && !p.text.empty()) {
            HFONT font = create_style_font(p.style);
            HGDIOBJ old = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
            TEXTMETRICW tm{};
            GetTextMetricsW(dc, &tm);
            const LONG ascent = tm.tmAscent > 0 ? tm.tmAscent : p.style.height;

            size_t pos = 0;
            while (pos < p.text.size()) {
                LONG limit = std::max(1L, max_width - x);
                int fit{};
                SIZE measure{};
                GetTextExtentExPointW(dc, p.text.data() + pos, int(p.text.size() - pos), limit, &fit, nullptr,
                                      &measure);
                if (!fit && has_content) {
                    commit_line();
                    continue;
                }
                fit = std::max(fit, 1);
                if (pos + size_t(fit) < p.text.size()) {
                    auto space = p.text.rfind(L' ', pos + size_t(fit) - 1);
                    if (space != p.text.npos && space > pos)
                        fit = int(space - pos) + 1;
                }
                GetTextExtentPoint32W(dc, p.text.data() + pos, fit, &measure);
                if (!has_content) {
                    cur.align = p.style.align;
                    has_content = true;
                }
                LayoutItem item;
                item.kind = LayoutItem::Kind::Text;
                item.x = x;
                item.w = measure.cx;
                item.h = std::max(measure.cy, LONG(tm.tmHeight));
                item.ascent = ascent;
                item.part = &p;
                item.text = p.text.substr(pos, size_t(fit));
                cur.height = std::max(cur.height, item.h);
                cur.max_ascent = std::max(cur.max_ascent, item.ascent);
                cur.items.push_back(std::move(item));
                x += measure.cx;
                pos += size_t(fit);
                if (pos < p.text.size())
                    commit_line();
            }
            SelectObject(dc, old);
            if (font)
                DeleteObject(font);
        }
    }

    if (has_content)
        commit_line();

    block.total_size = {max_x, y};
    return block;
}

void paint_block(HDC dc, const LayoutBlock &block, POINT origin, LONG avail_w, Icons &icons, Icons &pictures,
                 std::wstring_view root, int hover_link, bool paint, std::vector<HitRegion> &hits);

void paint_table(HDC dc, const LayoutTable &lt, POINT origin, Icons &icons, Icons &pictures,
                 std::wstring_view root, int hover_link, bool paint, std::vector<HitRegion> &hits) {
    if (!lt.table || lt.col_widths.empty() || lt.row_heights.empty())
        return;
    const auto &tbl = *lt.table;
    const LONG border = tbl.border;
    const LONG spacing = tbl.cellspacing;
    const LONG inner_gap = (spacing > 0) ? spacing : (border > 0 ? 1 : 0);

    // 预计算每列 X 和每行 Y 起点。
    std::vector<LONG> col_x(lt.col_widths.size());
    LONG cx = origin.x + border + spacing;
    for (size_t c = 0; c < lt.col_widths.size(); ++c) {
        col_x[c] = cx;
        cx += lt.col_widths[c] + inner_gap;
    }
    std::vector<LONG> row_y(lt.row_heights.size());
    LONG ry = origin.y + border + spacing;
    for (size_t r = 0; r < lt.row_heights.size(); ++r) {
        row_y[r] = ry;
        ry += lt.row_heights[r] + inner_gap;
    }

    RECT outer{origin.x, origin.y, origin.x + lt.total_size.cx, origin.y + lt.total_size.cy};
    if (paint) {
        if (tbl.bg_color != CLR_NONE) {
            SetDCBrushColor(dc, tbl.bg_color);
            FillRect(dc, &outer, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        if (border > 0) {
            SetDCBrushColor(dc, tbl.border_color);
            for (LONG i = 0; i < border; ++i) {
                RECT br{outer.left + i, outer.top + i, outer.right - i, outer.bottom - i};
                FrameRect(dc, &br, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }
        }
    }

    for (const auto &pc : lt.cells) {
        LONG left = col_x[pc.col];
        LONG top = row_y[pc.row];
        LONG cw = 0;
        for (int c = pc.col; c < pc.col + pc.colspan; ++c)
            cw += lt.col_widths[c];
        cw += inner_gap * (pc.colspan - 1);
        LONG ch = 0;
        for (int r = pc.row; r < pc.row + pc.rowspan; ++r)
            ch += lt.row_heights[r];
        ch += inner_gap * (pc.rowspan - 1);

        RECT cell_rc{left, top, left + cw, top + ch};
        if (paint) {
            if (pc.bg_color != CLR_NONE) {
                SetDCBrushColor(dc, pc.bg_color);
                FillRect(dc, &cell_rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }
            if (pc.border > 0) {
                // 当 cellspacing==0 时，单元格边框外扩 1px 与相邻格/外框无缝拼成单线网格。
                RECT brc = (spacing == 0) ? RECT{cell_rc.left - 1, cell_rc.top - 1, cell_rc.right + 1, cell_rc.bottom + 1}
                                          : cell_rc;
                SetDCBrushColor(dc, pc.border_color);
                FrameRect(dc, &brc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }
        }

        if (pc.layout) {
            LONG inner_w = std::max(1L, cw - 2 * pc.padding);
            LONG inner_h = std::max(0L, ch - 2 * pc.padding);
            LONG content_y = top + pc.padding;
            if (pc.valign == VAlign::Middle)
                content_y += std::max(0L, (inner_h - pc.layout->total_size.cy) / 2);
            else if (pc.valign == VAlign::Bottom)
                content_y += std::max(0L, inner_h - pc.layout->total_size.cy);
            paint_block(dc, *pc.layout, {left + pc.padding, content_y}, inner_w, icons, pictures, root,
                        hover_link, paint, hits);
        }
    }
}

void paint_block(HDC dc, const LayoutBlock &block, POINT origin, LONG avail_w, Icons &icons, Icons &pictures,
                 std::wstring_view root, int hover_link, bool paint, std::vector<HitRegion> &hits) {
    SetBkMode(dc, TRANSPARENT);
    const LONG doc_w = block.total_size.cx > 0 ? std::min(block.total_size.cx, avail_w) : avail_w;

    for (const auto &line : block.lines) {
        if (line.is_hr && line.hr_part) {
            if (paint) {
                const auto &p = *line.hr_part;
                LONG rw = p.hr_width > 0 ? std::min(LONG(p.hr_width), avail_w)
                                         : std::clamp(doc_w * (-p.hr_width) / 100, 1L, avail_w);
                LONG rx = origin.x;
                if (line.align == HAlign::Center)
                    rx += std::max(0L, (avail_w - rw) / 2);
                else if (line.align == HAlign::Right)
                    rx += std::max(0L, avail_w - rw);
                LONG ry = origin.y + line.y + std::max(0L, (line.height - p.hr_size) / 2);
                RECT hr_rc{rx, ry, rx + rw, ry + p.hr_size};
                SetDCBrushColor(dc, p.hr_color);
                FillRect(dc, &hr_rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }
            continue;
        }

        LONG line_x = origin.x;
        if (line.align == HAlign::Center)
            line_x += std::max(0L, (avail_w - line.width) / 2);
        else if (line.align == HAlign::Right)
            line_x += std::max(0L, avail_w - line.width);

        for (const auto &item : line.items) {
            LONG ix = line_x + item.x;
            LONG iy = origin.y + line.y;
            if (item.part) {
                switch (item.part->style.valign) {
                case VAlign::Top:
                case VAlign::Sup:
                    iy = origin.y + line.y;
                    break;
                case VAlign::Middle:
                    iy = origin.y + line.y + std::max(0L, (line.height - item.h) / 2);
                    break;
                case VAlign::Bottom:
                case VAlign::Sub:
                    iy = origin.y + line.y + std::max(0L, line.height - item.h);
                    break;
                case VAlign::Baseline:
                default:
                    iy = origin.y + line.y + std::max(0L, line.max_ascent - item.ascent);
                    break;
                }
            }

            if (item.kind == LayoutItem::Kind::Table && item.table) {
                paint_table(dc, *item.table, {ix, iy}, icons, pictures, root, hover_link, paint, hits);
                continue;
            }

            if (item.part && item.part->link_id > 0)
                hits.push_back(HitRegion{item.part->link_id, {ix, iy, ix + item.w, iy + item.h}});

            if (!paint || !item.part)
                continue;

            const bool hovered = item.part->link_id > 0 && item.part->link_id == hover_link;

            if (item.kind == LayoutItem::Kind::Image) {
                draw_image_part(dc, *item.part, int(ix), int(iy), int(item.w), int(item.h), icons, pictures, root,
                                hovered);
                continue;
            }

            if (item.kind == LayoutItem::Kind::Text) {
                const TextStyle &st = (hovered && item.part->has_hover_style) ? item.part->hover_style : item.part->style;
                if (st.bg_color != CLR_NONE) {
                    RECT bgr{ix, iy, ix + item.w, iy + item.h};
                    SetDCBrushColor(dc, st.bg_color);
                    FillRect(dc, &bgr, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                }
                HFONT font = create_style_font(st);
                HGDIOBJ old = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
                SetTextColor(dc, st.color);
                TextOutW(dc, int(ix), int(iy), item.text.data(), int(item.text.size()));
                if (st.overline) {
                    HPEN pen = CreatePen(PS_SOLID, 1, st.color);
                    HGDIOBJ old_p = SelectObject(dc, pen);
                    MoveToEx(dc, int(ix), int(iy), nullptr);
                    LineTo(dc, int(ix + item.w), int(iy));
                    SelectObject(dc, old_p);
                    DeleteObject(pen);
                }
                SelectObject(dc, old);
                if (font)
                    DeleteObject(font);
            }
        }
    }
}

} // namespace

SIZE Document::render(HDC dc, RECT area, Icons &icons, Icons &pictures, std::wstring_view root, bool paint,
                      int hover_link) {
    hit_regions.clear();
    LONG avail_w = std::max(1L, area.right - area.left);
    auto block = layout_block(dc, *this, avail_w, icons, pictures, root, hover_link);
    paint_block(dc, block, {area.left, area.top}, avail_w, icons, pictures, root, hover_link, paint, hit_regions);
    return block.total_size;
}

void paint_background(HDC dc, RECT r, int mode, int a, int b, int c, int granularity) {
    if (a == default_color)
        a = GetSysColor(COLOR_BTNFACE);
    if (b == default_color)
        b = GetSysColor(COLOR_INFOBK);
    if (c == default_color)
        c = RGB(255, 192, 192);

    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w <= 0 || h <= 0)
        return;

    if (mode <= 0) {
        SetDCBrushColor(dc, a);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return;
    }

    if (mode >= 1 && mode <= 6) {
        auto draw = [&](RECT rc, int first, int second, bool vertical) {
            auto vertex = [](LONG x, LONG y, COLORREF cl) {
                return TRIVERTEX{x,
                                 y,
                                 COLOR16(GetRValue(cl) << 8),
                                 COLOR16(GetGValue(cl) << 8),
                                 COLOR16(GetBValue(cl) << 8),
                                 0};
            };
            TRIVERTEX v[] = {vertex(rc.left, rc.top, first), vertex(rc.right, rc.bottom, second)};
            GRADIENT_RECT g{0, 1};
            GradientFill(dc, v, 2, &g, 1, vertical ? GRADIENT_FILL_RECT_V : GRADIENT_FILL_RECT_H);
        };
        bool vertical = (mode % 2 == 0);
        if (mode >= 3 && mode <= 6) {
            RECT r2 = r;
            if (vertical)
                r.bottom = r2.top = (r.top + r.bottom) / 2;
            else
                r.right = r2.left = (r.left + r.right) / 2;
            draw(r, a, b, vertical);
            draw(r2, b, mode >= 5 ? c : a, vertical);
        } else {
            draw(r, a, b, vertical);
        }
        return;
    }

    // 特殊背景效果 7..15：杂乱、特殊/水平/垂直阴影、水平/垂直/轻微/剧烈振荡、金属。
    DWORD *px{};
    HBITMAP dib = create_dib32(dc, w, h, &px);
    if (!dib || !px) {
        SetDCBrushColor(dc, a);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return;
    }
    const int base_r = GetRValue(a), base_g = GetGValue(a), base_b = GetBValue(a);
    const int gran = std::clamp(granularity, 1, 100);
    const double pi = 3.14159265358979323846;

    for (int y = 0; y < h; ++y) {
        const double ny = h > 1 ? double(y) / (h - 1) : 0.0;
        for (int x = 0; x < w; ++x) {
            const double nx = w > 1 ? double(x) / (w - 1) : 0.0;
            int delta = 0;
            switch (mode) {
            case 7: { // 杂乱 (noise)
                unsigned hash = unsigned(x * 374761393u + y * 668265263u);
                hash = (hash ^ (hash >> 13)) * 1274126177u;
                int v = int((hash >> 16) % (2 * gran + 1)) - gran;
                delta = v * 2;
                break;
            }
            case 8: // 特殊阴影 (diagshade)
                delta = int(((1.0 - (nx + ny) * 0.5) - 0.5) * gran * 4.0);
                break;
            case 9: // 水平阴影 (hshade)
                delta = int(((1.0 - nx) - 0.5) * gran * 4.0);
                break;
            case 10: // 垂直阴影 (vshade)
                delta = int(((1.0 - ny) - 0.5) * gran * 4.0);
                break;
            case 11: // 水平振荡 (hbump)
                delta = int(std::sin(nx * pi * 6.0) * gran * 2.5);
                break;
            case 12: // 垂直振荡 (vbump)
                delta = int(std::sin(ny * pi * 6.0) * gran * 2.5);
                break;
            case 13: // 轻微振荡 (softbump)
                delta = int((std::sin(nx * pi) * std::sin(ny * pi) - 0.5) * gran * 3.0);
                break;
            case 14: // 剧烈振荡 (hardbump)
                delta = int((std::sin(nx * pi * 2.0) * std::sin(ny * pi * 2.0)) * gran * 4.0);
                break;
            case 15: // 金属 (metal)
                delta = int((std::cos(ny * pi * 3.0) * 0.6 + std::sin((nx + ny) * pi * 2.0) * 0.4) * gran * 3.5);
                break;
            default:
                break;
            }
            int rr = std::clamp(base_r + delta, 0, 255);
            int gg = std::clamp(base_g + delta, 0, 255);
            int bb = std::clamp(base_b + delta, 0, 255);
            px[size_t(y) * size_t(w) + size_t(x)] = (DWORD(rr) << 16) | (DWORD(gg) << 8) | DWORD(bb);
        }
    }

    HDC mem = CreateCompatibleDC(dc);
    HGDIOBJ old = SelectObject(mem, dib);
    BitBlt(dc, r.left, r.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteDC(mem);
    DeleteObject(dib);
}

} // namespace iext5
