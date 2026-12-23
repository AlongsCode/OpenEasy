#include "html.hpp"
#include <windowsx.h>
namespace iext5 {
namespace {
constexpr UINT_PTR show_timer = 1, hide_timer = 2;
LRESULT CALLBACK popup_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto *raw = reinterpret_cast<Tip *>(data);
    auto state = std::dynamic_pointer_cast<Tip>(find(raw->window));
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, popup_proc, id);
        return DefSubclassProc(hwnd, msg, w, l);
    }
    if (!state)
        return DefSubclassProc(hwnd, msg, w, l);
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT p{};
        auto dc = BeginPaint(hwnd, &p);
        state->draw(dc);
        EndPaint(hwnd, &p);
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        if (auto link = state->document.link_at({GET_X_LPARAM(l), GET_Y_LPARAM(l)}))
            open_link(*state, *link);
        state->hide();
        return 0;
    }
    if (msg == WM_SETCURSOR) {
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(hwnd, &p);
        if (state->document.link_at(p)) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return DefSubclassProc(hwnd, msg, w, l);
}
LRESULT CALLBACK target_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto *raw = reinterpret_cast<Tip *>(data);
    auto state = std::dynamic_pointer_cast<Tip>(find(raw->window));
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, target_proc, id);
        if (state) {
            state->bindings.erase(hwnd);
            if (state->shown.target == hwnd)
                state->hide();
            if (state->pending.target == hwnd)
                state->pending = {};
        }
    } else if (state) {
        try {
            if (msg == WM_MOUSEMOVE)
                state->on_mouse(hwnd, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            if (msg == WM_MOUSELEAVE) {
                state->pending = {};
                if (state->num(Tip::HideWhenLeave))
                    state->hide();
            }
            if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_KEYDOWN)
                state->hide();
        } catch (const std::exception &e) {
            edk::host::report_error(e.what());
        }
    }
    return DefSubclassProc(hwnd, msg, w, l);
}
} // namespace
Tip::~Tip() {
    for (auto &[target, unused] : bindings)
        RemoveWindowSubclass(target, target_proc, reinterpret_cast<UINT_PTR>(this));
    if (IsWindow(popup)) {
        RemoveWindowSubclass(popup, popup_proc, 1);
        DestroyWindow(popup);
    }
}
void Tip::apply(int p) {
    if (p == -1 && !id.design)
        ShowWindow(window, SW_HIDE);
    if (p == -1 || p == IconImages)
        icons.load(blob(IconImages));
    if (p == -1 || p == PicImages)
        pictures.load(blob(PicImages));
    if (p == -1 || p == Font)
        set_font(Font);
}
bool Tip::bind(HWND target, Binding binding) {
    if (!target || target == window)
        return false;
    auto &list = bindings[target];
    if (!SetWindowSubclass(target, target_proc, reinterpret_cast<UINT_PTR>(this),
                           reinterpret_cast<DWORD_PTR>(this))) {
        bindings.erase(target);
        return false;
    }
    auto same = [&](const Binding &b) {
        if (b.rect.has_value() != binding.rect.has_value())
            return false;
        return !b.rect || EqualRect(&*b.rect, &*binding.rect);
    };
    if (auto it = std::find_if(list.begin(), list.end(), same); it != list.end())
        *it = std::move(binding);
    else
        list.push_back(std::move(binding));
    return true;
}
void Tip::on_mouse(HWND target, POINT p) {
    if (manual || num(DisableAutoShow) || (!num(ShowDisable) && !IsWindowEnabled(target)) ||
        (!num(ShowInactive) && GetForegroundWindow() != GetAncestor(target, GA_ROOT)))
        return;
    auto it = bindings.find(target);
    if (it == bindings.end())
        return;
    const Binding *match{};
    for (auto &candidate : it->second)
        if (!candidate.rect || PtInRect(&*candidate.rect, p)) {
            match = &candidate;
            if (candidate.rect)
                break;
        }
    if (!match) {
        pending = {};
        return;
    }
    std::string text = match->text;
    if (match->toolbar) {
        int index = int(SendMessageW(target, TB_HITTEST, 0, reinterpret_cast<LPARAM>(&p)));
        TBBUTTON b{};
        if (index < 0 || !SendMessageW(target, TB_GETBUTTON, index, reinterpret_cast<LPARAM>(&b)))
            return;
        auto length = int(SendMessageW(target, TB_GETBUTTONTEXTW, b.idCommand, 0));
        if (length >= 0) {
            std::wstring caption(length + 1, L'\0');
            SendMessageW(target, TB_GETBUTTONTEXTW, b.idCommand, reinterpret_cast<LPARAM>(caption.data()));
            caption.resize(length);
            text = edk::os::from_wide(caption);
        }
    }
    TRACKMOUSEEVENT tracker{sizeof(tracker), TME_LEAVE, target};
    TrackMouseEvent(&tracker);
    if (shown.active && shown.target == target && shown.text == text && !num(MouseTracking))
        return;
    if (pending.active && pending.target == target && pending.text == text) {
        pending.point = p;
        return;
    }
    pending = {target, p, std::move(text), match->icon, true};
    SetTimer(window, show_timer, UINT(std::clamp(num(BeforeShow), 1, 60000)), nullptr);
}
RECT Tip::text_area(RECT r) const {
    auto &self = const_cast<Tip &>(*this);
    InflateRect(&r, -std::clamp(self.num(MarginX), 0, 100), -std::clamp(self.num(MarginY), 0, 100));
    if (shown_icon >= 0 && icons.handle)
        r.left += icons.size().cx + 5;
    return r;
}
bool Tip::show(HWND target, POINT point, std::string text, int icon, bool timed) {
    if (!IsWindow(window))
        return false;
    abi::event_arg_value a[4]{};
    for (int i = 0; i < 3; ++i)
        a[i].m_inf.m_dtDataType = abi::sdt_int;
    int anchor_x = point.x, anchor_y = point.y;
    a[0].m_inf.m_int = HandleToLong(target);
    a[1].m_inf.m_pInt = &anchor_x;
    a[2].m_inf.m_pInt = &anchor_y;
    a[1].m_dwState = a[2].m_dwState = abi::EventArgValueFlag::IsPointer;
    char *edited = edk::host::clone_text(text);
    a[3].m_inf.m_dtDataType = abi::sdt_text;
    a[3].m_inf.m_ppText = &edited;
    a[3].m_dwState = abi::EventArgValueFlag::IsPointer;
    bool allow = fire_event(*this, 1, a);
    if (edited) {
        text = edited;
        edk::host::free(edited);
    } else
        text.clear();
    if (!allow || text.empty() || !IsWindow(window))
        return false;
    if (!IsWindow(popup)) {
        popup = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_LAYERED, L"STATIC",
                                L"", WS_POPUP | SS_NOTIFY, 0, 0, 0, 0, GetAncestor(window, GA_ROOT), nullptr,
                                GetModuleHandleW(nullptr), nullptr);
        if (!popup)
            return false;
        SetWindowSubclass(popup, popup_proc, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    point = {anchor_x, anchor_y};
    shown = {target, point, text, icon, true};
    shown_icon = icon;
    manual = !target;
    document.parse(text, bytes_text(blob(CSS)));
    RECT max_area{0, 0, 420, 480};
    auto dc = GetDC(popup);
    auto text_rect = text_area(max_area);
    auto extent = document.render(dc, text_rect, icons, pictures, {}, false);
    ReleaseDC(popup, dc);
    int width = std::clamp(int(extent.cx) + int(text_rect.left) + std::clamp(num(MarginX), 0, 100), 28, 620);
    int height = std::clamp(int(extent.cy) + 2 * std::clamp(num(MarginY), 0, 100), 22, 640);
    if (target)
        ClientToScreen(target, &point);
    RECT bounds{};
    MONITORINFO monitor{sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitor))
        bounds = monitor.rcWork;
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &bounds, 0);
    int x = point.x + num(AnchorOffsetX), y = point.y + 16 + num(AnchorOffsetY);
    if (num(Direction) < 3)
        y = point.y - height;
    x = std::clamp(x, int(bounds.left), std::max(int(bounds.left), int(bounds.right) - width));
    y = std::clamp(y, int(bounds.top), std::max(int(bounds.top), int(bounds.bottom) - height));
    SetLayeredWindowAttributes(popup, 0, BYTE((100 - std::clamp(num(Transparency), 0, 100)) * 255 / 100),
                               LWA_ALPHA);
    SetWindowPos(popup, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (num(Round)) {
        auto region = CreateRoundRectRgn(0, 0, width + 1, height + 1, num(RoundX), num(RoundY));
        if (!SetWindowRgn(popup, region, TRUE))
            DeleteObject(region);
    } else
        SetWindowRgn(popup, nullptr, TRUE);
    InvalidateRect(popup, nullptr, FALSE);
    KillTimer(window, hide_timer);
    if (timed && num(Stay) > 0)
        SetTimer(window, hide_timer, UINT(num(Stay)), nullptr);
    return true;
}
void Tip::hide() {
    if (!shown.active)
        return;
    shown = {};
    manual = false;
    ShowWindow(popup, SW_HIDE);
    KillTimer(window, hide_timer);
    fire(2);
}
void Tip::draw(HDC dc) {
    RECT r{};
    GetClientRect(popup, &r);
    paint_background(dc, r, num(Effect), num(BackColor1), num(BackColor2), num(BackColor3));
    if (num(BorderX) || num(BorderY)) {
        SetDCBrushColor(dc, num(BorderColor));
        FrameRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    }
    if (shown_icon >= 0)
        icons.draw(dc, shown_icon, std::max(0, num(MarginX)), std::max(0, num(MarginY)));
    document.render(dc, text_area(r), icons, pictures, {}, true);
}
Reply Tip::message(UINT m, WPARAM w, LPARAM) {
    if (m == WM_TIMER && w == show_timer) {
        KillTimer(window, show_timer);
        auto p = std::exchange(pending, {});
        if (p.active && IsWindow(p.target))
            show(p.target, p.point, std::move(p.text), p.icon, true);
        return 0;
    }
    if (m == WM_TIMER && w == hide_timer) {
        hide();
        return 0;
    }
    if (m == WM_NCDESTROY && IsWindow(popup)) {
        RemoveWindowSubclass(popup, popup_proc, 1);
        DestroyWindow(popup);
        popup = nullptr;
    }
    return {};
}
} // namespace iext5