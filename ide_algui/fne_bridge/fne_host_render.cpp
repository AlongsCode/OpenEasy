// 独立沙盒宿主：纯 CPU GDI / PrintWindow / DIB 离屏渲染、点阵画刷、设计菜单栏子类与消息泵

#include "fne_host_internal.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cwchar>

namespace easycore_ide::fne_host {

namespace {

void paint_design_menu_bar(HWND hwnd, HDC hdc, const LiveForm* form) {
    if (!hwnd || !hdc || !form || form->design_menu_titles.empty()) return;
    RECT wr{}, cr{};
    POINT c0{0, 0};
    if (!::GetWindowRect(hwnd, &wr) || !::GetClientRect(hwnd, &cr) || !::ClientToScreen(hwnd, &c0)) return;
    const int bar_left   = static_cast<int>(c0.x - wr.left);
    const int bar_right  = bar_left + static_cast<int>(cr.right - cr.left);
    const int bar_bottom = static_cast<int>(c0.y - wr.top);
    const int bar_top    = bar_bottom - kDesignMenuBarHeight;
    if (bar_right <= bar_left || bar_top < 0) return;

    const RECT bar_rc{bar_left, bar_top, bar_right, bar_bottom};
    HBRUSH bg = ::CreateSolidBrush(::GetSysColor(COLOR_MENU));
    ::FillRect(hdc, &bar_rc, bg);
    ::DeleteObject(bg);

    HPEN line_pen = ::CreatePen(PS_SOLID, 1, RGB(212, 212, 212));
    HGDIOBJ old_pen = ::SelectObject(hdc, line_pen);
    ::MoveToEx(hdc, bar_left, bar_bottom - 1, nullptr);
    ::LineTo(hdc, bar_right, bar_bottom - 1);
    ::SelectObject(hdc, old_pen);
    ::DeleteObject(line_pen);

    static HFONT s_menu_font = []() {
        LOGFONTW lf{};
        lf.lfHeight = -12;
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
        return ::CreateFontIndirectW(&lf);
    }();
    HGDIOBJ old_font = s_menu_font ? ::SelectObject(hdc, s_menu_font) : nullptr;
    ::SetBkMode(hdc, TRANSPARENT);
    ::SetTextColor(hdc, ::GetSysColor(COLOR_MENUTEXT));

    int x = bar_left + 7;
    for (const auto& title : form->design_menu_titles) {
        if (x >= bar_right - 4) break;
        RECT calc{0, 0, 0, kDesignMenuBarHeight};
        ::DrawTextW(hdc, title.c_str(), -1, &calc, DT_CALCRECT | DT_SINGLELINE);
        const int tw = static_cast<int>(calc.right - calc.left);
        RECT item_rc{x, bar_top, std::min(bar_right - 2, x + tw + 4), bar_bottom - 1};
        ::DrawTextW(hdc, title.c_str(), -1, &item_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        x += tw + 14;
    }
    if (old_font) ::SelectObject(hdc, old_font);
}

LRESULT CALLBACK design_form_menu_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                                UINT_PTR uid, DWORD_PTR dwRef) {
    auto* form = reinterpret_cast<LiveForm*>(dwRef);
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, design_form_menu_subclass_proc, uid);
        return ::DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (msg == WM_NCCALCSIZE) {
        const LRESULT r = ::DefSubclassProc(hwnd, msg, wp, lp);
        if (form && !form->design_menu_titles.empty()) {
            RECT* rc = wp ? &reinterpret_cast<NCCALCSIZE_PARAMS*>(lp)->rgrc[0]
                          : reinterpret_cast<RECT*>(lp);
            if (rc && rc->top + kDesignMenuBarHeight < rc->bottom) {
                rc->top += kDesignMenuBarHeight;
            }
        }
        return r;
    }
    if (msg == WM_NCPAINT) {
        const LRESULT r = ::DefSubclassProc(hwnd, msg, wp, lp);
        if (form && !form->design_menu_titles.empty()) {
            if (HDC hdc = ::GetWindowDC(hwnd)) {
                paint_design_menu_bar(hwnd, hdc, form);
                ::ReleaseDC(hwnd, hdc);
            }
        }
        return r;
    }
    if (msg == WM_PRINT) {
        const LRESULT r = ::DefSubclassProc(hwnd, msg, wp, lp);
        if (form && !form->design_menu_titles.empty() && (lp & PRF_NONCLIENT) != 0) {
            paint_design_menu_bar(hwnd, reinterpret_cast<HDC>(wp), form);
        }
        return r;
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

struct GridDotBrushCache {
    int    step_x = 0;
    int    step_y = 0;
    HBRUSH brush = nullptr;

    HBRUSH get(int sx, int sy) {
        if (brush && step_x == sx && step_y == sy) return brush;
        if (brush) {
            ::DeleteObject(brush);
            brush = nullptr;
        }
        step_x = sx;
        step_y = sy;
        const size_t pixel_count = static_cast<size_t>(sx) * static_cast<size_t>(sy);
        std::vector<uint8_t> dib(sizeof(BITMAPINFOHEADER) + pixel_count * sizeof(uint32_t), 0u);
        auto* bih = reinterpret_cast<BITMAPINFOHEADER*>(dib.data());
        bih->biSize = sizeof(BITMAPINFOHEADER);
        bih->biWidth = sx;
        bih->biHeight = sy; // Bottom-up DIB: visual (0, 0) is row (sy - 1), col 0
        bih->biPlanes = 1;
        bih->biBitCount = 32;
        bih->biCompression = BI_RGB;
        auto* px = reinterpret_cast<uint32_t*>(dib.data() + sizeof(BITMAPINFOHEADER));
        std::fill(px, px + pixel_count, 0xFFFFFFFFu);
        px[static_cast<size_t>(sy - 1) * static_cast<size_t>(sx)] = 0xFF000000u;
        brush = ::CreateDIBPatternBrushPt(dib.data(), DIB_RGB_COLORS);
        return brush;
    }

    ~GridDotBrushCache() {
        if (brush) ::DeleteObject(brush);
    }
};

bool is_dib_rect_all_black(const uint32_t* dib, int32_t dib_w, int32_t dib_h,
                           int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    x0 = std::clamp(x0, 0, dib_w);
    y0 = std::clamp(y0, 0, dib_h);
    x1 = std::clamp(x1, 0, dib_w);
    y1 = std::clamp(y1, 0, dib_h);
    if (x1 - x0 < 2 || y1 - y0 < 2) return false;
    for (int32_t y = y0; y < y1; ++y) {
        const uint32_t* row = dib + static_cast<size_t>(y) * static_cast<size_t>(dib_w);
        for (int32_t x = x0; x < x1; ++x) {
            if ((row[x] & 0x00FFFFFFu) != 0u) return false;
        }
    }
    return true;
}

uint64_t hash_dib_rect(const uint32_t* dib, int32_t dib_w, int32_t dib_h,
                       int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    x0 = std::clamp(x0, 0, dib_w);
    y0 = std::clamp(y0, 0, dib_h);
    x1 = std::clamp(x1, 0, dib_w);
    y1 = std::clamp(y1, 0, dib_h);
    uint64_t h = 14695981039346656037ull;
    for (int32_t y = y0; y < y1; ++y) {
        const uint32_t* row = dib + static_cast<size_t>(y) * static_cast<size_t>(dib_w);
        for (int32_t x = x0; x < x1; ++x) {
            h ^= static_cast<uint64_t>(row[x] & 0x00FFFFFFu);
            h *= 1099511628211ull;
        }
    }
    return h;
}

void paint_children_pure_gdi_rec(HWND parent, const RECT& form_wr, const RECT& clip_screen,
                                 HDC mem_dc, const uint32_t* dib,
                                 HDC fb_dc, const uint32_t* fb_bits, bool fb_valid,
                                 int32_t dib_w, int32_t dib_h, int depth = 0,
                                 bool skip_transparent_children = false) {
    if (!parent || depth > 16) return;
    HWND first = ::GetWindow(parent, GW_CHILD);
    if (!first) return;
    for (HWND hw = ::GetWindow(first, GW_HWNDLAST); hw && ::GetParent(hw) == parent;
         hw = ::GetWindow(hw, GW_HWNDPREV)) {
        if (!::IsWindow(hw) || !::IsWindowVisible(hw)) continue;
        RECT wr{};
        if (!::GetWindowRect(hw, &wr)) continue;
        RECT vis{};
        if (!::IntersectRect(&vis, &wr, &clip_screen)) continue;
        const int32_t x0 = std::clamp<int32_t>(vis.left - form_wr.left, 0, dib_w);
        const int32_t y0 = std::clamp<int32_t>(vis.top - form_wr.top, 0, dib_h);
        const int32_t x1 = std::clamp<int32_t>(vis.right - form_wr.left, 0, dib_w);
        const int32_t y1 = std::clamp<int32_t>(vis.bottom - form_wr.top, 0, dib_h);
        if (x1 <= x0 || y1 <= y0) continue;

        // 单独计算客户区矩形并校验客户区哈希，避免仅有 3D 非客户区边框的 WM_PAINT-only 控件（如农历日期框）误判为已绘制。
        int32_t cx0 = x0, cy0 = y0, cx1 = x1, cy1 = y1;
        RECT child_clip_screen = vis;
        RECT cr{};
        POINT c0{0, 0};
        if (::GetClientRect(hw, &cr) && ::ClientToScreen(hw, &c0)) {
            RECT cli_screen{c0.x + cr.left, c0.y + cr.top, c0.x + cr.right, c0.y + cr.bottom};
            RECT cli_vis{};
            if (::IntersectRect(&cli_vis, &cli_screen, &vis)) {
                child_clip_screen = cli_vis;
                const int32_t tx0 = std::clamp<int32_t>(cli_vis.left - form_wr.left, 0, dib_w);
                const int32_t ty0 = std::clamp<int32_t>(cli_vis.top - form_wr.top, 0, dib_h);
                const int32_t tx1 = std::clamp<int32_t>(cli_vis.right - form_wr.left, 0, dib_w);
                const int32_t ty1 = std::clamp<int32_t>(cli_vis.bottom - form_wr.top, 0, dib_h);
                if (tx1 > tx0 && ty1 > ty0) {
                    cx0 = tx0; cy0 = ty0; cx1 = tx1; cy1 = ty1;
                }
            }
        }

        const bool is_transparent_proxy =
            skip_transparent_children && ((::GetWindowLongPtrW(hw, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0);
        if (!is_transparent_proxy) {
            const uint64_t before_hash = hash_dib_rect(dib, dib_w, dib_h, cx0, cy0, cx1, cy1);
            const int saved = ::SaveDC(mem_dc);
            ::IntersectClipRect(mem_dc, x0, y0, x1, y1);
            ::SetViewportOrgEx(mem_dc, wr.left - form_wr.left, wr.top - form_wr.top, nullptr);
            ::SendMessageW(hw, WM_PRINT, reinterpret_cast<WPARAM>(mem_dc),
                           PRF_NONCLIENT | PRF_ERASEBKGND | PRF_CLIENT);
            if (saved) ::RestoreDC(mem_dc, saved);
            ::GdiFlush();

            const uint64_t after_hash = hash_dib_rect(dib, dib_w, dib_h, cx0, cy0, cx1, cy1);
            if (after_hash == before_hash && fb_valid && fb_dc && fb_bits) {
                if (!is_dib_rect_all_black(fb_bits, dib_w, dib_h, cx0, cy0, cx1, cy1)) {
                    const uint64_t fb_hash = hash_dib_rect(fb_bits, dib_w, dib_h, cx0, cy0, cx1, cy1);
                    if (fb_hash != before_hash) {
                        ::BitBlt(mem_dc, cx0, cy0, cx1 - cx0, cy1 - cy0, fb_dc, cx0, cy0, SRCCOPY);
                        ::GdiFlush();
                    }
                }
            }
        }

        // 严格按底到顶 Z 序递归绘制容器内子控件以及原生复合子控件（如表头 SysHeader32、组合框 EDIT、农历框按钮）
        if (::GetWindow(hw, GW_CHILD) != nullptr && !::IsRectEmpty(&child_clip_screen)) {
            paint_children_pure_gdi_rec(hw, form_wr, child_clip_screen, mem_dc, dib,
                                        fb_dc, fb_bits, fb_valid, dib_w, dib_h, depth + 1,
                                        skip_transparent_children);
        }
    }
}

} // namespace

LRESULT CALLBACK missing_unit_placeholder_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(hwnd, &ps);
        RECT rc{};
        ::GetClientRect(hwnd, &rc);
        HBRUSH bg = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(hdc, &rc, bg);
        ::DeleteObject(bg);
        HPEN pen = ::CreatePen(PS_SOLID, 1, RGB(145, 145, 145));
        HGDIOBJ old_pen = ::SelectObject(hdc, pen);
        HGDIOBJ old_br = ::SelectObject(hdc, ::GetStockObject(HOLLOW_BRUSH));
        ::Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        ::SelectObject(hdc, old_br);
        ::SelectObject(hdc, old_pen);
        ::DeleteObject(pen);

        static HFONT s_ph_font = []() {
            LOGFONTW lf{};
            lf.lfHeight = -14;
            lf.lfWeight = FW_BOLD;
            lf.lfCharSet = DEFAULT_CHARSET;
            lf.lfQuality = CLEARTYPE_QUALITY;
            wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
            return ::CreateFontIndirectW(&lf);
        }();
        HGDIOBJ old_font = s_ph_font ? ::SelectObject(hdc, s_ph_font) : nullptr;
        ::SetBkMode(hdc, TRANSPARENT);
        ::SetTextColor(hdc, RGB(208, 24, 24));
        RECT tr = rc;
        ::InflateRect(&tr, -4, -1);
        wchar_t label[256]{};
        if (::GetWindowTextW(hwnd, label, 256) <= 0) {
            wcsncpy_s(label, L"因所在支持库载入出错而无法创建", _TRUNCATE);
        }
        ::DrawTextW(hdc, label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (old_font) ::SelectObject(hdc, old_font);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

void install_or_refresh_design_menu_bar(LiveForm& form, bool repaint) {
    if (form.units.empty() || !form.units.front().hwnd || !::IsWindow(form.units.front().hwnd)) return;
    HWND fhwnd = form.units.front().hwnd;
    ::SetWindowSubclass(fhwnd, design_form_menu_subclass_proc, kDesignMenuSubclassId,
                        reinterpret_cast<DWORD_PTR>(&form));
    if (form.base_wndproc == 0) {
        form.base_wndproc = ::GetWindowLongPtrW(fhwnd, GWLP_WNDPROC);
    }
    const UINT swp_flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED |
                           (repaint ? 0u : SWP_NOREDRAW);
    ::SetWindowPos(fhwnd, nullptr, 0, 0, 0, 0, swp_flags);
    if (repaint) {
        ::RedrawWindow(fhwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
}

void remove_design_menu_bar_subclass(HWND fhwnd) {
    if (fhwnd && ::IsWindow(fhwnd)) {
        ::RemoveWindowSubclass(fhwnd, design_form_menu_subclass_proc, kDesignMenuSubclassId);
    }
}

POINT compute_offscreen_host_pos(int32_t w, int32_t h) {
    // 禁止使用 (-32000, -32000)：该坐标既是 Windows 最小化哨兵，
    // 在 96-DPI 虚拟化与多屏负坐标桌面下经 DPI 放大还可能溢出 int16 范围，
    // 导致 DWM/PrintWindow 跳过子组件合成并呈现纯黑矩形。
    const int32_t vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int32_t vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int32_t vw = std::max<int32_t>(::GetSystemMetrics(SM_CXVIRTUALSCREEN), 1920);
    const int32_t vh = std::max<int32_t>(::GetSystemMetrics(SM_CYVIRTUALSCREEN), 1080);
    constexpr int32_t kSafeLimit = 15000;
    const int32_t right_x = vx + vw + 1024;
    if (right_x >= 0 && right_x + w <= kSafeLimit && vy >= -kSafeLimit && vy + h <= kSafeLimit) {
        return POINT{right_x, std::max<int32_t>(0, vy)};
    }
    const int32_t bottom_y = vy + vh + 1024;
    if (bottom_y >= 0 && bottom_y + h <= kSafeLimit) {
        return POINT{0, bottom_y};
    }
    return POINT{-12000, -12000};
}

bool render_form_pure_gdi(LiveForm& form, HWND target, HDC mem_dc, void* dib_raw,
                          HDC fb_dc, void* fb_raw, int32_t w, int32_t h) {
    if (!target || !mem_dc || !dib_raw || w <= 0 || h <= 0) return false;
    const auto* dib = static_cast<const uint32_t*>(dib_raw);
    const auto* fb_bits = static_cast<const uint32_t*>(fb_raw);

    // 1. 先用 PrintWindow(target) 采集一份到 fb_dc：保留激活态蓝色标题栏、边框、设计菜单栏，
    //    同时为第三方自绘/换肤窗体（如 Exui 窗口Ex）和仅处理 WM_PAINT 的自定义控件保留整帧快照。
    bool fb_valid = false;
    if (fb_dc && fb_raw) {
        std::memset(fb_raw, 0x00, static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
        if (::PrintWindow(target, fb_dc, 0) != FALSE) {
            ::GdiFlush();
            if (!is_dib_rect_all_black(fb_bits, w, h, 0, 0, w, h)) {
                ::BitBlt(mem_dc, 0, 0, w, h, fb_dc, 0, 0, SRCCOPY);
                ::GdiFlush();
                fb_valid = true;
            }
        }
    }
    if (!fb_valid) {
        const bool prev_flush = form.flushing_children;
        form.flushing_children = true;
        ::SendMessageW(target, WM_PRINT, reinterpret_cast<WPARAM>(mem_dc),
                       PRF_NONCLIENT | PRF_ERASEBKGND | PRF_CLIENT);
        form.flushing_children = prev_flush;
        ::GdiFlush();
    }

    RECT form_wr{};
    if (!::GetWindowRect(target, &form_wr)) return true;
    RECT form_clip = form_wr;
    RECT cr{};
    POINT c0{0, 0};
    int32_t cli_x = 0, cli_y = 0, cli_w = w, cli_h = h;
    if (::GetClientRect(target, &cr) && ::ClientToScreen(target, &c0)) {
        RECT cli_screen{c0.x + cr.left, c0.y + cr.top, c0.x + cr.right, c0.y + cr.bottom};
        ::IntersectRect(&form_clip, &form_wr, &cli_screen);
        cli_x = static_cast<int32_t>(c0.x - form_wr.left);
        cli_y = static_cast<int32_t>(c0.y - form_wr.top);
        cli_w = static_cast<int32_t>(cr.right - cr.left);
        cli_h = static_cast<int32_t>(cr.bottom - cr.top);
    }

    // 若第三方界面库（如 Exui 窗口Ex）子类化了设计窗体并接管 WM_PAINT/WM_NCCALCSIZE，
    // 其子类通常不处理 WM_PRINTCLIENT，发送 WM_PRINTCLIENT 会穿透回底层 WTWindow 并用灰底+8x8点阵
    // 冲掉整个自绘标题栏、皮肤和画布。此时直接保留第 1 步 PrintWindow 采集的完整自绘画布，
    // 并仅对非 WS_EX_TRANSPARENT 的原生 Win32 子控件继续走纯 CPU WM_PRINT 叠加。
    const LONG_PTR cur_wndproc = ::GetWindowLongPtrW(target, GWLP_WNDPROC);
    const bool form_subclassed = (form.base_wndproc != 0 && cur_wndproc != form.base_wndproc);

    // 2. 对未被第三方子类化的标准 Win32 窗体，用纯 CPU WM_PRINTCLIENT 重刷干净底色与 8x8 网格点：
    //    保留第 1 步的激活蓝标题栏与设计菜单栏，同时彻底清除多屏下 PrintWindow 留下的
    //    WS_CLIPCHILDREN 纯黑镂空或旧帧残留，为透明标签/分组框/圆角按钮提供干净画布。
    if (!(form_subclassed && fb_valid) && cli_w > 0 && cli_h > 0) {
        const bool prev_flush = form.flushing_children;
        form.flushing_children = true;
        const int saved = ::SaveDC(mem_dc);
        ::IntersectClipRect(mem_dc, cli_x, cli_y, cli_x + cli_w, cli_y + cli_h);
        ::SetViewportOrgEx(mem_dc, cli_x, cli_y, nullptr);
        ::SendMessageW(target, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(mem_dc), PRF_CLIENT);
        if (saved) ::RestoreDC(mem_dc, saved);
        form.flushing_children = prev_flush;
        ::GdiFlush();
    }

    // 3. 严格按底到顶 Z 序对所有可见子控件执行纯 CPU WM_PRINT，
    //    彻底摆脱多屏/混合 DPI 离屏 DWM 重定向依赖（新增/拖动/重载全部实时清晰可见）。
    paint_children_pure_gdi_rec(target, form_wr, form_clip, mem_dc, dib,
                                fb_dc, fb_bits, fb_valid, w, h, 0,
                                form_subclassed && fb_valid);
    return true;
}

LRESULT CALLBACK offscreen_form_host_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == kDesignerPaintMsg) {
        // 原版 e.exe 0x519A00：krnln.fne 画完设计窗体背景后回调，此处直接绘制 8x8 黑色点阵
        auto* form = reinterpret_cast<LiveForm*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (form && !form->units.empty() && form->units.front().hwnd) {
            // 按底层到顶层处理已有的子窗口绘制请求，不再次使其失效。
            if (!form->flushing_children) {
                form->flushing_children = true;
                HWND parent = form->units.front().hwnd;
                HWND first = ::GetWindow(parent, GW_CHILD);
                for (HWND child = first ? ::GetWindow(first, GW_HWNDLAST) : nullptr;
                     child && ::GetParent(child) == parent;) {
                    HWND prev = ::GetWindow(child, GW_HWNDPREV);
                    if (::GetUpdateRect(child, nullptr, FALSE)) ::UpdateWindow(child);
                    child = prev;
                }
                form->flushing_children = false;
            }
            if (!form->show_grid) return 0;
            if (form->base_wndproc != 0 &&
                ::GetWindowLongPtrW(form->units.front().hwnd, GWLP_WNDPROC) != form->base_wndproc) {
                return 0;
            }
            HDC dc = reinterpret_cast<HDC>(lp);
            RECT clip{};
            if (wp != 0) ::CopyRect(&clip, reinterpret_cast<const RECT*>(wp));
            else ::GetClientRect(form->units.front().hwnd, &clip);
            if (dc && !::IsRectEmpty(&clip)) {
                const int stepX = std::clamp(form->grid_w, 2, 64);
                const int stepY = std::clamp(form->grid_h, 2, 64);
                static GridDotBrushCache s_grid_brush;
                if (HBRUSH br = s_grid_brush.get(stepX, stepY)) {
                    const int saved = ::SaveDC(dc);
                    POINT org{0, 0};
                    ::LPtoDP(dc, &org, 1);
                    ::SetBrushOrgEx(dc, org.x, org.y, nullptr);
                    ::SelectObject(dc, br);
                    // DPa (Dest AND Pattern): 0xFFFFFFFF preserves any custom form background/image,
                    // while 0xFF000000 at pattern (0,0) stamps crisp black grid dots in 1 GDI call.
                    ::PatBlt(dc, clip.left, clip.top,
                             clip.right - clip.left, clip.bottom - clip.top,
                             0x00A000C9u);
                    if (saved) ::RestoreDC(dc, saved);
                } else {
                    for (int y = clip.top - (clip.top % stepY); y <= clip.bottom; y += stepY) {
                        for (int x = clip.left - (clip.left % stepX); x <= clip.right; x += stepX) {
                            if (x >= clip.left && y >= clip.top) {
                                ::SetPixelV(dc, x, y, RGB(0, 0, 0));
                            }
                        }
                    }
                }
            }
        }
        return 0;
    }
    if (msg == kDesignerChkTabVisibleMsg) {
        auto* form = reinterpret_cast<LiveForm*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (form) {
            sync_tab_children_visibility(*form);
        }
        return 0;
    }
    if (msg == WM_ERASEBKGND) {
        RECT rc{};
        ::GetClientRect(hwnd, &rc);
        ::FillRect(reinterpret_cast<HDC>(wp), &rc, reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1));
        return 1;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

void FrameWatch::painted() {
    if (pending || !target) return;
    const ULONGLONG now = ::GetTickCount64();
    if (last_post_ms != 0 && now - last_post_ms < 33u) return;
    if (::PostMessageW(target, fb::kDesignerFrameDirty, ::GetCurrentProcessId(), form_id) != FALSE) {
        pending = true;
        last_post_ms = now;
    }
}

bool pump_messages_brief(HWND root) {
    MSG msg{};
    bool painted = false;
    // 连续动画不能饿死管道上的操作或关闭请求。
    for (int i = 0; i < 128 && ::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++i) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
        if (root && msg.message == WM_PAINT && ::GetAncestor(msg.hwnd, GA_ROOT) == root) painted = true;
    }
    return painted;
}

// 组件接管父窗体的客户区时，首帧可能要等其异步布局完成。只等该窗体的绘制，
// 40ms 内未完成时，交给空闲消息循环继续接收重绘。
void settle_client_frame(HWND root) {
    const auto deadline = ::GetTickCount64() + 40;
    while (!pump_messages_brief(root)) {
        const auto now = ::GetTickCount64();
        if (now >= deadline || ::MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(deadline - now),
                                                            QS_ALLINPUT, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0) break;
    }
}

void ServerState::ensure_dib(int32_t w, int32_t h) {
    if (dib && dib_w == w && dib_h == h) return;
    if (mem_dc && old_bmp) ::SelectObject(mem_dc, old_bmp);
    if (dib) { ::DeleteObject(dib); dib = nullptr; }
    if (!mem_dc) mem_dc = ::CreateCompatibleDC(nullptr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // Top-down BGRA32
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    dib = ::CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &dib_bits, nullptr, 0);
    old_bmp = ::SelectObject(mem_dc, dib);
    dib_w = w;
    dib_h = h;
}

void ServerState::ensure_fb_dib(int32_t w, int32_t h) {
    if (fb_dib && fb_w == w && fb_h == h) return;
    if (fb_dc && fb_old_bmp) ::SelectObject(fb_dc, fb_old_bmp);
    if (fb_dib) { ::DeleteObject(fb_dib); fb_dib = nullptr; }
    if (!fb_dc) fb_dc = ::CreateCompatibleDC(nullptr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    fb_dib = ::CreateDIBSection(fb_dc, &bmi, DIB_RGB_COLORS, &fb_bits, nullptr, 0);
    fb_old_bmp = ::SelectObject(fb_dc, fb_dib);
    fb_w = w;
    fb_h = h;
}

void ServerState::put_form(std::unique_ptr<LiveForm> f) {
    if (!f) return;
    const uint32_t fid = f->form_id;
    if (forms.find(fid) == forms.end()) {
        form_order.push_back(fid);
    }
    forms[fid] = std::move(f);
}

void ServerState::erase_form(uint32_t form_id) {
    forms.erase(form_id);
    form_order.erase(std::remove(form_order.begin(), form_order.end(), form_id), form_order.end());
}

void ServerState::clear_forms() {
    forms.clear();
    form_order.clear();
}

LiveForm* ServerState::find_form(uint32_t form_id) {
    auto it = forms.find(form_id);
    return it == forms.end() ? nullptr : it->second.get();
}

LiveForm* ServerState::find_form_live(uint32_t form_id) {
    if (creating_form && creating_form->form_id == form_id) {
        return creating_form;
    }
    return find_form(form_id);
}

std::vector<LiveForm*> ServerState::collect_live_forms() {
    std::vector<LiveForm*> out;
    out.reserve(form_order.size() + (creating_form ? 1u : 0u));
    bool creating_placed = false;
    for (uint32_t fid : form_order) {
        if (creating_form && creating_form->form_id == fid) {
            out.push_back(creating_form);
            creating_placed = true;
        } else if (LiveForm* f = find_form(fid)) {
            out.push_back(f);
        }
    }
    if (creating_form && !creating_placed) {
        out.push_back(creating_form);
    }
    return out;
}

ServerState::~ServerState() {
    creating_form = nullptr;
    clear_forms();
    if (fb_dc && fb_old_bmp) ::SelectObject(fb_dc, fb_old_bmp);
    if (fb_dib) ::DeleteObject(fb_dib);
    if (fb_dc) ::DeleteDC(fb_dc);
    if (mem_dc && old_bmp) ::SelectObject(mem_dc, old_bmp);
    if (dib) ::DeleteObject(dib);
    if (mem_dc) ::DeleteDC(mem_dc);
}

void handle_render_form(RpcContext& ctx) {
    const uint32_t form_id = ctx.rd.u32();
    LiveForm* form = ctx.state.find_form(form_id);
    if (!ctx.rd.ok() || !form || form->units.empty() || !form->units.front().hwnd) {
        ctx.err(-1, "设计窗体不存在");
        return;
    }
    const int32_t w = std::max<int32_t>(1, form->width);
    const int32_t h = std::max<int32_t>(1, form->height);
    const uint32_t stride = static_cast<uint32_t>(w) * 4u;
    const uint32_t img_bytes = stride * static_cast<uint32_t>(h);
    if (fb::kShmPixelOffset + img_bytes > fb::kShmMaxBytes) {
        ctx.err(-2, "设计窗体尺寸超出共享内存上限");
        return;
    }
    ctx.state.ensure_dib(w, h);
    std::memset(ctx.state.dib_bits, 0xFF, img_bytes);
    HWND target = form->units.front().hwnd;
    const auto rt0 = std::chrono::steady_clock::now();
    // 可选的预览位仅影响本次同步绘制，旧 IDE 只传 form_id。
    const bool grid = form->show_grid;
    const bool preview = ctx.rd.remaining() && ctx.rd.b();
    if (preview) form->show_grid = false;
    bool hide_nonvisual = preview;
    if (!preview) {
        const auto sink = ctx.rd.remaining() >= 8 ? static_cast<UINT_PTR>(ctx.rd.u64()) : 0;
        ctx.state.watch.target = reinterpret_cast<HWND>(sink);
        ctx.state.watch.root = form->host_hwnd;
        ctx.state.watch.form_id = form_id;
        ctx.state.watch.pending = false;
        if (ctx.rd.remaining() >= 1) hide_nonvisual = ctx.rd.b();
    }
    if (form->client_changed) {
        form->client_changed = false;
        settle_client_frame(form->host_hwnd);
    }
    std::vector<HWND> hidden_nonvisual;
    if (hide_nonvisual && form->units.size() > 1) {
        hidden_nonvisual.reserve(form->units.size() - 1);
        for (size_t i = 1; i < form->units.size(); ++i) {
            const auto& u = form->units[i];
            if (!u.hwnd || !::IsWindow(u.hwnd) || !::IsWindowVisible(u.hwnd)) continue;
            const abi::lib_data_type_info* dt = core_type_for(u.data_type);
            if (dt && abi::HasFlag(dt->m_dwState, abi::DataTypeState::FunctionProvider)) {
                ::SetWindowPos(u.hwnd, nullptr, 0, 0, 0, 0,
                               SWP_HIDEWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE |
                               SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOREDRAW);
                hidden_nonvisual.push_back(u.hwnd);
            }
        }
    }
    // 纯 CPU WM_PRINT 渲染窗体与全部可见子控件树，彻底绕开多屏/混合 DPI 下 DWM
    // 离屏重定向表面导致的子控件变黑及新增/拖动后变透明问题；对仅处理 WM_PAINT 的
    // 第三方自定义控件再按需走懒加载 PrintWindow 回退拷贝。
    ctx.state.ensure_fb_dib(w, h);
    const BOOL printed = render_form_pure_gdi(
        *form, target, ctx.state.mem_dc, ctx.state.dib_bits, ctx.state.fb_dc, ctx.state.fb_bits, w, h)
        ? TRUE : FALSE;
    for (HWND hw : hidden_nonvisual) {
        if (::IsWindow(hw)) {
            ::SetWindowPos(hw, nullptr, 0, 0, 0, 0,
                           SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE |
                           SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOREDRAW);
        }
    }
    form->show_grid = grid;
    if (!printed) {
        ctx.err(-3, "设计窗体取帧失败");
        return;
    }
    // PrintWindow 已完成离屏整帧采集，清除之前 MoveWindow/RemoveUnit 遗留的无效区域，
    // 避免空闲循环紧接着因旧 WM_PAINT 误报一次冗余的 kDesignerFrameDirty。
    if (form->host_hwnd && ::IsWindow(form->host_hwnd)) {
        ::RedrawWindow(form->host_hwnd, nullptr, nullptr, RDW_VALIDATE | RDW_ALLCHILDREN);
    }
    ::RedrawWindow(target, nullptr, nullptr, RDW_VALIDATE | RDW_ALLCHILDREN);
    ::GdiFlush();

    uint32_t* __restrict dst = reinterpret_cast<uint32_t*>(ctx.state.shm_base + fb::kShmPixelOffset);
    const uint32_t* __restrict src = reinterpret_cast<const uint32_t*>(ctx.state.dib_bits);
    const size_t px_count = static_cast<size_t>(w) * static_cast<size_t>(h);
    for (size_t i = 0; i < px_count; ++i) {
        dst[i] = src[i] | 0xFF000000u;
    }
    const uint32_t r_us = static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - rt0).count());

    ++ctx.state.frame_gen;
    fb::ShmFrameHeader sh{};
    sh.magic = fb::kShmMagic;
    sh.generation = ctx.state.frame_gen;
    sh.form_id = form->form_id;
    sh.width = static_cast<uint32_t>(w);
    sh.height = static_cast<uint32_t>(h);
    sh.stride = stride;
    sh.render_us = r_us;
    std::memcpy(ctx.state.shm_base, &sh, sizeof(sh));

    RECT wr{}, cr{};
    POINT c0{0, 0};
    int32_t cli_x = 0, cli_y = 0, cli_w = w, cli_h = h;
    if (::GetWindowRect(target, &wr) && ::GetClientRect(target, &cr) && ::ClientToScreen(target, &c0)) {
        cli_x = static_cast<int32_t>(c0.x - wr.left);
        cli_y = static_cast<int32_t>(c0.y - wr.top);
        cli_w = static_cast<int32_t>(cr.right - cr.left);
        cli_h = static_cast<int32_t>(cr.bottom - cr.top);
    }

    ctx.rep.u32(sh.generation);
    ctx.rep.u32(sh.width);
    ctx.rep.u32(sh.height);
    ctx.rep.u32(sh.stride);
    ctx.rep.u32(sh.render_us);
    ctx.rep.i32(cli_x);
    ctx.rep.i32(cli_y);
    ctx.rep.i32(cli_w);
    ctx.rep.i32(cli_h);
    ctx.ok();
}

} // namespace easycore_ide::fne_host
