#include "workspace_internal.h"
#include <algorithm>
#include <cstring>

namespace workspace {
namespace detail {
namespace {

thread_local std::vector<HWND> g_mdi_clients;
thread_local HHOOK g_mdi_hook = nullptr;

LRESULT CALLBACK mdi_accel_hook(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && wp == PM_REMOVE && lp && !g_mdi_clients.empty()) {
        auto *m = reinterpret_cast<MSG *>(lp);
        if ((m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) &&
            (m->wParam == VK_TAB || m->wParam == VK_F4 || m->wParam == VK_F6) &&
            (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
            bool menu_open = false;
            for (const auto &wb : menubars()) {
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

} // namespace

std::vector<std::weak_ptr<Unit>> &menubars() {
    static std::vector<std::weak_ptr<Unit>> list;
    return list;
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

Ref state(HWND w) {
    DWORD_PTR data{};
    if (w && GetWindowSubclass(w, control_proc, subclass_id, &data)) return *reinterpret_cast<Ref *>(data);
    return {};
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
    auto &bars = menubars();
    bars.erase(std::remove_if(bars.begin(), bars.end(),
                              [](const std::weak_ptr<Unit> &wp) {
                                  auto sp = wp.lock();
                                  return !sp || !sp->hwnd || !IsWindow(sp->hwnd);
                              }),
               bars.end());
}

Ref find_menubar_for_frame(HWND root) {
    if (!root) return {};
    prune_menubars();
    for (const auto &wp : menubars()) {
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

} // namespace detail

abi::pfn_interface_t query(Kind kind, abi::InterfaceId id) {
    using I = abi::InterfaceId;
    using F = abi::pfn_interface_t;
    switch (id) {
    case I::CreateUnit:
        switch (kind) {
        case Kind::Client:
            return reinterpret_cast<F>(detail::create<Kind::Client>);
        case Kind::Document:
            return reinterpret_cast<F>(detail::create<Kind::Document>);
        case Kind::Dock:
            return reinterpret_cast<F>(detail::create<Kind::Dock>);
        case Kind::Pane:
            return reinterpret_cast<F>(detail::create<Kind::Pane>);
        }
        break;
    case I::GetAllPropertyData:
        return reinterpret_cast<F>(detail::save);
    case I::GetPropertyData:
        return reinterpret_cast<F>(detail::get);
    case I::NotifyPropertyChanged:
        return reinterpret_cast<F>(detail::change);
    case I::PropertyUpdateUi:
        return reinterpret_cast<F>(detail::enabled);
    default:
        break;
    }
    return nullptr;
}

} // namespace workspace
