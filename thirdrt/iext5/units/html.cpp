#include "html.hpp"
#include <windowsx.h>
#include <shellapi.h>

#pragma comment(lib, "shell32")

namespace iext5 {

bool fire_event(Unit &unit, int index, std::span<abi::event_arg_value> args) {
    if (!unit.ready || unit.id.design)
        return true;
    abi::event_notify2 e{};
    e.m_dwFormId = unit.id.form;
    e.m_dwUnitId = unit.id.unit;
    e.m_nEventIndex = index;
    e.m_nArgCount = int(args.size());
    std::copy(args.begin(), args.end(), e.m_arg);
    auto handled = edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&e));
    return !(handled && e.m_blHasRetVal && !e.m_infRetData.m_bool);
}

void open_link(Unit &unit, const LinkInfo &link) {
    if (!link.event.empty()) {
        std::string value = link.event;
        abi::event_arg_value arg{};
        arg.m_inf.m_dtDataType = abi::sdt_text;
        arg.m_inf.m_pText = value.data();
        fire_event(unit, 0, {&arg, 1});
        return;
    }
    if (link.url.empty())
        return;
    auto url = edk::os::to_wide(link.url);
    if (url.empty())
        return;
    if (url.find(L':') == url.npos)
        url.insert(0, L"http://");
    auto lower_prefix = url.substr(0, std::min<size_t>(url.size(), 8));
    for (auto &c : lower_prefix)
        if (c >= L'A' && c <= L'Z')
            c += 32;
    if (!lower_prefix.starts_with(L"http://") && !lower_prefix.starts_with(L"https://") &&
        !lower_prefix.starts_with(L"mailto:"))
        return;
    ShellExecuteW(unit.window, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void Html::apply(int p) {
    if (p == -1 || p == Border)
        set_border(window, num(Border));
    if (p == -1 || p == HTML || p == CSS) {
        hover_link = 0;
        document.parse(bytes_text(blob(HTML)), bytes_text(blob(CSS)));
    }
    if (p == -1 || p == IconImages)
        icons.load(blob(IconImages));
    if (p == -1 || p == PicImages)
        pictures.load(blob(PicImages));
    InvalidateRect(window, nullptr, FALSE);
}

Reply Html::message(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_PAINT || m == WM_PRINTCLIENT) {
        PAINTSTRUCT p{};
        HDC dc = m == WM_PAINT ? BeginPaint(window, &p) : reinterpret_cast<HDC>(w);
        RECT r{};
        GetClientRect(window, &r);
        const int cw = r.right - r.left;
        const int ch = r.bottom - r.top;
        if (cw > 0 && ch > 0) {
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, cw, ch);
            HGDIOBJ old = bmp ? SelectObject(mem, bmp) : nullptr;
            HDC target_dc = (mem && bmp) ? mem : dc;

            paint_background(target_dc, r, num(Effect), num(BackColor), num(BackColor2), num(BackColor3),
                             num(Granularity));
            RECT content = r;
            InflateRect(&content, -std::max(1, num(MarginX)), -std::max(1, num(MarginY)));
            document.render(target_dc, content, icons, pictures, edk::os::to_wide(str(RootPath)), true, hover_link);

            if (mem && bmp) {
                BitBlt(dc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
            }
            if (bmp)
                DeleteObject(bmp);
            if (mem)
                DeleteDC(mem);
        }
        if (m == WM_PAINT)
            EndPaint(window, &p);
        return 0;
    }
    if (m == WM_MOUSEMOVE) {
        if (!tracking_mouse) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, window, 0};
            TrackMouseEvent(&tme);
            tracking_mouse = true;
        }
        int hit = document.hit_link_id({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        if (hit != hover_link) {
            hover_link = hit;
            InvalidateRect(window, nullptr, FALSE);
        }
        return {};
    }
    if (m == WM_MOUSELEAVE) {
        tracking_mouse = false;
        if (hover_link != 0) {
            hover_link = 0;
            InvalidateRect(window, nullptr, FALSE);
        }
        return {};
    }
    if (m == WM_SETCURSOR) {
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(window, &pt);
        if (auto link = document.link_at(pt)) {
            if (!link->url.empty() || !link->event.empty()) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        return {};
    }
    if (m == WM_LBUTTONUP) {
        if (auto link = document.link_at({GET_X_LPARAM(l), GET_Y_LPARAM(l)})) {
            if (!link->url.empty() || !link->event.empty()) {
                LinkInfo copy = *link;
                open_link(*this, copy);
                return 0;
            }
        }
        return {};
    }
    return {};
}

} // namespace iext5
