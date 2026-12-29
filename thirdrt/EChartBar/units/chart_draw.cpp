#include "chart.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace EChartBar {
namespace {
using P = Property;
constexpr COLORREF default_color = 0xff000000;
constexpr double pi = 3.14159265358979323846;

COLORREF resolve_color(COLORREF color, COLORREF fallback) {
    return color == default_color ? fallback : (color & 0x00ffffffu);
}

COLORREF mix_color(COLORREF color, int bias) {
    return RGB((GetRValue(color) + bias) / 2, (GetGValue(color) + bias) / 2,
               (GetBValue(color) + bias) / 2);
}

void setup_lometric_down(HDC dc, int origin_x, int origin_y) {
    SetMapMode(dc, MM_ANISOTROPIC);
    const int dpi_x = std::max(1, GetDeviceCaps(dc, LOGPIXELSX));
    const int dpi_y = std::max(1, GetDeviceCaps(dc, LOGPIXELSY));
    SetWindowExtEx(dc, 254, 254, nullptr);
    SetViewportExtEx(dc, dpi_x, dpi_y, nullptr);
    SetWindowOrgEx(dc, 0, 0, nullptr);
    SetViewportOrgEx(dc, origin_x, origin_y, nullptr);
}

SIZE dp_to_lp_size(HDC dc, LONG dx, LONG dy) {
    POINT pts[2] = {{0, 0}, {dx, dy}};
    DPtoLP(dc, pts, 2);
    return {pts[1].x - pts[0].x, pts[1].y - pts[0].y};
}

void segment(HDC dc, LONG x1, LONG y1, LONG x2, LONG y2) {
    MoveToEx(dc, x1, y1, nullptr);
    LineTo(dc, x2, y2);
}

SIZE text_extent(HDC dc, std::wstring_view text) {
    SIZE sz{};
    if (!text.empty())
        GetTextExtentPoint32W(dc, text.data(), static_cast<int>(text.size()), &sz);
    return sz;
}

void draw_text_at(HDC dc, LONG x, LONG y, std::wstring_view text) {
    if (!text.empty())
        TextOutW(dc, x, y, text.data(), static_cast<int>(text.size()));
}

std::wstring format_double(double value, int digits) {
    wchar_t buffer[64]{};
    swprintf_s(buffer, L"%.*f", std::clamp(digits, 0, 10), value);
    return buffer;
}

double nonnegative(double value) { return std::isfinite(value) ? std::max(0.0, value) : 0.0; }

struct ScopedPen {
    HDC dc{};
    HPEN handle{};
    HGDIOBJ old{};
    ScopedPen(HDC target, int style, int width, COLORREF color) : dc(target) {
        handle = CreatePen(style, width, color);
        if (handle)
            old = SelectObject(dc, handle);
    }
    ~ScopedPen() {
        if (old)
            SelectObject(dc, old);
        if (handle)
            DeleteObject(handle);
    }
};

struct ScopedBrush {
    HDC dc{};
    HBRUSH handle{};
    HGDIOBJ old{};
    ScopedBrush(HDC target, COLORREF color) : dc(target) {
        handle = CreateSolidBrush(color);
        if (handle)
            old = SelectObject(dc, handle);
    }
    ~ScopedBrush() {
        if (old)
            SelectObject(dc, old);
        if (handle)
            DeleteObject(handle);
    }
};

struct ScopedFont {
    HDC dc{};
    HFONT handle{};
    HGDIOBJ old{};
    ScopedFont(HDC target, const edk::bytes& font_data) : dc(target) {
        LOGFONTW lf{};
        if (font_data.size() == sizeof(LOGFONTA)) {
            LOGFONTA stored{};
            std::memcpy(&stored, font_data.data(), sizeof(stored));
            lf.lfHeight = stored.lfHeight;
            lf.lfWidth = stored.lfWidth;
            lf.lfEscapement = stored.lfEscapement;
            lf.lfOrientation = stored.lfOrientation;
            lf.lfWeight = stored.lfWeight;
            lf.lfItalic = stored.lfItalic;
            lf.lfUnderline = stored.lfUnderline;
            lf.lfStrikeOut = stored.lfStrikeOut;
            auto face = edk::os::to_wide({stored.lfFaceName, strnlen(stored.lfFaceName, LF_FACESIZE)});
            wcsncpy_s(lf.lfFaceName, face.c_str(), _TRUNCATE);
        } else {
            GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(lf), &lf);
        }

        int screen_dpi_x = 96;
        int screen_dpi_y = 96;
        if (HDC screen = GetDC(nullptr)) {
            screen_dpi_x = std::max(1, GetDeviceCaps(screen, LOGPIXELSX));
            screen_dpi_y = std::max(1, GetDeviceCaps(screen, LOGPIXELSY));
            ReleaseDC(nullptr, screen);
        }
        lf.lfWidth = MulDiv(lf.lfWidth, 254, screen_dpi_x);
        lf.lfHeight = MulDiv(lf.lfHeight, 254, screen_dpi_y);

        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfOutPrecision = OUT_DEFAULT_PRECIS;
        lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
        lf.lfQuality = PROOF_QUALITY;
        lf.lfPitchAndFamily = DEFAULT_PITCH;

        handle = CreateFontIndirectW(&lf);
        if (handle)
            old = SelectObject(dc, handle);
    }
    ~ScopedFont() {
        if (old)
            SelectObject(dc, old);
        if (handle)
            DeleteObject(handle);
    }
};

std::wstring format_pie_legend(const std::string& title, double value, double total, int digits) {
    const int d = std::clamp(digits, 0, 10);
    const double pct = total > 0.0 ? (value / total * 100.0) : 0.0;
    wchar_t num_buf[96]{};
    swprintf_s(num_buf, L"%.*f[%.*f%%]", d, value, d, pct);
    std::wstring result = edk::os::to_wide(title);
    result.push_back(L' ');
    result += num_buf;
    return result;
}

} // namespace

void Chart::render(HDC dc, RECT area, bool interactive, bool printing) {
    if (interactive)
        hit_areas.clear();
    const int dev_width = area.right - area.left;
    const int dev_height = area.bottom - area.top;
    if (!dc || dev_width <= 0 || dev_height <= 0)
        return;

    const int previous = SaveDC(dc);
    if (!previous)
        return;
    IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);
    setup_lometric_down(dc, area.left, area.top);

    const SIZE logical = dp_to_lp_size(dc, dev_width, dev_height);
    const LONG width = logical.cx;
    const LONG height = logical.cy;
    if (width <= 0 || height <= 0) {
        RestoreDC(dc, previous);
        return;
    }

    const COLORREF raw_ground = static_cast<COLORREF>(integer(P::Background));
    if (!printing || raw_ground != default_color) {
        const COLORREF ground = resolve_color(raw_ground, GetSysColor(COLOR_BTNFACE));
        ScopedPen pen(dc, PS_SOLID, 1, ground);
        ScopedBrush brush(dc, ground);
        Rectangle(dc, 0, 0, width, height);
    }

    if (background) {
        BITMAP info{};
        if (GetObjectW(background, sizeof(info), &info) && info.bmWidth > 0 && info.bmHeight > 0) {
            if (HDC source = CreateCompatibleDC(dc)) {
                HGDIOBJ old_bmp = SelectObject(source, background);
                SetBrushOrgEx(dc, 0, 0, nullptr);
                if (integer(P::Stretch)) {
                    SetStretchBltMode(dc, HALFTONE);
                    StretchBlt(dc, 0, 0, width, height, source, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
                } else {
                    const int saved_pic = SaveDC(dc);
                    SetMapMode(dc, MM_TEXT);
                    SetViewportOrgEx(dc, area.left, area.top, nullptr);
                    SetWindowOrgEx(dc, 0, 0, nullptr);
                    BitBlt(dc, 0, 0, std::min<int>(dev_width, info.bmWidth),
                           std::min<int>(dev_height, info.bmHeight), source, 0, 0, SRCCOPY);
                    RestoreDC(dc, saved_pic);
                }
                SelectObject(source, old_bmp);
                DeleteDC(source);
            }
        }
    }

    if (integer(P::Border)) {
        ScopedPen pen(dc, PS_SOLID, 1, resolve_color(integer(P::BorderColor), RGB(0, 0, 0)));
        HGDIOBJ old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, 0, 0, width, height);
        SelectObject(dc, old_brush);
    }

    SetBkMode(dc, TRANSPARENT);
    const LONG title_bottom = draw_title(dc, width);

    if (kind == Kind::Pie) {
        double total = 0.0;
        for (int n = 0; n < static_cast<int>(legends.size()); ++n)
            total += nonnegative(value(0, n));
        if (total > 0.0 && std::isfinite(total)) {
            const LONG legend_left = draw_pie_legend(dc, width, title_bottom, total);
            draw_pie(dc, width, height, title_bottom, legend_left, total);
        }
    } else {
        const LONG legend_left = draw_axis_legend(dc, width, title_bottom);
        draw_axes(dc, width, height, title_bottom, legend_left, interactive);
    }

    RestoreDC(dc, previous);
}

LONG Chart::draw_title(HDC dc, LONG width) {
    if (!integer(P::ShowTitle))
        return 0;
    ScopedFont title_font(dc, font_blob(P::TitleFont));
    SetTextColor(dc, resolve_color(integer(P::TitleColor), GetSysColor(COLOR_WINDOWTEXT)));
    const std::wstring caption = edk::os::to_wide(label(P::Title));
    const SIZE sz = text_extent(dc, caption);
    draw_text_at(dc, (width - sz.cx) / 2, 20, caption);
    return sz.cy + 20;
}

LONG Chart::draw_axis_legend(HDC dc, LONG width, LONG title_bottom) {
    if (!integer(P::ShowLegend) || legends.empty())
        return width;
    ScopedFont leg_font(dc, font_blob(P::LegendFont));
    SetTextColor(dc, resolve_color(integer(P::LegendColor), GetSysColor(COLOR_WINDOWTEXT)));

    LONG max_w = 0;
    LONG item_h = 0;
    for (const auto& legend : legends) {
        std::wstring title = edk::os::to_wide(legend.title);
        const SIZE sz = text_extent(dc, title.empty() ? std::wstring_view(L" ") : std::wstring_view(title));
        if (sz.cx > max_w) {
            max_w = sz.cx;
            item_h = sz.cy;
        }
        if (item_h == 0)
            item_h = sz.cy;
    }
    if (item_h <= 0)
        item_h = text_extent(dc, L" ").cy;

    const LONG legend_x = std::max(0L, width - item_h - max_w - 24);
    const LONG swatch_right = legend_x + (item_h / 3) * 2;
    const LONG text_x = legend_x + item_h;
    LONG y = title_bottom + 20;

    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(BLACK_PEN));
    for (const auto& legend : legends) {
        {
            ScopedBrush brush(dc, resolve_color(legend.color, RGB(0, 0, 0)));
            Rectangle(dc, legend_x, y, swatch_right, y + item_h);
        }
        draw_text_at(dc, text_x, y, edk::os::to_wide(legend.title));
        y += item_h + 10;
    }
    SelectObject(dc, old_pen);
    return legend_x;
}

LONG Chart::draw_pie_legend(HDC dc, LONG width, LONG title_bottom, double total) {
    if (!integer(P::ShowLegend) || legends.empty())
        return width;
    ScopedFont leg_font(dc, font_blob(P::LegendFont));
    SetTextColor(dc, resolve_color(integer(P::LegendColor), GetSysColor(COLOR_WINDOWTEXT)));

    const int digits = integer(P::Digits);
    const int count = static_cast<int>(legends.size());
    std::vector<std::wstring> rows;
    rows.reserve(count);

    LONG max_item_w = 0;
    for (int i = 0; i < count; ++i) {
        rows.push_back(format_pie_legend(legends[i].title, nonnegative(value(0, i)), total, digits));
        const SIZE sz = text_extent(dc, rows.back());
        max_item_w = std::max(max_item_w, sz.cx);
    }

    const LONG item_h = text_extent(dc, L" ").cy;
    const std::wstring header = L"\u5355\u4f4d:" + edk::os::to_wide(label(P::XUnit));
    const LONG header_w = text_extent(dc, header).cx;
    const LONG col_w = std::max(item_h + max_item_w, header_w);
    const LONG legend_x = std::max(0L, width - col_w - 30);
    const LONG swatch_right = legend_x + (item_h / 3) * 2;
    const LONG text_x = legend_x + item_h;
    const LONG start_y = title_bottom + 20;
    const LONG row_step = item_h + 10;

    draw_text_at(dc, legend_x, start_y, header);

    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(BLACK_PEN));
    for (int i = 0; i < count; ++i) {
        const LONG row_y = start_y + (i + 1) * row_step;
        {
            ScopedBrush brush(dc, resolve_color(legends[i].color, RGB(0, 0, 0)));
            Rectangle(dc, legend_x, row_y, swatch_right, row_y + item_h);
        }
        draw_text_at(dc, text_x, row_y, rows[i]);
    }
    SelectObject(dc, old_pen);
    return legend_x;
}

void Chart::draw_axes(HDC dc, LONG width, LONG height, LONG title_bottom, LONG legend_left,
                      bool interactive) {
    (void)width;
    const int max_y = std::max(1, integer(P::MaxY));
    const int ticks = std::clamp(integer(P::YTicks), 0, 100);
    const int count = static_cast<int>(categories.size());
    const int series = static_cast<int>(legends.size());
    const bool bar = (kind == Kind::Bar);
    const bool three_d = bar && (integer(P::ThreeD) != 0);

    ScopedFont ax_font(dc, font_blob(P::AxisFont));
    const COLORREF axis_text_color = resolve_color(integer(P::AxisColor), GetSysColor(COLOR_WINDOWTEXT));
    SetTextColor(dc, axis_text_color);

    std::vector<std::wstring> y_labels;
    y_labels.reserve(ticks);
    LONG max_y_w = 0;
    for (int i = 1; i <= ticks; ++i) {
        const int tick_val = static_cast<int>(double(i) * double(max_y) / double(ticks) + 0.5);
        y_labels.push_back(std::to_wstring(tick_val));
        max_y_w = std::max(max_y_w, text_extent(dc, y_labels.back()).cx);
    }

    const std::wstring y_unit = edk::os::to_wide(label(P::YUnit));
    const std::wstring x_unit = edk::os::to_wide(label(P::XUnit));
    const SIZE y_unit_sz = text_extent(dc, y_unit);
    const SIZE x_unit_sz = text_extent(dc, x_unit);
    max_y_w = std::max(max_y_w, y_unit_sz.cx / 2);

    LONG max_x_h = 0;
    for (int c = 0; c < count; ++c)
        max_x_h = std::max(max_x_h, text_extent(dc, edk::os::to_wide(categories[c])).cy);
    if (max_x_h == 0)
        max_x_h = text_extent(dc, L" ").cy;

    auto bar_half_width = [&](LONG span) -> LONG {
        if (count <= 0 || series <= 0 || span <= 0)
            return 0;
        const LONG slot = span / count;
        const LONG denom = 9 * series + 4;
        return (slot * 6 / denom) / 2;
    };

    const LONG x0 = max_y_w + 40;
    const LONG y0 = height - max_x_h - 36;
    const LONG x1_raw = legend_left - x_unit_sz.cx - 10;
    const LONG d_init = three_d ? std::max(0L, bar_half_width(x1_raw - x0)) : 0;
    const LONG x1 = x1_raw - d_init;
    const LONG y1 = title_bottom + y_unit_sz.cy + d_init + 24;

    if (x1 <= x0 + 2 || y0 <= y1 + 2)
        return;

    const LONG d = three_d ? std::max(0L, bar_half_width(x1 - x0)) : 0;

    // 1. Axes and 2D/3D frame
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(BLACK_PEN));
    segment(dc, x0, y0, x0, y1);
    segment(dc, x0, y0, x1, y0);
    segment(dc, x0, y0, x0 - 15, y0);

    const SIZE zero_sz = text_extent(dc, L"0");
    draw_text_at(dc, x0 - zero_sz.cx - 20, y0 - zero_sz.cy / 2, L"0");

    if (d > 0) {
        segment(dc, x0 + d, y0 - d, x0 + d, y1 - d);
        segment(dc, x0 + d, y0 - d, x1 + d, y0 - d);
        segment(dc, x0, y0, x0 + d, y0 - d);
        segment(dc, x1, y0, x1 + d, y0 - d);
        segment(dc, x0, y1, x0 + d, y1 - d);
    }
    segment(dc, x1 + d, y0 - d, x1 + d, y1 - d);
    segment(dc, x1 + d, y1 - d, x0 + d, y1 - d);

    // 2. Y-axis ticks and labels
    std::vector<LONG> y_tick_pos;
    y_tick_pos.reserve(ticks);
    const LONG y_span = y0 - y1;
    for (int i = 1; i <= ticks; ++i) {
        const LONG ty = y0 - static_cast<LONG>(double(y_span) / double(ticks) * double(i));
        y_tick_pos.push_back(ty);
        segment(dc, x0, ty, x0 - 15, ty);
    }
    for (int i = 0; i < ticks; ++i) {
        const SIZE sz = text_extent(dc, y_labels[i]);
        draw_text_at(dc, x0 - sz.cx - 20, y_tick_pos[i] - sz.cy / 2, y_labels[i]);
    }

    // 3. X-axis ticks and category labels
    std::vector<LONG> x_tick_pos;
    x_tick_pos.reserve(count);
    const LONG x_span = x1 - x0;
    for (int c = 0; c < count; ++c) {
        const LONG tx = x0 + static_cast<LONG>(double(x_span) / double(count) * double(c + 1));
        x_tick_pos.push_back(tx);
        segment(dc, tx, y0, tx, y0 + 15);
    }
    for (int c = 0; c < count; ++c) {
        const std::wstring cat = edk::os::to_wide(categories[c]);
        const SIZE sz = text_extent(dc, cat);
        const LONG left_edge = (c == 0) ? x0 : x_tick_pos[c - 1];
        const LONG right_edge = x_tick_pos[c];
        const LONG tx = left_edge + (right_edge - left_edge - sz.cx) / 2;
        draw_text_at(dc, tx, y0 + 10, cat);
    }

    // 4. Horizontal dotted gridlines (skipping top border i == ticks - 1)
    if (ticks > 1) {
        ScopedPen grid_pen(dc, PS_DOT, 1, RGB(128, 128, 128));
        for (int i = 0; i < ticks - 1; ++i) {
            const LONG ty = y_tick_pos[i];
            MoveToEx(dc, x0, ty, nullptr);
            if (d > 0)
                LineTo(dc, x0 + d, ty - d);
            LineTo(dc, x1 + d, ty - d);
        }
    }

    // 5. X-axis unit and Y-axis unit
    if (!x_unit.empty())
        draw_text_at(dc, x1 + d + 5, y0 - x_unit_sz.cy / 2, x_unit);
    if (!y_unit.empty())
        draw_text_at(dc, x0 - y_unit_sz.cx / 2, y1 - d - y_unit_sz.cy - 10, y_unit);

    SelectObject(dc, old_pen);

    if (count <= 0 || series <= 0)
        return;

    auto value_to_y = [&](double v) -> LONG {
        const double nv = nonnegative(v);
        if (nv >= double(max_y))
            return y1;
        return y0 - static_cast<LONG>(nv / double(max_y) * double(y_span));
    };

    const int digits = integer(P::Digits);
    const bool show_values = integer(P::ShowValues) != 0;
    const LONG cat_step = x_span / count;

    if (bar) {
        const LONG half_w = std::max(1L, bar_half_width(x_span));
        for (int c = 0; c < count; ++c) {
            const LONG cat_left = x0 + c * cat_step;
            for (int s = 0; s < series; ++s) {
                const COLORREF color = resolve_color(legends[s].color, RGB(0, 0, 0));
                const double val = value(c, s);
                const LONG bar_left = cat_left + half_w + s * 3 * half_w;
                const LONG bar_right = bar_left + 2 * half_w;
                const LONG bar_top = value_to_y(val);

                {
                    ScopedPen pen(dc, PS_SOLID, 1, color);
                    ScopedBrush brush(dc, color);
                    Rectangle(dc, bar_left, bar_top, bar_right, y0);
                }

                if (interactive) {
                    POINT hit_pts[2] = {{bar_left, bar_top}, {bar_right, y0}};
                    LPtoDP(dc, hit_pts, 2);
                    RECT hit{std::min(hit_pts[0].x, hit_pts[1].x), std::min(hit_pts[0].y, hit_pts[1].y),
                             std::max(hit_pts[0].x, hit_pts[1].x), std::max(hit_pts[0].y, hit_pts[1].y)};
                    hit_areas.push_back({hit, val});
                }

                if (three_d) {
                    const COLORREF top_color = mix_color(color, 0xa0);
                    const POINT top_poly[4] = {{bar_left, bar_top},
                                               {bar_left + half_w, bar_top - half_w},
                                               {bar_right + half_w, bar_top - half_w},
                                               {bar_right, bar_top}};
                    {
                        ScopedPen pen(dc, PS_SOLID, 1, top_color);
                        ScopedBrush brush(dc, top_color);
                        Polygon(dc, top_poly, 4);
                    }

                    const COLORREF side_color = mix_color(color, 0x28);
                    const POINT side_poly[4] = {{bar_right, y0},
                                                {bar_right, bar_top},
                                                {bar_right + half_w, bar_top - half_w},
                                                {bar_right + half_w, y0 - half_w}};
                    {
                        ScopedPen pen(dc, PS_SOLID, 1, side_color);
                        ScopedBrush brush(dc, side_color);
                        Polygon(dc, side_poly, 4);
                    }
                }
            }
        }

        if (show_values) {
            SetTextColor(dc, axis_text_color);
            for (int c = 0; c < count; ++c) {
                const LONG cat_left = x0 + c * cat_step;
                for (int s = 0; s < series; ++s) {
                    const double val = value(c, s);
                    const std::wstring text = format_double(val, digits);
                    const SIZE sz = text_extent(dc, text);
                    const LONG bar_left = cat_left + half_w + s * 3 * half_w;
                    const LONG bar_top = value_to_y(val);
                    if (three_d) {
                        const LONG tx = bar_left + (3 * half_w) / 2 - sz.cx / 2;
                        const LONG ty = bar_top - half_w - sz.cy - 4;
                        draw_text_at(dc, tx, ty, text);
                    } else {
                        const LONG tx = bar_left + half_w - sz.cx / 2;
                        const LONG ty = bar_top - sz.cy - 4;
                        draw_text_at(dc, tx, ty, text);
                    }
                }
            }
        }
    } else {
        for (int s = 0; s < series; ++s) {
            const COLORREF color = resolve_color(legends[s].color, RGB(0, 0, 0));
            ScopedPen line_pen(dc, PS_SOLID, 5, color);
            ScopedBrush marker_brush(dc, color);
            POINT prev{};
            for (int c = 0; c < count; ++c) {
                const double val = value(c, s);
                const LONG px = x0 + c * cat_step + cat_step / 2 + 1;
                const LONG py = value_to_y(val);

                Rectangle(dc, px - 7, py - 7, px + 8, py + 8);
                if (c > 0)
                    segment(dc, prev.x, prev.y, px, py);
                prev = {px, py};

                if (interactive) {
                    POINT hit_pts[2] = {{px - 7, py - 7}, {px + 8, py + 8}};
                    LPtoDP(dc, hit_pts, 2);
                    RECT hit{std::min(hit_pts[0].x, hit_pts[1].x) - 3,
                             std::min(hit_pts[0].y, hit_pts[1].y) - 3,
                             std::max(hit_pts[0].x, hit_pts[1].x) + 3,
                             std::max(hit_pts[0].y, hit_pts[1].y) + 3};
                    hit_areas.push_back({hit, val});
                }
            }
        }

        if (show_values) {
            SetTextColor(dc, axis_text_color);
            for (int c = 0; c < count; ++c) {
                for (int s = 0; s < series; ++s) {
                    const double val = value(c, s);
                    const std::wstring text = format_double(val, digits);
                    const SIZE sz = text_extent(dc, text);
                    const LONG px = x0 + c * cat_step + cat_step / 2 + 1;
                    const LONG py = value_to_y(val);
                    draw_text_at(dc, px - sz.cx / 2, py - sz.cy - 12, text);
                }
            }
        }
    }
}

void Chart::draw_pie(HDC dc, LONG width, LONG height, LONG title_bottom, LONG legend_left, double total) {
    (void)width;
    const LONG avail_w = legend_left - 60;
    const LONG avail_h = (height - title_bottom) - 60;
    if (avail_w <= 4 || avail_h <= 4 || total <= 0.0)
        return;

    const bool three_d = integer(P::ThreeD) != 0;
    const bool outline = integer(P::PieOutline) != 0;
    const int ratio_opt = integer(P::PieRatio);

    LONG rx = 0;
    LONG ry = 0;
    if (three_d) {
        rx = avail_w / 2;
        if (ratio_opt > 0)
            ry = rx / ratio_opt;
        else
            ry = (avail_h * 3) / 8;
        if (ry > rx)
            ry = rx;
    } else {
        rx = std::min(avail_w / 2, avail_h / 2);
        ry = rx;
    }
    if (rx <= 1 || ry <= 1)
        return;

    const LONG cx = legend_left / 2;
    const LONG cy = title_bottom + ry + 30;
    LONG thick = 0;
    if (three_d) {
        const int custom_thick = integer(P::PieThickness);
        if (custom_thick > 0)
            thick = custom_thick;
        else if (ry < rx)
            thick = ry / 4;
    }

    auto pie_point = [&](double deg, LONG dy) -> POINT {
        const double rad = deg * (pi / 180.0);
        return {cx - std::lround(double(rx) * std::cos(rad)),
                cy - std::lround(double(ry) * std::sin(rad)) + dy};
    };

    const int count = static_cast<int>(legends.size());

    // 1. 3D front side skirt (bottom half of ellipse: deg in [180, 360])
    if (three_d && thick > 0) {
        double cum = 0.0;
        for (int k = 0; k < count; ++k) {
            const double val = nonnegative(value(0, k));
            const double a0 = cum / total * 360.0;
            cum += val;
            const double a1 = cum / total * 360.0;
            if (val <= 0.0)
                continue;

            const double s0 = std::max(a0, 180.0);
            const double s1 = std::min(a1, 360.0);
            if (s1 <= s0 + 1e-6)
                continue;

            const COLORREF skirt_color = mix_color(resolve_color(legends[k].color, RGB(0, 0, 0)), 0x0a);
            const int steps = std::max(4, static_cast<int>(std::ceil((s1 - s0) / 3.0)));
            std::vector<POINT> poly;
            poly.reserve(static_cast<size_t>(steps + 1) * 2);
            const LONG inner_ry = std::max(1L, ry - std::min(ry / 2, 5L));
            for (int i = 0; i <= steps; ++i) {
                const double deg = s0 + (s1 - s0) * i / steps;
                const double rad = deg * (pi / 180.0);
                poly.push_back({cx - std::lround(double(rx) * std::cos(rad)),
                                cy - std::lround(double(inner_ry) * std::sin(rad))});
            }
            for (int i = steps; i >= 0; --i)
                poly.push_back(pie_point(s0 + (s1 - s0) * i / steps, thick));

            ScopedPen pen(dc, PS_SOLID, 1, skirt_color);
            ScopedBrush brush(dc, skirt_color);
            Polygon(dc, poly.data(), static_cast<int>(poly.size()));
        }
    }

    // 2. Optional 3D skirt boundary lines + top pie slices
    if (three_d && thick > 0 && outline) {
        ScopedPen skirt_outline(dc, PS_SOLID, 1, RGB(0x50, 0x50, 0x50));
        segment(dc, cx - rx, cy, cx - rx, cy + thick);
        segment(dc, cx + rx, cy, cx + rx, cy + thick);
        Arc(dc, cx - rx, cy - ry + thick, cx + rx, cy + ry + thick, cx - rx, cy + thick, cx + rx,
            cy + thick);
    }

    POINT start_pt{cx - rx, cy};
    double cum = 0.0;
    for (int k = 0; k < count; ++k) {
        const double val = nonnegative(value(0, k));
        cum += val;
        if (val <= 0.0)
            continue;
        const double end_deg = cum / total * 360.0;
        const POINT end_pt = (k == count - 1) ? POINT{cx - rx, cy} : pie_point(end_deg, 0);

        const bool same_pt = (std::abs(end_pt.x - start_pt.x) <= 1 && std::abs(end_pt.y - start_pt.y) <= 1);
        if (!same_pt || (val / total > 0.9)) {
            const COLORREF slice_color = resolve_color(legends[k].color, RGB(0, 0, 0));
            ScopedPen slice_pen(dc, PS_SOLID, 1, outline ? RGB(0x50, 0x50, 0x50) : slice_color);
            ScopedBrush brush(dc, slice_color);
            Pie(dc, cx - rx, cy - ry, cx + rx, cy + ry, end_pt.x, end_pt.y, start_pt.x, start_pt.y);
        }
        start_pt = end_pt;
    }
}

} // namespace EChartBar
