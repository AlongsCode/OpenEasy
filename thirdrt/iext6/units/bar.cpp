#include "bar.hpp"
#include <windowsx.h>
namespace iext6 {
namespace {
RECT slice(RECT r, bool vertical, int start, int size) {
    if (vertical) {
        r.bottom = r.top + start + size;
        r.top += start;
    } else {
        r.right = r.left + start + size;
        r.left += start;
    }
    return r;
}
void fill(HDC dc, RECT r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}
void draw_image(Icons &images, HDC dc, RECT r, int index, int mode) {
    if (!images.handle || IsRectEmpty(&r))
        return;
    auto s = images.size();
    if (mode == 2) {
        ImageList_DrawEx(images.handle, index, dc, r.left, r.top, r.right - r.left, r.bottom - r.top, CLR_NONE,
                         CLR_NONE, ILD_SCALE | ILD_TRANSPARENT);
        return;
    }
    int saved = SaveDC(dc);
    IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
    if (mode == 3 && s.cx && s.cy) {
        for (int y = r.top; y < r.bottom; y += s.cy)
            for (int x = r.left; x < r.right; x += s.cx)
                images.draw(dc, index, x, y);
    } else
        images.draw(dc, index, r.left + (mode == 1 ? (r.right - r.left - s.cx) / 2 : 0),
                    r.top + (mode == 1 ? (r.bottom - r.top - s.cy) / 2 : 0));
    RestoreDC(dc, saved);
}
void draw_strip(Icons &images, HDC dc, RECT r, bool vertical, bool ends, bool center, int mode) {
    if (!images.handle || IsRectEmpty(&r))
        return;
    int extent = vertical ? r.bottom - r.top : r.right - r.left;
    auto s = images.size();
    int edge = ends ? std::clamp(int(vertical ? s.cy : s.cx), 0, extent / 2) : 0;
    if (center)
        draw_image(images, dc, slice(r, vertical, edge, extent - edge * 2),
                   ImageList_GetImageCount(images.handle) > 1 ? 1 : 0, mode);
    if (edge) {
        draw_image(images, dc, slice(r, vertical, 0, edge), 0, 2);
        draw_image(images, dc, slice(r, vertical, extent - edge, edge), 2, 2);
    }
}
} // namespace
void Bar::apply(int p) {
    if (p == -1 || p == Font)
        set_font(Font);
    if (p == -1 || p == EndsImageList)
        ends.load(blob(EndsImageList));
    if (p == -1 || p == BackgroundImages)
        background.load(blob(BackgroundImages));
    if (p == -1 || p == ForegroundImages)
        foreground.load(blob(ForegroundImages));
    if (p == -1 || p == ThumbImages)
        thumb.load(blob(ThumbImages));
    if (p == Kind) {
        const int kind = num(Kind);
        if (kind) {
            num(ShowEnds) = kind == 1;
            num(ShowForeground) = kind == 2;
            num(ShowThumb) = kind == 1 || kind == 3;
            num(AllowUserAdjust) = kind != 2;
            num(ShowPercentText) = kind == 2;
        }
    }
    if (p == Value)
        fire(0);
    InvalidateRect(window, nullptr, FALSE);
}
bool Bar::enabled(int p) {
    if (p == TextColor || p == Font)
        return num(ShowPercentText) != 0;
    if (p == EndsImageList)
        return num(ShowEnds) != 0;
    if (p >= BackgroundImages && p <= IndentBackgroundEnds)
        return num(ShowBackground) != 0;
    if (p >= ForegroundImages && p <= ShowForegroundCenter)
        return num(ShowForeground) != 0;
    if (p >= ThumbImages && p <= StretchThumb)
        return num(ShowThumb) != 0;
    return true;
}
Bar::Layout Bar::layout() {
    RECT r{};
    GetClientRect(window, &r);
    bool vertical = num(Direction) != 0;
    int extent = vertical ? r.bottom : r.right;
    auto end = ends.size();
    int edge = num(ShowEnds) ? std::min(extent / 2, int(ends.handle ? (vertical ? end.cy : end.cx)
                                                                    : GetSystemMetrics(SM_CXVSCROLL)))
                             : 0;
    int track = extent - 2 * edge;
    double span = std::max(1.0, double(num(MaxValue)) - num(MinValue));
    int value = pressed == 2 && !num(AllowTracking) ? preview : num(Value);
    double fraction = std::clamp((double(value) - num(MinValue)) / span, 0.0, 1.0);
    auto knob = thumb.size();
    int width = std::clamp(int(thumb.handle ? (vertical ? knob.cy : knob.cx) : 15), 0, track);
    if (num(StretchThumb))
        width =
            std::min(track, std::max(width, int(track * std::clamp(double(num(PageChange)) / span, 0.0, 1.0))));
    return {slice(r, vertical, 0, edge), slice(r, vertical, extent - edge, edge), slice(r, vertical, edge, track),
            slice(r, vertical, edge, int(fraction * track)),
            slice(r, vertical, edge + int((track - width) * fraction), width)};
}
void Bar::draw(HDC dc) {
    RECT r{};
    GetClientRect(window, &r);
    auto l = layout();
    bool vertical = num(Direction) != 0;
    fill(dc, r, GetSysColor(COLOR_BTNFACE));
    if (num(ShowBackground)) {
        RECT bg = num(IndentBackgroundEnds) ? l.track : r;
        fill(dc, bg, GetSysColor(COLOR_SCROLLBAR));
        draw_strip(background, dc, bg, vertical, num(ShowBackgroundEnds), num(ShowBackgroundCenter),
                   num(BackgroundDrawing));
    }
    if (num(ShowForeground)) {
        fill(dc, l.fill, GetSysColor(COLOR_HIGHLIGHT));
        draw_strip(foreground, dc, l.fill, vertical, num(ShowForegroundEnds), num(ShowForegroundCenter),
                   num(ForegroundDrawing));
    }
    if (num(ShowThumb)) {
        if (thumb.handle)
            draw_strip(thumb, dc, l.thumb, vertical, num(ShowThumbEnds), num(ShowThumbCenter), num(ThumbDrawing));
        else {
            fill(dc, l.thumb, GetSysColor(COLOR_BTNFACE));
            DrawEdge(dc, &l.thumb, pressed == 2 ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT);
        }
    }
    if (num(ShowEnds)) {
        if (ends.handle) {
            int count = ImageList_GetImageCount(ends.handle);
            draw_image(ends, dc, l.first, pressed == 1 && count >= 4 ? 1 : 0, 2);
            draw_image(ends, dc, l.last, count >= 4 ? (pressed == 3 ? 3 : 2) : count > 1 ? 1 : 0, 2);
        } else {
            DrawFrameControl(dc, &l.first, DFC_SCROLL,
                             (vertical ? DFCS_SCROLLUP : DFCS_SCROLLLEFT) | (pressed == 1 ? DFCS_PUSHED : 0));
            DrawFrameControl(dc, &l.last, DFC_SCROLL,
                             (vertical ? DFCS_SCROLLDOWN : DFCS_SCROLLRIGHT) | (pressed == 3 ? DFCS_PUSHED : 0));
        }
    }
    if (num(ShowPercentText)) {
        double span = std::max(1.0, double(num(MaxValue)) - num(MinValue));
        auto text =
            std::to_wstring(int(100 * std::clamp((double(num(Value)) - num(MinValue)) / span, 0.0, 1.0))) + L"%";
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, COLORREF(num(TextColor)));
        SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        DrawTextW(dc, text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}
void Bar::change_value(int next) {
    next = std::clamp(next, num(MinValue), std::max(num(MinValue), num(MaxValue)));
    if (num(Value) == next)
        return;
    num(Value) = next;
    InvalidateRect(window, nullptr, FALSE);
    fire(0);
}
int Bar::pixel_to_value(POINT pt) {
    auto l = layout();
    bool y = num(Direction) != 0;
    int min = y ? l.track.top : l.track.left,
        length = y ? l.track.bottom - l.track.top : l.track.right - l.track.left;
    int width = y ? l.thumb.bottom - l.thumb.top : l.thumb.right - l.thumb.left;
    auto f = std::clamp(double((y ? pt.y : pt.x) - min - drag_offset) /
                            std::max(1, length - (num(ShowThumb) ? width : 0)),
                        0.0, 1.0);
    return int(num(MinValue) + f * (double(num(MaxValue)) - num(MinValue)));
}
Reply Bar::message(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_PAINT) {
        PAINTSTRUCT p{};
        auto dc = BeginPaint(window, &p);
        draw(dc);
        EndPaint(window, &p);
        return 0;
    }
    if (m == WM_PRINTCLIENT) {
        draw(reinterpret_cast<HDC>(w));
        return 0;
    }
    POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    auto step = [&](int delta) {
        change_value(int(std::clamp(int64_t(num(Value)) + delta, int64_t(INT_MIN), int64_t(INT_MAX))));
    };
    if (m == WM_LBUTTONDOWN && !id.design && num(AllowUserAdjust)) {
        SetFocus(window);
        SetCapture(window);
        auto r = layout();
        if (PtInRect(&r.first, pt)) {
            pressed = 1;
            step(-num(LineChange));
        } else if (PtInRect(&r.last, pt)) {
            pressed = 3;
            step(num(LineChange));
        } else if (num(ShowThumb) && PtInRect(&r.thumb, pt)) {
            pressed = 2;
            preview = num(Value);
            drag_offset = num(Direction) ? pt.y - r.thumb.top : pt.x - r.thumb.left;
        } else {
            pressed = 4;
            step((num(Direction) ? pt.y < r.thumb.top : pt.x < r.thumb.left) ? -num(PageChange) : num(PageChange));
        }
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (m == WM_MOUSEMOVE && pressed == 2) {
        preview = pixel_to_value(pt);
        if (num(AllowTracking))
            change_value(preview);
        else
            InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (m == WM_LBUTTONUP && pressed) {
        int action = std::exchange(pressed, 0);
        ReleaseCapture();
        if (action == 2)
            change_value(pixel_to_value(pt));
        else if (action == 1 || action == 3)
            fire(action == 1 ? 1 : 2);
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (m == WM_CAPTURECHANGED) {
        pressed = 0;
        InvalidateRect(window, nullptr, FALSE);
    }
    if (m == WM_KEYDOWN && num(AllowUserAdjust)) {
        switch (w) {
        case VK_LEFT:
        case VK_UP:
            step(-num(LineChange));
            return 0;
        case VK_RIGHT:
        case VK_DOWN:
            step(num(LineChange));
            return 0;
        case VK_PRIOR:
            step(-num(PageChange));
            return 0;
        case VK_NEXT:
            step(num(PageChange));
            return 0;
        case VK_HOME:
            change_value(num(MinValue));
            return 0;
        case VK_END:
            change_value(num(MaxValue));
            return 0;
        }
    }
    return {};
}
} // namespace iext6