#include "workspace.h"
#include "doc_tabs.h"
#include "menu_strip.h"
#include <edk/window_service.hpp>
#include <algorithm>
#include <climits>
#include <cstring>
#include <cwchar>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace workspace {
namespace {
using N = abi::NotifySys;
using edk::host::notify;
constexpr UINT initialized = 0x806f;
constexpr UINT layout_after_show = WM_APP + 0x367;
constexpr UINT layout_menu = WM_APP + 0x368;
constexpr UINT layout_tabs = WM_APP + 0x369;
constexpr UINT_PTR subclass_id = 0x57534b31;

struct Properties {
    uint32_t format = 0x31534b57;
    int side = 0;
    int fill = 1;
};

enum Caption { Standard, Compact, Hidden, Toolbar };

struct Unit {
    struct {
        abi::dword_t form, unit;
        abi::bool_t design;
    } id{};
    Kind kind{};
    Properties props;
    Caption caption{Standard};
    bool maximized{};
    bool allow_float{true};
    bool allow_vert_dock{true};
    bool dynamic_menu{}; // true when created via DynamicMenuBar::BindWindow or DockManager::DockMenu
    std::string title;
    HWND hwnd{}, owner{}, client{}, form_root{}, mini_frame{};
    DWORD saved_exstyle{};
    bool document{}, floating{}, ready{}, busy{}, closing{}, moving{};
    bool measured{}, bands_normalized{};
    bool resizing_edge{};
    bool resizing_combo{};
    int split_origin_pos{};
    int split_origin_size{};
    int combo_origin_span{1};
    int compact_btn_down{-1}; // 0=float/dock [□], 1=close/hide [×]
    bool compact_btn_pushed{};
    int edge{}, width{}, height{}, design_w{}, design_h{};
    int row_id{}, col_order{};
    bool dock_menu{}, updating_menu{}, classic_theme{};
    HWND menu_bar{}, status_bar{};
    int doc_tabs_mode{0}; // 0=Auto(>1), 1=Always, 2=Hidden (Kind::Client)
    COLORREF tab_color{CLR_INVALID}; // custom tab tint (Kind::Document)
    std::vector<HWND> doc_order;     // stable MDI document tab order (Kind::Client)
    std::unique_ptr<DocTabStrip> doc_tabs;
    std::weak_ptr<Unit> combo_master;
    int combo_permille{500};
    std::weak_ptr<Unit> workspace;
    std::unique_ptr<MenuStrip> menu;

    bool band() const { return (kind == Kind::Pane && caption == Toolbar) || menu != nullptr; }
    bool spans_full_row() const { return menu != nullptr; }
    bool vertical_band() const {
        const int e = edge ? edge : (props.side ? props.side : 3);
        return band() && !floating && (e == 1 || e == 2);
    }

    bool fire(int index) const {
        if (!ready || id.design || !id.unit) return true;
        abi::event_notify2 e{};
        e.m_dwFormId = id.form;
        e.m_dwUnitId = id.unit;
        e.m_nEventIndex = index;
        auto handled = notify(N::NrsEventNotify2, abi::NotifyPtr(&e));
        return !(handled && e.m_blHasRetVal && !e.m_infRetData.m_bool);
    }
};
using Ref = std::shared_ptr<Unit>;
std::vector<std::weak_ptr<Unit>> g_menubars;
thread_local bool g_syncing_nc = false;
thread_local std::vector<HWND> g_mdi_clients;
thread_local HHOOK g_mdi_hook = nullptr;

LRESULT CALLBACK mdi_accel_hook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == PM_REMOVE && lp && !g_mdi_clients.empty()) {
        auto *m = reinterpret_cast<MSG *>(lp);
        if ((m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) &&
            (m->wParam == VK_TAB || m->wParam == VK_F4 || m->wParam == VK_F6) &&
            (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
            bool menu_open = false;
            for (const auto &wb : g_menubars) {
                if (auto b = wb.lock(); b && b->menu && b->menu->is_tracking_popup()) {
                    menu_open = true;
                    break;
                }
            }
            if (!menu_open && m->hwnd) {
                HWND root = GetAncestor(m->hwnd, GA_ROOT);
                if (root && IsWindowEnabled(root)) {
                    for (HWND c : g_mdi_clients) {
                        if (IsWindow(c) && IsWindowVisible(c) && GetAncestor(c, GA_ROOT) == root) {
                            if (TranslateMDISysAccel(c, m)) {
                                m->message = WM_NULL;
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    return CallNextHookEx(g_mdi_hook, code, wp, lp);
}

void register_mdi_client(HWND client) {
    if (!client) return;
    if (std::find(g_mdi_clients.begin(), g_mdi_clients.end(), client) == g_mdi_clients.end())
        g_mdi_clients.push_back(client);
    if (!g_mdi_hook)
        g_mdi_hook = SetWindowsHookExW(WH_GETMESSAGE, mdi_accel_hook, nullptr, GetCurrentThreadId());
}

void unregister_mdi_client(HWND client) {
    g_mdi_clients.erase(
        std::remove_if(g_mdi_clients.begin(), g_mdi_clients.end(),
                       [client](HWND h) { return h == client || !IsWindow(h); }),
        g_mdi_clients.end());
    if (g_mdi_clients.empty() && g_mdi_hook) {
        UnhookWindowsHookEx(g_mdi_hook);
        g_mdi_hook = nullptr;
    }
}

// Classic VC6 / MFC 5.95 CDockContext hollow drag tracker (click-through, non-activating, DWM-safe):
//   - docked == true  : crisp thin 2px hollow frame (1px dark outer + 1px light inner)
//   - docked == false : thick 4px hollow 8x8 checkerboard halftone frame (matches CDC::GetHalftoneBrush)
struct PreviewOverlay {
    HWND hwnd{};
    HBRUSH halftone{};
    bool docked{true};
    RECT last_rc{};

    HBRUSH halftone_brush() {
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

    static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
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

    void show(RECT screen_rect, bool is_docked = true) {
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

    void hide() {
        SetRectEmpty(&last_rc);
        if (hwnd && IsWindow(hwnd)) ShowWindow(hwnd, SW_HIDE);
    }
};
thread_local PreviewOverlay g_preview;

LRESULT CALLBACK control_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK frame_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK mini_frame_proc(HWND, UINT, WPARAM, LPARAM);

Ref state(HWND w) {
    DWORD_PTR data{};
    if (w && GetWindowSubclass(w, control_proc, subclass_id, &data)) return *reinterpret_cast<Ref *>(data);
    return {};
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
std::vector<HWND> g_mini_frames;
void sync_owned_mini_frames_active(HWND frame, BOOL active) {
    if (g_syncing_nc) return;
    g_syncing_nc = true;
    g_mini_frames.erase(
        std::remove_if(g_mini_frames.begin(), g_mini_frames.end(), [](HWND h) { return !h || !IsWindow(h); }),
        g_mini_frames.end());
    for (HWND mf : g_mini_frames) {
        if (auto u = mini_frame_unit(mf); u && u->floating) {
            HWND root = u->form_root ? u->form_root : GetAncestor(u->owner, GA_ROOT);
            if (root == frame && IsWindowVisible(mf)) {
                SendMessageW(mf, WM_NCACTIVATE, active, 0);
            }
        }
    }
    g_syncing_nc = false;
}
Ref lookup(abi::hunit_t unit) {
    if (!unit || unit == abi::nr_err) return {};
    return state(reinterpret_cast<HWND>(notify(N::NasGetHwndOfCwndObject, unit)));
}
Ref lookup(abi::munit id) {
    return lookup(static_cast<abi::hunit_t>(notify(N::NrsGetUnitPtr, id.form_id, id.unit_id)));
}
std::wstring wide(const std::string &title) {
    int n = MultiByteToWideChar(CP_UTF8, 0, title.data(), int(title.size()), nullptr, 0);
    std::wstring result(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, title.data(), int(title.size()), result.data(), n);
    return result;
}
void set_title(Unit &s, const char *title) {
    s.title = title ? title : "";
    SetWindowTextW(s.hwnd, wide(s.title).c_str());
}
RECT area(HWND w) {
    RECT r{};
    GetClientRect(w, &r);
    return r;
}
void place(HWND w, RECT r) {
    const int nw = std::max(0L, r.right - r.left);
    const int nh = std::max(0L, r.bottom - r.top);
    if (HWND parent = GetParent(w)) {
        RECT cur{};
        if (GetWindowRect(w, &cur)) {
            MapWindowPoints(nullptr, parent, reinterpret_cast<LPPOINT>(&cur), 2);
            if (cur.left == r.left && cur.top == r.top && (cur.right - cur.left) == nw &&
                (cur.bottom - cur.top) == nh) {
                return;
            }
        }
    }
    SetWindowPos(w, nullptr, r.left, r.top, nw, nh, SWP_NOACTIVATE | SWP_NOZORDER);
}

UINT detached_menu_swap_msg() {
    static const UINT msg = RegisterWindowMessageW(L"ERT_DETACHED_HMENU_SWAP");
    return msg;
}

void prune_menubars() {
    g_menubars.erase(std::remove_if(g_menubars.begin(), g_menubars.end(),
                                    [](const std::weak_ptr<Unit> &wp) {
                                        auto sp = wp.lock();
                                        return !sp || !sp->hwnd || !IsWindow(sp->hwnd);
                                    }),
                     g_menubars.end());
}

Ref find_menubar_for_frame(HWND root) {
    if (!root) return {};
    prune_menubars();
    for (const auto &wp : g_menubars) {
        if (auto sp = wp.lock(); sp && sp->menu && sp->form_root == root && sp->hwnd && IsWindow(sp->hwnd))
            return sp;
    }
    return {};
}

Ref find_dock_in_frame(HWND root) {
    if (!root || !IsWindow(root)) return {};
    for (auto w = GetWindow(root, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (auto u = state(w); u && u->kind == Kind::Dock) return u;
    }
    return {};
}

bool is_dock_parent(const Unit &s) {
    auto p = state(s.owner);
    return p && p->kind == Kind::Dock;
}

bool is_owned_floating(HWND frame, HWND candidate) {
    if (!frame || !candidate || !IsWindow(candidate)) return false;
    auto u = mini_frame_unit(candidate);
    if (!u) u = state(candidate);
    if (!u || !u->floating) return false;
    HWND root = u->form_root ? u->form_root : GetAncestor(u->owner, GA_ROOT);
    return root == frame;
}

HWND find_mdi_client(HWND owner, HWND form_root) {
    auto scan = [](HWND container) -> HWND {
        if (!container || !IsWindow(container)) return nullptr;
        for (auto w = GetWindow(container, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            if (auto host = state(w); host && host->client && IsWindow(host->client)) return host->client;
        }
        return nullptr;
    };
    if (HWND c = scan(owner)) return c;
    if (form_root && form_root != owner) {
        if (HWND c = scan(form_root)) return c;
        for (auto w = GetWindow(form_root, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            if (auto dock = state(w); dock && dock->kind == Kind::Dock) {
                if (HWND c = scan(w)) return c;
            }
        }
    }
    return nullptr;
}

UINT_PTR frame_hook_key(HWND bar_hwnd) {
    return reinterpret_cast<UINT_PTR>(bar_hwnd) ^ static_cast<UINT_PTR>(0x4d454e55u);
}

void install_frame_hook(Unit &bar) {
    if (bar.id.design || !bar.form_root || !IsWindow(bar.form_root) || !bar.hwnd) return;
    SetWindowSubclass(bar.form_root, frame_proc, frame_hook_key(bar.hwnd),
                      reinterpret_cast<DWORD_PTR>(bar.hwnd));
}

void remove_frame_hook(Unit &bar) {
    if (!bar.form_root || !IsWindow(bar.form_root) || !bar.hwnd) return;
    RemoveWindowSubclass(bar.form_root, frame_proc, frame_hook_key(bar.hwnd));
}

HWND find_child_toolbar(HWND pane_hwnd) {
    if (!pane_hwnd || !IsWindow(pane_hwnd)) return nullptr;
    HWND first = GetWindow(pane_hwnd, GW_CHILD);
    if (!first || GetWindow(first, GW_HWNDNEXT)) return nullptr;
    wchar_t cls[64]{};
    if (GetClassNameW(first, cls, 64) > 0 && _wcsicmp(cls, TOOLBARCLASSNAMEW) == 0) return first;
    return nullptr;
}

// Synchronize an embedded Win32 ToolbarWindow32 (e.g. iext 工具条) between
// horizontal single-row, vertical single-column (Left/Right dock), and floating multi-row wrap.
SIZE sync_child_toolbar(Unit &pane, int wrap_width = 0) {
    HWND tb = find_child_toolbar(pane.hwnd);
    if (!tb) return {};
    LONG style = GetWindowLongW(tb, GWL_STYLE);
    if (!(style & TBSTYLE_WRAPABLE)) SetWindowLongW(tb, GWL_STYLE, style | TBSTYLE_WRAPABLE);
    const int count = static_cast<int>(SendMessageW(tb, TB_BUTTONCOUNT, 0, 0));
    if (count <= 0) return {};

    const bool vert = pane.vertical_band();
    const DWORD bsz = static_cast<DWORD>(SendMessageW(tb, TB_GETBUTTONSIZE, 0, 0));
    const int btn_w = std::max<int>(22, LOWORD(bsz));
    const int btn_h = std::max<int>(22, HIWORD(bsz));

    if (vert) {
        // Single-column vertical toolbar (1:1 MFC CToolBar vertical dock).
        int total_h = 0;
        for (int i = 0; i < count; ++i) {
            TBBUTTON b{};
            if (!SendMessageW(tb, TB_GETBUTTON, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&b))) continue;
            if (b.fsState & TBSTATE_HIDDEN) continue;
            if (!(b.fsState & TBSTATE_WRAP)) {
                SendMessageW(tb, TB_SETSTATE, static_cast<WPARAM>(b.idCommand),
                             MAKELONG(b.fsState | TBSTATE_WRAP, 0));
            }
            total_h += (b.fsStyle & BTNS_SEP) ? 8 : btn_h;
        }
        SendMessageW(tb, TB_AUTOSIZE, 0, 0);
        RECT last{};
        for (int i = count - 1; i >= 0; --i) {
            if (SendMessageW(tb, TB_GETITEMRECT, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&last)) &&
                last.bottom > last.top) {
                total_h = std::max<int>(total_h, last.bottom + 2);
                break;
            }
        }
        return {btn_w + 2, std::max<int>(btn_h, total_h)};
    }

    if (pane.floating && wrap_width > 0) {
        // Floating multi-row wrap based on current client width.
        int x = 0;
        int rows = 1;
        int max_x = 0;
        for (int i = 0; i < count; ++i) {
            TBBUTTON b{};
            if (!SendMessageW(tb, TB_GETBUTTON, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&b))) continue;
            if (b.fsState & TBSTATE_HIDDEN) continue;
            int iw = (b.fsStyle & BTNS_SEP) ? 8 : btn_w;
            bool need_wrap = false;
            if (i + 1 < count) {
                TBBUTTON nb{};
                int nw = btn_w;
                if (SendMessageW(tb, TB_GETBUTTON, static_cast<WPARAM>(i + 1), reinterpret_cast<LPARAM>(&nb)))
                    nw = (nb.fsStyle & BTNS_SEP) ? 8 : btn_w;
                if (x + iw + nw > wrap_width && x + iw > 0) need_wrap = true;
            }
            BYTE want = need_wrap ? static_cast<BYTE>(b.fsState | TBSTATE_WRAP)
                                  : static_cast<BYTE>(b.fsState & ~TBSTATE_WRAP);
            if (want != b.fsState) SendMessageW(tb, TB_SETSTATE, static_cast<WPARAM>(b.idCommand), MAKELONG(want, 0));
            x += iw;
            max_x = std::max(max_x, x);
            if (need_wrap) {
                x = 0;
                ++rows;
            }
        }
        SendMessageW(tb, TB_AUTOSIZE, 0, 0);
        return {std::max(btn_w, max_x), std::max(btn_h, rows * btn_h + 2)};
    }

    // Horizontal single-row toolbar.
    for (int i = 0; i < count; ++i) {
        TBBUTTON b{};
        if (!SendMessageW(tb, TB_GETBUTTON, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(&b))) continue;
        if (b.fsState & TBSTATE_WRAP) {
            SendMessageW(tb, TB_SETSTATE, static_cast<WPARAM>(b.idCommand),
                         MAKELONG(b.fsState & ~TBSTATE_WRAP, 0));
        }
    }
    SendMessageW(tb, TB_AUTOSIZE, 0, 0);
    SIZE sz{};
    if (SendMessageW(tb, TB_GETMAXSIZE, 0, reinterpret_cast<LPARAM>(&sz)) && sz.cx > 0) return sz;
    return {btn_w, btn_h};
}

void fill_single(Unit &s) {
    if (s.menu) {
        HWND client = s.id.design ? nullptr : find_mdi_client(s.owner, s.form_root);
        const int eff_edge = s.edge ? s.edge : (s.props.side ? s.props.side : 3);
        s.menu->layout(client, eff_edge, s.floating, s.allow_float);
        return;
    }
    if (s.band() && !s.id.design) {
        RECT cr = area(s.hwnd);
        sync_child_toolbar(s, s.floating ? (cr.right - cr.left) : 0);
    }
    HWND child = GetWindow(s.hwnd, GW_CHILD);
    if (s.props.fill && child && !GetWindow(child, GW_HWNDNEXT)) place(child, area(s.hwnd));
}

void refit_siblings(HWND parent);
void place_standalone_menubar(Unit &s) {
    if (!s.menu || s.id.design || !s.ready || s.floating || !s.owner || is_dock_parent(s)) return;
    if (!s.edge) s.edge = 3;
    if (!s.allow_vert_dock && (s.edge == 1 || s.edge == 2)) s.edge = 3;
    const int thick = s.menu->thickness();
    s.width = thick;
    s.height = thick;
    RECT r = area(s.owner);
    RECT next = r;
    switch (s.edge) {
    case 1:
        next.right = std::min<LONG>(r.right, r.left + thick);
        break;
    case 2:
        next.left = std::max<LONG>(r.left, r.right - thick);
        break;
    case 4:
        next.top = std::max<LONG>(r.top, r.bottom - thick);
        break;
    default:
        next.bottom = std::min<LONG>(r.bottom, r.top + thick);
        break;
    }
    place(s.hwnd, next);
    fill_single(s);
    refit_siblings(s.owner);
}

int nearest(RECT r, POINT p) {
    LONG distance[]{p.x - r.left, r.right - p.x, p.y - r.top, r.bottom - p.y};
    return int(std::min_element(distance, distance + 4) - distance) + 1;
}

// Compute tight content-hugging width/height for toolbar bands (matching MFC CToolBar capsules).
int natural_band_width(const Unit &pane) {
    if (pane.menu) return pane.menu->thickness();
    constexpr int kNcHorz = 12; // 9px left gripper + 3px right border
    HWND first = GetWindow(pane.hwnd, GW_CHILD);
    if (first && !GetWindow(first, GW_HWNDNEXT)) {
        wchar_t cls[64]{};
        if (GetClassNameW(first, cls, 64) > 0 && _wcsicmp(cls, TOOLBARCLASSNAMEW) == 0) {
            SIZE sz{};
            if (SendMessageW(first, TB_GETMAXSIZE, 0, reinterpret_cast<LPARAM>(&sz)) && sz.cx > 0) {
                return std::max<int>(48, sz.cx + kNcHorz + 4);
            }
        }
    }
    if (first && GetWindow(first, GW_HWNDNEXT)) {
        // Multi-control toolbar band (e.g. two ComboBoxes in 导航面板): hug rightmost child.
        int max_right = 0;
        for (HWND ch = first; ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
            if (!(GetWindowLongW(ch, GWL_STYLE) & WS_VISIBLE)) continue;
            RECT cr{};
            GetWindowRect(ch, &cr);
            MapWindowPoints(nullptr, pane.hwnd, reinterpret_cast<POINT *>(&cr), 2);
            max_right = std::max<int>(max_right, cr.right);
        }
        if (max_right > 0) return std::max<int>(48, max_right + 4 + kNcHorz);
    }
    int base = pane.design_w > 0 ? pane.design_w : pane.width;
    return std::max<int>(48, base);
}

int natural_band_height(const Unit &pane) {
    if (pane.menu) return pane.menu->thickness();
    constexpr int kNcVert = 4; // 2px top + 2px bottom BDR_RAISEDINNER chrome
    int base = pane.design_h > 0 ? pane.design_h : pane.height;
    return std::max<int>(27, base + kNcVert);
}

void measure(Unit &pane) {
    RECT r{};
    GetWindowRect(pane.hwnd, &r);
    pane.width = r.right - r.left;
    pane.height = r.bottom - r.top;
    if (!pane.measured) {
        pane.design_w = pane.width;
        pane.design_h = pane.height;
        pane.measured = true;
    }
    POINT tl{r.left, r.top};
    POINT mid{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    ScreenToClient(pane.owner, &tl);
    ScreenToClient(pane.owner, &mid);
    if (pane.menu) {
        pane.row_id = -1000;
        pane.col_order = 0;
        pane.edge = pane.props.side ? pane.props.side : 3;
        const int thick = pane.menu->thickness();
        pane.width = thick;
        pane.height = thick;
        if (!pane.allow_vert_dock && (pane.edge == 1 || pane.edge == 2)) pane.edge = 3;
    } else {
        pane.edge = pane.props.side ? pane.props.side : nearest(area(pane.owner), mid);
        pane.row_id = (pane.edge >= 3) ? tl.y : tl.x;
        pane.col_order = (pane.edge >= 3) ? tl.x : tl.y;
    }
}

void normalize_band_rows(std::vector<Ref> &bands, int edge) {
    std::vector<Ref> list;
    for (auto &b : bands)
        if (b->band() && b->edge == edge && !b->spans_full_row()) list.push_back(b);
    if (list.empty()) return;
    std::stable_sort(list.begin(), list.end(), [](const Ref &a, const Ref &b) {
        if (a->row_id != b->row_id) return a->row_id < b->row_id;
        return a->col_order < b->col_order;
    });
    // Cluster initial design-time rows within 12px tolerance only on first arrange.
    int cur_row = 0;
    int last_raw = list.front()->row_id;
    int col = 0;
    for (auto &b : list) {
        if (b->row_id - last_raw > 12) {
            cur_row += 10;
            last_raw = b->row_id;
            col = 0;
        }
        b->row_id = cur_row;
        b->col_order = col;
        col += 10;
    }
}

// Keep the design-time rectangle until every sibling has been reparented.
void arrange(const Ref &manager) {
    if (!manager || manager->kind != Kind::Dock || manager->busy || !manager->ready) return;
    manager->busy = true;
    RECT r = area(manager->hwnd);
    std::vector<Ref> panes;
    HWND center{};
    bool first_measure = !manager->bands_normalized;
    for (auto w = GetWindow(manager->hwnd, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        auto child = state(w);
        if (!child) continue;
        if (child->kind == Kind::Client) center = w;
        if (child->kind == Kind::Pane && !child->floating && (GetWindowLongW(w, GWL_STYLE) & WS_VISIBLE))
            panes.push_back(child);
    }
    for (const auto &pane : panes) {
        if (!pane->measured) {
            measure(*pane);
        }
        if (pane->menu) {
            const int thick = pane->menu->thickness();
            pane->width = thick;
            pane->height = thick;
            if (!pane->allow_vert_dock && (pane->edge == 1 || pane->edge == 2)) pane->edge = 3;
        }
    }
    if (first_measure && !panes.empty()) {
        manager->bands_normalized = true;
        for (int e = 1; e <= 4; ++e) normalize_band_rows(panes, e);
    }

    auto layout_horiz_bands = [&](int edge) {
        std::vector<Ref> list;
        for (auto &p : panes)
            if (p->band() && p->edge == edge) list.push_back(p);
        std::stable_sort(list.begin(), list.end(), [](const Ref &a, const Ref &b) {
            if (a->spans_full_row() != b->spans_full_row()) return a->spans_full_row() > b->spans_full_row();
            if (a->row_id != b->row_id) return a->row_id < b->row_id;
            return a->col_order < b->col_order;
        });

        // Group by logical row_id, then wrap into visual rows when narrow.
        size_t i = 0;
        while (i < list.size()) {
            const int rid = list[i]->row_id;
            const bool full = list[i]->spans_full_row();
            if (full) {
                auto &b = list[i++];
                const int h = std::min<int>(std::max(0L, r.bottom - r.top), b->menu->thickness());
                RECT next = r;
                if (edge == 3) {
                    next.bottom = (r.top += h);
                } else {
                    next.top = (r.bottom -= h);
                }
                place(b->hwnd, next);
                continue;
            }
            std::vector<Ref> row;
            while (i < list.size() && !list[i]->spans_full_row() && list[i]->row_id == rid) row.push_back(list[i++]);

            // Split row into visual sub-rows if total width exceeds available width.
            size_t s = 0;
            while (s < row.size()) {
                int avail = std::max<int>(48, r.right - r.left);
                int used = 0;
                int row_h = 0;
                size_t e_idx = s;
                while (e_idx < row.size()) {
                    int bw = natural_band_width(*row[e_idx]);
                    if (e_idx > s && used + bw > avail) break;
                    used += bw;
                    row_h = std::max(row_h, natural_band_height(*row[e_idx]));
                    ++e_idx;
                }
                row_h = std::min<int>(std::max(0L, r.bottom - r.top), row_h);
                int row_y = (edge == 3) ? r.top : (r.bottom - row_h);
                if (edge == 3)
                    r.top += row_h;
                else
                    r.bottom -= row_h;

                int x = r.left;
                for (size_t k = s; k < e_idx; ++k) {
                    auto &b = row[k];
                    int bw = std::min<int>(natural_band_width(*b), std::max<int>(48, r.right - x));
                    RECT next{x, row_y, x + bw, row_y + row_h};
                    place(b->hwnd, next);
                    x += bw;
                }
                s = e_idx;
            }
        }
    };

    auto layout_vert_bands = [&](int edge) {
        std::vector<Ref> list;
        for (auto &p : panes)
            if (p->band() && p->edge == edge) list.push_back(p);
        std::stable_sort(list.begin(), list.end(), [](const Ref &a, const Ref &b) {
            if (a->spans_full_row() != b->spans_full_row()) return a->spans_full_row() > b->spans_full_row();
            if (a->row_id != b->row_id) return a->row_id < b->row_id;
            return a->col_order < b->col_order;
        });
        for (auto &b : list) {
            int bw = b->menu ? b->menu->thickness() : natural_band_height(*b);
            int bh = std::max(0L, r.bottom - r.top);
            if (!b->menu && find_child_toolbar(b->hwnd)) {
                SIZE tbsz = sync_child_toolbar(*b);
                if (tbsz.cx > 0) bw = std::max<int>(28, tbsz.cx + 4);
                if (tbsz.cy > 0) bh = std::min<int>(bh, tbsz.cy + 12);
            }
            const int w = std::min<int>(std::max(0L, r.right - r.left), bw);
            RECT next = r;
            if (edge == 1)
                next.right = (r.left += w);
            else
                next.left = (r.right -= w);
            if (!b->spans_full_row()) next.bottom = std::min<LONG>(next.bottom, next.top + std::max(48, bh));
            place(b->hwnd, next);
        }
    };

    // 1. Horizontal bands (MenuBar + multi-band toolbars) at Top and Bottom
    layout_horiz_bands(3);
    layout_horiz_bands(4);

    // 2. Non-band horizontal panes at Top and Bottom (supports dual-pane combo split)
    auto is_combo_secondary = [](const Ref &p) -> bool {
        auto m = p->combo_master.lock();
        return m && !m->floating && !p->floating && m->edge == p->edge && m->hwnd && IsWindowVisible(m->hwnd);
    };
    auto find_combo_secondary = [&](const Ref &master) -> Ref {
        for (auto &cand : panes) {
            if (!cand->band() && cand != master && cand->edge == master->edge &&
                cand->combo_master.lock() == master) {
                return cand;
            }
        }
        return {};
    };

    for (auto &pane : panes) {
        if (pane->band() || pane->edge < 3 || is_combo_secondary(pane)) continue;
        RECT next = r;
        int h = std::min<int>(std::max(0L, r.bottom - r.top), pane->height);
        if (pane->edge == 3)
            next.bottom = (r.top += h);
        else
            next.top = (r.bottom -= h);
        if (auto sec = find_combo_secondary(pane)) {
            const int span = std::max<int>(96, next.right - next.left);
            const int split_w = std::clamp<int>(MulDiv(span, pane->combo_permille, 1000), 48, span - 48);
            RECT r1{next.left, next.top, next.left + split_w, next.bottom};
            RECT r2{next.left + split_w, next.top, next.right, next.bottom};
            sec->height = pane->height;
            place(pane->hwnd, r1);
            place(sec->hwnd, r2);
        } else {
            place(pane->hwnd, next);
        }
    }

    // 3. Vertical bands (vertically docked MenuBar / toolbars) at Left and Right
    layout_vert_bands(1);
    layout_vert_bands(2);

    // 4. Side panes at Left and Right (supports 5.95 dual-pane combo split, e.g. 工作夹 + 信息面板)
    for (auto &pane : panes) {
        if (pane->band() || pane->edge >= 3 || is_combo_secondary(pane)) continue;
        RECT next = r;
        int w = std::min<int>(std::max(0L, r.right - r.left), pane->width);
        if (pane->edge == 1)
            next.right = (r.left += w);
        else
            next.left = (r.right -= w);
        if (auto sec = find_combo_secondary(pane)) {
            const int span = std::max<int>(96, next.bottom - next.top);
            const int split_h = std::clamp<int>(MulDiv(span, pane->combo_permille, 1000), 48, span - 48);
            RECT r1{next.left, next.top, next.right, next.top + split_h};
            RECT r2{next.left, next.top + split_h, next.right, next.bottom};
            sec->width = pane->width;
            place(pane->hwnd, r1);
            place(sec->hwnd, r2);
        } else {
            place(pane->hwnd, next);
        }
    }

    // 5. Center MDI client
    if (center) place(center, r);
    manager->busy = false;
}

void sync_doc_tabs(Unit &host) {
    if (host.kind != Kind::Client || host.id.design || !host.client || !IsWindow(host.client)) return;
    // Prune closed or hidden windows from stable tab order (check WS_VISIBLE so docs created
    // in _启动窗口_创建完毕 before the form is shown keep their exact creation order!)
    host.doc_order.erase(
        std::remove_if(host.doc_order.begin(), host.doc_order.end(),
                       [](HWND h) { return !h || !IsWindow(h) || !(GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE); }),
        host.doc_order.end());
    // Append any visible MDI child not yet tracked
    for (HWND ch = GetWindow(host.client, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
        if (!(GetWindowLongW(ch, GWL_STYLE) & WS_VISIBLE)) continue;
        auto doc = state(ch);
        if (!doc || !doc->document) continue;
        if (std::find(host.doc_order.begin(), host.doc_order.end(), ch) == host.doc_order.end())
            host.doc_order.push_back(ch);
    }

    HWND active = reinterpret_cast<HWND>(SendMessageW(host.client, WM_MDIGETACTIVE, 0, 0));
    std::vector<DocTabStrip::Entry> entries;
    entries.reserve(host.doc_order.size());
    int active_idx = -1;
    for (HWND ch : host.doc_order) {
        auto doc = state(ch);
        wchar_t buf[256]{};
        GetWindowTextW(ch, buf, 255);
        std::wstring label = buf[0] ? std::wstring(buf) : (doc ? wide(doc->title) : L"文档");
        if (ch == active) active_idx = static_cast<int>(entries.size());
        entries.push_back({ch, std::move(label), doc ? doc->tab_color : CLR_INVALID});
    }

    const bool show = host.doc_tabs &&
                      ((host.doc_tabs_mode == 1 && !entries.empty()) ||
                       (host.doc_tabs_mode == 0 && entries.size() > 1));
    RECT r = area(host.hwnd);
    if (show) {
        const int th = DocTabStrip::strip_height();
        RECT mr{r.left, r.top, r.right, std::max<LONG>(r.top, r.bottom - th)};
        RECT tr{r.left, mr.bottom, r.right, r.bottom};
        place(host.client, mr);
        host.doc_tabs->set_documents(std::move(entries), active_idx);
        host.doc_tabs->place(tr);
        host.doc_tabs->set_visible(true);
    } else {
        if (host.doc_tabs) host.doc_tabs->set_visible(false);
        place(host.client, r);
    }
}

void fit(Unit &s) {
    if (!s.props.fill || !s.owner) return;
    auto parent = state(s.owner);
    if (parent && parent->kind == Kind::Dock) return;
    RECT r = area(s.owner);
    HWND explicit_sb = (s.kind == Kind::Dock && s.status_bar && IsWindow(s.status_bar) &&
                        IsWindowVisible(s.status_bar))
                           ? s.status_bar
                           : nullptr;
    if (explicit_sb) {
        RECT sr{};
        GetWindowRect(explicit_sb, &sr);
        const int sh = std::max<int>(0, sr.bottom - sr.top);
        if (sh > 0 && sh < (r.bottom - r.top)) {
            if (GetParent(explicit_sb) == s.owner) {
                place(explicit_sb, {r.left, r.bottom - sh, r.right, r.bottom});
            }
            r.bottom -= sh;
        }
    }
    for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        if (w == s.hwnd || w == explicit_sb || !IsWindowVisible(w)) continue;
        if (auto bar = state(w); bar && bar->menu && !bar->floating) {
            const int thick = bar->menu->thickness();
            const int e = bar->edge ? bar->edge : 3;
            switch (e) {
            case 1:
                r.left = std::min<LONG>(r.right, r.left + thick);
                break;
            case 2:
                r.right = std::max<LONG>(r.left, r.right - thick);
                break;
            case 4:
                r.bottom = std::max<LONG>(r.top, r.bottom - thick);
                break;
            default:
                r.top = std::min<LONG>(r.bottom, r.top + thick);
                break;
            }
            continue;
        }
        // Automatically reserve bottom space for standard Win32 status bar (msctls_statusbar32)
        if (!explicit_sb) {
            wchar_t cls[64]{};
            if (GetClassNameW(w, cls, 64) > 0 && _wcsicmp(cls, STATUSCLASSNAMEW) == 0) {
                SendMessageW(w, WM_SIZE, 0, 0);
                RECT sr{};
                GetWindowRect(w, &sr);
                const int sh = std::max<int>(0, sr.bottom - sr.top);
                if (sh > 0 && sh < (r.bottom - r.top)) r.bottom -= sh;
            }
        }
    }
    place(s.hwnd, r);
}

void refit_siblings(HWND parent) {
    if (!parent || !IsWindow(parent)) return;
    for (auto w = GetWindow(parent, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        auto child = state(w);
        if (child && (child->kind == Kind::Client || child->kind == Kind::Dock) && child->ready) {
            fit(*child);
            if (child->kind == Kind::Dock) arrange(child);
        }
    }
}

HWND create_window(Unit &, HWND, DWORD, unsigned, int, int, int, int);

Ref attach_menubar_internal(HWND frame, HWND host_parent, bool allow_float, bool allow_vert) {
    if (!frame || !IsWindow(frame) || !host_parent || !IsWindow(host_parent)) return {};
    if (auto existing = find_menubar_for_frame(frame)) {
        existing->allow_float = allow_float;
        existing->allow_vert_dock = allow_vert;
        existing->menu->update();
        if (is_dock_parent(*existing))
            arrange(state(existing->owner));
        else
            place_standalone_menubar(*existing);
        fill_single(*existing);
        return existing;
    }

    auto bar = std::make_shared<Unit>();
    bar->kind = Kind::Pane;
    bar->caption = Toolbar;
    bar->dynamic_menu = true;
    bar->allow_float = allow_float;
    bar->allow_vert_dock = allow_vert;
    bar->row_id = -1000;
    bar->col_order = 0;
    bar->edge = 3;
    bar->title = "菜单栏";
    bar->owner = host_parent;
    bar->form_root = frame;
    bar->height = std::max(30, GetSystemMetrics(SM_CYMENU) + 10);
    bar->width = area(host_parent).right;
    HWND w = create_window(*bar, host_parent, 0, 0, 0, 0, bar->width, bar->height);
    if (!w) return {};
    bar->hwnd = w;
    auto slot = std::make_unique<Ref>(bar);
    bar->menu = std::make_unique<MenuStrip>();
    if (SetWindowSubclass(w, control_proc, subclass_id, reinterpret_cast<DWORD_PTR>(slot.get())))
        slot.release();
    if (!slot && bar->menu->attach(frame, w, false) && bar->hwnd) {
        bar->ready = true;
        bar->height = bar->menu->thickness();
        bar->width = bar->menu->thickness();
        g_menubars.push_back(bar);
        install_frame_hook(*bar);
        if (auto dock = state(host_parent); dock && dock->kind == Kind::Dock) dock->menu_bar = w;
        SetWindowPos(w, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                         SWP_NOACTIVATE);
        if (is_dock_parent(*bar))
            arrange(state(bar->owner));
        else
            place_standalone_menubar(*bar);
        fill_single(*bar);
        return bar;
    }
    if (bar->hwnd) DestroyWindow(w);
    return {};
}

// The window still owns menu commands and accelerators. Only the presentation
// of its menu changes. SetMenu can resize the frame synchronously.
void sync_menu(const Ref &manager) {
    if (manager->kind != Kind::Dock || !manager->ready || manager->updating_menu) return;
    manager->updating_menu = true;
    HWND root = GetAncestor(manager->hwnd, GA_ROOT);
    auto current = state(manager->menu_bar);
    if (!manager->dock_menu) {
        if (current && current->menu && !current->dynamic_menu) DestroyWindow(current->hwnd);
        if (current && !current->dynamic_menu) manager->menu_bar = nullptr;
    } else if (current && current->menu) {
        current->menu->update();
        fill_single(*current);
    } else if (root && GetMenu(root)) {
        if (auto bar = attach_menubar_internal(root, manager->hwnd, true, true)) {
            bar->dynamic_menu = false;
            manager->menu_bar = bar->hwnd;
        }
    }
    manager->updating_menu = false;
}

LRESULT CALLBACK frame_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    HWND bar_hwnd = reinterpret_cast<HWND>(data);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(w, frame_proc, key);
        return DefSubclassProc(w, msg, wp, lp);
    }
    auto bar = state(bar_hwnd);
    if (!bar || !bar->menu) {
        RemoveWindowSubclass(w, frame_proc, key);
        return DefSubclassProc(w, msg, wp, lp);
    }
    if (msg != 0 && msg == detached_menu_swap_msg()) {
        if (!bar->id.design && bar->menu) {
            const int old_thick = bar->menu->thickness();
            bar->menu->adopt_menu(reinterpret_cast<HMENU>(wp));
            if (bar->menu->thickness() != old_thick) {
                fill_single(*bar);
                if (is_dock_parent(*bar)) arrange(state(bar->owner));
                else if (!bar->floating) place_standalone_menubar(*bar);
            }
            return 1;
        }
        return 0;
    }
    if (msg == WM_MENUSELECT) {
        bar->menu->on_menu_select(wp, lp);
    } else if (msg == WM_SYSCHAR) {
        if (bar->menu->mnemonic(wp)) return 0;
    } else if (msg == WM_SYSKEYDOWN && wp == VK_F10 && !(lp & (1 << 30))) {
        if (bar->menu->open_first()) return 0;
    } else if (msg == WM_NCACTIVATE) {
        if (!g_syncing_nc) {
            if (wp == FALSE && is_owned_floating(w, reinterpret_cast<HWND>(lp))) {
                bar->menu->on_frame_nc_activate(true);
                sync_owned_mini_frames_active(w, TRUE);
                return DefSubclassProc(w, msg, TRUE, lp);
            }
            bar->menu->on_frame_nc_activate(wp != 0);
            sync_owned_mini_frames_active(w, wp != 0 ? TRUE : FALSE);
        }
    } else if (msg == WM_SIZE || (msg == WM_SHOWWINDOW && wp)) {
        if (bar->ready) {
            if (GetMenu(w)) bar->menu->update();
            if (!bar->floating && !is_dock_parent(*bar)) place_standalone_menubar(*bar);
        }
    }
    return DefSubclassProc(w, msg, wp, lp);
}

LRESULT CALLBACK resize_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(w, resize_proc, key);
    if (msg == WM_SIZE || (msg == WM_SHOWWINDOW && wp)) {
        if (auto child = state(reinterpret_cast<HWND>(key))) {
            sync_menu(child);
            fit(*child);
            arrange(child);
        }
    }
    return DefSubclassProc(w, msg, wp, lp);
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
    g_mini_frames.push_back(mf);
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
    g_preview.hide();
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
                g_syncing_nc = true;
                SendMessageW(mf, WM_NCACTIVATE, TRUE, 0);
                g_syncing_nc = false;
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

struct DropTarget {
    bool valid{};
    int edge{3};
    int row_id{0};
    int col_order{0};
    bool same_row{};
    RECT preview_screen{};
};

DropTarget compute_drop_target(Unit &s, POINT screen_pt) {
    DropTarget t{};
    if (!s.owner || !IsWindow(s.owner)) return t;
    POINT p = screen_pt;
    ScreenToClient(s.owner, &p);
    RECT r = area(s.owner);
    if (!PtInRect(&r, p)) return t;

    const int margin = GetSystemMetrics(SM_CYCAPTION) * 2;
    auto to_screen = [&](RECT cr) {
        MapWindowPoints(s.owner, nullptr, reinterpret_cast<POINT *>(&cr), 2);
        return cr;
    };

    if (s.band()) {
        std::vector<Ref> top_bars, bot_bars;
        int top_end = 0;
        int bot_start = r.bottom;
        int left_end = 0;
        int right_start = r.right;
        if (is_dock_parent(s)) {
            for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
                auto b = state(w);
                if (!b || b->hwnd == s.hwnd || !b->band() || b->floating || !IsWindowVisible(w)) continue;
                RECT br{};
                GetWindowRect(w, &br);
                MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&br), 2);
                if (b->edge == 3) {
                    top_end = std::max<int>(top_end, br.bottom);
                    if (!b->spans_full_row()) top_bars.push_back(b);
                } else if (b->edge == 4) {
                    bot_start = std::min<int>(bot_start, br.top);
                    if (!b->spans_full_row()) bot_bars.push_back(b);
                } else if (b->edge == 1) {
                    left_end = std::max<int>(left_end, br.right);
                } else if (b->edge == 2) {
                    right_start = std::min<int>(right_start, br.left);
                }
            }
        }

        const int top_zone = std::max(margin, top_end + margin / 2);
        const int bot_zone = std::min<int>(r.bottom - margin, bot_start - margin / 2);
        const bool can_vert = !s.menu || s.allow_vert_dock;
        const int left_zone = std::max(margin, left_end + margin / 2);
        const int right_zone = std::min<int>(r.right - margin, right_start - margin / 2);

        const bool in_top = p.y <= top_zone;
        const bool in_bot = p.y >= bot_zone;
        const bool in_left = can_vert && p.x <= left_zone;
        const bool in_right = can_vert && p.x >= right_zone;
        if (!in_top && !in_bot && !in_left && !in_right) return t;

        int chosen = 3;
        if (in_top || in_bot) {
            chosen = in_top ? 3 : 4;
            int dy = in_top ? p.y : (r.bottom - p.y);
            if (in_left && p.x < dy && p.y > top_end) chosen = 1;
            if (in_right && (r.right - p.x) < dy && p.y > top_end) chosen = 2;
        } else {
            chosen = in_left ? 1 : 2;
        }

        t.valid = true;
        t.edge = chosen;

        if (chosen == 1 || chosen == 2) {
            const int thick = s.menu ? s.menu->thickness() : natural_band_height(s);
            RECT cr = r;
            cr.top = top_end;
            cr.bottom = std::max<LONG>(cr.top + 48, bot_start);
            if (chosen == 1) {
                cr.left = left_end;
                cr.right = std::min<LONG>(r.right, cr.left + thick);
            } else {
                cr.right = right_start;
                cr.left = std::max<LONG>(r.left, cr.right - thick);
            }
            t.row_id = s.menu ? -1000 : 0;
            t.col_order = 0;
            t.preview_screen = to_screen(cr);
            return t;
        }

        // Full-row MenuStrip always docks on its own top/bottom row.
        if (s.spans_full_row()) {
            const int h = s.menu->thickness();
            RECT cr{r.left, chosen == 3 ? r.top : (r.bottom - h), r.right, chosen == 3 ? (r.top + h) : r.bottom};
            t.row_id = -1000;
            t.col_order = 0;
            t.preview_screen = to_screen(cr);
            return t;
        }

        // Multi-band Toolbar: check if cursor lands INSIDE an existing row (same-row side-by-side)
        // or between/outside rows (new row)!
        auto &bars = (chosen == 3) ? top_bars : bot_bars;
        struct RowInfo {
            int row_id;
            int top;
            int bottom;
            std::vector<std::pair<RECT, Ref>> items;
        };
        std::map<int, RowInfo> row_map;
        for (auto &b : bars) {
            RECT br{};
            GetWindowRect(b->hwnd, &br);
            MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&br), 2);
            auto &ri = row_map[b->row_id];
            if (ri.items.empty()) {
                ri.row_id = b->row_id;
                ri.top = br.top;
                ri.bottom = br.bottom;
            } else {
                ri.top = std::min<int>(ri.top, br.top);
                ri.bottom = std::max<int>(ri.bottom, br.bottom);
            }
            ri.items.push_back({br, b});
        }
        std::vector<RowInfo> rows;
        for (auto &kv : row_map) {
            auto &ri = kv.second;
            std::stable_sort(ri.items.begin(), ri.items.end(),
                             [](const auto &a, const auto &b) { return a.first.left < b.first.left; });
            rows.push_back(std::move(ri));
        }

        const int bw = std::min<int>(natural_band_width(s), std::max<int>(48, r.right - r.left));
        const int bh = natural_band_height(s);

        // Check same-row hit (cursor inside [row.top + 4, row.bottom - 4])
        for (auto &ri : rows) {
            if (p.y >= ri.top + 4 && p.y <= ri.bottom - 4) {
                t.same_row = true;
                t.row_id = ri.row_id;
                int insert_x = r.left;
                int col = -5;
                for (size_t i = 0; i < ri.items.size(); ++i) {
                    const RECT &ir = ri.items[i].first;
                    const int mid_x = (ir.left + ir.right) / 2;
                    if (p.x >= mid_x) {
                        col = ri.items[i].second->col_order + 5;
                        insert_x = ir.right;
                    } else {
                        if (i == 0) {
                            col = ri.items[i].second->col_order - 5;
                            insert_x = ir.left;
                        }
                        break;
                    }
                }
                t.col_order = col;
                int x1 = std::min<int>(insert_x, std::max<int>(r.left, r.right - bw));
                RECT cr{x1, ri.top, std::min<int>(r.right, x1 + bw), ri.bottom};
                t.preview_screen = to_screen(cr);
                return t;
            }
        }

        // Otherwise insert as a NEW row at the appropriate vertical slot.
        int insert_y = (chosen == 3) ? top_end : std::max<int>(r.top, bot_start - bh);
        int new_rid = rows.empty() ? 0 : (rows.back().row_id + 10);
        for (size_t i = 0; i < rows.size(); ++i) {
            int mid_y = (rows[i].top + rows[i].bottom) / 2;
            if ((chosen == 3 && p.y < mid_y) || (chosen == 4 && p.y > mid_y)) {
                new_rid = rows[i].row_id - 5;
                insert_y = (chosen == 3) ? rows[i].top : std::max<int>(r.top, rows[i].bottom - bh);
                break;
            }
        }
        t.same_row = false;
        t.row_id = new_rid;
        t.col_order = 0;
        RECT cr{r.left, insert_y, std::min<int>(r.right, r.left + bw),
                std::min<int>(r.bottom, insert_y + bh)};
        t.preview_screen = to_screen(cr);
        return t;
    }

    // Regular DockPane: match arrange() layering so the dock preview never overlaps
    // top/bottom toolbars or top/bottom docked panes (e.g. 信息面板).
    int band_top = r.top;
    int band_bottom = r.bottom;
    int hpane_top = r.top;
    int hpane_bottom = r.bottom;
    int vband_left = r.left;
    int vband_right = r.right;
    int spane_left = r.left;
    int spane_right = r.right;
    if (is_dock_parent(s)) {
        for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto b = state(w);
            if (!b || b->hwnd == s.hwnd || b->kind != Kind::Pane || b->floating || !IsWindowVisible(w)) continue;
            RECT br{};
            GetWindowRect(w, &br);
            MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&br), 2);
            if (b->band()) {
                if (b->edge == 3) band_top = std::max<int>(band_top, br.bottom);
                else if (b->edge == 4) band_bottom = std::min<int>(band_bottom, br.top);
                else if (b->edge == 1) vband_left = std::max<int>(vband_left, br.right);
                else if (b->edge == 2) vband_right = std::min<int>(vband_right, br.left);
            }
        }
        hpane_top = band_top;
        hpane_bottom = band_bottom;
        spane_left = vband_left;
        spane_right = vband_right;
        for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto b = state(w);
            if (!b || b->hwnd == s.hwnd || b->kind != Kind::Pane || b->band() || b->floating || !IsWindowVisible(w))
                continue;
            RECT br{};
            GetWindowRect(w, &br);
            MapWindowPoints(nullptr, s.owner, reinterpret_cast<POINT *>(&br), 2);
            if (b->edge == 3) hpane_top = std::max<int>(hpane_top, br.bottom);
            else if (b->edge == 4) hpane_bottom = std::min<int>(hpane_bottom, br.top);
            else if (b->edge == 1) spane_left = std::max<int>(spane_left, br.right);
            else if (b->edge == 2) spane_right = std::min<int>(spane_right, br.left);
        }
    }
    if (hpane_bottom < hpane_top + 48) {
        hpane_top = band_top;
        hpane_bottom = band_bottom;
    }
    if (spane_right < spane_left + 48) {
        spane_left = vband_left;
        spane_right = vband_right;
    }

    const bool in_left = (p.x >= vband_left - 16 && p.x <= spane_left + margin &&
                          p.y >= hpane_top && p.y <= hpane_bottom);
    const bool in_right = (p.x <= vband_right + 16 && p.x >= spane_right - margin &&
                           p.y >= hpane_top && p.y <= hpane_bottom);
    const bool in_top = (p.y >= band_top - 16 && p.y <= hpane_top + margin);
    const bool in_bottom = (p.y <= band_bottom + 16 && p.y >= hpane_bottom - margin);
    if (!in_left && !in_right && !in_top && !in_bottom) return t;

    int best_edge = 0;
    int best_dist = INT_MAX;
    auto consider = [&](bool ok, int edge, int dist) {
        if (ok && dist < best_dist) {
            best_dist = dist;
            best_edge = edge;
        }
    };
    consider(in_left, 1, std::abs(p.x - spane_left));
    consider(in_right, 2, std::abs(spane_right - p.x));
    consider(in_top, 3, std::abs(p.y - hpane_top));
    consider(in_bottom, 4, std::abs(hpane_bottom - p.y));
    if (best_edge == 0) return t;

    t.valid = true;
    t.edge = best_edge;
    const int full_w = std::max<int>(1, r.right - r.left);
    const int full_h = std::max<int>(1, r.bottom - r.top);
    const int avail_w = std::max<int>(80, spane_right - spane_left);
    int pw = s.width;
    if (pw > full_w / 2) pw = std::max<int>(160, full_w / 4);
    pw = std::clamp<int>(pw, 80, avail_w);
    int ph = s.height;
    if (ph > full_h / 2) ph = std::max<int>(120, full_h / 4);
    ph = std::clamp<int>(ph, 80, std::max<int>(80, band_bottom - band_top));

    RECT cr{};
    switch (t.edge) {
    case 1:
        cr = RECT{spane_left, hpane_top, spane_left + pw, hpane_bottom};
        break;
    case 2:
        cr = RECT{spane_right - pw, hpane_top, spane_right, hpane_bottom};
        break;
    case 3:
        cr = RECT{r.left, hpane_top, r.right, std::min<int>(band_bottom, hpane_top + ph)};
        break;
    case 4:
        cr = RECT{r.left, std::max<int>(band_top, hpane_bottom - ph), r.right, hpane_bottom};
        break;
    }
    t.preview_screen = to_screen(cr);
    return t;
}

void commit_dock_target(Unit &s, const DropTarget &t) {
    if (!t.valid) return;
    const bool edge_changed = (s.edge != t.edge);
    if (edge_changed) {
        s.combo_master.reset();
        if (is_dock_parent(s)) {
            for (auto ch = GetWindow(s.owner, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                if (auto u = state(ch); u && u->combo_master.lock().get() == &s) u->combo_master.reset();
            }
        }
    }
    s.edge = t.edge;
    if (s.band()) {
        s.row_id = t.row_id;
        s.col_order = t.col_order;
        if (is_dock_parent(s) && !s.spans_full_row()) {
            std::vector<Ref> siblings;
            for (auto w = GetWindow(s.owner, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
                auto b = state(w);
                if (b && b->band() && !b->spans_full_row() && b->edge == s.edge &&
                    (!b->floating || b->hwnd == s.hwnd)) {
                    siblings.push_back(b);
                }
            }
            if (auto self_ref = state(s.hwnd)) {
                if (std::find(siblings.begin(), siblings.end(), self_ref) == siblings.end())
                    siblings.push_back(self_ref);
            }
            std::map<int, std::vector<Ref>> by_row;
            for (auto &b : siblings) by_row[b->row_id].push_back(b);
            int nr = 0;
            for (auto &kv : by_row) {
                auto &vec = kv.second;
                std::stable_sort(vec.begin(), vec.end(),
                                 [](const auto &a, const auto &b) { return a->col_order < b->col_order; });
                int nc = 0;
                for (auto &b : vec) {
                    b->row_id = nr;
                    b->col_order = nc;
                    nc += 10;
                }
                nr += 10;
            }
        }
        if (s.floating) {
            floating(s, false);
        } else {
            if (is_dock_parent(s)) arrange(state(s.owner));
            else if (s.menu) place_standalone_menubar(s);
            fill_single(s);
            s.fire(0);
        }
        return;
    }

    auto r = area(s.owner);
    const int full_w = std::max<int>(1, r.right - r.left);
    const int full_h = std::max<int>(1, r.bottom - r.top);
    if (s.edge < 3 && s.width > full_w / 2) s.width = std::max<int>(160, full_w / 4);
    if (s.edge > 2 && s.height > full_h / 2) s.height = std::max<int>(120, full_h / 4);
    if (s.floating) {
        floating(s, false);
    } else if (is_dock_parent(s)) {
        arrange(state(s.owner));
        fill_single(s);
        s.fire(0);
    }
}

void drop(Unit &s) {
    g_preview.hide();
    if (GetKeyState(VK_CONTROL) & 0x8000) return;
    POINT pt{};
    GetCursorPos(&pt);
    DropTarget t = compute_drop_target(s, pt);
    if (!t.valid) return;
    commit_dock_target(s, t);
}

// Classic VC6 / MFC 5.95 CDockContext::Track modal drag loop:
//   - Keeps the real pane undisturbed while moving a hollow outline tracker:
//       * thin 2px hollow frame when snapped to a dock target (Ctrl suppresses docking)
//       * thick 4px halftone checkerboard frame when floating
//   - Esc or right-click cancels cleanly; LButtonUp commits dock or float.
void track_dock_drag(Unit &s, POINT start_pt) {
    HWND pane_w = s.hwnd;
    HWND drag_w = outer_hwnd(s);
    if (!s.ready || !IsWindow(pane_w) || !IsWindow(drag_w) || !s.owner || !IsWindow(s.owner)) return;
    if (GetCapture() != nullptr) return;
    Ref guard = state(pane_w);
    if (!guard) return;

    RECT start_wr{};
    GetWindowRect(drag_w, &start_wr);
    int fw = std::max<int>(120, start_wr.right - start_wr.left);
    int fh = std::max<int>(64, start_wr.bottom - start_wr.top);
    if (!s.floating) {
        const DWORD mf_style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME;
        const DWORD mf_ex = WS_EX_TOOLWINDOW;
        if (s.menu) {
            SIZE sz = s.menu->ideal_size(0);
            RECT box{0, 0, sz.cx, sz.cy};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = std::max<int>(120, box.right - box.left);
            fh = std::max<int>(36, box.bottom - box.top);
        } else if (s.band()) {
            RECT box{0, 0, std::max(48, natural_band_width(s) - 12), std::max(24, natural_band_height(s) - 4)};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = std::max<int>(80, box.right - box.left);
            fh = std::max<int>(36, box.bottom - box.top);
        } else {
            RECT cr{};
            GetClientRect(pane_w, &cr);
            RECT box{0, 0, std::clamp<int>(cr.right - cr.left, 160, 560),
                     std::clamp<int>(cr.bottom - cr.top, 100, 460)};
            AdjustWindowRectEx(&box, mf_style, FALSE, mf_ex);
            fw = box.right - box.left;
            fh = box.bottom - box.top;
        }
    }

    int off_x = start_pt.x - start_wr.left;
    int off_y = start_pt.y - start_wr.top;
    if (!s.floating) {
        off_x = std::clamp<int>(off_x, 16, std::max<int>(16, fw - 24));
        off_y = std::clamp<int>(off_y, 6, 16);
    }

    auto calc_float_rect = [&](POINT pt) {
        return RECT{pt.x - off_x, pt.y - off_y, pt.x - off_x + fw, pt.y - off_y + fh};
    };

    auto update_tracker = [&](POINT pt) {
        const bool force_float = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        DropTarget t{};
        if (!force_float) t = compute_drop_target(s, pt);
        if (t.valid) {
            g_preview.show(t.preview_screen, true);
        } else if (s.allow_float) {
            g_preview.show(calc_float_rect(pt), false);
        } else {
            g_preview.hide();
        }
    };

    SetCapture(drag_w);
    POINT end_pt = start_pt;
    POINT live_pt{};
    if (GetCursorPos(&live_pt)) end_pt = live_pt;
    update_tracker(end_pt);

    bool commit = false;
    MSG msg{};
    while (GetCapture() == drag_w && s.ready && IsWindow(pane_w) && IsWindow(drag_w)) {
        if (!GetMessageW(&msg, nullptr, 0, 0)) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        switch (msg.message) {
        case WM_MOUSEMOVE:
            if (!GetCursorPos(&end_pt)) end_pt = msg.pt;
            update_tracker(end_pt);
            break;
        case WM_KEYDOWN:
            if (msg.wParam == VK_ESCAPE) {
                ReleaseCapture();
                break;
            }
            if (msg.wParam == VK_CONTROL) {
                if (GetCursorPos(&live_pt)) end_pt = live_pt;
                update_tracker(end_pt);
            }
            break;
        case WM_KEYUP:
            if (msg.wParam == VK_CONTROL) {
                if (GetCursorPos(&live_pt)) end_pt = live_pt;
                update_tracker(end_pt);
            }
            break;
        case WM_RBUTTONDOWN:
            ReleaseCapture();
            break;
        case WM_LBUTTONUP:
            if (!GetCursorPos(&end_pt)) end_pt = msg.pt;
            commit = true;
            ReleaseCapture();
            break;
        default:
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            break;
        }
    }

    g_preview.hide();
    if (!commit || !s.ready || !IsWindow(pane_w)) return;

    const bool force_float = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    DropTarget t{};
    if (!force_float) t = compute_drop_target(s, end_pt);
    if (t.valid) {
        commit_dock_target(s, t);
    } else if (s.allow_float) {
        const RECT fr = calc_float_rect(end_pt);
        if (!s.floating) floating(s, true);
        HWND host = outer_hwnd(s);
        if (s.ready && s.floating && IsWindow(host)) {
            SetWindowPos(host, HWND_TOP, fr.left, fr.top, fr.right - fr.left, fr.bottom - fr.top,
                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }
}

LRESULT CALLBACK mini_frame_proc(HWND mf, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCDESTROY) {
        g_mini_frames.erase(std::remove(g_mini_frames.begin(), g_mini_frames.end(), mf), g_mini_frames.end());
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
        if (!g_syncing_nc) {
            HWND root = s->form_root ? s->form_root : GetAncestor(s->owner, GA_ROOT);
            if (wp == TRUE) {
                if (root && IsWindow(root)) {
                    g_syncing_nc = true;
                    SendMessageW(root, WM_NCACTIVATE, TRUE, reinterpret_cast<LPARAM>(mf));
                    g_syncing_nc = false;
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
            g_preview.show(t.preview_screen, true);
        else
            g_preview.hide();
        break;
    }
    case WM_EXITSIZEMOVE:
        if (s->moving) {
            s->moving = false;
            g_preview.hide();
            drop(*s);
        }
        break;
    case WM_CAPTURECHANGED:
        if (s->moving) g_preview.hide();
        break;
    case WM_CLOSE:
        g_preview.hide();
        ShowWindow(mf, SW_HIDE);
        ShowWindow(s->hwnd, SW_HIDE);
        return 0;
    }
    return DefWindowProcW(mf, msg, wp, lp);
}

// 1:1 MFC 5.95 CCoolDialogBar NC layout (6px inner resize edge + optional 6px dual-pane combo
// splitter + 17px compact leading strip: top horizontal strip with right [□][×] for Left/Right
// docks, and left vertical strip with stacked [×]/[□] + vertical gripper for Top/Bottom docks).
struct CoolLayout {
    int edge{1};
    bool has_splitter{};
    bool has_combo_splitter{};
    bool has_compact_bar{};
    bool compact_vertical{};
    RECT split_rc{};
    RECT combo_split_rc{};
    RECT strip_rc{};
    RECT grip_rc{};
    RECT btn_float_rc{};
    RECT btn_close_rc{};
    RECT caption_rc{};
};

bool is_active_combo_secondary(const Unit &s) {
    auto m = s.combo_master.lock();
    return m && !m->floating && !s.floating && m->edge == s.edge && m->hwnd && IsWindowVisible(m->hwnd);
}

CoolLayout compute_cool_layout(const Unit &s, int bw, int bh) {
    CoolLayout cl{};
    if (s.kind != Kind::Pane || s.band() || s.floating || bw <= 0 || bh <= 0) return cl;
    const int e = s.edge ? s.edge : s.props.side;
    cl.edge = e;
    cl.has_splitter = (e >= 1 && e <= 4);
    cl.has_combo_splitter = is_active_combo_secondary(s);
    cl.has_compact_bar = (s.caption == Compact);
    cl.compact_vertical = cl.has_compact_bar && (e == 3 || e == 4);
    if (cl.has_splitter) {
        switch (e) {
        case 1:
            cl.split_rc = {std::max(0, bw - 6), 0, bw, bh};
            break;
        case 2:
            cl.split_rc = {0, 0, std::min(6, bw), bh};
            break;
        case 3:
            cl.split_rc = {0, std::max(0, bh - 6), bw, bh};
            break;
        case 4:
            cl.split_rc = {0, 0, bw, std::min(6, bh)};
            break;
        }
    }
    if (cl.has_combo_splitter) {
        if (e == 1 || e == 2) {
            cl.combo_split_rc = {e == 2 ? 6 : 0, 0, e == 1 ? std::max(0, bw - 6) : bw, std::min(6, bh)};
        } else {
            cl.combo_split_rc = {0, e == 4 ? 6 : 0, std::min(6, bw), e == 3 ? std::max(0, bh - 6) : bh};
        }
    }
    if (cl.has_compact_bar) {
        if (cl.compact_vertical) {
            // 1:1 real e.exe 5.95 horizontal pane (Bottom/Top): 17px left vertical leading strip
            // with [×] on top, [□] right below, and vertical 3px raised gripper down the left edge.
            const int bar_l = cl.has_combo_splitter ? 6 : 0;
            const int bar_y = (e == 4) ? 6 : 0;
            const int bar_b = (e == 3) ? std::max(0, bh - 6) : bh;
            cl.strip_rc = {bar_l, bar_y, std::min(bw, bar_l + 17), bar_b};
            cl.btn_close_rc = {bar_l + 3, bar_y + 4, bar_l + 14, bar_y + 15};
            cl.btn_float_rc = {bar_l + 3, bar_y + 17, bar_l + 14, bar_y + 28};
            const int grip_b = std::max(bar_y + 32, bar_b - 6);
            cl.grip_rc = {bar_l + 7, bar_y + 32, bar_l + 10, grip_b};
            cl.caption_rc = {bar_l, bar_y + 30, bar_l + 17, std::max(bar_y + 30, bar_b)};
        } else {
            // 1:1 real e.exe 5.95 vertical pane (Left/Right): 17px top horizontal leading strip
            // with 3px horizontal raised gripper and [□][×] buttons on top-right.
            const int bar_y = (cl.has_combo_splitter ? 6 : 0);
            const int bar_l = (e == 2 ? 6 : 0);
            const int bar_r = (e == 1) ? std::max(0, bw - 6) : bw;
            cl.strip_rc = {bar_l, bar_y, bar_r, std::min(bh, bar_y + 17)};
            cl.btn_close_rc = {bar_r - 15, bar_y + 5, bar_r - 4, bar_y + 16};
            cl.btn_float_rc = {bar_r - 28, bar_y + 5, bar_r - 17, bar_y + 16};
            const int grip_r = std::max(bar_l + 6, bar_r - 32);
            cl.grip_rc = {bar_l + 6, bar_y + 9, grip_r, bar_y + 12};
            cl.caption_rc = {bar_l, bar_y, std::max(bar_l, bar_r - 30), bar_y + 17};
        }
    }
    return cl;
}

void draw_cool_button(HDC dc, RECT rc, int kind, bool pushed) {
    if (rc.right - rc.left < 7 || rc.bottom - rc.top < 7) return;
    FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(dc, &rc, pushed ? BDR_SUNKENOUTER : BDR_RAISEDINNER, BF_RECT);
    const int ox = pushed ? 1 : 0;
    const int oy = pushed ? 1 : 0;
    HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    if (kind == 0) {
        // [□] miniature floating-window icon (2px title strip + 1px hollow frame)
        RECT box{rc.left + 2 + ox, rc.top + 2 + oy, rc.left + 9 + ox, rc.top + 9 + oy};
        FrameRect(dc, &box, black);
        RECT topbar{box.left, box.top, box.right, box.top + 2};
        FillRect(dc, &topbar, black);
    } else {
        // [×] crisp classic 5x5 bold diagonal cross
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
        HGDIOBJ old = SelectObject(dc, pen);
        const int x0 = rc.left + 3 + ox;
        const int y0 = rc.top + 3 + oy;
        for (int i = 0; i < 5; ++i) {
            SetPixel(dc, x0 + i, y0 + i, RGB(0, 0, 0));
            if (i + 1 < 5) SetPixel(dc, x0 + i + 1, y0 + i, RGB(0, 0, 0));
            SetPixel(dc, x0 + 4 - i, y0 + i, RGB(0, 0, 0));
            if (4 - i - 1 >= 0) SetPixel(dc, x0 + 3 - i, y0 + i, RGB(0, 0, 0));
        }
        SelectObject(dc, old);
        DeleteObject(pen);
    }
}

LRESULT CALLBACK control_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto slot = reinterpret_cast<Ref *>(data);
    auto s = *slot;
    if (msg == WM_NCDESTROY) {
        if (s->moving) g_preview.hide();
        s->ready = false;
        if (s->mini_frame && IsWindow(s->mini_frame)) {
            HWND mf = s->mini_frame;
            s->mini_frame = nullptr;
            SetWindowLongPtrW(mf, GWLP_USERDATA, 0);
            DestroyWindow(mf);
        }
        remove_frame_hook(*s);
        if (s->owner) {
            if (auto dock = state(s->owner); dock && dock->kind == Kind::Dock && dock->menu_bar == w)
                dock->menu_bar = nullptr;
            RemoveWindowSubclass(s->owner, resize_proc, reinterpret_cast<UINT_PTR>(w));
        }
        RemoveWindowSubclass(w, control_proc, key);
        s->hwnd = nullptr;
        s->menu.reset();
        if (s->doc_tabs) s->doc_tabs->destroy();
        s->doc_tabs.reset();
        if (s->client) unregister_mdi_client(s->client);
        delete slot;
        return DefSubclassProc(w, msg, wp, lp);
    }

    // MenuStrip paints its own continuous EDGE_ETCHED top/bottom borders and 3px BDR_RAISEDINNER
    // gripper across the full width; only intercept HTCAPTION over its gripper area here.
    if (s->menu && !s->floating && !s->id.design && msg == WM_NCHITTEST) {
        const int grip = s->menu->gripper_extent();
        if (grip > 0) {
            RECT r{};
            GetWindowRect(w, &r);
            POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            const bool vert = s->vertical_band();
            if (PtInRect(&r, p) && (vert ? p.y < r.top + grip : p.x < r.left + grip)) return HTCAPTION;
        }
    }

    // 1:1 Classic MFC 5.95 CControlBar toolbar capsule NC chrome
    const bool has_band_chrome = !s->menu && s->band() && s->allow_float && !s->floating;
    if (has_band_chrome && (msg == WM_NCCALCSIZE || msg == WM_NCPAINT || msg == WM_NCHITTEST || msg == WM_PRINT)) {
        const bool vert = s->vertical_band();
        const int grip = 9;
        if (msg == WM_NCCALCSIZE) {
            auto &r = *reinterpret_cast<RECT *>(lp);
            if (!vert) {
                r.left = std::min<LONG>(r.right, r.left + grip);
                r.top = std::min<LONG>(r.bottom, r.top + 2);
                r.right = std::max<LONG>(r.left, r.right - 3);
                r.bottom = std::max<LONG>(r.top, r.bottom - 2);
            } else {
                r.top = std::min<LONG>(r.bottom, r.top + grip);
                r.left = std::min<LONG>(r.right, r.left + 2);
                r.right = std::max<LONG>(r.left, r.right - 2);
                r.bottom = std::max<LONG>(r.top, r.bottom - 3);
            }
            return 0;
        }
        RECT r{};
        GetWindowRect(w, &r);
        if (msg == WM_NCHITTEST) {
            if (s->id.design) return DefSubclassProc(w, msg, wp, lp);
            POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
            if (PtInRect(&r, p) && (!vert ? p.x < r.left + grip : p.y < r.top + grip)) return HTCAPTION;
            return DefSubclassProc(w, msg, wp, lp);
        }
        auto draw_band = [&](HDC dc) {
            const int bw = r.right - r.left;
            const int bh = r.bottom - r.top;
            HBRUSH face = GetSysColorBrush(COLOR_BTNFACE);
            if (!vert) {
                RECT lstrip{0, 0, grip, bh};
                RECT tstrip{0, 0, bw, 2};
                RECT rstrip{std::max(0, bw - 3), 0, bw, bh};
                RECT bstrip{0, std::max(0, bh - 2), bw, bh};
                FillRect(dc, &lstrip, face);
                FillRect(dc, &tstrip, face);
                FillRect(dc, &rstrip, face);
                FillRect(dc, &bstrip, face);
                RECT outer{0, 0, bw, bh};
                DrawEdge(dc, &outer, BDR_RAISEDINNER, BF_RECT);
                RECT gline{4, 3, 7, std::max(3, bh - 3)};
                DrawEdge(dc, &gline, BDR_RAISEDINNER, BF_RECT);
            } else {
                RECT tstrip{0, 0, bw, grip};
                RECT lstrip{0, 0, 2, bh};
                RECT rstrip{std::max(0, bw - 2), 0, bw, bh};
                RECT bstrip{0, std::max(0, bh - 3), bw, bh};
                FillRect(dc, &tstrip, face);
                FillRect(dc, &lstrip, face);
                FillRect(dc, &rstrip, face);
                FillRect(dc, &bstrip, face);
                RECT outer{0, 0, bw, bh};
                DrawEdge(dc, &outer, BDR_RAISEDINNER, BF_RECT);
                RECT gline{3, 4, std::max(3, bw - 3), 7};
                DrawEdge(dc, &gline, BDR_RAISEDINNER, BF_RECT);
            }
        };
        if (msg == WM_PRINT) {
            LRESULT res = DefSubclassProc(w, msg, wp, lp);
            if ((lp & PRF_NONCLIENT) && wp) draw_band(reinterpret_cast<HDC>(wp));
            return res;
        }
        HDC dc = GetWindowDC(w);
        draw_band(dc);
        ReleaseDC(w, dc);
        return 0;
    }

    // 1:1 Classic MFC 5.95 CCoolDialogBar NC chrome (compact gripper + [□]/[×] + 6px edge splitter)
    const bool has_cool_chrome = s->kind == Kind::Pane && !s->band() && !s->floating;
    if (has_cool_chrome && (msg == WM_NCCALCSIZE || msg == WM_NCPAINT || msg == WM_NCHITTEST || msg == WM_PRINT)) {
        const bool is_std = (s->caption == Standard);
        if (msg == WM_NCCALCSIZE) {
            if (is_std) DefSubclassProc(w, msg, wp, lp);
            auto &r = *reinterpret_cast<RECT *>(lp);
            auto cl = compute_cool_layout(*s, r.right - r.left, r.bottom - r.top);
            if (cl.has_splitter) {
                switch (cl.edge) {
                case 1:
                    r.right = std::max<LONG>(r.left, r.right - 6);
                    break;
                case 2:
                    r.left = std::min<LONG>(r.right, r.left + 6);
                    break;
                case 3:
                    r.bottom = std::max<LONG>(r.top, r.bottom - 6);
                    break;
                case 4:
                    r.top = std::min<LONG>(r.bottom, r.top + 6);
                    break;
                }
            }
            if (cl.has_combo_splitter) {
                if (cl.edge == 1 || cl.edge == 2)
                    r.top = std::min<LONG>(r.bottom, r.top + 6);
                else
                    r.left = std::min<LONG>(r.right, r.left + 6);
            }
            if (cl.has_compact_bar) {
                if (cl.compact_vertical) {
                    r.left = std::min<LONG>(r.right, r.left + 17);
                    r.right = std::max<LONG>(r.left, r.right - 2);
                    if (cl.edge == 4)
                        r.bottom = std::max<LONG>(r.top, r.bottom - 2);
                    else
                        r.top = std::min<LONG>(r.bottom, r.top + 2);
                } else {
                    r.top = std::min<LONG>(r.bottom, r.top + 17);
                    r.bottom = std::max<LONG>(r.top, r.bottom - 2);
                }
            }
            return 0;
        }
        RECT r{};
        GetWindowRect(w, &r);
        const int bw = r.right - r.left;
        const int bh = r.bottom - r.top;
        auto cl = compute_cool_layout(*s, bw, bh);
        if (msg == WM_NCHITTEST) {
            if (s->id.design) return DefSubclassProc(w, msg, wp, lp);
            POINT p{static_cast<short>(LOWORD(lp)) - r.left, static_cast<short>(HIWORD(lp)) - r.top};
            if (cl.has_splitter && PtInRect(&cl.split_rc, p)) return HTSIZE;
            if (cl.has_combo_splitter && PtInRect(&cl.combo_split_rc, p))
                return (cl.edge == 1 || cl.edge == 2) ? HTTOP : HTLEFT;
            if (cl.has_compact_bar) {
                if (PtInRect(&cl.btn_close_rc, p)) return HTSYSMENU;
                if (PtInRect(&cl.btn_float_rc, p)) return HTREDUCE;
                if (PtInRect(&cl.caption_rc, p)) return HTCAPTION;
            }
            return DefSubclassProc(w, msg, wp, lp);
        }
        auto draw_cool = [&](HDC dc) {
            HBRUSH face = GetSysColorBrush(COLOR_BTNFACE);
            if (cl.has_compact_bar) {
                FillRect(dc, &cl.strip_rc, face);
                if (cl.compact_vertical) {
                    const int ty = (cl.edge == 4) ? 6 : 0;
                    const int by = (cl.edge == 3) ? std::max(0, bh - 6) : bh;
                    RECT rpad{std::max(0, bw - 2), ty, bw, by};
                    FillRect(dc, &rpad, face);
                    if (cl.edge == 4) {
                        RECT bpad{cl.strip_rc.right, std::max(0, bh - 2), bw, bh};
                        FillRect(dc, &bpad, face);
                    } else {
                        RECT tpad{cl.strip_rc.right, 0, bw, std::min(2, bh)};
                        FillRect(dc, &tpad, face);
                    }
                    if (cl.grip_rc.bottom > cl.grip_rc.top + 4) {
                        DrawEdge(dc, &cl.grip_rc, BDR_RAISEDINNER, BF_RECT);
                    }
                } else {
                    RECT bot{cl.strip_rc.left, std::max(0, bh - 2), cl.strip_rc.right, bh};
                    FillRect(dc, &bot, face);
                    if (cl.grip_rc.right > cl.grip_rc.left + 4) {
                        DrawEdge(dc, &cl.grip_rc, BDR_RAISEDINNER, BF_RECT);
                    }
                }
                draw_cool_button(dc, cl.btn_float_rc, 0, s->compact_btn_down == 0 && s->compact_btn_pushed);
                draw_cool_button(dc, cl.btn_close_rc, 1, s->compact_btn_down == 1 && s->compact_btn_pushed);
            }
            if (cl.has_combo_splitter) {
                FillRect(dc, &cl.combo_split_rc, face);
                DrawEdge(dc, &cl.combo_split_rc, BDR_RAISEDINNER, BF_RECT);
            }
            if (cl.has_splitter) {
                FillRect(dc, &cl.split_rc, face);
                DrawEdge(dc, &cl.split_rc, BDR_RAISEDINNER, BF_RECT);
            }
        };
        if (msg == WM_PRINT) {
            LRESULT res = DefSubclassProc(w, msg, wp, lp);
            if ((lp & PRF_NONCLIENT) && wp) draw_cool(reinterpret_cast<HDC>(wp));
            return res;
        }
        if (is_std) DefSubclassProc(w, msg, wp, lp);
        HDC dc = GetWindowDC(w);
        draw_cool(dc);
        ReleaseDC(w, dc);
        return 0;
    }

    if (s->menu) {
        LRESULT handled_ret = 0;
        if (s->menu->handle_host_message(msg, wp, lp, handled_ret)) return handled_ret;
    }

    if (!s->id.design) {
        const bool pane = s->kind == Kind::Pane;
        if (s->menu) {
            if (msg == layout_menu) {
                fill_single(*s);
                return 0;
            }
            if (msg == WM_MOUSEACTIVATE && s->floating && LOWORD(lp) == HTCLIENT) {
                return MA_NOACTIVATE;
            }
            if (msg == WM_SIZING && s->floating && lp) {
                auto *wr = reinterpret_cast<RECT *>(lp);
                RECT chrome{0, 0, 0, 0};
                AdjustWindowRectEx(&chrome, GetWindowLongW(w, GWL_STYLE), FALSE, GetWindowLongW(w, GWL_EXSTYLE));
                const int dx = (chrome.right - chrome.left);
                const int dy = (chrome.bottom - chrome.top);
                const int cw = std::max<int>(48, (wr->right - wr->left) - dx);
                SIZE need = s->menu->ideal_size(cw);
                const int total_h = need.cy + dy;
                if (wp == WMSZ_TOP || wp == WMSZ_TOPLEFT || wp == WMSZ_TOPRIGHT)
                    wr->top = wr->bottom - total_h;
                else
                    wr->bottom = wr->top + total_h;
                return TRUE;
            }
        }
        if (msg == WM_DESTROY && s->kind == Kind::Dock) {
            s->ready = false;
            if (auto bar = state(s->menu_bar); bar && bar->menu) DestroyWindow(bar->hwnd);
        }
        if (s->kind == Kind::Document && !s->document && msg == WM_WINDOWPOSCHANGING)
            reinterpret_cast<WINDOWPOS *>(lp)->flags &= ~SWP_SHOWWINDOW;
        if (msg == layout_after_show) {
            if (s->kind == Kind::Document && !s->document) ShowWindow(w, SW_HIDE);
            if (s->kind == Kind::Dock) {
                sync_menu(s);
                arrange(s);
            }
            return 0;
        }
        if (msg == initialized) {
            // ShowWindow on an initially hidden parent may only flip WS_VISIBLE,
            // without sending WM_WINDOWPOSCHANGED to its children.
            if ((s->kind == Kind::Document && !s->document) || s->kind == Kind::Dock)
                PostMessageW(w, layout_after_show, 0, 0);
            s->owner = GetParent(w);
            s->form_root = GetAncestor(w, GA_ROOT);
            if (s->kind != Kind::Document) s->ready = true;
            if (s->kind == Kind::Client || s->kind == Kind::Dock) {
                SetWindowSubclass(s->owner, resize_proc, reinterpret_cast<UINT_PTR>(w), 0);
                sync_menu(s);
                fit(*s);
                if (s->client)
                    sync_doc_tabs(*s);
                else
                    arrange(s);
            } else {
                if (pane && !s->measured) measure(*s);
                fill_single(*s);
            }
        }
        if (msg == layout_tabs && s->kind == Kind::Client) {
            sync_doc_tabs(*s);
            return 0;
        }
        if (msg == WM_SIZE && s->ready) {
            if (s->document || pane) fill_single(*s);
            if (s->document || (pane && !s->busy && !s->menu)) s->fire(1);
            if (s->client) sync_doc_tabs(*s);
            if (s->kind == Kind::Dock) arrange(s);
        }
        if (s->document) {
            if (msg == WM_MDIACTIVATE || msg == WM_DESTROY || msg == WM_SIZE || msg == WM_SETTEXT) {
                HWND root = GetAncestor(w, GA_ROOT);
                if (auto manager = s->workspace.lock(); manager && manager->menu_bar)
                    PostMessageW(manager->menu_bar, layout_menu, 0, 0);
                if (auto bar = find_menubar_for_frame(root); bar && bar->hwnd)
                    PostMessageW(bar->hwnd, layout_menu, 0, 0);
                if (HWND mdi_parent = GetParent(s->owner); mdi_parent && IsWindow(mdi_parent)) {
                    if (auto host = state(mdi_parent); host && host->kind == Kind::Client)
                        PostMessageW(mdi_parent, layout_tabs, 0, 0);
                }
            }
            if (msg == WM_MDIACTIVATE && reinterpret_cast<HWND>(lp) == w) s->fire(4);
            if (msg == WM_CLOSE) {
                if (s->closing) return 0;
                s->closing = true;
                if (!s->fire(2)) {
                    s->closing = false;
                    return 0;
                }
            }
            if (msg == WM_DESTROY) {
                s->closing = true;
                s->fire(3);
                s->ready = false;
            }
        }
        if (pane && s->ready && !s->busy) {
            if (msg == WM_SIZING && !s->menu && s->band() && s->floating && lp && find_child_toolbar(w)) {
                auto *wr = reinterpret_cast<RECT *>(lp);
                RECT chrome{0, 0, 0, 0};
                AdjustWindowRectEx(&chrome, GetWindowLongW(w, GWL_STYLE), FALSE, GetWindowLongW(w, GWL_EXSTYLE));
                const int dx = (chrome.right - chrome.left);
                const int dy = (chrome.bottom - chrome.top);
                const int cw = std::max<int>(28, (wr->right - wr->left) - dx);
                SIZE need = sync_child_toolbar(*s, cw);
                if (need.cy > 0) {
                    const int total_h = need.cy + dy;
                    if (wp == WMSZ_TOP || wp == WMSZ_TOPLEFT || wp == WMSZ_TOPRIGHT)
                        wr->top = wr->bottom - total_h;
                    else
                        wr->bottom = wr->top + total_h;
                    return TRUE;
                }
            }
            if (msg == WM_SETCURSOR && !s->floating && !s->band()) {
                const UINT ht = LOWORD(lp);
                if (ht == HTSIZE) {
                    const int e = s->edge ? s->edge : s->props.side;
                    SetCursor(LoadCursorW(nullptr, (e == 1 || e == 2) ? IDC_SIZEWE : IDC_SIZENS));
                    return TRUE;
                }
                if ((ht == HTTOP || ht == HTLEFT) && is_active_combo_secondary(*s)) {
                    SetCursor(LoadCursorW(nullptr, ht == HTTOP ? IDC_SIZENS : IDC_SIZEWE));
                    return TRUE;
                }
            }
            if (msg == WM_NCACTIVATE && s->floating && wp == TRUE && !g_syncing_nc) {
                HWND root = s->form_root ? s->form_root : GetAncestor(s->owner, GA_ROOT);
                if (root && IsWindow(root)) {
                    g_syncing_nc = true;
                    SendMessageW(root, WM_NCACTIVATE, TRUE, reinterpret_cast<LPARAM>(w));
                    g_syncing_nc = false;
                }
            }
            if (msg == WM_NCLBUTTONDBLCLK && wp == HTCAPTION) {
                floating(*s, !s->floating);
                return 0;
            }
            if (msg == WM_NCLBUTTONDOWN && s->floating && wp == HTCAPTION) {
                SetWindowPos(w, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
                POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                if (DragDetect(w, p) && s->ready) {
                    track_dock_drag(*s, p);
                }
                return 0;
            }
            if (msg == WM_NCLBUTTONDOWN && !s->floating) {
                if (wp == HTSIZE && !s->band()) {
                    POINT pt{};
                    GetCursorPos(&pt);
                    const int e = s->edge ? s->edge : s->props.side;
                    auto master = is_active_combo_secondary(*s) ? s->combo_master.lock() : s;
                    s->resizing_edge = true;
                    s->split_origin_pos = (e == 1 || e == 2) ? pt.x : pt.y;
                    s->split_origin_size = (e == 1 || e == 2) ? master->width : master->height;
                    SetCapture(w);
                    return 0;
                }
                if ((wp == HTTOP || wp == HTLEFT) && !s->band() && is_active_combo_secondary(*s)) {
                    auto master = s->combo_master.lock();
                    RECT mr{}, sr{};
                    GetWindowRect(master->hwnd, &mr);
                    GetWindowRect(w, &sr);
                    POINT pt{};
                    GetCursorPos(&pt);
                    const bool vert_stack = (s->edge == 1 || s->edge == 2);
                    s->resizing_combo = true;
                    s->split_origin_pos = vert_stack ? pt.y : pt.x;
                    s->split_origin_size = master->combo_permille;
                    s->combo_origin_span = std::max<int>(
                        96, vert_stack ? (sr.bottom - mr.top) : (sr.right - mr.left));
                    SetCapture(w);
                    return 0;
                }
                if ((wp == HTREDUCE || wp == HTSYSMENU) && !s->band() && s->caption == Compact) {
                    s->compact_btn_down = (wp == HTREDUCE) ? 0 : 1;
                    s->compact_btn_pushed = true;
                    SetCapture(w);
                    RedrawWindow(w, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
                    return 0;
                }
                if (wp == HTCAPTION) {
                    POINT p{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
                    if (DragDetect(w, p) && s->ready) {
                        track_dock_drag(*s, p);
                    }
                    return 0;
                }
            }
            if (msg == WM_MOUSEMOVE && (s->resizing_edge || s->resizing_combo || s->compact_btn_down >= 0)) {
                POINT pt{};
                GetCursorPos(&pt);
                if (s->resizing_combo) {
                    if (auto master = s->combo_master.lock()) {
                        const bool vert_stack = (s->edge == 1 || s->edge == 2);
                        const int delta = (vert_stack ? pt.y : pt.x) - s->split_origin_pos;
                        const int dperm = MulDiv(delta, 1000, std::max(96, s->combo_origin_span));
                        const int next_p = std::clamp<int>(s->split_origin_size + dperm, 150, 850);
                        if (next_p != master->combo_permille) {
                            master->combo_permille = next_p;
                            arrange(state(s->owner));
                        }
                    }
                    return 0;
                }
                if (s->resizing_edge) {
                    const int e = s->edge ? s->edge : s->props.side;
                    auto master = is_active_combo_secondary(*s) ? s->combo_master.lock() : s;
                    RECT pr = area(s->owner);
                    if (e == 1 || e == 2) {
                        const int delta = (e == 1) ? (pt.x - s->split_origin_pos) : (s->split_origin_pos - pt.x);
                        const int max_w = std::max<int>(80, (pr.right - pr.left) - 100);
                        const int next_w = std::clamp<int>(s->split_origin_size + delta, 64, max_w);
                        if (next_w != master->width) {
                            master->width = next_w;
                            s->width = next_w;
                            arrange(state(s->owner));
                        }
                    } else if (e == 3 || e == 4) {
                        const int delta = (e == 3) ? (pt.y - s->split_origin_pos) : (s->split_origin_pos - pt.y);
                        const int max_h = std::max<int>(80, (pr.bottom - pr.top) - 100);
                        const int next_h = std::clamp<int>(s->split_origin_size + delta, 64, max_h);
                        if (next_h != master->height) {
                            master->height = next_h;
                            s->height = next_h;
                            arrange(state(s->owner));
                        }
                    }
                    return 0;
                }
                if (s->compact_btn_down >= 0) {
                    RECT wr{};
                    GetWindowRect(w, &wr);
                    auto cl = compute_cool_layout(*s, wr.right - wr.left, wr.bottom - wr.top);
                    POINT loc{pt.x - wr.left, pt.y - wr.top};
                    const RECT &target_rc = (s->compact_btn_down == 0) ? cl.btn_float_rc : cl.btn_close_rc;
                    const bool pushed = PtInRect(&target_rc, loc) != FALSE;
                    if (pushed != s->compact_btn_pushed) {
                        s->compact_btn_pushed = pushed;
                        RedrawWindow(w, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
                    }
                    return 0;
                }
            }
            if (msg == WM_LBUTTONUP && (s->resizing_edge || s->resizing_combo || s->compact_btn_down >= 0)) {
                if (s->resizing_edge || s->resizing_combo) {
                    s->resizing_edge = false;
                    s->resizing_combo = false;
                    if (GetCapture() == w) ReleaseCapture();
                    return 0;
                }
                const int btn = s->compact_btn_down;
                const bool fire_btn = s->compact_btn_pushed;
                s->compact_btn_down = -1;
                s->compact_btn_pushed = false;
                if (GetCapture() == w) ReleaseCapture();
                RedrawWindow(w, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
                if (fire_btn) {
                    if (btn == 0)
                        floating(*s, true);
                    else if (btn == 1)
                        ShowWindow(w, SW_HIDE);
                }
                return 0;
            }
            if (msg == WM_CAPTURECHANGED && (s->resizing_edge || s->resizing_combo || s->compact_btn_down >= 0)) {
                s->resizing_edge = false;
                s->resizing_combo = false;
                if (s->compact_btn_down >= 0) {
                    s->compact_btn_down = -1;
                    s->compact_btn_pushed = false;
                    RedrawWindow(w, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
                }
            }
            if (msg == WM_MOVING) {
                s->moving = true;
                if (s->floating) {
                    const bool force_float = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                    POINT pt{};
                    GetCursorPos(&pt);
                    auto t = force_float ? DropTarget{} : compute_drop_target(*s, pt);
                    if (t.valid)
                        g_preview.show(t.preview_screen, true);
                    else
                        g_preview.hide();
                }
            }
            if (msg == WM_EXITSIZEMOVE && s->moving) {
                s->moving = false;
                g_preview.hide();
                if (s->floating) drop(*s);
            }
            if (msg == WM_CAPTURECHANGED && s->moving) {
                g_preview.hide();
            }
            if (msg == WM_CLOSE) {
                g_preview.hide();
                if (s->floating) floating(*s, false);
                return 0;
            }
            if (msg == WM_SETTEXT && s->floating && s->mini_frame && IsWindow(s->mini_frame) && lp) {
                SetWindowTextW(s->mini_frame, reinterpret_cast<LPCWSTR>(lp));
            }
            if (msg == WM_SHOWWINDOW && lp == 0 && s->floating && s->mini_frame && IsWindow(s->mini_frame)) {
                ShowWindow(s->mini_frame, wp ? SW_SHOWNOACTIVATE : SW_HIDE);
            }
            if (msg == WM_WINDOWPOSCHANGED &&
                (reinterpret_cast<WINDOWPOS *>(lp)->flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW))) {
                const auto wflags = reinterpret_cast<WINDOWPOS *>(lp)->flags;
                if (s->floating && s->mini_frame && IsWindow(s->mini_frame)) {
                    if (wflags & SWP_SHOWWINDOW) ShowWindow(s->mini_frame, SW_SHOWNOACTIVATE);
                    else if (wflags & SWP_HIDEWINDOW) ShowWindow(s->mini_frame, SW_HIDE);
                }
                if (is_dock_parent(*s)) arrange(state(s->owner));
            }
        }
        if (!s->hwnd) return 0;
    }
    return DefSubclassProc(w, msg, wp, lp);
}

HWND create_window(Unit &s, HWND parent, DWORD style, unsigned id, int x, int y, int w, int h) {
    auto module = GetModuleHandleW(nullptr);
    auto title = wide(s.title);
    if (s.kind == Kind::Document && !s.id.design) {
        if (auto host = state(parent); host && host->client) {
            s.document = true;
            s.workspace = state(GetParent(parent));
            WNDCLASSW wc{};
            wc.hInstance = module;
            wc.lpszClassName = L"OpenEasy.MDIChild";
            wc.lpfnWndProc = DefMDIChildProcW;
            wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
            MDICREATESTRUCTW info{wc.lpszClassName,
                                  title.c_str(),
                                  module,
                                  CW_USEDEFAULT,
                                  CW_USEDEFAULT,
                                  w,
                                  h,
                                  WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                  0};
            return reinterpret_cast<HWND>(
                SendMessageW(host->client, WM_MDICREATE, 0, reinterpret_cast<LPARAM>(&info)));
        }
        style &= ~WS_VISIBLE;
    }
    DWORD ex = 0;
    if (s.kind == Kind::Pane || s.kind == Kind::Document) {
        if (s.caption == Standard && !s.maximized) style |= WS_CAPTION;
        if (s.kind == Kind::Document && !s.maximized)
            style |= WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
        else if (s.kind == Kind::Pane)
            ex = WS_EX_TOOLWINDOW;
    } else if (s.id.design) {
        ex = WS_EX_CLIENTEDGE;
    }
    WNDCLASSW wc{};
    wc.hInstance = module;
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = DefWindowProcW;
    wc.lpszClassName = L"OpenEasy.Workspace";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    HWND window = CreateWindowExW(ex, wc.lpszClassName, title.c_str(),
                                  style | WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, x, y, w, h, parent,
                                  reinterpret_cast<HMENU>(UINT_PTR(id)), module, nullptr);
    if (window && s.kind == Kind::Client && !s.id.design) {
        // Windows must see only real documents in its MDI child list, never the hidden template.
        CLIENTCREATESTRUCT options{nullptr, 50000};
        s.client = CreateWindowExW(WS_EX_CLIENTEDGE, L"MDICLIENT", nullptr,
                                   WS_VISIBLE | WS_CHILD | WS_CLIPCHILDREN | WS_HSCROLL | WS_VSCROLL, 0, 0, w,
                                   h, window, nullptr, module, &options);
        if (!s.client) {
            DestroyWindow(window);
            return nullptr;
        }
        HWND mdi_client = s.client;
        register_mdi_client(mdi_client);
        s.doc_tabs = std::make_unique<DocTabStrip>();
        s.doc_tabs->create(
            window,
            [mdi_client](HWND doc) {
                if (IsWindow(mdi_client) && IsWindow(doc))
                    SendMessageW(mdi_client, WM_MDIACTIVATE, reinterpret_cast<WPARAM>(doc), 0);
            },
            [](HWND doc) {
                if (IsWindow(doc)) PostMessageW(doc, WM_CLOSE, 0, 0);
            });
    }
    return window;
}

template <Kind kind>
abi::hunit_t EDK_WINAPI create(abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent,
                               unsigned id, abi::handle_t, int x, int y, int w, int h, abi::dword_t form,
                               abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    auto s = std::make_shared<Unit>();
    s->id = {form, unit, design};
    s->kind = kind;
    if (kind == Kind::Pane) s->title = "停靠面板";
    if (kind == Kind::Document) s->title = "新文档";
    if (data && size > int(sizeof(Properties))) {
        Properties p;
        memcpy(&p, data, sizeof(p));
        if (p.format == s->props.format && p.side >= 0 && p.side <= 4) {
            s->props = p;
            auto text = reinterpret_cast<const char *>(data + sizeof(p));
            s->title.assign(text, strnlen(text, size - sizeof(p)));
            // Old archives end at the title. The optional byte is zero in padded blocks.
            auto offset = sizeof(p) + s->title.size() + 1;
            if (offset < size_t(size)) {
                if (kind == Kind::Pane && data[offset] <= Toolbar) s->caption = Caption(data[offset]);
                if (kind == Kind::Dock) s->dock_menu = data[offset] == 1;
                if (kind == Kind::Document) s->maximized = data[offset] == 1;
                if (kind == Kind::Client && data[offset] <= 2) s->doc_tabs_mode = data[offset];
            }
        }
    }
    auto slot = std::make_unique<Ref>(s);
    s->hwnd = create_window(*s, static_cast<HWND>(parent), style, id, x, y, w, h);
    if (!s->hwnd) return 0;
    if (SetWindowSubclass(s->hwnd, control_proc, subclass_id, reinterpret_cast<DWORD_PTR>(slot.get()))) {
        slot.release();
        if (s->kind == Kind::Pane)
            SetWindowPos(s->hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        auto result = notify(N::NasCreateCwndObjectFromHwnd, abi::NotifyPtr(s->hwnd), abi::NotifyPtr(&s->id));
        if (result && result != abi::nr_err) return static_cast<abi::hunit_t>(result);
    }
    DestroyWindow(s->hwnd);
    return 0;
}

abi::handle_t EDK_WINAPI save(abi::hunit_t unit) {
    auto s = lookup(unit);
    if (!s) return nullptr;
    auto size = s->title.size() + 1;
    HGLOBAL memory = GlobalAlloc(GHND, sizeof(Properties) + size + 1);
    if (auto p = static_cast<char *>(GlobalLock(memory))) {
        memcpy(p, &s->props, sizeof(Properties));
        memcpy(p + sizeof(Properties), s->title.c_str(), size);
        auto &option = p[sizeof(Properties) + size];
        if (s->kind == Kind::Pane) option = char(s->caption);
        if (s->kind == Kind::Dock) option = char(s->dock_menu);
        if (s->kind == Kind::Document) option = char(s->maximized);
        if (s->kind == Kind::Client) option = char(s->doc_tabs_mode);
        GlobalUnlock(memory);
        return memory;
    }
    GlobalFree(memory);
    return nullptr;
}
abi::bool_t EDK_WINAPI enabled(abi::hunit_t, int) {
    return TRUE;
}
abi::bool_t EDK_WINAPI get(abi::hunit_t unit, int index, abi::unit_property_value *value) {
    auto s = lookup(unit);
    if (!s || !value) return FALSE;
    if (index == 0 && (s->kind == Kind::Document || s->kind == Kind::Pane))
        value->m_szText = s->title.data();
    else if (index == 1 && s->kind == Kind::Pane)
        value->m_int = s->props.side;
    else if (s->kind == Kind::Pane && index == 3)
        value->m_int = s->caption;
    else if (s->kind == Kind::Dock && index == 1)
        value->m_int = s->dock_menu;
    else if (s->kind == Kind::Client && index == 1)
        value->m_int = s->doc_tabs_mode;
    else if (s->kind == Kind::Document && index == 2)
        value->m_int = s->maximized;
    else
        value->m_int = s->props.fill;
    return TRUE;
}
abi::bool_t EDK_WINAPI change(abi::hunit_t unit, int index, abi::unit_property_value *value, char **tip) {
    if (tip) *tip = nullptr;
    auto s = lookup(unit);
    if (!s || !value) return FALSE;
    if (index == 0 && (s->kind == Kind::Document || s->kind == Kind::Pane))
        set_title(*s, value->m_szText);
    else if (index == 1 && s->kind == Kind::Pane) {
        s->props.side = std::clamp<int>(value->m_int, 0, 4);
        s->edge = s->props.side;
        if (s->ready) arrange(state(s->owner));
    } else if (s->kind == Kind::Dock && index == 1) {
        s->dock_menu = value->m_int != 0;
        sync_menu(s);
        arrange(s);
    } else if (s->kind == Kind::Client && index == 1) {
        s->doc_tabs_mode = std::clamp<int>(value->m_int, 0, 2);
        if (s->ready) sync_doc_tabs(*s);
    } else if (s->kind == Kind::Document && index == 2) {
        s->maximized = value->m_int != 0;
    } else if (s->kind == Kind::Pane && index == 3) {
        s->caption = Caption(std::clamp<int>(value->m_int, Standard, Toolbar));
        if (!s->floating) {
            auto style = GetWindowLongW(s->hwnd, GWL_STYLE);
            SetWindowLongW(s->hwnd, GWL_STYLE,
                           s->caption == Standard ? style | WS_CAPTION : style & ~WS_CAPTION);
            SetWindowPos(s->hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            if (s->ready && is_dock_parent(*s)) arrange(state(s->owner));
        }
    } else {
        s->props.fill = value->m_int != 0;
        if (s->ready) {
            if (s->document || s->kind == Kind::Pane)
                fill_single(*s);
            else
                fit(*s);
        }
    }
    return FALSE;
}

HWND resolve_window_arg(const abi::mdata_inf &arg) {
    const auto dt = arg.m_dtDataType & ~abi::dt_is_var;
    const bool is_var = (arg.m_dtDataType & abi::dt_is_var) != 0u;
    if (dt == abi::sdt_int) {
        int32_t v = is_var ? (arg.m_pInt ? *arg.m_pInt : 0) : arg.m_int;
        return reinterpret_cast<HWND>(static_cast<uintptr_t>(static_cast<uint32_t>(v)));
    }
    if (dt == abi::sdt_int64) {
        int64_t v = is_var ? (arg.m_pInt64 ? *arg.m_pInt64 : 0) : arg.m_int64;
        return reinterpret_cast<HWND>(static_cast<uintptr_t>(v));
    }
    // Accept a Window unit directly (e.g. 菜单条.绑定窗口 (_启动窗口))
    abi::munit u = is_var ? (arg.m_pUnit ? *arg.m_pUnit : abi::munit{}) : arg.m_unit;
    if (u.form_id || u.unit_id) {
        auto hunit = static_cast<abi::hunit_t>(notify(N::NrsGetUnitPtr, u.form_id, u.unit_id));
        if (hunit && hunit != abi::nr_err) {
            return reinterpret_cast<HWND>(notify(N::NasGetHwndOfCwndObject, hunit));
        }
    }
    return nullptr;
}

bool read_opt_bool(const abi::mdata_inf *args, int count, int idx, bool fallback) {
    if (idx >= count || args[idx].m_dtDataType == abi::sdt_null) return fallback;
    const bool is_var = (args[idx].m_dtDataType & abi::dt_is_var) != 0u;
    return (is_var ? (args[idx].m_pBool ? *args[idx].m_pBool : 0) : args[idx].m_bool) != 0;
}

int read_opt_int(const abi::mdata_inf *args, int count, int idx, int fallback) {
    if (idx >= count || args[idx].m_dtDataType == abi::sdt_null) return fallback;
    const bool is_var = (args[idx].m_dtDataType & abi::dt_is_var) != 0u;
    return is_var ? (args[idx].m_pInt ? *args[idx].m_pInt : fallback) : args[idx].m_int;
}

void apply_classic_theme_tree(HWND root, bool classic) {
    if (!root || !IsWindow(root)) return;
    using SetThemeFn = HRESULT(WINAPI *)(HWND, LPCWSTR, LPCWSTR);
    static SetThemeFn pSetWindowTheme = []() -> SetThemeFn {
        HMODULE uxt = LoadLibraryW(L"uxtheme.dll");
        return uxt ? reinterpret_cast<SetThemeFn>(GetProcAddress(uxt, "SetWindowTheme")) : nullptr;
    }();
    if (!pSetWindowTheme) return;
    const wchar_t *sub = classic ? L"" : nullptr;
    pSetWindowTheme(root, sub, sub);
    struct Ctx {
        SetThemeFn fn;
        const wchar_t *sub;
    } ctx{pSetWindowTheme, sub};
    EnumChildWindows(
        root,
        [](HWND ch, LPARAM lp) -> BOOL {
            auto *c = reinterpret_cast<Ctx *>(lp);
            c->fn(ch, c->sub, c->sub);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    RedrawWindow(root, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

void dock_bar_to_side(Unit &bar, int side) {
    if (side >= 1 && side <= 4) {
        if (!bar.allow_vert_dock && (side == 1 || side == 2)) side = 3;
        bar.edge = side;
    }
    if (bar.floating) {
        floating(bar, false);
    } else {
        SetWindowPos(bar.hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (is_dock_parent(bar))
            arrange(state(bar.owner));
        else if (bar.menu)
            place_standalone_menubar(bar);
        fill_single(bar);
    }
}
} // namespace

abi::pfn_interface_t query(Kind kind, abi::InterfaceId id) {
    using I = abi::InterfaceId;
    using F = abi::pfn_interface_t;
    switch (id) {
    case I::CreateUnit:
        switch (kind) {
        case Kind::Client:
            return reinterpret_cast<F>(create<Kind::Client>);
        case Kind::Document:
            return reinterpret_cast<F>(create<Kind::Document>);
        case Kind::Dock:
            return reinterpret_cast<F>(create<Kind::Dock>);
        case Kind::Pane:
            return reinterpret_cast<F>(create<Kind::Pane>);
        }
        break;
    case I::GetAllPropertyData:
        return reinterpret_cast<F>(save);
    case I::GetPropertyData:
        return reinterpret_cast<F>(get);
    case I::NotifyPropertyChanged:
        return reinterpret_cast<F>(change);
    case I::PropertyUpdateUi:
        return reinterpret_cast<F>(enabled);
    default:
        break;
    }
    return nullptr;
}

void execute(Op op, abi::mdata_inf *ret, int count, abi::mdata_inf *args) {
    // Non-visual DynamicMenuBar handle operations (args[0] is compound handle slot holding HWND)
    if (op >= DynBindWindow && op <= DynDockSide) {
        auto *slot = edk::get_compound_param<HWND>(args[0]);
        if (!slot) return;
        switch (op) {
        case DynBindWindow: {
            if (count < 2) return;
            HWND target = resolve_window_arg(args[1]);
            if (!target || !IsWindow(target)) return;
            HWND root = GetAncestor(target, GA_ROOT);
            if (!root || !IsWindow(root)) root = target;
            const bool allow_float = read_opt_bool(args, count, 2, true);
            const bool allow_vert = read_opt_bool(args, count, 3, true);
            HWND host = root;
            if (auto dock = find_dock_in_frame(root)) host = dock->hwnd;
            auto bar = attach_menubar_internal(root, host, allow_float, allow_vert);
            if (bar && bar->hwnd) {
                *slot = bar->hwnd;
                ret->m_bool = TRUE;
            }
            return;
        }
        case DynUnbind: {
            if (*slot && IsWindow(*slot)) {
                auto bar = state(*slot);
                HWND owner = bar ? bar->owner : nullptr;
                DestroyWindow(*slot);
                if (owner && IsWindow(owner)) {
                    if (auto dock = state(owner); dock && dock->kind == Kind::Dock)
                        arrange(dock);
                    else
                        refit_siblings(owner);
                }
            }
            *slot = nullptr;
            return;
        }
        case DynFloat:
            if (auto bar = state(*slot); bar && bar->menu) floating(*bar, true);
            return;
        case DynDock:
            if (auto bar = state(*slot); bar && bar->menu) {
                dock_bar_to_side(*bar, read_opt_int(args, count, 1, 0));
            }
            return;
        case DynRefresh:
            if (auto bar = state(*slot); bar && bar->menu) {
                bar->menu->update();
                if (is_dock_parent(*bar))
                    arrange(state(bar->owner));
                else
                    place_standalone_menubar(*bar);
                fill_single(*bar);
            }
            return;
        case DynIsFloating:
            if (auto bar = state(*slot); bar && bar->menu) ret->m_bool = bar->floating ? TRUE : FALSE;
            return;
        case DynDockSide:
            if (auto bar = state(*slot); bar && bar->menu) ret->m_int = bar->edge ? bar->edge : 3;
            return;
        default:
            return;
        }
    }

    auto s = lookup(args[0].m_unit);
    if (!s || !s->ready) return;
    HWND client = s->client;
    if ((op <= Previous || op == CreateFromTemplate || op == DocumentCount) && !client) return;
    if (((op >= Close && op <= Size) || op == SetTabColor) && !s->document) return;
    if ((op == Float || op == Dock || op == DockBeside || op == IsFloating || op == DockSide ||
         op == CombineWith || op == Uncombine || op == PaneClientSize) &&
        s->kind != Kind::Pane)
        return;
    if ((op == FloatMenu || op == DockMenu || op == RefreshMenu || op == SaveLayout || op == LoadLayout ||
         op == AttachStatusBar || op == SetClassicTheme) &&
        s->kind != Kind::Dock)
        return;

    auto instantiate_from = [&](const Ref &source, const char *opt_title) {
        if (!source || source->kind != Kind::Document || source->document || GetParent(source->hwnd) != s->hwnd)
            return;
        ShowWindow(source->hwnd, SW_HIDE);
        auto id = notify(edk::runtime::instantiate_unit_tree, source->id.form, source->id.unit);
        if (!id || id == abi::nr_err) return;
        abi::munit ref{source->id.form, static_cast<abi::dword_t>(id)};
        auto child = lookup(ref);
        if (!child || !child->document) return;
        if (opt_title) set_title(*child, opt_title);
        if (auto manager = child->workspace.lock(); manager && manager->classic_theme)
            apply_classic_theme_tree(child->hwnd, true);
        s->doc_order.push_back(child->hwnd);
        ShowWindow(child->hwnd, SW_SHOW);
        if (child->maximized)
            SendMessageW(client, WM_MDIMAXIMIZE, reinterpret_cast<WPARAM>(child->hwnd), 0);
        SendMessageW(client, WM_MDIACTIVATE, reinterpret_cast<WPARAM>(child->hwnd), 0);
        if (!child->hwnd) return;
        child->ready = true;
        child->fire(0);
        if (child->ready &&
            reinterpret_cast<HWND>(SendMessageW(client, WM_MDIGETACTIVE, 0, 0)) == child->hwnd)
            child->fire(4);
        sync_doc_tabs(*s);
        if (child->ready) ret->m_unit = ref;
    };

    switch (op) {
    case Create: {
        for (auto w = GetWindow(s->hwnd, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto source = state(w);
            if (!source || source->kind != Kind::Document) continue;
            const char *title = (count > 1 && args[1].m_dtDataType == abi::sdt_text) ? args[1].m_pText : nullptr;
            instantiate_from(source, title);
            return;
        }
        break;
    }
    case CreateFromTemplate: {
        if (count < 2) break;
        auto source = lookup(args[1].m_unit);
        const char *title = (count > 2 && args[2].m_dtDataType == abi::sdt_text) ? args[2].m_pText : nullptr;
        instantiate_from(source, title);
        break;
    }
    case DocumentCount: {
        int n = 0;
        for (HWND ch = GetWindow(client, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
            if (!(GetWindowLongW(ch, GWL_STYLE) & WS_VISIBLE)) continue;
            if (auto doc = state(ch); doc && doc->document) ++n;
        }
        ret->m_int = n;
        break;
    }
    case SetTabColor: {
        if (count < 2) break;
        int col = read_opt_int(args, count, 1, -1);
        s->tab_color = (col < 0) ? CLR_INVALID : static_cast<COLORREF>(col & 0x00FFFFFF);
        if (HWND mdi_parent = GetParent(s->owner); mdi_parent && IsWindow(mdi_parent)) {
            if (auto host = state(mdi_parent); host && host->kind == Kind::Client)
                PostMessageW(mdi_parent, layout_tabs, 0, 0);
        }
        break;
    }
    case Current:
        if (auto child = state(reinterpret_cast<HWND>(SendMessageW(client, WM_MDIGETACTIVE, 0, 0))))
            ret->m_unit = {child->id.form, child->id.unit};
        break;
    case Cascade:
        SendMessageW(client, WM_MDICASCADE, 0, 0);
        break;
    case Horizontal:
    case Vertical:
        SendMessageW(client, WM_MDITILE, op == Horizontal ? MDITILE_HORIZONTAL : MDITILE_VERTICAL, 0);
        break;
    case Icons:
        SendMessageW(client, WM_MDIICONARRANGE, 0, 0);
        break;
    case Next:
    case Previous:
        SendMessageW(client, WM_MDINEXT, 0, op == Previous);
        break;
    case Close:
        SendMessageW(s->hwnd, WM_CLOSE, 0, 0);
        break;
    case Activate:
        SendMessageW(s->owner, WM_MDIACTIVATE, reinterpret_cast<WPARAM>(s->hwnd), 0);
        break;
    case FindControl: {
        if (count < 3 || !args[2].m_pUnit) break;
        auto ref = args[0].m_unit;
        auto source = args[1].m_unit;
        if (source.form_id != ref.form_id) break;
        auto type = notify(N::NrsGetUnitDataType, source.form_id, source.unit_id);
        if (!type || type == abi::nr_err || type != args[1].m_dtDataType ||
            type != (args[2].m_dtDataType & ~abi::dt_is_var))
            break;
        auto id = notify(edk::runtime::find_unit_copy, abi::NotifyPtr(&ref), source.unit_id);
        if (id && id != abi::nr_err) {
            abi::munit match{ref.form_id, static_cast<abi::dword_t>(id)};
            memcpy(args[2].m_pUnit, &match, sizeof(match));
            ret->m_bool = TRUE;
        }
        break;
    }
    case Size:
    case PaneClientSize: {
        auto r = area(s->hwnd);
        if (count >= 3 && args[1].m_pInt && args[2].m_pInt) {
            *args[1].m_pInt = r.right;
            *args[2].m_pInt = r.bottom;
        }
        break;
    }
    case Float:
    case Dock:
        floating(*s, op == Float);
        break;
    case Arrange:
        arrange(s);
        break;
    case FloatMenu:
        if (auto bar = state(s->menu_bar); bar && bar->menu) floating(*bar, true);
        break;
    case DockMenu:
        if (auto bar = state(s->menu_bar); bar && bar->menu) {
            dock_bar_to_side(*bar, read_opt_int(args, count, 1, 0));
        }
        break;
    case RefreshMenu: {
        HWND old_bar = s->menu_bar;
        auto before = state(old_bar);
        const int old_thick = (before && before->menu) ? before->menu->thickness() : -1;
        sync_menu(s);
        auto after = state(s->menu_bar);
        const int new_thick = (after && after->menu) ? after->menu->thickness() : -1;
        if (s->menu_bar != old_bar || new_thick != old_thick) {
            arrange(s);
        }
        break;
    }
    case DockBeside: {
        if (count < 2) break;
        auto target = lookup(args[1].m_unit);
        if (!target || target->kind != Kind::Pane || target->hwnd == s->hwnd || target->owner != s->owner) break;
        const bool on_right = read_opt_bool(args, count, 2, true);
        if (!target->measured) measure(*target);
        if (!s->measured) measure(*s);
        s->edge = target->edge;
        s->row_id = target->row_id;
        s->col_order = on_right ? (target->col_order + 5) : (target->col_order - 5);
        if (s->floating) {
            floating(*s, false);
        } else {
            SetWindowPos(s->hwnd, nullptr, 0, 0, 0, 0,
                         SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (is_dock_parent(*s)) arrange(state(s->owner));
        }
        break;
    }
    case IsFloating:
        ret->m_bool = s->floating ? TRUE : FALSE;
        break;
    case DockSide:
        ret->m_int = s->edge ? s->edge : s->props.side;
        break;
    case CombineWith: {
        if (count < 2 || s->band()) break;
        auto master = lookup(args[1].m_unit);
        if (!master || master->kind != Kind::Pane || master->band() || master->hwnd == s->hwnd ||
            master->owner != s->owner)
            break;
        // Avoid cycle if master was previously secondary to s
        if (master->combo_master.lock() == s) master->combo_master.reset();
        if (!master->measured) measure(*master);
        if (!s->measured) measure(*s);
        master->combo_permille = std::clamp<int>(read_opt_int(args, count, 2, 500), 150, 850);
        if (master->floating) floating(*master, false);
        s->edge = master->edge ? master->edge : 1;
        s->combo_master = master;
        if (s->floating) {
            floating(*s, false);
            s->combo_master = master;
        }
        SetWindowPos(s->hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (is_dock_parent(*s)) arrange(state(s->owner));
        break;
    }
    case Uncombine: {
        s->combo_master.reset();
        if (is_dock_parent(*s)) {
            for (auto ch = GetWindow(s->owner, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                if (auto u = state(ch); u && u->combo_master.lock() == s) {
                    u->combo_master.reset();
                    SetWindowPos(u->hwnd, nullptr, 0, 0, 0, 0,
                                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
        }
        SetWindowPos(s->hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (is_dock_parent(*s)) arrange(state(s->owner));
        break;
    }
    case AttachStatusBar: {
        HWND sb = (count >= 2) ? resolve_window_arg(args[1]) : nullptr;
        s->status_bar = (sb && IsWindow(sb)) ? sb : nullptr;
        if (s->classic_theme && s->status_bar) apply_classic_theme_tree(s->status_bar, true);
        fit(*s);
        arrange(s);
        break;
    }
    case SetClassicTheme: {
        s->classic_theme = read_opt_bool(args, count, 1, true);
        apply_classic_theme_tree(s->hwnd, s->classic_theme);
        if (s->status_bar && IsWindow(s->status_bar)) apply_classic_theme_tree(s->status_bar, s->classic_theme);
        if (s->owner && IsWindow(s->owner)) {
            for (HWND ch = GetWindow(s->owner, GW_CHILD); ch; ch = GetWindow(ch, GW_HWNDNEXT)) {
                if (ch == s->hwnd) continue;
                wchar_t cls[64]{};
                if (GetClassNameW(ch, cls, 64) > 0 && _wcsicmp(cls, STATUSCLASSNAMEW) == 0)
                    apply_classic_theme_tree(ch, s->classic_theme);
            }
        }
        break;
    }
    case SaveLayout: {
        std::ostringstream oss;
        oss << "WKS_LAYOUT_V1\n";
        if (auto bar = state(s->menu_bar); bar && bar->menu) {
            RECT wr{};
            GetWindowRect(outer_hwnd(*bar), &wr);
            oss << "MENU|" << (bar->edge ? bar->edge : 3) << '|' << (bar->floating ? 1 : 0) << '|' << wr.left
                << '|' << wr.top << '|' << (wr.right - wr.left) << '|' << (wr.bottom - wr.top) << '\n';
        }
        for (auto w = GetWindow(s->hwnd, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto p = state(w);
            if (!p || p->kind != Kind::Pane || p->menu) continue;
            if (!p->measured) measure(*p);
            RECT wr{};
            GetWindowRect(outer_hwnd(*p), &wr);
            auto master = p->combo_master.lock();
            const uint32_t mid = master ? master->id.unit : 0u;
            oss << "PANE|" << p->id.unit << '|' << (p->edge ? p->edge : p->props.side) << '|' << p->row_id
                << '|' << p->col_order << '|' << p->width << '|' << p->height << '|' << (p->floating ? 1 : 0)
                << '|' << (IsWindowVisible(outer_hwnd(*p)) ? 1 : 0) << '|' << wr.left << '|' << wr.top << '|'
                << (wr.right - wr.left) << '|' << (wr.bottom - wr.top) << '|' << mid << '|'
                << p->combo_permille << '\n';
        }
        // Also serialize currently floating panes owned by this DockManager
        for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto p = mini_frame_unit(w);
            if (!p) p = state(w);
            if (!p || p->kind != Kind::Pane || p->menu || !p->floating || p->owner != s->hwnd) continue;
            RECT wr{};
            GetWindowRect(outer_hwnd(*p), &wr);
            oss << "PANE|" << p->id.unit << '|' << (p->edge ? p->edge : p->props.side) << '|' << p->row_id
                << '|' << p->col_order << '|' << p->width << '|' << p->height << "|1|"
                << (IsWindowVisible(outer_hwnd(*p)) ? 1 : 0) << '|' << wr.left << '|' << wr.top << '|'
                << (wr.right - wr.left) << '|' << (wr.bottom - wr.top) << "|0|" << p->combo_permille << '\n';
        }
        ret->m_pText = edk::host::clone_text(oss.str());
        break;
    }
    case LoadLayout: {
        if (count < 2 || args[1].m_dtDataType == abi::sdt_null) break;
        const bool is_var = (args[1].m_dtDataType & abi::dt_is_var) != 0u;
        const char *raw = is_var ? (args[1].m_ppText ? *args[1].m_ppText : nullptr) : args[1].m_pText;
        if (!raw || std::strncmp(raw, "WKS_LAYOUT_V1", 13) != 0) break;

        // Collect all panes belonging to this DockManager (docked + currently floating)
        std::map<uint32_t, Ref> pane_by_id;
        for (auto w = GetWindow(s->hwnd, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
            if (auto p = state(w); p && p->kind == Kind::Pane && !p->menu && p->id.unit)
                pane_by_id[p->id.unit] = p;
        }
        for (HWND w = GetTopWindow(nullptr); w; w = GetWindow(w, GW_HWNDNEXT)) {
            auto p = mini_frame_unit(w);
            if (!p) p = state(w);
            if (p && p->kind == Kind::Pane && !p->menu && p->floating &&
                p->owner == s->hwnd && p->id.unit) {
                pane_by_id[p->id.unit] = p;
            }
        }

        std::istringstream iss(raw);
        std::string line;
        std::getline(iss, line); // header
        struct PendingCombo {
            Ref sec;
            uint32_t master_id;
        };
        std::vector<PendingCombo> combos;

        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            std::vector<std::string> tok;
            std::istringstream ls(line);
            std::string part;
            while (std::getline(ls, part, '|')) tok.push_back(part);

            if (tok.size() >= 7 && tok[0] == "MENU") {
                if (auto bar = state(s->menu_bar); bar && bar->menu) {
                    int edge = std::clamp(std::atoi(tok[1].c_str()), 1, 4);
                    bool fl = std::atoi(tok[2].c_str()) != 0;
                    int fx = std::atoi(tok[3].c_str()), fy = std::atoi(tok[4].c_str());
                    int fw = std::atoi(tok[5].c_str()), fh = std::atoi(tok[6].c_str());
                    bar->edge = edge;
                    floating(*bar, fl);
                    if (fl && fw > 40 && fh > 20) {
                        SetWindowPos(outer_hwnd(*bar), HWND_TOP, fx, fy, fw, fh, SWP_NOACTIVATE);
                    }
                }
            } else if (tok.size() >= 15 && tok[0] == "PANE") {
                uint32_t uid = static_cast<uint32_t>(std::strtoul(tok[1].c_str(), nullptr, 10));
                auto it = pane_by_id.find(uid);
                if (it == pane_by_id.end()) continue;
                auto &p = it->second;
                p->measured = true;
                p->edge = std::clamp(std::atoi(tok[2].c_str()), 1, 4);
                p->row_id = std::atoi(tok[3].c_str());
                p->col_order = std::atoi(tok[4].c_str());
                p->width = std::max(48, std::atoi(tok[5].c_str()));
                p->height = std::max(24, std::atoi(tok[6].c_str()));
                bool fl = std::atoi(tok[7].c_str()) != 0;
                bool vis = std::atoi(tok[8].c_str()) != 0;
                int fx = std::atoi(tok[9].c_str()), fy = std::atoi(tok[10].c_str());
                int fw = std::atoi(tok[11].c_str()), fh = std::atoi(tok[12].c_str());
                uint32_t mid = static_cast<uint32_t>(std::strtoul(tok[13].c_str(), nullptr, 10));
                p->combo_permille = std::clamp(std::atoi(tok[14].c_str()), 150, 850);
                p->combo_master.reset();
                floating(*p, fl);
                if (fl && fw > 40 && fh > 24) {
                    SetWindowPos(outer_hwnd(*p), HWND_TOP, fx, fy, fw, fh, SWP_NOACTIVATE);
                }
                ShowWindow(outer_hwnd(*p), vis ? SW_SHOWNA : SW_HIDE);
                ShowWindow(p->hwnd, vis ? SW_SHOWNA : SW_HIDE);
                if (mid && !fl) combos.push_back({p, mid});
            }
        }
        for (auto &c : combos) {
            auto mit = pane_by_id.find(c.master_id);
            if (mit != pane_by_id.end() && mit->second != c.sec) {
                c.sec->combo_master = mit->second;
                c.sec->edge = mit->second->edge;
                SetWindowPos(c.sec->hwnd, nullptr, 0, 0, 0, 0,
                             SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
        }
        s->bands_normalized = true;
        arrange(s);
        ret->m_bool = TRUE;
        break;
    }
    default:
        break;
    }
}
} // namespace workspace
