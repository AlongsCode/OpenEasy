#include "doc_tabs.h"
#include <algorithm>

namespace workspace {
namespace {
constexpr wchar_t kClassName[] = L"OpenEasy.DocTabStrip";
constexpr UINT kCmdCloseCurrent = 4001;
constexpr UINT kCmdCloseOthers = 4002;
constexpr UINT kCmdCloseAll = 4003;
} // namespace

DocTabStrip::~DocTabStrip() {
    destroy();
    destroy_fonts();
}

void DocTabStrip::destroy() {
    if (hwnd && IsWindow(hwnd)) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        DestroyWindow(hwnd);
    }
    hwnd = nullptr;
}

void DocTabStrip::destroy_fonts() {
    if (font_normal) {
        DeleteObject(font_normal);
        font_normal = nullptr;
    }
    if (font_bold) {
        DeleteObject(font_bold);
        font_bold = nullptr;
    }
}

void DocTabStrip::ensure_fonts() {
    if (font_normal && font_bold) return;
    LOGFONTW lf{};
    GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(lf), &lf);
    font_normal = CreateFontIndirectW(&lf);
    lf.lfWeight = FW_BOLD;
    font_bold = CreateFontIndirectW(&lf);
}

bool DocTabStrip::create(HWND parent, ActivateFn activate_cb, CloseFn close_cb) {
    if (!parent || !IsWindow(parent)) return false;
    on_activate = std::move(activate_cb);
    on_close = std::move(close_cb);
    ensure_fonts();

    auto mod = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = mod;
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wnd_proc;
    wc.lpszClassName = kClassName;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    hwnd = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 1, strip_height(),
                           parent, nullptr, mod, this);
    return hwnd != nullptr;
}

void DocTabStrip::set_visible(bool visible) {
    if (hwnd && IsWindow(hwnd)) ShowWindow(hwnd, visible ? SW_SHOWNA : SW_HIDE);
}

void DocTabStrip::place(RECT r) {
    if (!hwnd || !IsWindow(hwnd)) return;
    SetWindowPos(hwnd, nullptr, r.left, r.top, std::max<LONG>(0, r.right - r.left),
                 std::max<LONG>(0, r.bottom - r.top), SWP_NOACTIVATE | SWP_NOZORDER);
    InvalidateRect(hwnd, nullptr, FALSE);
}

int DocTabStrip::measure_tab(HDC dc, const std::wstring &text, int height) const {
    HGDIOBJ old = font_bold ? SelectObject(dc, font_bold) : nullptr;
    RECT mr{};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &mr, DT_CALCRECT | DT_SINGLELINE);
    if (old) SelectObject(dc, old);
    return (mr.right - mr.left) + height + 4;
}

void DocTabStrip::tab_points(const RECT &r, int kind, POINT (&p)[6]) {
    const int h = r.bottom - r.top;
    if (kind < 3) {
        p[0] = {r.left, r.top};
        p[1] = {r.left, r.bottom};
        for (int k = 2; k < 6; ++k) p[k] = {r.left + h / 2, r.top};
    } else {
        p[0] = {r.left, r.top};
        p[1] = {r.left + h / 4, r.top + h / 2};
        p[2] = {r.left + h / 2, r.bottom};
        p[3] = {r.right - h / 2, r.bottom};
        p[4] = {r.right - h / 4, r.top + h / 2};
        p[5] = {kind == 4 ? r.right - h / 2 : r.right, r.top};
    }
}

bool DocTabStrip::compute_layout(HDC dc, const RECT &client, int &first, std::vector<RECT> &rects,
                                 std::vector<int> &kinds, bool reveal) const {
    const int count = static_cast<int>(entries.size());
    rects.assign(count, RECT{});
    kinds.assign(count, 0);
    if (count == 0) {
        first = 0;
        return false;
    }

    const int h = std::max<int>(12, client.bottom - client.top);
    const int cw = client.right - client.left;
    std::vector<int> widths(count, 0);
    int total = 0;
    for (int i = 0; i < count; ++i) {
        widths[i] = measure_tab(dc, entries[i].label, h);
        total += widths[i] - (i == count - 1 ? 0 : h / 2);
    }

    const bool overflow = (count >= 2 && total > cw);
    if (!overflow) first = 0;
    first = std::clamp(first, 0, count - 1);

    if (overflow && reveal && active_index >= 0 && active_index < count) {
        if (active_index < first) first = active_index;
        int right = 2 * h - 3;
        for (int i = first; i <= active_index; ++i)
            right += widths[i] - (i == active_index ? 0 : h / 2);
        while (first < active_index && right > cw) {
            right -= widths[first++] - h / 2;
        }
    }
    if (overflow) {
        int right = 2 * h - 3;
        for (int i = first; i < count; ++i) right += widths[i] - (i == count - 1 ? 0 : h / 2);
        while (first > 0 && right + widths[first - 1] - h / 2 < cw) {
            right += widths[--first] - h / 2;
        }
    }

    int x = overflow ? (2 * h - 3) : 0;
    for (int i = 0; i < count; ++i) {
        if (i < first) {
            kinds[i] = (i == first - 1) ? (i == active_index ? 1 : 2) : 0;
            rects[i] = {2 * h - 3, 1, 2 * h - 3 + h / 2, h - 1};
        } else {
            kinds[i] = (i == active_index || i == count - 1) ? 3 : 4;
            rects[i] = {x, 0, x + widths[i], h - 1};
            x += widths[i] - h / 2;
        }
    }
    return overflow;
}

void DocTabStrip::set_documents(std::vector<Entry> list, int active) {
    const bool reveal = (active != active_index) || (list.size() != entries.size());
    entries = std::move(list);
    active_index = (active >= 0 && active < static_cast<int>(entries.size())) ? active : -1;
    if (hwnd && IsWindow(hwnd)) {
        if (reveal) {
            HDC dc = GetDC(hwnd);
            if (dc) {
                RECT client{};
                GetClientRect(hwnd, &client);
                std::vector<RECT> rects;
                std::vector<int> kinds;
                compute_layout(dc, client, first_index, rects, kinds, true);
                ReleaseDC(hwnd, dc);
            }
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

int DocTabStrip::hit_test(POINT pt) const {
    if (!hwnd || !IsWindow(hwnd)) return -5;
    HDC dc = GetDC(hwnd);
    if (!dc) return -5;
    RECT client{};
    GetClientRect(hwnd, &client);
    std::vector<RECT> rects;
    std::vector<int> kinds;
    int first = first_index;
    const bool overflow = compute_layout(dc, client, first, rects, kinds, false);
    ReleaseDC(hwnd, dc);

    const int h = client.bottom - client.top;
    if (overflow && pt.y >= 0 && pt.y < h) {
        if (pt.x >= 0 && pt.x < h - 2) return -2;
        if (pt.x >= h - 2 && pt.x < 2 * h - 3) return -3;
    }
    // Check active tab first (drawn on top), then others in order.
    auto check_idx = [&](int i) -> bool {
        if (i < 0 || i >= static_cast<int>(entries.size()) || !kinds[i]) return false;
        POINT pts[6];
        tab_points(rects[i], kinds[i], pts);
        HRGN rgn = CreatePolygonRgn(pts, 6, WINDING);
        bool hit = rgn && PtInRegion(rgn, pt.x, pt.y) != FALSE;
        if (rgn) DeleteObject(rgn);
        return hit;
    };
    if (active_index >= 0 && check_idx(active_index)) return active_index;
    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        if (i != active_index && check_idx(i)) return i;
    }
    return -5;
}

void DocTabStrip::draw_tab(HDC dc, const RECT &r, int kind, const std::wstring &text, bool active,
                           COLORREF custom_color) const {
    // 1:1 e.exe (43A540): selected fill COLOR_WINDOW, normal COLOR_BTNFACE;
    // custom_color tints the document tab's text ink color (e.g. navy for form, black for code, olive for decl).
    const COLORREF face = GetSysColor(active ? COLOR_WINDOW : COLOR_BTNFACE);
    const COLORREF ink = (custom_color != CLR_INVALID) ? custom_color : GetSysColor(COLOR_BTNTEXT);

    POINT pts[6];
    tab_points(r, kind, pts);
    HRGN rgn = CreatePolygonRgn(pts, 6, WINDING);
    if (rgn) {
        HBRUSH br = CreateSolidBrush(face);
        FillRgn(dc, rgn, br);
        DeleteObject(br);
        DeleteObject(rgn);
    }

    HPEN edge_pen = CreatePen(PS_SOLID, 1, GetSysColor(COLOR_BTNTEXT));
    HPEN shadow_pen = CreatePen(PS_SOLID, 1, GetSysColor(COLOR_3DDKSHADOW));
    HGDIOBJ old_pen = SelectObject(dc, edge_pen);
    const int half = (r.bottom - r.top) / 2;

    if (kind < 3) {
        MoveToEx(dc, r.left, r.bottom, nullptr);
        LineTo(dc, r.left + half, r.top);
        if (!active) {
            SelectObject(dc, shadow_pen);
            MoveToEx(dc, r.left - 1, r.bottom, nullptr);
            LineTo(dc, r.left + half - 1, r.top);
        }
    } else {
        MoveToEx(dc, r.left, r.top, nullptr);
        LineTo(dc, r.left + half, r.bottom);
        SelectObject(dc, shadow_pen);
        MoveToEx(dc, r.left + half + 1, r.bottom, nullptr);
        LineTo(dc, r.right - half, r.bottom);
        SelectObject(dc, edge_pen);
        MoveToEx(dc, r.right, r.top, nullptr);
        LineTo(dc, r.right - half, r.bottom);

        HGDIOBJ old_font = SelectObject(dc, active ? font_bold : font_normal);
        const int old_bk = SetBkMode(dc, TRANSPARENT);
        const COLORREF old_ink = SetTextColor(dc, ink);
        RECT tr{r.left + half, r.top + 2, r.right - half, r.bottom - 2};
        DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &tr,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SetTextColor(dc, old_ink);
        SetBkMode(dc, old_bk);
        if (old_font) SelectObject(dc, old_font);
    }
    SelectObject(dc, old_pen);
    DeleteObject(edge_pen);
    DeleteObject(shadow_pen);
}

void DocTabStrip::paint_to(HDC paint) {
    RECT client{};
    GetClientRect(hwnd, &client);
    const int cw = std::max<int>(1, client.right - client.left);
    const int ch = std::max<int>(1, client.bottom - client.top);

    HDC mem = CreateCompatibleDC(paint);
    HBITMAP bmp = mem ? CreateCompatibleBitmap(paint, cw, ch) : nullptr;
    HGDIOBJ old_bmp = (mem && bmp) ? SelectObject(mem, bmp) : nullptr;
    HDC dc = (mem && bmp) ? mem : paint;

    FillRect(dc, &client, GetSysColorBrush(COLOR_BTNFACE));

    std::vector<RECT> rects;
    std::vector<int> kinds;
    const bool overflow = compute_layout(dc, client, first_index, rects, kinds, false);
    const int count = static_cast<int>(entries.size());

    if (overflow) {
        // Exact 1:1 e.exe scroll arrow buttons
        RECT buttons[2]{{1, 2, ch - 2, ch - 1}, {ch - 2, 2, 2 * (ch - 2), ch - 1}};
        HPEN edge = CreatePen(PS_SOLID, 1, GetSysColor(COLOR_BTNTEXT));
        HGDIOBJ op = SelectObject(dc, edge);
        Rectangle(dc, 0, 1, 2 * ch - 3, ch);
        SelectObject(dc, op);
        DeleteObject(edge);
        static constexpr BYTE bits[28] = {
            0xbd, 0xfb, 0xdf, 0xbd, 0xb9, 0xf3, 0xcf, 0x9d, 0xb1, 0xe3, 0xc7, 0x8d, 0xa1, 0xc3,
            0xc3, 0x85, 0xb1, 0xe3, 0xc7, 0x8d, 0xb9, 0xf3, 0xcf, 0x9d, 0xbd, 0xfb, 0xdf, 0xbd};
        for (int b = 0; b < 2; ++b) {
            DrawFrameControl(dc, &buttons[b], DFC_BUTTON, DFCS_BUTTONPUSH);
            const int gx = buttons[b].left + ((buttons[b].right - buttons[b].left) - 8) / 2;
            const int gy = buttons[b].top + ((buttons[b].bottom - buttons[b].top) - 7) / 2;
            for (int y = 0; y < 7; ++y)
                for (int x = 0; x < 8; ++x)
                    if (!(bits[y * 4 + b + 1] & (0x80 >> x)))
                        SetPixel(dc, gx + x, gy + y, GetSysColor(COLOR_BTNTEXT));
        }
    }

    // Inactive tabs first, active tab on top (1:1 e.exe 43AB40)
    for (int i = 0; i < count; ++i) {
        if (kinds[i] && i != active_index) {
            draw_tab(dc, rects[i], kinds[i], entries[i].label, false, entries[i].color);
        }
    }
    if (active_index >= 0 && active_index < count && kinds[active_index]) {
        const int a = active_index;
        draw_tab(dc, rects[a], kinds[a], entries[a].label, true, entries[a].color);
    }

    if (mem && bmp) {
        BitBlt(paint, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old_bmp);
        DeleteObject(bmp);
        DeleteDC(mem);
    } else if (mem) {
        DeleteDC(mem);
    }
}

void DocTabStrip::show_context_menu(int index, POINT screen_pt) {
    if (index < 0 || index >= static_cast<int>(entries.size())) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kCmdCloseCurrent, L"关闭当前文档(&C)");
    AppendMenuW(menu, entries.size() > 1 ? MF_STRING : (MF_STRING | MF_GRAYED), kCmdCloseOthers,
                L"关闭其他文档(&O)");
    AppendMenuW(menu, MF_STRING, kCmdCloseAll, L"关闭全部文档(&A)");
    UINT cmd = static_cast<UINT>(
        TrackPopupMenuEx(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_RIGHTBUTTON,
                         screen_pt.x, screen_pt.y, hwnd, nullptr));
    DestroyMenu(menu);
    if (!cmd || !on_close) return;

    auto snapshot = entries;
    HWND target = snapshot[index].hwnd;
    if (cmd == kCmdCloseCurrent) {
        on_close(target);
    } else if (cmd == kCmdCloseOthers) {
        for (const auto &e : snapshot)
            if (e.hwnd != target) on_close(e.hwnd);
    } else if (cmd == kCmdCloseAll) {
        for (const auto &e : snapshot) on_close(e.hwnd);
    }
}

LRESULT CALLBACK DocTabStrip::wnd_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto *self = reinterpret_cast<DocTabStrip *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lp);
        self = static_cast<DocTabStrip *>(cs->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return TRUE;
    }
    if (!self) return DefWindowProcW(w, msg, wp, lp);

    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PRINTCLIENT:
        if (wp) self->paint_to(reinterpret_cast<HDC>(wp));
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC paint = BeginPaint(w, &ps);
        self->paint_to(paint);
        EndPaint(w, &ps);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        const int idx = self->hit_test(pt);
        if (idx == -2) {
            if (self->first_index > 0) --self->first_index;
            InvalidateRect(w, nullptr, FALSE);
        } else if (idx == -3) {
            if (self->first_index + 1 < static_cast<int>(self->entries.size())) {
                HDC dc = GetDC(w);
                if (dc) {
                    RECT client{};
                    GetClientRect(w, &client);
                    std::vector<RECT> rects;
                    std::vector<int> kinds;
                    int first = self->first_index;
                    self->compute_layout(dc, client, first, rects, kinds, false);
                    ReleaseDC(w, dc);
                    if (!rects.empty() && rects.back().right > client.right) ++self->first_index;
                }
            }
            InvalidateRect(w, nullptr, FALSE);
        } else if (idx >= 0 && idx < static_cast<int>(self->entries.size())) {
            if (self->on_activate) self->on_activate(self->entries[idx].hwnd);
        }
        return 0;
    }

    case WM_MBUTTONDOWN: {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        const int idx = self->hit_test(pt);
        if (idx >= 0 && idx < static_cast<int>(self->entries.size()) && self->on_close) {
            self->on_close(self->entries[idx].hwnd);
        }
        return 0;
    }

    case WM_RBUTTONDOWN: {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        const int idx = self->hit_test(pt);
        if (idx >= 0 && idx < static_cast<int>(self->entries.size())) {
            if (self->on_activate) self->on_activate(self->entries[idx].hwnd);
            POINT scr = pt;
            ClientToScreen(w, &scr);
            self->show_context_menu(idx, scr);
        }
        return 0;
    }

    default:
        return DefWindowProcW(w, msg, wp, lp);
    }
}
} // namespace workspace
