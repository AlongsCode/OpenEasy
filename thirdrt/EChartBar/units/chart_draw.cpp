#include "chart.hpp"
#include <cmath>
#include <numeric>

namespace EChartBar {
namespace {
using P = Property;
constexpr COLORREF default_color = 0xff000000;

void fill(HDC dc, RECT area, COLORREF color) {
    auto brush = CreateSolidBrush(color);
    FillRect(dc, &area, brush);
    DeleteObject(brush);
}

void frame(HDC dc, RECT area, COLORREF color) {
    auto brush = CreateSolidBrush(color);
    FrameRect(dc, &area, brush);
    DeleteObject(brush);
}

void segment(HDC dc, LONG x1, LONG y1, LONG x2, LONG y2) {
    MoveToEx(dc, x1, y1, nullptr);
    LineTo(dc, x2, y2);
}

void polygon(HDC dc, std::span<const POINT> points, COLORREF color) {
    auto brush = CreateSolidBrush(color);
    auto old = SelectObject(dc, brush);
    Polygon(dc, points.data(), static_cast<int>(points.size()));
    SelectObject(dc, old);
    DeleteObject(brush);
}

COLORREF shade(COLORREF color, int percent) {
    return RGB(GetRValue(color) * percent / 100, GetGValue(color) * percent / 100,
               GetBValue(color) * percent / 100);
}

void text(HDC dc, RECT area, std::wstring_view value, UINT style) {
    DrawTextW(dc, value.data(), static_cast<int>(value.size()), &area, style | DT_NOPREFIX | DT_SINGLELINE);
}

std::wstring format(double value, int digits) {
    wchar_t buffer[64]{};
    swprintf_s(buffer, L"%.*f", std::clamp(digits, 0, 10), value);
    return buffer;
}

double nonnegative(double value) { return std::isfinite(value) ? std::max(0.0, value) : 0.0; }
} // namespace

void Chart::render(HDC dc, RECT area, bool interactive) {
    if (interactive)
        hit_areas.clear();
    if (!dc || area.right <= area.left || area.bottom <= area.top)
        return;
    const int previous = SaveDC(dc);
    if (!previous)
        return;
    IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);

    COLORREF ground = integer(P::Background);
    fill(dc, area, ground == default_color ? GetSysColor(COLOR_BTNFACE) : ground);
    if (background) {
        BITMAP info{};
        if (GetObjectW(background, sizeof(info), &info) && info.bmWidth && info.bmHeight) {
            if (HDC source = CreateCompatibleDC(dc)) {
                auto back = SelectObject(source, background);
                if (integer(P::Stretch))
                    StretchBlt(dc, area.left, area.top, area.right - area.left, area.bottom - area.top,
                               source, 0, 0, info.bmWidth, info.bmHeight, SRCCOPY);
                else
                    BitBlt(dc, area.left, area.top, info.bmWidth, info.bmHeight, source, 0, 0, SRCCOPY);
                SelectObject(source, back);
                DeleteDC(source);
            }
        }
    }

    if (integer(P::Border))
        frame(dc, area, integer(P::BorderColor));
    SetBkMode(dc, TRANSPARENT);
    InflateRect(&area, -6, -6);
    const auto stock = GetStockObject(DEFAULT_GUI_FONT);
    if (integer(P::ShowTitle)) {
        SelectObject(dc, font ? font : stock);
        SetTextColor(dc, integer(P::TitleColor));
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        RECT title = area;
        title.bottom = std::min(title.bottom, title.top + metrics.tmHeight + 6);
        text(dc, title, edk::os::to_wide(label(P::Title)), DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
        area.top = title.bottom;
    }
    if (integer(P::ShowLegend) && !legends.empty()) {
        SelectObject(dc, legend_font ? legend_font : stock);
        SetTextColor(dc, integer(P::LegendColor));
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        LONG line = std::max(15L, metrics.tmHeight + 4), x = area.left, y = area.bottom - line;
        LONG max_width = area.right - area.left;
        for (const auto& legend : legends) {
            auto title = edk::os::to_wide(legend.title);
            SIZE size{};
            GetTextExtentPoint32W(dc, title.data(), static_cast<int>(title.size()), &size);
            LONG item_width = std::clamp(size.cx + 27, 24L, std::max(24L, max_width));
            if (x > area.left && x + item_width > area.right) {
                x = area.left;
                y -= line;
            }
            if (y < area.top + 20)
                break;
            fill(dc, {x, y + 3, x + 12, y + line - 3}, legend.color);
            frame(dc, {x, y + 3, x + 12, y + line - 3}, shade(legend.color, 70));
            text(dc, {x + 17, y, x + item_width, y + line}, title, DT_VCENTER | DT_END_ELLIPSIS);
            x += item_width;
        }
        area.bottom = std::max(area.top, y - 3);
    }
    if (area.right > area.left && area.bottom > area.top) {
        if (kind == Kind::Pie)
            draw_pie(dc, area, interactive);
        else
            draw_axes(dc, area, interactive);
    }
    RestoreDC(dc, previous);
}

void Chart::draw_axes(HDC dc, RECT area, bool interactive) {
    const int max_y = std::max(1, integer(P::MaxY));
    int ticks = std::clamp(integer(P::YTicks), 0, 100);
    SelectObject(dc, axis_font ? axis_font : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(dc, integer(P::AxisColor));
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    const LONG label_height = std::max(14L, tm.tmHeight + 2);
    auto y_unit = edk::os::to_wide(label(P::YUnit));
    auto x_unit = edk::os::to_wide(label(P::XUnit));
    const auto last_tick = std::to_wstring(max_y);
    SIZE tick_size{};
    GetTextExtentPoint32W(dc, last_tick.data(), static_cast<int>(last_tick.size()), &tick_size);
    RECT plot{area.left + tick_size.cx + 11, area.top + (y_unit.empty() ? 2 : label_height), area.right - 5,
              area.bottom - label_height * (x_unit.empty() ? 1 : 2)};
    if (plot.right <= plot.left || plot.bottom <= plot.top)
        return;
    text(dc, {area.left, area.top, plot.right, plot.top}, y_unit, DT_LEFT);
    text(dc, {plot.left, area.bottom - label_height, plot.right, area.bottom}, x_unit, DT_RIGHT);

    SelectObject(dc, GetStockObject(DC_PEN));
    const auto plot_height = plot.bottom - plot.top;
    const auto plot_width = plot.right - plot.left;
    auto to_y = [&](double n) {
        return plot.bottom - LONG(std::clamp(nonnegative(n) / max_y, 0.0, 1.0) * plot_height);
    };
    for (int i = 0; ticks && i <= ticks; ++i) {
        LONG y = plot.bottom - MulDiv(plot_height, i, ticks);
        SetDCPenColor(dc, RGB(198, 201, 205));
        segment(dc, plot.left, y, plot.right, y);
        text(dc, {area.left, y - label_height / 2, plot.left - 4, y + label_height / 2},
             format(double(i) * max_y / ticks, 0), DT_RIGHT | DT_VCENTER);
    }
    SetDCPenColor(dc, integer(P::AxisColor));
    segment(dc, plot.left, plot.top, plot.left, plot.bottom);
    segment(dc, plot.left, plot.bottom, plot.right, plot.bottom);
    int count = static_cast<int>(categories.size());
    int series = static_cast<int>(legends.size());
    if (!count || !series)
        return;

    const bool bar = kind == Kind::Bar;
    const LONG step = std::max(1L, plot_width / count);
    for (int x = 0; x < count; ++x) {
        LONG px = plot.left + MulDiv(plot_width, x, count);
        LONG right = plot.left + MulDiv(plot_width, x + 1, count);
        text(dc, {px, plot.bottom + 2, right, plot.bottom + label_height + 2},
             edk::os::to_wide(categories[x]), DT_CENTER | DT_END_ELLIPSIS);
    }

    for (int n = 0; n < series; ++n) {
        COLORREF color = legends[n].color;
        POINT previous{};
        for (int x = 0; x < count; ++x) {
            const double number = value(x, n);
            LONG left = plot.left + MulDiv(plot_width, x, count);
            const LONG py = to_y(number);
            if (bar) {
                LONG column = std::max(1L, (step - 4) / series);
                LONG px = left + 2 + n * column;
                RECT block{px, py, std::min(px + column - 1, plot.right), plot.bottom};
                fill(dc, block, color);
                if (integer(P::ThreeD) && block.right > block.left && block.bottom > block.top) {
                    LONG edge = std::min(7L, std::max(1L, column / 3));
                    const POINT side[] = {{block.right, py},
                                          {block.right + edge, py - edge},
                                          {block.right + edge, block.bottom - edge},
                                          {block.right, block.bottom}};
                    const POINT top[] = {
                        {px, py}, {px + edge, py - edge}, {block.right + edge, py - edge}, {block.right, py}};
                    SelectObject(dc, GetStockObject(NULL_PEN));
                    polygon(dc, side, shade(color, 70));
                    polygon(dc, top, shade(color, 85));
                    SelectObject(dc, GetStockObject(DC_PEN));
                }
                if (interactive)
                    hit_areas.push_back({block, number});
                if (integer(P::ShowValues))
                    text(dc, {block.left - 10, py - label_height, block.right + 10, py},
                         format(number, integer(P::Digits)), DT_CENTER);
            } else {
                LONG px = left + step / 2;
                SetDCPenColor(dc, color);
                if (x)
                    segment(dc, previous.x, previous.y, px, py);
                fill(dc, {px - 2, py - 2, px + 3, py + 3}, color);
                previous = {px, py};
                if (interactive)
                    hit_areas.push_back({{px - 6, py - 6, px + 7, py + 7}, number});
                if (integer(P::ShowValues))
                    text(dc, {px - 23, py - label_height, px + 23, py}, format(number, integer(P::Digits)),
                         DT_CENTER);
            }
        }
    }
}

void Chart::draw_pie(HDC dc, RECT area, bool) {
    constexpr double full_turn = 6.283185307179586;
    double total = 0.0;
    for (int n = 0; n < int(legends.size()); ++n)
        total += nonnegative(value(0, n));
    if (total <= 0 || !std::isfinite(total))
        return;
    const LONG width = area.right - area.left, height = area.bottom - area.top;
    if (width < 10 || height < 10)
        return;
    const bool three_d = integer(P::ThreeD) != 0;
    const LONG thickness =
        three_d ? std::clamp(integer(P::PieThickness) > 0
                                 ? MulDiv(integer(P::PieThickness), GetDeviceCaps(dc, LOGPIXELSY), 2540)
                                 : height / 9,
                             1L, std::max(1L, height / 3))
                : 0;
    const double radius_x = width * 0.43;
    const double ratio = three_d ? std::clamp(1.0 - integer(P::PieRatio) * 0.1, 0.35, 0.85) : 1.0;
    const double radius_y = std::min(double(height - thickness) * 0.44, radius_x * ratio);
    const LONG x = (area.left + area.right) / 2, y = (area.top + area.bottom - thickness) / 2;
    auto point = [&](double angle, LONG depth) -> POINT {
        return {x + lround(radius_x * cos(angle)), y + lround(radius_y * sin(angle)) + depth};
    };
    auto wedges = [&](LONG depth, bool shadow) {
        double start = -full_turn / 4;
        for (int n = 0; n < int(legends.size()); ++n) {
            double arc = full_turn * nonnegative(value(0, n)) / total;
            if (arc <= 0)
                continue;
            const COLORREF color = legends[n].color;
            SelectObject(dc, integer(P::PieOutline) && !shadow ? GetStockObject(BLACK_PEN)
                                                               : GetStockObject(NULL_PEN));
            std::vector<POINT> shape{{x, y + depth}};
            const int segments = std::max(2, int(ceil(arc * 15.0)));
            for (int i = 0; i <= segments; ++i)
                shape.push_back(point(start + arc * i / segments, depth));
            polygon(dc, shape, shadow ? shade(color, 63) : color);
            start += arc;
        }
    };
    for (LONG depth = thickness; depth > 0; --depth)
        wedges(depth, true);
    wedges(0, false);

    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    SelectObject(dc, legend_font ? legend_font : GetStockObject(DEFAULT_GUI_FONT));
    const auto unit = edk::os::to_wide(label(P::XUnit));
    double start = -full_turn / 4;
    for (int n = 0; n < int(legends.size()); ++n) {
        double number = nonnegative(value(0, n));
        double arc = full_turn * number / total;
        if (arc > 0.03) {
            POINT label_point = point(start + arc / 2, 0);
            label_point.x = (label_point.x + x) / 2;
            label_point.y = (label_point.y + y) / 2;
            text(dc, {label_point.x - 70, label_point.y - 9, label_point.x + 70, label_point.y + 9},
                 format(number, integer(P::Digits)) + unit, DT_CENTER | DT_VCENTER);
        }
        start += arc;
    }
}

} // namespace EChartBar
