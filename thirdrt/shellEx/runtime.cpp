#include "runtime.hpp"
#include <commctrl.h>
#include <shellapi.h>
#include <map>
#include <vector>
#include <algorithm>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "gdi32.lib")
namespace shell_ext {
namespace {
constexpr UINT feedback = 32885;
HWND wnd(int h) { return (HWND)(INT_PTR)h; }
bool local(HWND h) { return h && GetWindowThreadProcessId(h, nullptr) == GetCurrentThreadId(); }
struct State {
    HWND tip{};
    HFONT font{};
    std::map<HWND, std::wstring> texts;
    std::map<HWND, HWND> labels;
    std::map<int, std::pair<HWND, HWND>> keys;
};
thread_local State ui;
TOOLINFOW tool(HWND h) {
    TOOLINFOW t{sizeof(t)};
    t.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    t.hwnd = h;
    t.uId = (UINT_PTR)h;
    return t;
}
void finish() {
    if (ui.texts.empty()) {
        if (auto w = std::exchange(ui.tip, nullptr))
            DestroyWindow(w);
        if (auto f = std::exchange(ui.font, nullptr))
            DeleteObject(f);
    }
}
// The legacy label ABI transports a borrowed UTF-8 pointer in a signed int.
void file(HWND label, HWND src, const std::string &path) {
#ifdef _WIN64
    const size_t len = path.size() + 1;
    for (UINT_PTR at = 0x18000000; at < 0x78000000; at += 0x40000) {
        auto p = VirtualAlloc((void *)at, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!p)
            continue;
        memcpy(p, path.c_str(), len);
        SendMessageW(label, feedback, (WPARAM)src, (LPARAM)p);
        VirtualFree(p, 0, MEM_RELEASE);
        return;
    }
#else
    SendMessageW(label, feedback, (WPARAM)src, (LPARAM)path.c_str());
#endif
}
LRESULT CALLBACK hook(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR) {
    if (m == WM_DROPFILES && ui.labels.contains(h)) {
        auto label = ui.labels[h];
        auto drop = (HDROP)w;
        auto n = DragQueryFileW(drop, UINT_MAX, nullptr, 0);
        if (local(label))
            SendMessageW(label, feedback, (WPARAM)h, n);
        for (UINT i = 0; i < n && local(label) && local(h); ++i) {
            std::wstring buf(DragQueryFileW(drop, i, nullptr, 0) + 1, 0);
            buf.resize(DragQueryFileW(drop, i, buf.data(), (UINT)buf.size()));
            file(label, h, edk::os::from_wide(buf));
        }
        DragFinish(drop);
        return 0;
    }
    if (m == WM_HOTKEY) {
        auto it = ui.keys.find((int)w);
        if (it != ui.keys.end() && it->second.first == h) {
            auto target = it->second.second;
            if (local(target))
                SendMessageW(target, feedback, w, 0);
            return 0;
        }
    }
    if (m == WM_NCDESTROY) {
        RemoveWindowSubclass(h, hook, id);
        for (auto it = ui.keys.begin(); it != ui.keys.end();) {
            if (it->second.first == h || it->second.second == h) {
                UnregisterHotKey(it->second.first, it->first);
                it = ui.keys.erase(it);
            } else
                ++it;
        }
        std::erase_if(ui.labels, [h](auto &pair) { return pair.first == h || pair.second == h; });
        if (ui.texts.contains(h))
            erase((int)(INT_PTR)h);
    }
    return DefSubclassProc(h, m, w, l);
}
bool track(HWND h) { return local(h) && SetWindowSubclass(h, hook, 1, 0); }
bool drop(HWND h, HWND label) {
    if (!track(h) || !track(label))
        return false;
    ui.labels[h] = label;
    DragAcceptFiles(h, TRUE);
    return true;
}
} // namespace
bool add(int handle, std::string_view text, bool balloon, bool center) {
    auto h = wnd(handle);
    if (!track(h))
        return false;
    if (!ui.tip) {
        INITCOMMONCONTROLSEX ic{sizeof(ic), ICC_WIN95_CLASSES};
        InitCommonControlsEx(&ic);
        ui.tip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                 WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX | (balloon ? TTS_BALLOON : 0),
                                 CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr,
                                 GetModuleHandleW(nullptr), nullptr);
        if (!ui.tip)
            return false;
        SendMessageW(ui.tip, TTM_SETMAXTIPWIDTH, 0, 640);
    }
    if (ui.texts.contains(h)) {
        update(handle, text);
        return true;
    }
    auto t = tool(h);
    if (center)
        t.uFlags |= TTF_CENTERTIP;
    auto &s = ui.texts[h];
    s = edk::os::to_wide(text);
    t.lpszText = s.data();
    if (SendMessageW(ui.tip, TTM_ADDTOOLW, 0, (LPARAM)&t))
        return true;
    ui.texts.erase(h);
    finish();
    return false;
}
void erase(int handle) {
    auto h = wnd(handle);
    if (!ui.texts.contains(h))
        return;
    auto t = tool(h);
    SendMessageW(ui.tip, TTM_DELTOOLW, 0, (LPARAM)&t);
    ui.texts.erase(h);
    finish();
}
void update(int handle, std::string_view text) {
    auto h = wnd(handle);
    if (!ui.texts.contains(h))
        return;
    auto t = tool(h);
    auto &s = ui.texts[h];
    s = edk::os::to_wide(text);
    t.lpszText = s.data();
    SendMessageW(ui.tip, TTM_UPDATETIPTEXTW, 0, (LPARAM)&t);
}
void style(int kind, int v, std::string_view title) {
    if (!ui.tip)
        return;
    if (kind == 3 || kind == 4)
        SendMessageW(ui.tip, kind == 3 ? TTM_SETTIPBKCOLOR : TTM_SETTIPTEXTCOLOR, (WPARAM)v, 0);
    if (kind == 5)
        SendMessageW(ui.tip, TTM_SETDELAYTIME, TTDT_AUTOPOP, v < 0 ? 32767 : std::min(v, 32767));
    if (kind == 6)
        SendMessageW(ui.tip, TTM_SETTITLEW, title.empty() ? 0 : std::clamp(v, 0, 3),
                     (LPARAM)edk::os::to_wide(title).c_str());
}
int font(int hwnd, void *raw) {
    struct Font {
        int angle, bold, italic, strike, line, pt;
        const char *name;
    };
    if (!raw || !ui.tip || !local(wnd(hwnd)))
        return 0;
    auto f = static_cast<Font *>(raw);
    auto face = edk::os::to_wide(f->name ? f->name : "");
    HDC dc = GetDC(wnd(hwnd));
    int dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(wnd(hwnd), dc);
    auto next = CreateFontW(-MulDiv(f->pt, dpi, 72), 0, 0, 0, f->bold ? 700 : 400, f->italic, f->line,
                            f->strike, DEFAULT_CHARSET, 0, 0, 0, 0, face.c_str());
    if (!next)
        return 0;
    SendMessageW(ui.tip, WM_SETFONT, (WPARAM)next, TRUE);
    if (ui.font)
        DeleteObject(ui.font);
    ui.font = next;
    return (int)(INT_PTR)next;
}
bool drops(int label, edk::variadic<int> controls) {
    bool ok = controls.size() > 0;
    for (size_t i = 0; i < controls.size(); ++i)
        ok = drop(wnd(controls[i]), wnd(label)) && ok;
    return ok;
}
bool tree(int parent, int child, int label) {
    return IsChild(wnd(parent), wnd(child)) && drop(wnd(child), wnd(label));
}
int hotkey(int window, int label, int flags, int key) {
    auto h = wnd(window);
    if (!track(h) || !track(wnd(label)) || key <= 0 || key > 255)
        return 0;
    int id = 0x4100;
    while (id < 0xbfff && ui.keys.contains(id))
        ++id;
    UINT mods = ((flags & 1) ? MOD_CONTROL : 0) | ((flags & 2) ? MOD_SHIFT : 0) | ((flags & 4) ? MOD_ALT : 0);
    if (id >= 0xbfff || !RegisterHotKey(h, id, mods, key))
        return 0;
    ui.keys[id] = {h, wnd(label)};
    return id;
}
bool cancel(int win, int id) {
    auto it = ui.keys.find(id);
    if (it == ui.keys.end() || it->second.first != wnd(win) || !UnregisterHotKey(wnd(win), id))
        return false;
    ui.keys.erase(it);
    return true;
}
std::intptr_t address(edk::variadic<edk::any_arg> a) {
    if (a.empty())
        return 0;
    auto p = a[0].raw();
    if (!p)
        return 0;
    if (p->m_dtDataType & abi::dt_is_ary) {
        auto data = (int *)p->m_pAryData;
        if (!data || *data < 1 || *data > 32)
            return 0;
        return (INT_PTR)(data + 1 + *data);
    }
    if (p->m_dtDataType == abi::sdt_bin)
        return p->m_pBin ? (INT_PTR)(p->m_pBin + 8) : 0;
    return p->m_intptr;
}
} // namespace shell_ext
