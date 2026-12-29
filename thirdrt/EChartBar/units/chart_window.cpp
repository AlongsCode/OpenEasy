#include "chart.hpp"
#include <windowsx.h>

namespace EChartBar {
namespace {
using P = Property;
}

Chart::~Chart() {
    if (IsWindow(tooltip))
        DestroyWindow(tooltip);
    if (background)
        DeleteObject(background);
    if (axis_font)
        DeleteObject(axis_font);
    if (legend_font)
        DeleteObject(legend_font);
}

void Chart::set_background() {
    if (background)
        DeleteObject(std::exchange(background, nullptr));
    auto& picture = blob(slot(P::BackgroundPicture));
    if (picture.empty())
        return;
    auto result =
        edk::host::notify(abi::NotifySys::NasGetHbitmap, abi::NotifyPtr(picture.data()), picture.size());
    if (result && result != abi::nr_err)
        background = reinterpret_cast<HBITMAP>(result);
}

void Chart::apply(int property) {
    int category = integer(P::ActiveCategory), legend = integer(P::ActiveLegend);
    const bool valid_x = size_t(category) < categories.size();
    const bool valid_legend = size_t(legend) < legends.size();
    if (property == slot(P::LegendCount) || (kind != Kind::Pie && property == slot(P::CategoryCount)))
        resize(kind == Kind::Pie ? 1 : integer(P::CategoryCount), integer(P::LegendCount));
    if (valid_legend && property == slot(P::LegendLabel))
        legends[legend].title = label(P::LegendLabel);
    if (valid_legend && property == slot(P::ActiveLegendColor))
        legends[legend].color = integer(P::ActiveLegendColor);
    if (kind != Kind::Pie && valid_x && property == slot(P::CategoryLabel))
        categories[category] = label(P::CategoryLabel);
    if (valid_x && valid_legend && property == slot(P::Value)) {
        size_t index = data_index(category, legend);
        if (index >= values.size())
            values.resize(index + 1);
        values[index] = std::get<double>(props[property]);
    }
    if (property == slot(P::Digits))
        version = kind == Kind::Pie ? 2 : 4;
    if (kind != Kind::Pie && property == slot(P::ShowValues))
        version = std::max(3u, version);
    if (kind != Kind::Pie && property == slot(P::Tooltip))
        version = 4;
    if (property == -1 || property == slot(P::BackgroundPicture))
        set_background();
    if (property == -1 || property == slot(P::TitleFont))
        set_font(slot(P::TitleFont));
    if (kind != Kind::Pie && (property == -1 || property == slot(P::AxisFont)))
        update_font(window, axis_font, blob(slot(P::AxisFont)));
    if (property == -1 || property == slot(P::LegendFont))
        update_font(window, legend_font, blob(slot(P::LegendFont)));
    InvalidateRect(window, nullptr, FALSE);
}

void Chart::snapshot(int property) {
    int category = integer(P::ActiveCategory), legend = integer(P::ActiveLegend);
    bool valid_legend = size_t(legend) < legends.size();
    if (property == slot(P::LegendLabel))
        label(P::LegendLabel) = valid_legend ? legends[legend].title : std::string{};
    if (property == slot(P::ActiveLegendColor))
        num(property) = valid_legend ? int(legends[legend].color) : 0xffffff;
    if (kind != Kind::Pie && property == slot(P::CategoryLabel))
        label(P::CategoryLabel) = size_t(category) < categories.size() ? categories[category] : std::string{};
    if (property == slot(P::Value))
        props[property] = value(category, legend);
}

void Chart::update_tip(POINT p) {
    if (kind == Kind::Pie)
        return;
    std::wstring next;
    if (auto hit = std::find_if(hit_areas.begin(), hit_areas.end(),
                                [&](const Hit& h) { return PtInRect(&h.rect, p); });
        hit != hit_areas.end()) {
        next = edk::os::to_wide(label(P::Tooltip));
        wchar_t number[32]{};
        swprintf_s(number, L"%.*f", std::clamp(integer(P::Digits), 0, 10), hit->value);
        for (size_t i = 0; (i = next.find(L"${v}", i)) != std::wstring::npos; i += wcslen(number))
            next.replace(i, 4, number);
    }
    if (next == tip)
        return;
    if (!tooltip)
        tooltip =
            CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                            0, 0, 0, 0, window, nullptr, nullptr, nullptr);
    if (!tooltip)
        return;
    TOOLINFOW tool{sizeof(tool)};
    tool.hwnd = window;
    tool.uId = reinterpret_cast<UINT_PTR>(window);
    tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    SendMessageW(tooltip, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    tip = std::move(next);
    if (!tip.empty()) {
        tool.lpszText = tip.data();
        SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }
}

Reply Chart::message(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEMOVE:
        update_tip({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        return {};
    case WM_SIZE:
        InvalidateRect(window, nullptr, FALSE);
        return {};
    case WM_PRINTCLIENT: {
        RECT rect{};
        GetClientRect(window, &rect);
        render(reinterpret_cast<HDC>(w), rect, false, false);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        RECT rect{};
        GetClientRect(window, &rect);
        const int width = rect.right - rect.left;
        const int height = rect.bottom - rect.top;
        if (width > 0 && height > 0) {
            HDC memdc = CreateCompatibleDC(dc);
            HBITMAP bmp = memdc ? CreateCompatibleBitmap(dc, width, height) : nullptr;
            if (memdc && bmp) {
                HGDIOBJ old = SelectObject(memdc, bmp);
                render(memdc, {0, 0, width, height}, true, false);
                BitBlt(dc, 0, 0, width, height, memdc, 0, 0, SRCCOPY);
                SelectObject(memdc, old);
            } else {
                render(dc, rect, true, false);
            }
            if (bmp)
                DeleteObject(bmp);
            if (memdc)
                DeleteDC(memdc);
        }
        EndPaint(window, &ps);
        return 0;
    }
    default:
        return {};
    }
}

} // namespace EChartBar
