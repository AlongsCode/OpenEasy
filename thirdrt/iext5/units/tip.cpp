#include "html.hpp"
#include <algorithm>
#include <windowsx.h>

namespace iext5 {
namespace {

constexpr UINT_PTR show_timer = 1, hide_timer = 2;
constexpr wchar_t popup_class_shadow[] = L"iext5_TipPopupShadow";
constexpr wchar_t popup_class_plain[] = L"iext5_TipPopupPlain";

void ensure_popup_classes() {
    static bool registered = [] {
        HINSTANCE inst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_SAVEBITS | CS_DROPSHADOW;
        wc.lpszClassName = popup_class_shadow;
        RegisterClassExW(&wc);

        wc.style = CS_HREDRAW | CS_VREDRAW | CS_SAVEBITS;
        wc.lpszClassName = popup_class_plain;
        RegisterClassExW(&wc);
        return true;
    }();
    (void)registered;
}

// 线程级消息钩子：当弹出提示框显示时，在点击任意其它窗口或按下任意键时可靠关闭提示框。
thread_local HHOOK g_getmsg_hook{};
thread_local std::vector<Tip *> g_active_tips;

LRESULT CALLBACK getmsg_hook_proc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && wParam == PM_REMOVE && lParam != 0 && !g_active_tips.empty()) {
        const auto *msg = reinterpret_cast<const MSG *>(lParam);
        const UINT m = msg->message;
        const bool is_click = (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || m == WM_MBUTTONDOWN ||
                               m == WM_NCLBUTTONDOWN || m == WM_NCRBUTTONDOWN || m == WM_NCMBUTTONDOWN);
        const bool is_key = (m == WM_KEYDOWN || m == WM_SYSKEYDOWN);
        const bool is_wheel = (m == WM_MOUSEWHEEL);
        if (is_click || is_key || is_wheel) {
            auto snapshot = g_active_tips;
            for (Tip *tip : snapshot) {
                if (!tip)
                    continue;
                if (is_click && msg->hwnd == tip->popup)
                    continue;
                if (is_wheel && tip->manual)
                    continue;
                tip->cancel_pending();
                tip->hide();
            }
        }
    }
    return CallNextHookEx(g_getmsg_hook, code, wParam, lParam);
}

void register_tip_hook(Tip *tip) {
    if (tip->hook_registered)
        return;
    g_active_tips.push_back(tip);
    tip->hook_registered = true;
    if (!g_getmsg_hook)
        g_getmsg_hook = SetWindowsHookExW(WH_GETMESSAGE, getmsg_hook_proc, nullptr, GetCurrentThreadId());
}

void unregister_tip_hook(Tip *tip) {
    if (!tip->hook_registered)
        return;
    std::erase(g_active_tips, tip);
    tip->hook_registered = false;
    if (g_active_tips.empty() && g_getmsg_hook) {
        UnhookWindowsHookEx(g_getmsg_hook);
        g_getmsg_hook = nullptr;
    }
}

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
        HDC dc = BeginPaint(hwnd, &p);
        state->draw(dc);
        EndPaint(hwnd, &p);
        return 0;
    }
    if (msg == WM_MOUSEMOVE) {
        state->on_popup_mouse({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        return 0;
    }
    if (msg == WM_MOUSELEAVE) {
        state->on_popup_leave();
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        std::optional<LinkInfo> clicked;
        if (auto link = state->document.link_at({GET_X_LPARAM(l), GET_Y_LPARAM(l)})) {
            if (!link->url.empty() || !link->event.empty())
                clicked = *link;
        }
        // 先隐藏置顶气泡，避免遮挡链接事件弹出的对话框或信息框。
        state->hide();
        if (clicked)
            open_link(*state, *clicked);
        return 0;
    }
    if (msg == WM_SETCURSOR) {
        POINT pt{};
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        if (auto link = state->document.link_at(pt)) {
            if (!link->url.empty() || !link->event.empty()) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

LRESULT CALLBACK root_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
    auto *raw = reinterpret_cast<Tip *>(data);
    auto state = std::dynamic_pointer_cast<Tip>(find(raw->window));
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, root_proc, id);
        if (state && state->root_window == hwnd)
            state->root_window = nullptr;
        return DefSubclassProc(hwnd, msg, w, l);
    }
    if (state) {
        if ((msg == WM_ACTIVATEAPP && w == FALSE && !state->num(Tip::ShowInactive)) || msg == WM_MOVE ||
            msg == WM_SIZE) {
            state->cancel_pending();
            state->hide();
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
                state->cancel_pending();
            if (state->last_shown_target == hwnd) {
                state->last_shown_target = nullptr;
                state->last_shown_text.clear();
            }
        }
    } else if (state) {
        try {
            if (msg == WM_MOUSEMOVE)
                state->on_mouse(hwnd, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            else if (msg == WM_MOUSELEAVE)
                state->on_mouse_leave(hwnd);
            else if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN ||
                     msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
                // 点击或按键时必须同时取消待触发的悬停定时器，防止点击后弹出提示框被悬停提示覆盖缩小！
                state->cancel_pending();
                state->hide();
            }
        } catch (const std::exception &e) {
            edk::host::report_error(e.what());
        }
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

int flip_direction_x(int dir) {
    switch (dir) {
    case 0:
        return 2;
    case 2:
        return 0;
    case 3:
        return 6;
    case 4:
        return 7;
    case 5:
        return 8;
    case 6:
        return 3;
    case 7:
        return 4;
    case 8:
        return 5;
    case 9:
        return 11;
    case 11:
        return 9;
    default:
        return dir;
    }
}

int flip_direction_y(int dir) {
    switch (dir) {
    case 0:
        return 9;
    case 1:
        return 10;
    case 2:
        return 11;
    case 9:
        return 0;
    case 10:
        return 1;
    case 11:
        return 2;
    case 3:
        return 5;
    case 5:
        return 3;
    case 6:
        return 8;
    case 8:
        return 6;
    default:
        return dir;
    }
}

} // namespace

Tip::~Tip() {
    unregister_tip_hook(this);
    if (root_window && IsWindow(root_window))
        RemoveWindowSubclass(root_window, root_proc, reinterpret_cast<UINT_PTR>(this));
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
    if (p == -1) {
        if (HWND root = GetAncestor(window, GA_ROOT); root && root != root_window) {
            if (root_window && IsWindow(root_window))
                RemoveWindowSubclass(root_window, root_proc, reinterpret_cast<UINT_PTR>(this));
            root_window = root;
            SetWindowSubclass(root_window, root_proc, reinterpret_cast<UINT_PTR>(this),
                              reinterpret_cast<DWORD_PTR>(this));
        }
    }
    if (p == -1 || p == IconImages)
        icons.load(blob(IconImages));
    if (p == -1 || p == PicImages)
        pictures.load(blob(PicImages));
    if (p == -1 || p == Font)
        set_font(Font);
    if (p != -1 && shown.active && IsWindow(popup) && IsWindowVisible(popup)) {
        if (p == Transparency) {
            SetLayeredWindowAttributes(popup, 0, BYTE((100 - std::clamp(num(Transparency), 0, 100)) * 255 / 100),
                                       LWA_ALPHA);
        }
        InvalidateRect(popup, nullptr, FALSE);
    }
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

void Tip::cancel_pending() {
    if (IsWindow(window))
        KillTimer(window, show_timer);
    pending = {};
}

void Tip::on_mouse_leave(HWND target) {
    if (pending.target == target)
        cancel_pending();
    if (last_shown_target == target) {
        last_shown_target = nullptr;
        last_shown_text.clear();
    }
    if (!manual && shown.active && shown.target == target && num(HideWhenLeave))
        hide();
}

void Tip::on_mouse(HWND target, POINT p) {
    // 注意：DisableAutoShow 对应的中文属性名为“禁止自动隐藏”，不用于禁止悬停显示。
    if (manual || (!num(ShowDisable) && !IsWindowEnabled(target)) ||
        (!num(ShowInactive) && GetForegroundWindow() != GetAncestor(target, GA_ROOT)))
        return;
    // 鼠标按键按下期间不重新启动悬停提示。
    if ((GetKeyState(VK_LBUTTON) & 0x8000) || (GetKeyState(VK_RBUTTON) & 0x8000) ||
        (GetKeyState(VK_MBUTTON) & 0x8000))
        return;

    auto it = bindings.find(target);
    if (it == bindings.end())
        return;

    const Binding *match{};
    for (auto &candidate : it->second) {
        if (!candidate.rect || PtInRect(&*candidate.rect, p)) {
            match = &candidate;
            if (candidate.rect)
                break;
        }
    }
    if (!match) {
        if (pending.target == target)
            cancel_pending();
        if (shown.active && shown.target == target)
            hide();
        return;
    }

    std::string text = match->text;
    if (match->toolbar) {
        int index = int(SendMessageW(target, TB_HITTEST, 0, reinterpret_cast<LPARAM>(&p)));
        TBBUTTON b{};
        if (index < 0 || !SendMessageW(target, TB_GETBUTTON, index, reinterpret_cast<LPARAM>(&b))) {
            if (pending.target == target)
                cancel_pending();
            return;
        }
        auto length = int(SendMessageW(target, TB_GETBUTTONTEXTW, b.idCommand, 0));
        if (length >= 0) {
            std::wstring caption(size_t(length) + 1, L'\0');
            SendMessageW(target, TB_GETBUTTONTEXTW, b.idCommand, reinterpret_cast<LPARAM>(caption.data()));
            caption.resize(size_t(length));
            text = edk::os::from_wide(caption);
        }
    }

    TRACKMOUSEEVENT tracker{sizeof(tracker), TME_LEAVE, target, 0};
    TrackMouseEvent(&tracker);

    if (!num(AllowMultiple) && last_shown_target == target && last_shown_text == text && !shown.active)
        return;

    if (shown.active && shown.target == target && shown.text == text) {
        if (num(MouseTracking)) {
            POINT scr = p;
            ClientToScreen(target, &scr);
            int x = scr.x + num(AnchorOffsetX) - shown_layout.tip.x;
            int y = scr.y + num(AnchorOffsetY) - shown_layout.tip.y;
            SetWindowPos(popup, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        }
        return;
    }
    // 从一个热点切换到同一控件上的另一个热点时，隐藏旧提示。
    if (shown.active && shown.target == target && shown.text != text)
        hide();

    if (pending.active && pending.target == target && pending.text == text) {
        pending.point = p;
        return;
    }
    pending = {target, p, std::move(text), match->icon, match->rect, true};
    SetTimer(window, show_timer, UINT(std::clamp(num(BeforeShow), 1, 60000)), nullptr);
}

void Tip::on_popup_mouse(POINT pt) {
    if (!popup_tracking && IsWindow(popup)) {
        TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, popup, 0};
        TrackMouseEvent(&tme);
        popup_tracking = true;
    }
    if (!manual && num(HideWhenHover) && !document.has_links()) {
        hide();
        return;
    }
    int hit = document.hit_link_id(pt);
    if (hit != hover_link) {
        hover_link = hit;
        InvalidateRect(popup, nullptr, FALSE);
    }
}

void Tip::on_popup_leave() {
    popup_tracking = false;
    if (hover_link != 0) {
        hover_link = 0;
        if (IsWindow(popup))
            InvalidateRect(popup, nullptr, FALSE);
    }
}

Tip::BalloonLayout Tip::compute_layout(int body_w, int body_h, int direction) const {
    auto &self = const_cast<Tip &>(*this);
    BalloonLayout lo{};
    lo.direction = std::clamp(direction, 0, 11);
    const int rx_raw = std::clamp(self.num(RoundX), 0, 100);
    const int ry_raw = std::clamp(self.num(RoundY), 0, 100);
    lo.has_round = self.num(Round) != 0 && rx_raw > 0 && ry_raw > 0;
    lo.round_x = lo.has_round ? std::min(rx_raw, body_w) : 0;
    lo.round_y = lo.has_round ? std::min(ry_raw, body_h) : 0;

    const int aw_raw = std::clamp(self.num(AnchorX), 0, 80);
    const int ah_raw = std::clamp(self.num(AnchorY), 0, 80);
    lo.has_tail = self.num(Anchor) != 0 && aw_raw >= 2 && ah_raw >= 2;
    const int aw = lo.has_tail ? std::min(aw_raw, std::max(4, std::min(body_w, body_h) - 4)) : 0;
    const int ah = lo.has_tail ? ah_raw : 0;
    const int am = std::clamp(self.num(AnchorMargin), 0, 200);

    if (!lo.has_tail) {
        lo.win_w = body_w;
        lo.win_h = body_h;
        lo.body = {0, 0, body_w, body_h};
        lo.tip = {0, (lo.direction < 3) ? 0 : body_h};
        return lo;
    }

    const int corner_x = lo.round_x / 2;
    const int corner_y = lo.round_y / 2;

    if (lo.direction >= 9) {
        // 下左(9) / 下中(10) / 下右(11)：手柄在下边向下指
        lo.win_w = body_w;
        lo.win_h = body_h + ah;
        lo.body = {0, 0, body_w, body_h};
        int min_x = std::min(corner_x, std::max(0, (body_w - aw) / 2));
        int max_x = std::max(min_x, body_w - min_x - aw);
        int by = std::max(0, body_h - 2);
        int ty = lo.win_h;
        if (lo.direction == 9) {
            int x0 = std::clamp(am, min_x, max_x);
            lo.tail[0] = {x0, by};
            lo.tail[1] = {x0 + aw, by};
            lo.tail[2] = {x0, ty};
            lo.tip = {x0, lo.win_h};
        } else if (lo.direction == 10) {
            int cx = body_w / 2;
            int x0 = std::clamp(cx - aw / 2, min_x, max_x);
            lo.tail[0] = {x0, by};
            lo.tail[1] = {x0 + aw, by};
            lo.tail[2] = {cx, ty};
            lo.tip = {cx, lo.win_h};
        } else {
            int x1 = std::clamp(body_w - am, min_x + aw, body_w - min_x);
            lo.tail[0] = {x1 - aw, by};
            lo.tail[1] = {x1, by};
            lo.tail[2] = {x1, ty};
            lo.tip = {x1, lo.win_h};
        }
    } else if (lo.direction <= 2) {
        // 上左(0) / 上中(1) / 上右(2)：手柄在上边向上指
        lo.win_w = body_w;
        lo.win_h = body_h + ah;
        lo.body = {0, ah, body_w, ah + body_h};
        int min_x = std::min(corner_x, std::max(0, (body_w - aw) / 2));
        int max_x = std::max(min_x, body_w - min_x - aw);
        int by = lo.body.top + 2;
        int ty = 0;
        if (lo.direction == 0) {
            int x0 = std::clamp(am, min_x, max_x);
            lo.tail[0] = {x0, by};
            lo.tail[1] = {x0 + aw, by};
            lo.tail[2] = {x0, ty};
            lo.tip = {x0, -1};
        } else if (lo.direction == 1) {
            int cx = body_w / 2;
            int x0 = std::clamp(cx - aw / 2, min_x, max_x);
            lo.tail[0] = {x0, by};
            lo.tail[1] = {x0 + aw, by};
            lo.tail[2] = {cx, ty};
            lo.tip = {cx, -1};
        } else {
            int x1 = std::clamp(body_w - am, min_x + aw, body_w - min_x);
            lo.tail[0] = {x1 - aw, by};
            lo.tail[1] = {x1, by};
            lo.tail[2] = {x1, ty};
            lo.tip = {x1, -1};
        }
    } else if (lo.direction <= 5) {
        // 左上(3) / 左中(4) / 左下(5)：手柄在左边向左指
        lo.win_w = body_w + ah;
        lo.win_h = body_h;
        lo.body = {ah, 0, ah + body_w, body_h};
        int min_y = std::min(corner_y, std::max(0, (body_h - aw) / 2));
        int max_y = std::max(min_y, body_h - min_y - aw);
        int bx = lo.body.left + 2;
        int tx = 0;
        if (lo.direction == 3) {
            int y0 = std::clamp(am, min_y, max_y);
            lo.tail[0] = {bx, y0};
            lo.tail[1] = {bx, y0 + aw};
            lo.tail[2] = {tx, y0};
            lo.tip = {-1, y0};
        } else if (lo.direction == 4) {
            int cy = body_h / 2;
            int y0 = std::clamp(cy - aw / 2, min_y, max_y);
            lo.tail[0] = {bx, y0};
            lo.tail[1] = {bx, y0 + aw};
            lo.tail[2] = {tx, cy};
            lo.tip = {-1, cy};
        } else {
            int y1 = std::clamp(body_h - am, min_y + aw, body_h - min_y);
            lo.tail[0] = {bx, y1 - aw};
            lo.tail[1] = {bx, y1};
            lo.tail[2] = {tx, y1};
            lo.tip = {-1, y1};
        }
    } else {
        // 右上(6) / 右中(7) / 右下(8)：手柄在右边向右指
        lo.win_w = body_w + ah;
        lo.win_h = body_h;
        lo.body = {0, 0, body_w, body_h};
        int min_y = std::min(corner_y, std::max(0, (body_h - aw) / 2));
        int max_y = std::max(min_y, body_h - min_y - aw);
        int bx = std::max(0, body_w - 2);
        int tx = lo.win_w;
        if (lo.direction == 6) {
            int y0 = std::clamp(am, min_y, max_y);
            lo.tail[0] = {bx, y0};
            lo.tail[1] = {bx, y0 + aw};
            lo.tail[2] = {tx, y0};
            lo.tip = {lo.win_w, y0};
        } else if (lo.direction == 7) {
            int cy = body_h / 2;
            int y0 = std::clamp(cy - aw / 2, min_y, max_y);
            lo.tail[0] = {bx, y0};
            lo.tail[1] = {bx, y0 + aw};
            lo.tail[2] = {tx, cy};
            lo.tip = {lo.win_w, cy};
        } else {
            int y1 = std::clamp(body_h - am, min_y + aw, body_h - min_y);
            lo.tail[0] = {bx, y1 - aw};
            lo.tail[1] = {bx, y1};
            lo.tail[2] = {tx, y1};
            lo.tip = {lo.win_w, y1};
        }
    }
    return lo;
}

HRGN Tip::create_region(const BalloonLayout &lo) const {
    // Win32 CreateRoundRectRgn 右下角比 CreateRectRgn 少 1px，需 +1 才能覆盖完整 [0, W)x[0, H)。
    HRGN body_rgn =
        lo.has_round
            ? CreateRoundRectRgn(lo.body.left, lo.body.top, lo.body.right + 1, lo.body.bottom + 1, lo.round_x,
                                 lo.round_y)
            : CreateRectRgn(lo.body.left, lo.body.top, lo.body.right, lo.body.bottom);
    if (!body_rgn || !lo.has_tail)
        return body_rgn;
    HRGN tail_rgn = CreatePolygonRgn(lo.tail, 3, ALTERNATE);
    if (!tail_rgn)
        return body_rgn;
    HRGN combined = CreateRectRgn(0, 0, 1, 1);
    if (combined) {
        CombineRgn(combined, body_rgn, tail_rgn, RGN_OR);
        DeleteObject(body_rgn);
        DeleteObject(tail_rgn);
        return combined;
    }
    DeleteObject(tail_rgn);
    return body_rgn;
}

RECT Tip::text_area(const BalloonLayout &lo, SIZE content_sz) const {
    auto &self = const_cast<Tip &>(*this);
    const int mx = std::clamp(self.num(MarginX), 0, 100);
    const int my = std::clamp(self.num(MarginY), 0, 100);
    const bool has_icon = shown_icon >= 0 && icons.handle && shown_icon < ImageList_GetImageCount(icons.handle);
    const SIZE icon_sz = has_icon ? icons.size() : SIZE{};

    RECT r = lo.body;
    InflateRect(&r, -mx, -my);
    if (has_icon && icon_sz.cx > 0)
        r.left += icon_sz.cx + 6;
    const LONG avail_h = std::max(0L, r.bottom - r.top);
    if (self.num(TextBottom))
        r.top = std::max(r.top, r.bottom - content_sz.cy);
    else if (self.num(TextVCenter))
        r.top += std::max(0L, (avail_h - content_sz.cy) / 2);
    return r;
}

POINT Tip::icon_origin(const BalloonLayout &lo, SIZE) const {
    auto &self = const_cast<Tip &>(*this);
    const int mx = std::clamp(self.num(MarginX), 0, 100);
    const int my = std::clamp(self.num(MarginY), 0, 100);
    const SIZE icon_sz = icons.size();
    const LONG inner_h = std::max(0L, (lo.body.bottom - lo.body.top) - 2 * my);
    LONG iy = lo.body.top + my;
    if (self.num(IconBottom))
        iy = lo.body.bottom - my - icon_sz.cy;
    else if (self.num(IconVCenter))
        iy += std::max(0L, (inner_h - icon_sz.cy) / 2);
    return {lo.body.left + mx, iy};
}

bool Tip::show(HWND target, POINT point, std::string text, int icon, bool timed) {
    if (!IsWindow(window))
        return false;
    // 一旦开始显示新的提示框，立即清理待触发的悬停定时器，彻底杜绝旧定时器覆盖新提示框。
    cancel_pending();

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

    const bool want_shadow = num(Shadow) != 0;
    if (IsWindow(popup) && popup_has_shadow != want_shadow) {
        RemoveWindowSubclass(popup, popup_proc, 1);
        DestroyWindow(popup);
        popup = nullptr;
    }
    if (!IsWindow(popup)) {
        ensure_popup_classes();
        popup = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_LAYERED,
                                want_shadow ? popup_class_shadow : popup_class_plain, L"", WS_POPUP, 0, 0, 0, 0,
                                GetAncestor(window, GA_ROOT), nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!popup)
            return false;
        popup_has_shadow = want_shadow;
        SetWindowSubclass(popup, popup_proc, 1, reinterpret_cast<DWORD_PTR>(this));
    }

    point = {anchor_x, anchor_y};
    POINT screen_pt = point;
    if (target)
        ClientToScreen(target, &screen_pt);

    RECT bounds{};
    MONITORINFO monitor{sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromPoint(screen_pt, MONITOR_DEFAULTTONEAREST), &monitor))
        bounds = monitor.rcWork;
    else
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &bounds, 0);

    shown = {target, point, text, icon, std::nullopt, true};
    shown_icon = icon;
    manual = !target;
    hover_link = 0;
    popup_tracking = false;
    if (target) {
        last_shown_target = target;
        last_shown_text = text;
    }

    document.parse(text, bytes_text(blob(CSS)));

    const int mx = std::clamp(num(MarginX), 0, 100);
    const int my = std::clamp(num(MarginY), 0, 100);
    const bool has_icon = shown_icon >= 0 && icons.handle && shown_icon < ImageList_GetImageCount(icons.handle);
    const SIZE icon_sz = has_icon ? icons.size() : SIZE{};
    const int icon_extra_w = (has_icon && icon_sz.cx > 0) ? (icon_sz.cx + 6) : 0;

    const int work_w = std::max(320, int(bounds.right - bounds.left) - 40);
    const int work_h = std::max(240, int(bounds.bottom - bounds.top) - 40);
    const int max_text_w = std::max(120, work_w - 2 * mx - icon_extra_w);

    HDC dc = GetDC(popup);
    SIZE extent = document.render(dc, {0, 0, max_text_w, work_h}, icons, pictures, {}, false, 0);
    ReleaseDC(popup, dc);

    shown_content_size = extent;
    const int content_w = int(extent.cx) + icon_extra_w;
    const int content_h = std::max(int(extent.cy), int(icon_sz.cy));
    const int body_w = std::clamp(content_w + 2 * mx, 28, work_w);
    const int body_h = std::clamp(content_h + 2 * my, 20, work_h);

    const int target_x = screen_pt.x + num(AnchorOffsetX);
    const int target_y = screen_pt.y + num(AnchorOffsetY);

    int dir = std::clamp(num(Direction), 0, 11);
    BalloonLayout layout = compute_layout(body_w, body_h, dir);
    int x = target_x - layout.tip.x;
    int y = target_y - layout.tip.y;

    // 靠近屏幕边缘时自动翻转手柄方位，保持尖端始终指向光标/锚点。
    if (x + layout.win_w > bounds.right) {
        dir = flip_direction_x(dir);
        layout = compute_layout(body_w, body_h, dir);
        x = target_x - layout.tip.x;
    } else if (x < bounds.left) {
        dir = flip_direction_x(dir);
        layout = compute_layout(body_w, body_h, dir);
        x = target_x - layout.tip.x;
    }
    if (y < bounds.top) {
        dir = flip_direction_y(dir);
        layout = compute_layout(body_w, body_h, dir);
        y = target_y - layout.tip.y;
    } else if (y + layout.win_h > bounds.bottom) {
        dir = flip_direction_y(dir);
        layout = compute_layout(body_w, body_h, dir);
        y = target_y - layout.tip.y;
    }
    x = std::clamp(x, int(bounds.left), std::max(int(bounds.left), int(bounds.right) - layout.win_w));
    y = std::clamp(y, int(bounds.top), std::max(int(bounds.top), int(bounds.bottom) - layout.win_h));

    shown_layout = layout;

    SetLayeredWindowAttributes(popup, 0, BYTE((100 - std::clamp(num(Transparency), 0, 100)) * 255 / 100),
                               LWA_ALPHA);
    SetWindowPos(popup, HWND_TOPMOST, x, y, layout.win_w, layout.win_h, SWP_NOACTIVATE | SWP_NOREDRAW);
    if (HRGN rgn = create_region(layout)) {
        if (!SetWindowRgn(popup, rgn, FALSE))
            DeleteObject(rgn);
    } else {
        SetWindowRgn(popup, nullptr, FALSE);
    }
    ShowWindow(popup, SW_SHOWNA);
    RedrawWindow(popup, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME);

    register_tip_hook(this);

    KillTimer(window, hide_timer);
    if (timed && !num(DisableAutoShow) && num(Stay) > 0)
        SetTimer(window, hide_timer, UINT(num(Stay)), nullptr);
    return true;
}

void Tip::hide() {
    cancel_pending();
    unregister_tip_hook(this);
    if (!shown.active)
        return;
    shown = {};
    manual = false;
    hover_link = 0;
    popup_tracking = false;
    if (IsWindow(popup))
        ShowWindow(popup, SW_HIDE);
    if (IsWindow(window))
        KillTimer(window, hide_timer);
    fire(2);
}

void Tip::draw(HDC dc) {
    RECT r{};
    GetClientRect(popup, &r);
    const int cw = r.right - r.left;
    const int ch = r.bottom - r.top;
    if (cw <= 0 || ch <= 0)
        return;

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, cw, ch);
    HGDIOBJ old = bmp ? SelectObject(mem, bmp) : nullptr;
    HDC target_dc = (mem && bmp) ? mem : dc;

    paint_background(target_dc, r, num(Effect), num(BackColor1), num(BackColor2), num(BackColor3),
                     num(Granularity));

    const bool has_icon = shown_icon >= 0 && icons.handle && shown_icon < ImageList_GetImageCount(icons.handle);
    if (has_icon) {
        POINT ip = icon_origin(shown_layout, shown_content_size);
        icons.draw(target_dc, shown_icon, ip.x, ip.y);
    }

    RECT text_rc = text_area(shown_layout, shown_content_size);
    document.render(target_dc, text_rc, icons, pictures, {}, true, hover_link);

    const int bx = std::max(0, num(BorderX));
    const int by = std::max(0, num(BorderY));
    if (bx > 0 || by > 0) {
        if (HRGN rgn = create_region(shown_layout)) {
            COLORREF bcol = num(BorderColor);
            if (bcol == COLORREF(default_color))
                bcol = GetSysColor(COLOR_INFOTEXT);
            HBRUSH brush = CreateSolidBrush(bcol);
            if (brush) {
                FrameRgn(target_dc, rgn, brush, std::max(1, bx), std::max(1, by));
                DeleteObject(brush);
            }
            DeleteObject(rgn);
        }
    }

    if (mem && bmp) {
        BitBlt(dc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
    }
    if (bmp)
        DeleteObject(bmp);
    if (mem)
        DeleteDC(mem);
}

Reply Tip::message(UINT m, WPARAM w, LPARAM) {
    if (m == WM_TIMER && w == show_timer) {
        KillTimer(window, show_timer);
        auto p = std::exchange(pending, {});
        if (manual || !p.active || !IsWindow(p.target))
            return 0;
        if ((GetKeyState(VK_LBUTTON) & 0x8000) || (GetKeyState(VK_RBUTTON) & 0x8000) ||
            (GetKeyState(VK_MBUTTON) & 0x8000))
            return 0;
        if (!num(ShowInactive) && GetForegroundWindow() != GetAncestor(p.target, GA_ROOT))
            return 0;
        POINT cur{};
        if (!GetCursorPos(&cur))
            return 0;
        HWND under = WindowFromPoint(cur);
        if (under != p.target && !IsChild(p.target, under))
            return 0;
        POINT client = cur;
        ScreenToClient(p.target, &client);
        if (p.rect && !PtInRect(&*p.rect, client))
            return 0;
        show(p.target, client, std::move(p.text), p.icon, true);
        return 0;
    }
    if (m == WM_TIMER && w == hide_timer) {
        hide();
        return 0;
    }
    if (m == WM_NCDESTROY) {
        cancel_pending();
        unregister_tip_hook(this);
        if (root_window && IsWindow(root_window)) {
            RemoveWindowSubclass(root_window, root_proc, reinterpret_cast<UINT_PTR>(this));
            root_window = nullptr;
        }
        if (IsWindow(popup)) {
            RemoveWindowSubclass(popup, popup_proc, 1);
            DestroyWindow(popup);
            popup = nullptr;
        }
    }
    return {};
}

} // namespace iext5
