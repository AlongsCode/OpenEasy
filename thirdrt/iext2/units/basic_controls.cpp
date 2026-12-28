#include "controls.hpp"
#include "image.hpp"
#include <windowsx.h>
#include <vfw.h>
#include <cstdio>
#include <mmsystem.h>
#include <gdiplus.h>
#pragma comment(lib, "gdiplus.lib")
namespace iext2 {
namespace {
// [local-patch] GDI+ 抗锯齿圆角：GDI 的 RoundRect 与窗口区域裁剪都是硬边，半径一大就有台阶
bool gdip_ready() {
    static ULONG_PTR token = 0;
    static bool ok = [] {
        Gdiplus::GdiplusStartupInput input;
        return Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;
    }();
    return ok;
}

void gdip_round_rect(Gdiplus::GraphicsPath &path, float x, float y, float w, float h, float r) {
    const float d = r * 2.0f;
    path.Reset();
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

// 取按钮外侧若干采样点，出现最多的颜色即父窗口背景色（设计器里也能取到窗体底色）
COLORREF parent_around(HWND wnd, int radius) {
    RECT r{};
    GetWindowRect(wnd, &r);
    const int inset = std::max(2, radius / 2);
    const POINT probes[4] = {
        {r.left - 3, r.top + inset}, {r.right + 3, r.top + inset},
        {r.left + inset, r.top - 3}, {r.left + inset, r.bottom + 3}};
    HDC screen = GetDC(nullptr);
    COLORREF best = CLR_INVALID;
    int best_hits = 0;
    for (const POINT &p : probes) {
        const COLORREF c = GetPixel(screen, p.x, p.y);
        if (c == CLR_INVALID) continue;
        int hits = 0;
        for (const POINT &q : probes) {
            const COLORREF d = GetPixel(screen, q.x, q.y);
            if (d != CLR_INVALID && RGB(GetRValue(d), GetGValue(d), GetBValue(d)) ==
                                          RGB(GetRValue(c), GetGValue(c), GetBValue(c)))
                ++hits;
        }
        if (hits > best_hits) {
            best_hits = hits;
            best = RGB(GetRValue(c), GetGValue(c), GetBValue(c));
        }
    }
    ReleaseDC(nullptr, screen);
    return best == CLR_INVALID ? GetSysColor(COLOR_BTNFACE) : best;
}
} // namespace

void SuperBtn::after_change(int p) {
    if (p == PicDisabled || p == TransColorDisabled)
        version = 2;
}
void SuperBtn::apply(int p) {
    if (p == -1 || p == Caption)
        SetWindowTextW(window, edk::os::to_wide(str(Caption)).c_str());
    if (p == -1 || p == Font)
        set_font(Font);
    if (p == CheckBox || p == DefaultStyle)
        restyle(BS_TYPEMASK | BS_PUSHLIKE);
    if (p == -1 || p == Checked)
        SendMessageW(window, BM_SETCHECK, num(Checked) ? BST_CHECKED : BST_UNCHECKED, 0);
    if (p == -1 || p == ToolTip) {
        if (!tip)
            tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP, 0, 0, 0, 0,
                                  window, nullptr, nullptr, nullptr);
        TOOLINFOW ti{sizeof ti};
        ti.hwnd = window;
        ti.uId = reinterpret_cast<UINT_PTR>(window);
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        SendMessageW(tip, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
        tip_text = edk::os::to_wide(str(ToolTip));
        ti.lpszText = tip_text.data();
        if (!tip_text.empty())
            SendMessageW(tip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    }
    update_region();
    InvalidateRect(window, nullptr, TRUE);
}
// [local-patch] 圆角改用 GDI+ 抗锯齿绘制，窗口不再做区域裁剪（裁剪是硬边，会出锯齿）
void SuperBtn::update_region() {
    if (!window || !IsWindow(window))
        return;
    SetWindowRgn(window, nullptr, TRUE);
}
void SuperBtn::snapshot(int p) {
    if ((p == Checked || p == -1) && num(CheckBox))
        num(Checked) = SendMessageW(window, BM_GETCHECK, 0, 0) == BST_CHECKED;
}
Reply SuperBtn::parent(UINT msg, WPARAM w, LPARAM) {
    if (msg == WM_COMMAND && HIWORD(w) == BN_CLICKED) {
        snapshot(Checked);
        if (!blob(ClickSound).empty())
            PlaySoundA(reinterpret_cast<const char *>(blob(ClickSound).data()), nullptr,
                       SND_MEMORY | SND_SYNC | SND_NODEFAULT);
        else if (num(StandardSound))
            MessageBeep(MB_OK);
        fire(0);
    }
    return {};
}
Reply SuperBtn::message(UINT msg, WPARAM, LPARAM) {
    if (msg == WM_SIZE) {
        update_region();
        return {};
    }
    if (msg == WM_MOUSEMOVE) {
        TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, window, 0};
        TrackMouseEvent(&e);
        InvalidateRect(window, nullptr, FALSE);
    }
    if (msg == WM_MOUSELEAVE)
        InvalidateRect(window, nullptr, FALSE);
    if (msg != WM_PAINT)
        return {};
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(window, &ps);
    RECT r{};
    GetClientRect(window, &r);
    POINT pt{};
    GetCursorPos(&pt);
    ScreenToClient(window, &pt);
    bool hot = PtInRect(&r, pt), focus = GetFocus() == window, enabled = IsWindowEnabled(window);
    bool pressed = (SendMessageW(window, BM_GETSTATE, 0, 0) & BST_PUSHED) || num(Checked);
    int fg = num(DefaultColor) ? GetSysColor(enabled ? COLOR_BTNTEXT : COLOR_GRAYTEXT)
                               : num(hot     ? FgColorIn
                                     : focus ? FgColorFocus
                                             : FgColorOut);
    int bg = num(DefaultColor) ? GetSysColor(COLOR_BTNFACE)
                               : num(hot     ? BkColorIn
                                     : focus ? BkColorFocus
                                             : BkColorOut);
    const int box_w = r.right - r.left;
    const int box_h = r.bottom - r.top;
    const int radius = std::clamp<int>(num(CornerRadius), 0, std::min(box_w, box_h) / 2);
    const COLORREF face = bg == default_color ? GetSysColor(COLOR_BTNFACE) : static_cast<COLORREF>(bg);
    const COLORREF border_clr = GetSysColor(enabled ? COLOR_BTNSHADOW : COLOR_GRAYTEXT);
    bool painted = false;
    if (radius > 0 && box_w > 2 && box_h > 2 && gdip_ready()) {
        Gdiplus::Bitmap canvas(box_w, box_h, PixelFormat32bppPARGB);
        {
            Gdiplus::Graphics g(&canvas);
            const COLORREF around = parent_around(window, radius);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            g.Clear(Gdiplus::Color(255, GetRValue(around), GetGValue(around), GetBValue(around)));
            COLORREF fill_clr = face;
            if (pressed && enabled)
                fill_clr = RGB(GetRValue(face) * 86 / 100, GetGValue(face) * 86 / 100, GetBValue(face) * 86 / 100);
            const bool has_border = num(DrawBorder) != 0;
            const float pad = has_border ? 0.5f : 0.0f;
            Gdiplus::GraphicsPath path;
            gdip_round_rect(path, pad, pad, static_cast<float>(box_w - 1) - pad * 2.0f,
                            static_cast<float>(box_h - 1) - pad * 2.0f,
                            std::max(0.0f, static_cast<float>(radius) - pad));
            Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(fill_clr), GetGValue(fill_clr),
                                                     GetBValue(fill_clr)));
            g.FillPath(&brush, &path);
            if (has_border) {
                Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(border_clr), GetGValue(border_clr),
                                                GetBValue(border_clr)), 1.0f);
                g.DrawPath(&pen, &path);
            }
        }
        Gdiplus::Graphics target(dc);
        target.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        target.DrawImage(&canvas, 0, 0, box_w, box_h);
        painted = true;
    }
    if (!painted) {
        SetDCBrushColor(dc, face);
        FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
        if (num(DrawBorder))
            DrawEdge(dc, &r, pressed ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_ADJUST);
    }
    int p = !enabled && !blob(PicDisabled).empty() ? PicDisabled : hot && !blob(PicIn).empty() ? PicIn : PicOut;
    Image img(blob(p));
    auto label = edk::os::to_wide(str(Caption));
    SetTextColor(dc, fg);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    if (img.valid()) {
        int w = std::min<int>(img.width(), r.right - r.left), h = std::min<int>(img.height(), r.bottom - r.top);
        int x = label.empty() || num(AlignStyle) == 1 || num(AlignStyle) == 3 ? (r.left + r.right - w) / 2
                : num(AlignStyle) == 2                                        ? r.right - w
                                                                              : r.left;
        int y = num(AlignStyle) == 1 && !label.empty() ? r.top : (r.top + r.bottom - h) / 2;
        img.draw(dc, {x, y, x + w, y + h}, 0, num(p + 1));
        if (num(AlignStyle) == 0)
            r.left += w;
        else if (num(AlignStyle) == 2)
            r.right -= w;
        else if (num(AlignStyle) == 1)
            r.top += h;
    }
    DrawTextW(dc, label.c_str(), -1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    if (focus && num(DrawFocus))
        DrawFocusRect(dc, &r);
    EndPaint(window, &ps);
    return 0;
}
void IPEditBox::apply(int p) {
    if (p == -1 || p == Font)
        set_font(Font);
    if (p == -1 || p == IPAddress) {
        unsigned a, b, c, d;
        char tail;
        if (sscanf_s(str(IPAddress).c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail, 1) == 4 &&
            (a | b | c | d) <= 255)
            SendMessageW(window, IPM_SETADDRESS, 0, MAKEIPADDRESS(a, b, c, d));
        else
            SendMessageW(window, IPM_CLEARADDRESS, 0, 0);
    }
}
void IPEditBox::snapshot(int p) {
    if (p != -1 && p != IPAddress)
        return;
    DWORD a{};
    if (SendMessageW(window, IPM_GETADDRESS, 0, (LPARAM)&a) == 0) {
        str(IPAddress).clear();
        return;
    }
    char s[16];
    sprintf_s(s, "%u.%u.%u.%u", FIRST_IPADDRESS(a), SECOND_IPADDRESS(a), THIRD_IPADDRESS(a), FOURTH_IPADDRESS(a));
    str(IPAddress) = s;
}
Reply IPEditBox::parent(UINT m, WPARAM, LPARAM l) {
    if (m == WM_NOTIFY && reinterpret_cast<NMHDR *>(l)->code == IPN_FIELDCHANGED)
        fire(0);
    return {};
}
void SplitterBar::apply(int) {
    InvalidateRect(window, nullptr, TRUE);
}
Reply SplitterBar::message(UINT m, WPARAM w, LPARAM l) {
    const bool vertical = num(Orientation) != 0;
    if (m == WM_SETCURSOR) {
        SetCursor(LoadCursorW(nullptr, vertical ? IDC_SIZEWE : IDC_SIZENS));
        return TRUE;
    }
    if (m == WM_LBUTTONDOWN) {
        GetCursorPos(&drag_start);
        SetCapture(window);
        return 0;
    }
    if ((m == WM_RBUTTONDOWN || (m == WM_KEYDOWN && w == VK_ESCAPE)) && GetCapture() == window) {
        ReleaseCapture();
        return 0;
    }
    if (m == WM_LBUTTONUP && GetCapture() == window) {
        ReleaseCapture();
        RECT r{}, bounds{};
        GetWindowRect(window, &r);
        MapWindowPoints(nullptr, owner, (POINT *)&r, 2);
        GetClientRect(owner, &bounds);
        POINT end{};
        GetCursorPos(&end);
        int old = vertical ? r.left : r.top;
        int pos = std::clamp<int>(
            old + (vertical ? end.x - drag_start.x : end.y - drag_start.y), 0,
            std::max<LONG>(0, vertical ? bounds.right - (r.right - r.left) : bounds.bottom - (r.bottom - r.top)));
        if (pos != old)
            fire(0, {old, pos});
        return 0;
    }
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        auto dc = BeginPaint(window, &ps);
        RECT r;
        GetClientRect(window, &r);
        SetDCBrushColor(dc, num(BackColor) == default_color ? GetSysColor(COLOR_BTNFACE) : num(BackColor));
        FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
        EndPaint(window, &ps);
        return 0;
    }
    return {};
}
} // namespace iext2
