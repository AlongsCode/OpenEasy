#include "units.hpp"
#include <windowsx.h>
#include <cmath>

namespace jedi {
namespace {
struct Direction {
    char code;
    int event;
};
// 角度从右向下按屏幕坐标递增。
constexpr Direction directions[] = {{'R', 4}, {'3', 8}, {'D', 2}, {'1', 6},
                                    {'L', 3}, {'7', 5}, {'U', 1}, {'9', 7}};
} // namespace
COLORREF win_color(int value) noexcept {
    auto raw = static_cast<unsigned>(value);
    if ((raw >> 24) == 0xff)
        return GetSysColor(static_cast<int>(raw & 0xff));
    return static_cast<COLORREF>(raw & 0xffffff);
}
std::wstring window_text(HWND window) {
    std::wstring text(static_cast<size_t>(GetWindowTextLengthW(window)) + 1, L'\0');
    text.resize(static_cast<size_t>(GetWindowTextW(window, text.data(), static_cast<int>(text.size()))));
    return text;
}

void CaptionButton::apply(int) {
    set_border(window, num(Border));
    InvalidateRect(window, nullptr, TRUE);
}
void CaptionButton::start(int x, int y) {
    if (!IsWindowEnabled(window))
        return;
    path.assign(1, POINT{x, y});
    gesture.clear();
    num(TrailActive) = 1;
    InvalidateRect(window, nullptr, FALSE);
}
void CaptionButton::trail(int x, int y) {
    if (!num(TrailActive) || path.empty())
        return;
    const long long dx = static_cast<long long>(x) - path.back().x;
    const long long dy = static_cast<long long>(y) - path.back().y;
    if (std::max(std::abs(dx), std::abs(dy)) < std::max(15, num(GridSize)))
        return;
    const double angle = std::atan2(static_cast<double>(dy), static_cast<double>(dx));
    int sector = static_cast<int>(std::lround(angle * 4.0 / 3.14159265358979323846));
    const char code = directions[(sector + 8) % 8].code;
    if (gesture.empty() || gesture.back() != code)
        gesture.push_back(code);
    path.push_back({x, y});
    InvalidateRect(window, nullptr, FALSE);
}
void CaptionButton::end() {
    if (!num(TrailActive))
        return;
    num(TrailActive) = 0;
    path.clear();
    InvalidateRect(window, nullptr, FALSE);
    auto completed = std::exchange(gesture, {});
    if (completed.empty() || id.design || !ready)
        return;
    if (num(CustomGesture)) {
        abi::event_notify2 event{};
        event.m_dwFormId = id.form;
        event.m_dwUnitId = id.unit;
        event.m_nEventIndex = 0;
        event.m_nArgCount = 1;
        event.m_arg[0].m_inf.m_dtDataType = abi::sdt_text;
        event.m_arg[0].m_inf.m_pText = completed.data();
        edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&event));
    } else if (completed.size() == 1) {
        for (const auto &direction : directions)
            if (direction.code == completed[0]) {
                fire(direction.event);
                break;
            }
    }
}
Reply CaptionButton::message(UINT msg, WPARAM, LPARAM lp) {
    switch (msg) {
    case WM_LBUTTONDOWN:
        SetCapture(window);
        start(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_MOUSEMOVE:
        if (!num(TrailActive))
            return {};
        trail(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_LBUTTONUP:
        end();
        if (GetCapture() == window)
            ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        path.clear();
        gesture.clear();
        num(TrailActive) = 0;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        RECT rect{};
        GetClientRect(window, &rect);
        SetDCBrushColor(dc, win_color(num(BackColor)));
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        if (path.size() > 1)
            Polyline(dc, path.data(), static_cast<int>(path.size()));
        EndPaint(window, &paint);
        return 0;
    }
    default:
        return {};
    }
}
} // namespace jedi
