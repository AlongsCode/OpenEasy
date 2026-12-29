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

// 父窗口类背景画刷的颜色。比屏幕采样可靠：不受遮挡、未绘制、邻近控件干扰。
COLORREF class_bg(HWND parent) {
    HBRUSH brush = reinterpret_cast<HBRUSH>(GetClassLongPtrW(parent, GCLP_HBRBACKGROUND));
    if (brush == nullptr)
        return CLR_INVALID;
    LOGBRUSH lb{};
    if (GetObjectW(brush, sizeof lb, &lb) != sizeof lb || lb.lbStyle != BS_SOLID)
        return CLR_INVALID;
    return lb.lbColor;
}

// 取按钮外侧若干采样点，出现最多的颜色即父窗口背景色（设计器里也能取到窗体底色）。
// 注意：GetPixel 在屏幕 DC 上每次都要锁显示表面，开销极大（单次可达数十毫秒），
// 所以改成「一次 BitBlt 抓一小块 → 在本地 DIB 上读像素」，并按父窗口缓存结果。
COLORREF parent_around(HWND wnd, int radius) {
    static struct {
        HWND parent;
        COLORREF color;
    } s_cache[8]{};
    static int s_next = 0;
    const COLORREF fallback = GetSysColor(COLOR_BTNFACE);
    HWND parent = GetParent(wnd);
    if (parent) {
        for (const auto &entry : s_cache)
            if (entry.parent == parent && entry.color != CLR_INVALID)
                return entry.color;
        // 类背景是纯色画刷时直接用它，避免采样偏差（差几个色阶就会显出方角）
        if (const COLORREF exact = class_bg(parent); exact != CLR_INVALID) {
            s_cache[s_next].parent = parent;
            s_cache[s_next].color = exact;
            s_next = (s_next + 1) % 8;
            return exact;
        }
    }
    RECT r{};
    GetWindowRect(wnd, &r);
    if (r.right - r.left <= 0 || r.bottom - r.top <= 0)
        return fallback;
    const int inset = std::max(2, radius / 2);
    const int cw = (r.right - r.left) + 8;
    const int ch = (r.bottom - r.top) + 8;
    const int pts[4][2] = {{1, 4 + inset}, {cw - 2, 4 + inset}, {4 + inset, 1},
                           {4 + inset, ch - 2}};
    COLORREF result = fallback;
    bool sampled = false;

    // 从任一源 DC 抓 cw x ch 的区域，取四个采样点的众数色
    auto grab = [&](HDC src, int src_x, int src_y) -> bool {
        HDC mem = CreateCompatibleDC(src);
        if (mem == nullptr)
            return false;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = cw;
        bi.bmiHeader.biHeight = -ch;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        bool ok = false;
        if (dib && bits) {
            HGDIOBJ old = SelectObject(mem, dib);
            if (BitBlt(mem, 0, 0, cw, ch, src, src_x, src_y, SRCCOPY)) {
                const auto *px = static_cast<const uint32_t *>(bits);
                int best_hits = 0;
                for (int i = 0; i < 4; ++i) {
                    const uint32_t c = px[pts[i][1] * cw + pts[i][0]] & 0x00FFFFFFu;
                    int hits = 0;
                    for (int j = 0; j < 4; ++j)
                        if ((px[pts[j][1] * cw + pts[j][0]] & 0x00FFFFFFu) == c)
                            ++hits;
                    if (hits > best_hits) {
                        best_hits = hits;
                        result = RGB((c >> 16) & 0xFFu, (c >> 8) & 0xFFu, c & 0xFFu);
                    }
                }
                ok = best_hits > 0;
            }
            SelectObject(mem, old);
        }
        if (dib)
            DeleteObject(dib);
        DeleteDC(mem);
        return ok;
    };

    HDC screen = GetDC(nullptr);
    if (screen) {
        sampled = grab(screen, r.left - 4, r.top - 4);
        ReleaseDC(nullptr, screen);
    }
    // 设计宿主把窗体放在屏幕外，屏幕像素全是黑的；此时改从父窗口 DC 抓，
    // 父窗口 DC 也不可用时按白底处理（设计器画布默认白底）
    const bool offscreen = r.right < 0 || r.bottom < 0 || r.left > 32000 || r.top > 32000;
    if (offscreen && (!sampled || result == RGB(0, 0, 0))) {
        bool from_parent = false;
        if (parent) {
            HDC pdc = GetDCEx(parent, nullptr, DCX_CACHE | DCX_CLIPCHILDREN);
            if (pdc) {
                POINT org{0, 0};
                ClientToScreen(wnd, &org);
                ScreenToClient(parent, &org);
                from_parent = grab(pdc, org.x - 4, org.y - 4) && result != RGB(0, 0, 0);
                ReleaseDC(parent, pdc);
            }
        }
        if (!from_parent) {
            result = RGB(255, 255, 255);
            sampled = true;
        }
    }
    if (parent) {
        s_cache[s_next].parent = parent;
        s_cache[s_next].color = result;
        s_next = (s_next + 1) % 8;
    }
    return result;
}

// 把父窗口真正把自己画一遍（WM_PRINTCLIENT），直接拿到按钮底下的真实背景像素。
// 这样圆角外侧（四个角）与父窗口完全一致，任何色差造成的方角都不会出现；
// 父窗口不响应时返回 false，调用方退回纯色填充。
bool paint_parent_backdrop(HDC dc, HWND window, int w, int h) {
    thread_local bool busy = false;
    HWND parent = GetParent(window);
    if (parent == nullptr || busy)
        return false;
    struct BusyGuard {
        bool &flag;
        explicit BusyGuard(bool &f) : flag(f) { flag = true; }
        ~BusyGuard() { flag = false; }
    } guard{busy};
    const COLORREF sentinel = RGB(0xFF, 0x00, 0xFF);
    HBRUSH brush = CreateSolidBrush(sentinel);
    RECT rc{0, 0, w, h};
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
    POINT org{0, 0};
    ClientToScreen(window, &org);
    ScreenToClient(parent, &org);
    const int saved = SaveDC(dc);
    SetViewportOrgEx(dc, -org.x, -org.y, nullptr);
    DWORD_PTR result = 0;
    SendMessageTimeoutW(parent, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc),
                        PRF_CLIENT | PRF_ERASEBKGND, SMTO_ABORTIFHUNG | SMTO_NORMAL, 200, &result);
    RestoreDC(dc, saved);
    // 四个角一定落在圆角外面：只要有一角不再是哨兵色，就说明父窗口确实画了背景
    for (int i = 0; i < 4; ++i) {
        const int x = (i & 1) ? w - 1 : 0;
        const int y = (i & 2) ? h - 1 : 0;
        if (GetPixel(dc, x, y) != sentinel)
            return true;
    }
    return false;
}

// 圆角按钮的离屏缓存：只在尺寸/位置/配色/状态变化时重画一次，WM_PAINT 只做一次 BitBlt
struct RoundCache {
    HDC dc{};
    HBITMAP bmp{};
    HBITMAP old{};
    HWND parent{};
    int org_x{};
    int org_y{};
    int w{};
    int h{};
    int radius{};
    COLORREF face{};
    COLORREF border{};
    bool has_border{};
};

void round_cache_release(RoundCache *&cache) {
    if (cache == nullptr)
        return;
    if (cache->dc) {
        if (cache->old)
            SelectObject(cache->dc, cache->old);
        DeleteDC(cache->dc);
    }
    if (cache->bmp)
        DeleteObject(cache->bmp);
    delete cache;
    cache = nullptr;
}

bool paint_round_button(RoundCache *&cache, HWND window, HDC target, int w, int h, int radius,
                        COLORREF face, COLORREF border, bool has_border, bool dimmed) {
    if (cache == nullptr)
        cache = new RoundCache{};
    COLORREF fill = face;
    if (dimmed)
        fill = RGB(GetRValue(face) * 86 / 100, GetGValue(face) * 86 / 100, GetBValue(face) * 86 / 100);
    HWND parent = GetParent(window);
    POINT org{0, 0};
    if (parent) {
        ClientToScreen(window, &org);
        ScreenToClient(parent, &org);
    }
    const bool reuse = cache->dc != nullptr && cache->parent == parent &&
                       cache->org_x == org.x && cache->org_y == org.y &&
                       cache->w == w && cache->h == h &&
                       cache->radius == radius && cache->face == fill && cache->border == border &&
                       cache->has_border == has_border;
    if (!reuse) {
        HDC screen = GetDC(nullptr);
        if (cache->dc == nullptr)
            cache->dc = CreateCompatibleDC(screen);
        else if (cache->bmp) {
            SelectObject(cache->dc, cache->old);
            DeleteObject(cache->bmp);
        }
        // 用 DIB section（纯内存）而不是 DDB，避免每次重建都走显示驱动分配
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = w;
        bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        cache->bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, screen);
        if (cache->bmp == nullptr)
            return false;
        cache->old = static_cast<HBITMAP>(SelectObject(cache->dc, cache->bmp));
        const COLORREF around = parent_around(window, radius);
        // 先铺底：优先让父窗口把自己画一遍（四角与父窗口像素完全一致，彻底没有方角），
        // 父窗口不响应 WM_PRINTCLIENT 时才退回纯色填充。
        if (!paint_parent_backdrop(cache->dc, window, w, h)) {
            HBRUSH brush = CreateSolidBrush(around);
            RECT rc{0, 0, w, h};
            FillRect(cache->dc, &rc, brush);
            DeleteObject(brush);
        }
        // 4 倍超采样再降采样：单层 GDI+ 抗锯齿在「饱和色 → 白底」的边缘只有约 1px 过渡，
        // 看起来像硬切的直线；超采样能得到多级过渡，深色填充的圆角也显得圆润。
        // 源位图四周各留 1 目标像素的余量，降采样只取中间区域，避免双三次采样越界
        // 产生「方形底边」的浅色描边。圆角外侧保持全透明，靠合成叠到底图上，
        // 因此四角颜色就是父窗口的真实像素，不存在任何色差方框。
        constexpr int kScale = 4;
        const int margin = kScale;
        Gdiplus::Bitmap big(w * kScale + margin * 2, h * kScale + margin * 2, PixelFormat32bppPARGB);
        {
            Gdiplus::Graphics g(&big);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            g.Clear(Gdiplus::Color(0, 0, 0, 0));
            g.ScaleTransform(static_cast<float>(kScale), static_cast<float>(kScale));
            g.TranslateTransform(1.0f, 1.0f);
            const float pad = has_border ? 0.5f : 0.0f;
            Gdiplus::GraphicsPath path;
            gdip_round_rect(path, pad, pad, static_cast<float>(w - 1) - pad * 2.0f,
                            static_cast<float>(h - 1) - pad * 2.0f,
                            std::max(0.0f, static_cast<float>(radius) - pad));
            Gdiplus::SolidBrush brush(
                Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
            g.FillPath(&brush, &path);
            if (has_border) {
                Gdiplus::Pen pen(
                    Gdiplus::Color(255, GetRValue(border), GetGValue(border), GetBValue(border)), 1.0f);
                g.DrawPath(&pen, &path);
            }
            g.Flush();
        }
        // SourceOver（默认）：把带 alpha 的圆角形状叠在底图上，边缘与底图自然融合
        {
            Gdiplus::Graphics g(cache->dc);
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            g.DrawImage(&big, Gdiplus::Rect(0, 0, w, h), margin, margin, w * kScale, h * kScale,
                        Gdiplus::UnitPixel);
            g.Flush();
        }
        cache->parent = parent;
        cache->org_x = org.x;
        cache->org_y = org.y;
        cache->w = w;
        cache->h = h;
        cache->radius = radius;
        cache->face = fill;
        cache->border = border;
        cache->has_border = has_border;
    }
    BitBlt(target, 0, 0, w, h, cache->dc, 0, 0, SRCCOPY);
    return true;
}

void fill_solid_rect(HDC dc, int x, int y, int w, int h, COLORREF color) {
    if (w <= 0 || h <= 0)
        return;
    RECT rc{x, y, x + w, y + h};
    SetBkColor(dc, color);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &rc, nullptr, 0, nullptr);
}

void draw_3d_rect(HDC dc, const RECT &r, COLORREF top_left, COLORREF bottom_right) {
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w <= 0 || h <= 0)
        return;
    fill_solid_rect(dc, r.left, r.top, w - 1, 1, top_left);
    fill_solid_rect(dc, r.left, r.top, 1, h - 1, top_left);
    fill_solid_rect(dc, r.right - 1, r.top, 1, h, bottom_right);
    fill_solid_rect(dc, r.left, r.bottom - 1, w, 1, bottom_right);
}

bool draw_xp_button_bg(HWND window, HDC dc, const RECT &r, bool enabled, bool pressed, bool hot, bool def_btn) {
    using OpenThemeFn = HANDLE(WINAPI *)(HWND, LPCWSTR);
    using CloseThemeFn = HRESULT(WINAPI *)(HANDLE);
    using DrawBgFn = HRESULT(WINAPI *)(HANDLE, HDC, int, int, LPCRECT, LPCRECT);
    static HMODULE mod = LoadLibraryW(L"uxtheme.dll");
    static auto open_fn = mod ? reinterpret_cast<OpenThemeFn>(GetProcAddress(mod, "OpenThemeData")) : nullptr;
    static auto close_fn = mod ? reinterpret_cast<CloseThemeFn>(GetProcAddress(mod, "CloseThemeData")) : nullptr;
    static auto draw_fn = mod ? reinterpret_cast<DrawBgFn>(GetProcAddress(mod, "DrawThemeBackground")) : nullptr;
    if (!open_fn || !close_fn || !draw_fn)
        return false;
    HANDLE theme = open_fn(window, L"BUTTON");
    if (!theme)
        return false;
    constexpr int bp_pushbutton = 1;
    constexpr int pbs_normal = 1;
    constexpr int pbs_hot = 2;
    constexpr int pbs_pressed = 3;
    constexpr int pbs_disabled = 4;
    constexpr int pbs_defaulted = 5;
    const int state = !enabled  ? pbs_disabled
                      : pressed ? pbs_pressed
                      : hot     ? pbs_hot
                      : def_btn ? pbs_defaulted
                                : pbs_normal;
    const HRESULT hr = draw_fn(theme, dc, bp_pushbutton, state, &r, nullptr);
    close_fn(theme);
    return SUCCEEDED(hr);
}
} // namespace

void SuperBtn::after_change(int p) {
    if ((p == PicDisabled || p == TransColorDisabled) && version < 2)
        version = 2;
    if (p == CornerRadius && version < 3)
        version = 3;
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
Reply SuperBtn::message(UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCDESTROY) {
        auto *cache = static_cast<RoundCache *>(paint_cache);
        round_cache_release(cache);
        paint_cache = cache;
    }
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_SIZE) {
        update_region();
        return {};
    }
    if (msg == WM_MOVE && num(CornerRadius) > 0) {
        InvalidateRect(window, nullptr, FALSE);
        return {};
    }
    if (msg == WM_MOUSEMOVE) {
        if (!hovered) {
            hovered = true;
            TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, window, 0};
            TrackMouseEvent(&e);
            InvalidateRect(window, nullptr, FALSE);
        }
        return {};
    }
    if (msg == WM_MOUSELEAVE) {
        if (hovered) {
            hovered = false;
            InvalidateRect(window, nullptr, FALSE);
        }
        return {};
    }
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_ENABLE:
    case WM_CAPTURECHANGED:
    case BM_SETSTATE:
    case BM_SETCHECK: {
        if (msg == WM_ENABLE && !w)
            hovered = false;
        const LRESULT res = DefSubclassProc(window, msg, w, l);
        if (IsWindow(window)) {
            InvalidateRect(window, nullptr, FALSE);
            if (IsWindowVisible(window))
                UpdateWindow(window);
        }
        return res;
    }
    default:
        break;
    }
    const bool is_print = (msg == WM_PRINTCLIENT);
    if (msg != WM_PAINT && !is_print)
        return {};
    PAINTSTRUCT ps{};
    HDC dc = is_print ? reinterpret_cast<HDC>(w) : BeginPaint(window, &ps);
    if (!dc)
        return 0;
    const int saved_dc = SaveDC(dc);
    RECT client_rc{};
    GetClientRect(window, &client_rc);
    RECT r = client_rc;
    const bool enabled = IsWindowEnabled(window) != FALSE;
    const bool hot = !is_print && enabled && hovered;
    const bool focus = !is_print && GetFocus() == window;
    const bool pressed = ((SendMessageW(window, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0) ||
                         (num(CheckBox) && num(Checked));
    const int btn_style = num(BtnStyle); // 0=平面风格, 1=立体风格, 2=XP风格
    const bool is_flat = (btn_style == 0);
    const bool is_3d = (btn_style == 1);
    const bool is_xp = (btn_style == 2);
    const bool is_default = (num(DefaultStyle) == 1 && !num(CheckBox));
    const int fg = num(DefaultColor) ? GetSysColor(enabled ? COLOR_BTNTEXT : COLOR_GRAYTEXT)
                                     : (!enabled ? GetSysColor(COLOR_GRAYTEXT)
                                                 : num(hot     ? FgColorIn
                                                       : focus ? FgColorFocus
                                                               : FgColorOut));
    const int bg = num(DefaultColor) ? GetSysColor(COLOR_BTNFACE)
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
        auto *cache = static_cast<RoundCache *>(paint_cache);
        const bool draw_round_border = is_3d || (num(DrawBorder) != 0 && (!is_flat || hot || pressed));
        painted = paint_round_button(cache, window, dc, box_w, box_h, radius, face, border_clr,
                                     draw_round_border, pressed && enabled);
        paint_cache = cache;
    }
    if (!painted) {
        fill_solid_rect(dc, r.left, r.top, box_w, box_h, face);
        if (is_flat) {
            if (num(DrawBorder) && (hot || pressed)) {
                draw_3d_rect(dc, r, GetSysColor(pressed ? COLOR_BTNSHADOW : COLOR_BTNHILIGHT),
                             GetSysColor(pressed ? COLOR_BTNHILIGHT : COLOR_BTNSHADOW));
                InflateRect(&r, -1, -1);
            }
        } else if (is_3d) {
            if (is_default) {
                draw_3d_rect(dc, r, GetSysColor(COLOR_WINDOWFRAME), GetSysColor(COLOR_WINDOWFRAME));
                InflateRect(&r, -1, -1);
            }
            DrawEdge(dc, &r, pressed ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_ADJUST);
        } else if (is_xp) {
            if (num(DrawBorder) || hot || pressed) {
                const bool themed =
                    num(DefaultColor) != 0 && draw_xp_button_bg(window, dc, r, enabled, pressed, hot, is_default);
                if (!themed) {
                    const COLORREF xp_border = !enabled           ? GetSysColor(COLOR_GRAYTEXT)
                                               : (hot || pressed) ? RGB(0, 120, 215)
                                                                  : RGB(0, 60, 116);
                    draw_3d_rect(dc, r, xp_border, xp_border);
                }
                InflateRect(&r, -2, -2);
            }
        } else if (num(DrawBorder)) {
            DrawEdge(dc, &r, pressed ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_ADJUST);
        }
    }
    if (pressed && enabled)
        OffsetRect(&r, num(PressStyle) == 0 ? 1 : 0, 1);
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
    if (focus && (is_3d || num(DrawFocus))) {
        RECT focus_rc = client_rc;
        InflateRect(&focus_rc, -3, -3);
        if (focus_rc.right > focus_rc.left && focus_rc.bottom > focus_rc.top)
            DrawFocusRect(dc, &focus_rc);
    }
    if (saved_dc)
        RestoreDC(dc, saved_dc);
    if (!is_print)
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
    if (m == WM_PAINT || m == WM_PRINTCLIENT) {
        const bool is_print = (m == WM_PRINTCLIENT);
        PAINTSTRUCT ps{};
        HDC dc = is_print ? reinterpret_cast<HDC>(w) : BeginPaint(window, &ps);
        if (!dc)
            return 0;
        RECT r{};
        GetClientRect(window, &r);
        SetDCBrushColor(dc, num(BackColor) == default_color ? GetSysColor(COLOR_BTNFACE) : num(BackColor));
        FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
        if (!is_print)
            EndPaint(window, &ps);
        return 0;
    }
    return {};
}
} // namespace iext2
