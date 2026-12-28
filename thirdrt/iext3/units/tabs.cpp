#include "controls.hpp"
#include <windowsx.h>
namespace iext3 {
DWORD Tabs::style() {
    int d = num(TabDirection);
    return WS_TABSTOP | TCS_OWNERDRAWFIXED | WS_CLIPCHILDREN | WS_CLIPSIBLINGS |
           (num(AllowMultiLines) ? TCS_MULTILINE : 0) | ((d == 1 || d == 3) ? TCS_BOTTOM : 0) |
           ((d >= 2) ? TCS_VERTICAL | TCS_MULTILINE : 0);
}
RECT Tabs::page_rect() {
    RECT r{};
    GetClientRect(window, &r);
    if (!num(HideTabs) && !num(HideMe))
        TabCtrl_AdjustRect(window, FALSE, &r);
    return r;
}
RECT Tabs::tab_rect(int index) {
    RECT rect{};
    if (index == -1) {
        for (int i : visible) {
            RECT r = tab_rect(i);
            UnionRect(&rect, &rect, &r);
        }
        return rect;
    }
    auto it = std::find(visible.begin(), visible.end(), index);
    if (it != visible.end())
        TabCtrl_GetItemRect(window, int(it - visible.begin()), &rect);
    return rect;
}
int Tabs::hit(POINT p) {
    TCHITTESTINFO h{p};
    int i = TabCtrl_HitTest(window, &h);
    return at(visible, i) ? visible[i] : -1;
}
void Tabs::refresh() {
    TabCtrl_DeleteAllItems(window);
    visible.clear();
    if (!num(HideTabs) && !num(HideMe))
        for (size_t i = 0; i < pages.size(); i++) {
            auto &p = pages[i];
            if (!p.visible && !num(ShowHiddenPage) && !id.design)
                continue;
            auto label = edk::os::u8_to_os_string(p.text);
            TCITEMW item{};
            item.mask = TCIF_TEXT | TCIF_IMAGE;
            item.pszText = label.data();
            item.iImage = p.icons[0];
            TabCtrl_InsertItem(window, int(visible.size()), &item);
            visible.push_back(int(i));
        }
    auto it = std::find(visible.begin(), visible.end(), num(PageIndex));
    TabCtrl_SetCurSel(window, it == visible.end() ? -1 : int(it - visible.begin()));
    InvalidateRect(window, nullptr, FALSE);
}
bool Tabs::select(int i, bool notify) {
    auto p = at(pages, i);
    if (!p || (!p->visible && !num(ShowHiddenPage) && !id.design) ||
        (!p->enabled && !num(EnableDisabledPage) && !id.design))
        return false;
    if (num(PageIndex) == i)
        return true;
    if (notify && !fire(1, {i}))
        return false;
    num(PageIndex) = i;
    refresh();
    if (ready) {
        edk::host::notify(abi::NotifySys::NrsChkTabVisible, id.form, id.unit);
        if (notify)
            fire(0, {});
    }
    return true;
}
void Tabs::apply(int p) {
    if (p < 0 || p == Items)
        unpack();
    if (p < 0 || p == Font)
        set_font(Font);
    if (p < 0 || p == TabDirection || p == AllowMultiLines)
        restyle(TCS_BOTTOM | TCS_MULTILINE | TCS_VERTICAL);
    if (p < 0 || p == TabHeight)
        TabCtrl_SetItemSize(window, 0, std::max(1, num(TabHeight)));
    if (p < 0 || p == IconImageList) {
        icons.load(blob(IconImageList));
        TabCtrl_SetImageList(window, icons.handle);
    }
    if (p < 0 || p == TabBackImageList)
        tab_backgrounds.load(blob(TabBackImageList));
    if (p < 0 || p == PageBackImage)
        load_picture();
    refresh();
    if (p == PageIndex && ready) {
        edk::host::notify(abi::NotifySys::NrsChkTabVisible, id.form, id.unit);
        fire(0, {});
    }
}
void Tabs::snapshot(int p) {
    if (p == Items && dirty)
        pack();
    if (p >= PageLeft && p <= PageHeight) {
        auto r = page_rect();
        int values[] = {r.left, r.top, r.right - r.left, r.bottom - r.top};
        num(p) = values[p - PageLeft];
    }
}
Reply Tabs::message(UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        if (HDC dc = BeginPaint(window, &ps)) {
            if (!IsRectEmpty(&ps.rcPaint))
                paint_buffered(dc, ps.rcPaint);
        }
        EndPaint(window, &ps);
        return 0;
    }
    if (msg == WM_PRINTCLIENT) {
        if (HDC dc = reinterpret_cast<HDC>(w)) {
            RECT client{};
            GetClientRect(window, &client);
            int saved = SaveDC(dc);
            paint_control(dc, client);
            if (saved)
                RestoreDC(dc, saved);
        }
        return 0;
    }
    if (msg == WM_SIZE || msg == WM_HSCROLL || msg == WM_SYSCOLORCHANGE || msg == WM_THEMECHANGED ||
        msg == WM_ENABLE) {
        auto result = DefSubclassProc(window, msg, w, l);
        InvalidateRect(window, nullptr, FALSE);
        return result;
    }
    POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    if (msg == WM_LBUTTONDOWN) {
        int i = hit(pt);
        if (i >= 0) {
            fire(2, {i});
            select(i);
            SetFocus(window);
            return 0;
        }
    }
    if (msg == WM_RBUTTONDOWN) {
        int i = hit(pt);
        if (i >= 0)
            fire(4, {i});
    }
    if (msg == WM_MOUSEMOVE) {
        int i = hit(pt);
        if (!tracking_mouse) {
            TRACKMOUSEEVENT e{sizeof(e), TME_LEAVE, window, 0};
            tracking_mouse = TrackMouseEvent(&e) != FALSE;
        }
        if (i != hover) {
            hover = i;
            tooltip.show(window, i >= 0 ? pages[i].tip : std::string_view{});
            if (i >= 0)
                fire(3, {i});
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    }
    if (msg == WM_MOUSELEAVE) {
        tracking_mouse = false;
        if (hover != -1) {
            hover = -1;
            tooltip.show(window, {});
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    }
    if (msg == WM_KEYDOWN && (w == VK_LEFT || w == VK_RIGHT || w == VK_HOME || w == VK_END) && !visible.empty()) {
        int pos = TabCtrl_GetCurSel(window), step = w == VK_LEFT || w == VK_END ? -1 : 1;
        pos = w == VK_HOME ? 0 : w == VK_END ? int(visible.size()) - 1 : pos + step;
        for (; pos >= 0 && pos < int(visible.size()); pos += step)
            if (select(visible[pos]))
                break;
        return 0;
    }
    return {};
}
Reply Tabs::parent(UINT msg, WPARAM, LPARAM l) {
    if (msg == WM_DRAWITEM)
        return TRUE;
    if (msg == WM_NOTIFY && reinterpret_cast<NMHDR *>(l)->code == TCN_SELCHANGE) {
        int i = TabCtrl_GetCurSel(window);
        if (at(visible, i) && !select(visible[i]))
            refresh();
    }
    return {};
}
} // namespace iext3
