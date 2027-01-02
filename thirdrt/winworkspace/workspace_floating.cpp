#include "workspace_internal.h"
#include <algorithm>
#include <cwchar>

namespace workspace::detail {

std::vector<HWND> &mini_frames() {
    static std::vector<HWND> list;
    return list;
}

bool &syncing_nc() {
    thread_local bool value = false;
    return value;
}

PreviewOverlay &preview_overlay() {
    thread_local PreviewOverlay overlay;
    return overlay;
}

HBRUSH PreviewOverlay::halftone_brush() {
    if (!halftone) {
        WORD bits[8];
        for (int i = 0; i < 8; ++i) bits[i] = static_cast<WORD>(0x5555u << (i & 1));
        HBITMAP bmp = CreateBitmap(8, 8, 1, 1, bits);
        if (bmp) {
            halftone = CreatePatternBrush(bmp);
            DeleteObject(bmp);
        }
    }
    return halftone;
}

LRESULT CALLBACK PreviewOverlay::proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_PAINT) {
        auto *self = reinterpret_cast<PreviewOverlay *>(GetWindowLongPtrW(w, GWLP_USERDATA));
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(w, &ps);
        RECT r{};
        GetClientRect(w, &r);
        if (self && !self->docked) {
            HBRUSH br = self->halftone_brush();
            SetTextColor(dc, RGB(0, 0, 0));
            SetBkColor(dc, RGB(255, 255, 255));
            SetBrushOrgEx(dc, 0, 0, nullptr);
            FillRect(dc, &r, br ? br : reinterpret_cast<HBRUSH>(GetStockObject(DKGRAY_BRUSH)));
        } else {
            HBRUSH outer = CreateSolidBrush(RGB(0, 0, 0));
            FrameRect(dc, &r, outer);
            DeleteObject(outer);
            InflateRect(&r, -1, -1);
            if (r.right > r.left && r.bottom > r.top) {
                HBRUSH inner = CreateSolidBrush(RGB(240, 240, 240));
                FrameRect(dc, &r, inner);
                DeleteObject(inner);
            }
        }
        EndPaint(w, &ps);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

void PreviewOverlay::show(RECT screen_rect, bool is_docked) {
    const int w = screen_rect.right - screen_rect.left;
    const int h = screen_rect.bottom - screen_rect.top;
    if (w <= 4 || h <= 4) {
        hide();
        return;
    }
    if (!hwnd || !IsWindow(hwnd)) {
        auto mod = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.hInstance = mod;
        wc.lpfnWndProc = proc;
        wc.lpszClassName = L"OpenEasy.DockPreview";
        RegisterClassW(&wc);
        hwnd = CreateWindowExW(WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                               wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, mod, nullptr);
        if (hwnd) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    if (!hwnd) return;
    const bool same_rect = EqualRect(&last_rc, &screen_rect) != FALSE;
    const bool same_mode = (docked == is_docked);
    const bool visible = IsWindowVisible(hwnd) != FALSE;
    if (visible && same_rect && same_mode) return;
    docked = is_docked;
    last_rc = screen_rect;
    const int thick = is_docked ? 2 : 4;
    HRGN outer = CreateRectRgn(0, 0, w, h);
    if (w > thick * 2 && h > thick * 2) {
        HRGN inner = CreateRectRgn(thick, thick, w - thick, h - thick);
        CombineRgn(outer, outer, inner, RGN_DIFF);
        DeleteObject(inner);
    }
    SetWindowRgn(hwnd, outer, FALSE);
    SetWindowPos(hwnd, HWND_TOPMOST, screen_rect.left, screen_rect.top, w, h,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

void PreviewOverlay::hide() {
    SetRectEmpty(&last_rc);
    if (hwnd && IsWindow(hwnd)) ShowWindow(hwnd, SW_HIDE);
}

Ref mini_frame_unit(HWND mf) {
    if (!mf || !IsWindow(mf)) return {};
    wchar_t cls[32]{};
    if (GetClassNameW(mf, cls, 32) <= 0 || std::wcscmp(cls, L"OpenEasy.MiniFrame") != 0) return {};
    return state(reinterpret_cast<HWND>(GetWindowLongPtrW(mf, GWLP_USERDATA)));
}

HWND outer_hwnd(const Unit &s) {
    return (s.floating && s.mini_frame && IsWindow(s.mini_frame)) ? s.mini_frame : s.hwnd;
}

void sync_owned_mini_frames_active(HWND frame, BOOL active) {
    if (syncing_nc()) return;
    syncing_nc() = true;
    auto &frames = mini_frames();
    frames.erase(
        std::remove_if(frames.begin(), frames.end(), [](HWND h) { return !h || !IsWindow(h); }),
        frames.end());
    for (HWND mf : frames) {
        if (auto u = mini_frame_unit(mf); u && u->floating) {
            HWND root = u->form_root ? u->form_root : GetAncestor(u->owner, GA_ROOT);
            if (root == frame && IsWindowVisible(mf)) {
                SendMessageW(mf, WM_NCACTIVATE, active, 0);
            }
        }
    }
    syncing_nc() = false;
}

bool is_owned_floating(HWND frame, HWND candidate) {
    if (!frame || !candidate || !IsWindow(candidate)) return false;
    auto u = mini_frame_unit(candidate);
    if (!u) u = state(candidate);
    if (!u || !u->floating) return false;
    HWND root = u->form_root ? u->form_root : GetAncestor(u->owner, GA_ROOT);
    return root == frame;
}

HWND create_mini_frame(HWND pane_hwnd, HWND owner_root, const wchar_t *title,
                       int x, int y, int w, int h, DWORD style, DWORD ex_style) {
    auto mod = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = mod;
    wc.lpfnWndProc = mini_frame_proc;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"OpenEasy.MiniFrame";
    RegisterClassW(&wc);
    HWND mf = CreateWindowExW(ex_style, wc.lpszClassName, title ? title : L"", style,
                              x, y, w, h, owner_root, nullptr, mod, nullptr);
    if (!mf) return nullptr;
    SetWindowLongPtrW(mf, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pane_hwnd));
    if (HMENU sys = GetSystemMenu(mf, FALSE)) {
        DeleteMenu(sys, SC_MINIMIZE, MF_BYCOMMAND);
        DeleteMenu(sys, SC_MAXIMIZE, MF_BYCOMMAND);
        DeleteMenu(sys, SC_RESTORE, MF_BYCOMMAND);
    }
    mini_frames().push_back(mf);
    return mf;
}

// Host floating panels inside a true top-level WS_EX_TOOLWINDOW mini-frame (1:1 MFC CMiniDockFrameWnd)
// so Windows DWM renders the authentic slim tool-window chrome, while child HWNDs/focus survive intact.
void floating(Unit &s, bool value) {
    if (!s.ready || s.busy || !IsWindow(s.owner) || s.floating == value) return;
    if (value && !s.allow_float) return;
    if (value) {
        s.combo_master.reset();
        if (is_dock_parent(s)) {
            for (auto ch = GetWindow(s.owner, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                if (auto u = state(ch); u && u->combo_master.lock().get() == &s) u->combo_master.reset();
            }
        }
    }
    preview_overlay().hide();
    s.busy = true;
    HWND w = s.hwnd;
    if (!s.measured) measure(s);
    RECT r{};
    GetWindowRect(outer_hwnd(s), &r);
    ShowWindow(w, SW_HIDE);
    if (!s.ready) return;
    auto flags = GetWindowLongW(w, GWL_STYLE);
    s.floating = value;
    if (value) {
        HWND root = s.form_root ? s.form_root : GetAncestor(s.owner, GA_ROOT);
        const DWORD mf_style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN;
        const DWORD mf_ex = WS_EX_TOOLWINDOW;
        int fw = r.right - r.left;
        int fh = r.bottom - r.top;
        if (s.menu) {
            SIZE sz = s.menu->ideal_size(0);
            RECT box{0, 0, sz.cx, sz.cy};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = box.right - box.left;
            fh = box.bottom - box.top;
        } else if (s.band()) {
            const int cw = std::max(48, natural_band_width(s) - 12);
            const int ch = std::max(24, natural_band_height(s) - 4);
            RECT box{0, 0, cw, ch};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = box.right - box.left;
            fh = box.bottom - box.top;
        } else {
            RECT cr{};
            GetClientRect(w, &cr);
            const int cw = std::clamp<int>(cr.right - cr.left, 160, 560);
            const int ch = std::clamp<int>(cr.bottom - cr.top, 100, 460);
            RECT box{0, 0, cw, ch};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = box.right - box.left;
            fh = box.bottom - box.top;
        }
        wchar_t tbuf[256]{};
        GetWindowTextW(w, tbuf, 255);
        std::wstring ttl = tbuf[0] ? std::wstring(tbuf) : wide(s.title);
        HWND mf = create_mini_frame(w, root, ttl.c_str(), r.left, r.top, fw, fh, mf_style, mf_ex);
        if (mf) {
            s.mini_frame = mf;
            s.saved_exstyle = static_cast<DWORD>(GetWindowLongW(w, GWL_EXSTYLE));
            SetWindowLongW(w, GWL_STYLE,
                           (flags & ~(WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_BORDER)) | WS_CHILD |
                               WS_CLIPCHILDREN);
            SetWindowLongW(w, GWL_EXSTYLE,
                           s.saved_exstyle & ~(WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME));
            SetParent(w, mf);
            RECT mfc{};
            GetClientRect(mf, &mfc);
            SetWindowPos(w, HWND_TOP, 0, 0, mfc.right - mfc.left, mfc.bottom - mfc.top,
                         SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOACTIVATE);
            ShowWindow(mf, SW_SHOWNOACTIVATE);
            if (root && GetForegroundWindow() == root) {
                syncing_nc() = true;
                SendMessageW(mf, WM_NCACTIVATE, TRUE, 0);
                syncing_nc() = false;
            }
        } else {
            s.floating = false;
            ShowWindow(w, SW_SHOWNA);
            s.busy = false;
            return;
        }
    } else {
        HWND mf = s.mini_frame;
        s.mini_frame = nullptr;
        if (mf && IsWindow(mf)) {
            GetWindowRect(mf, &r);
            ShowWindow(mf, SW_HIDE);
        }
        DWORD docked_style = (flags & ~(WS_POPUP | WS_THICKFRAME | WS_SYSMENU)) | WS_CHILD;
        if (s.caption != Standard || s.menu)
            docked_style &= ~WS_CAPTION;
        else
            docked_style |= WS_CAPTION;
        SetWindowLongW(w, GWL_STYLE, docked_style);
        SetWindowLongW(w, GWL_EXSTYLE, s.saved_exstyle);
        SetParent(w, s.owner);
        if (mf && IsWindow(mf)) {
            SetWindowLongPtrW(mf, GWLP_USERDATA, 0);
            DestroyWindow(mf);
        }
        MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&r), 2);
        SetWindowPos(w, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    }
    s.busy = false;
    if (is_dock_parent(s)) {
        arrange(state(s.owner));
    } else if (s.menu) {
        if (!value)
            place_standalone_menubar(s);
        else
            refit_siblings(s.owner);
    }
    fill_single(s);
    s.fire(0);
}

LRESULT CALLBACK mini_frame_proc(HWND mf, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCDESTROY) {
        auto &frames = mini_frames();
        frames.erase(std::remove(frames.begin(), frames.end(), mf), frames.end());
        return DefWindowProcW(mf, msg, wp, lp);
    }
    HWND pane_hwnd = reinterpret_cast<HWND>(GetWindowLongPtrW(mf, GWLP_USERDATA));
    auto s = state(pane_hwnd);
    if (!s || !s->floating || s->mini_frame != mf) {
        return DefWindowProcW(mf, msg, wp, lp);
    }
    switch (msg) {
    case WM_SIZE:
        if (!s->busy && s->hwnd && IsWindow(s->hwnd)) {
            RECT cr{};
            GetClientRect(mf, &cr);
            SetWindowPos(s->hwnd, nullptr, 0, 0, cr.right - cr.left, cr.bottom - cr.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            fill_single(*s);
        }
        return 0;
    case WM_MOUSEACTIVATE:
        if ((s->menu || s->band()) && LOWORD(lp) == HTCLIENT) return MA_NOACTIVATE;
        break;
    case WM_SIZING:
        if (lp && (s->menu || (s->band() && find_child_toolbar(s->hwnd)))) {
            auto *wr = reinterpret_cast<RECT *>(lp);
            RECT chrome{0, 0, 0, 0};
            AdjustWindowRectEx(&chrome, GetWindowLongW(mf, GWL_STYLE), FALSE, GetWindowLongW(mf, GWL_EXSTYLE));
            const int dx = chrome.right - chrome.left;
            const int dy = chrome.bottom - chrome.top;
            const int cw = std::max<int>(s->menu ? 48 : 28, (wr->right - wr->left) - dx);
            SIZE need = s->menu ? s->menu->ideal_size(cw) : sync_child_toolbar(*s, cw);
            if (need.cy > 0) {
                const int total_h = need.cy + dy;
                if (wp == WMSZ_TOP || wp == WMSZ_TOPLEFT || wp == WMSZ_TOPRIGHT)
                    wr->top = wr->bottom - total_h;
                else
                    wr->bottom = wr->top + total_h;
                return TRUE;
            }
        }
        break;
    case WM_NCACTIVATE:
        if (!syncing_nc()) {
            HWND root = s->form_root ? s->form_root : GetAncestor(s->owner, GA_ROOT);
            if (wp == TRUE) {
                if (root && IsWindow(root)) {
                    syncing_nc() = true;
                    SendMessageW(root, WM_NCACTIVATE, TRUE, reinterpret_cast<LPARAM>(mf));
                    syncing_nc() = false;
                }
            } else {
                HWND other = reinterpret_cast<HWND>(lp);
                if (other == root || is_owned_floating(root, other)) {
                    return DefWindowProcW(mf, msg, TRUE, lp);
                }
            }
        }
        break;
    case WM_NCLBUTTONDBLCLK:
        if (wp == HTCAPTION) {
            floating(*s, false);
            return 0;
        }
        break;
    case WM_NCLBUTTONDOWN:
        if (wp == HTCAPTION) {
            SetWindowPos(mf, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            if (DragDetect(mf, p) && s->ready) {
                track_dock_drag(*s, p);
            }
            return 0;
        }
        break;
    case WM_MOVING: {
        s->moving = true;
        const bool force_float = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        POINT pt{};
        GetCursorPos(&pt);
        auto t = force_float ? DropTarget{} : compute_drop_target(*s, pt);
        if (t.valid)
            preview_overlay().show(t.preview_screen, true);
        else
            preview_overlay().hide();
        break;
    }
    case WM_EXITSIZEMOVE:
        if (s->moving) {
            s->moving = false;
            preview_overlay().hide();
            drop(*s);
        }
        break;
    case WM_CAPTURECHANGED:
        if (s->moving) preview_overlay().hide();
        break;
    case WM_CLOSE:
        preview_overlay().hide();
        ShowWindow(mf, SW_HIDE);
        ShowWindow(s->hwnd, SW_HIDE);
        return 0;
    }
    return DefWindowProcW(mf, msg, wp, lp);
}

} // namespace workspace::detail
