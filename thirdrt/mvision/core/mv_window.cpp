#include "mvision.hpp"
#include <shobjidl.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mv {

extern void mv_dec_instance_count();

MachineVision::~MachineVision() {
    foobars_.clear();
    mv_dec_instance_count();
}

namespace {

static const wchar_t* kFoobarClass = L"MvFoobarOverlayClass";

static inline HWND hwnd_from_i32(std::int32_t h) noexcept {
    return reinterpret_cast<HWND>(static_cast<std::intptr_t>(h));
}
static inline std::int32_t hwnd_to_i32(HWND h) noexcept {
    return static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(h));
}

static LRESULT CALLBACK foobar_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* fb = reinterpret_cast<FoobarWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            if (fb && fb->mem_dc) {
                BitBlt(dc, 0, 0, fb->width, fb->height, fb->mem_dc, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCHITTEST:
            if (fb && fb->locked) return HTTRANSPARENT;
            return HTCAPTION;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static void ensure_foobar_class() {
    static std::once_flag once;
    std::call_once(once, []() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = foobar_wndproc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
        wc.lpszClassName = kFoobarClass;
        RegisterClassExW(&wc);
    });
}

static COLORREF parse_rgb_hex(std::string_view hex) {
    unsigned c = 0;
    std::string tmp(hex);
    std::sscanf(tmp.c_str(), "%x", &c);
    return RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
}

static std::wstring to_lower_w(std::wstring s) {
    for (auto& c : s) c = towlower(c);
    return s;
}

static std::wstring get_proc_name_by_pid(DWORD pid) {
    HANDLE hp = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return {};
    wchar_t buf[MAX_PATH * 2]{};
    DWORD sz = _countof(buf);
    std::wstring out;
    if (QueryFullProcessImageNameW(hp, 0, buf, &sz)) {
        out.assign(buf, sz);
    }
    CloseHandle(hp);
    return out;
}

static std::wstring base_name_w(const std::wstring& path) {
    auto pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? path : path.substr(pos + 1);
}

static void render_foobar_text_lines(FoobarWindow& fb) {
    RECT rc = fb.text_rect;
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        rc = {0, 0, fb.width, fb.height};
    }
    FillRect(fb.mem_dc, &rc, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    SetBkMode(fb.mem_dc, TRANSPARENT);
    HGDIOBJ old = fb.font ? SelectObject(fb.mem_dc, fb.font) : nullptr;
    TEXTMETRICW tm{};
    GetTextMetricsW(fb.mem_dc, &tm);
    int lh = std::max<int>(12, tm.tmHeight + fb.text_line_gap);

    if (fb.text_print_dir == 0) {
        int y = rc.top;
        for (const auto& ln : fb.text_lines) {
            if (y >= rc.bottom) break;
            SetTextColor(fb.mem_dc, ln.color);
            std::wstring wt = str_to_wide(ln.text);
            RECT lrc{rc.left, y, rc.right, std::min<LONG>(rc.bottom, y + lh)};
            DrawTextW(fb.mem_dc, wt.c_str(), static_cast<int>(wt.size()), &lrc, DT_LEFT | DT_SINGLELINE);
            y += lh;
        }
    } else {
        int y = rc.bottom - lh;
        for (auto it = fb.text_lines.rbegin(); it != fb.text_lines.rend(); ++it) {
            if (y < rc.top) break;
            SetTextColor(fb.mem_dc, it->color);
            std::wstring wt = str_to_wide(it->text);
            RECT lrc{rc.left, y, rc.right, y + lh};
            DrawTextW(fb.mem_dc, wt.c_str(), static_cast<int>(wt.size()), &lrc, DT_LEFT | DT_SINGLELINE);
            y -= lh;
        }
    }
    if (old) SelectObject(fb.mem_dc, old);
}

struct FindCtx {
    std::wstring cls_sub;
    std::wstring title_sub;
    std::wstring proc_lower;
    DWORD target_pid = 0;
    int filter = 0;
    std::vector<HWND> found;
    bool find_one = false;
};

static BOOL CALLBACK enum_wnd_cb(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<FindCtx*>(lp);
    if ((ctx->filter & 16) && !IsWindowVisible(hwnd)) return TRUE;

    wchar_t tbuf[512]{}, cbuf[256]{};
    GetWindowTextW(hwnd, tbuf, _countof(tbuf));
    GetClassNameW(hwnd, cbuf, _countof(cbuf));
    std::wstring wt(tbuf), wc(cbuf);

    if (ctx->find_one) {
        if (!ctx->cls_sub.empty() && wc.find(ctx->cls_sub) == std::wstring::npos) return TRUE;
        if (!ctx->title_sub.empty() && wt.find(ctx->title_sub) == std::wstring::npos) return TRUE;
    } else {
        if ((ctx->filter & 1) && !ctx->title_sub.empty() && wt.find(ctx->title_sub) == std::wstring::npos) return TRUE;
        if ((ctx->filter & 2) && !ctx->cls_sub.empty() && wc.find(ctx->cls_sub) == std::wstring::npos) return TRUE;
        if ((ctx->filter & 8) && ::GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
    }

    if (ctx->target_pid != 0) {
        DWORD pid = 0; GetWindowThreadProcessId(hwnd, &pid);
        if (pid != ctx->target_pid) return TRUE;
    }
    if (!ctx->proc_lower.empty()) {
        DWORD pid = 0; GetWindowThreadProcessId(hwnd, &pid);
        std::wstring p = to_lower_w(base_name_w(get_proc_name_by_pid(pid)));
        if (p != ctx->proc_lower) return TRUE;
    }

    ctx->found.push_back(hwnd);
    return ctx->find_one ? FALSE : TRUE;
}

static bool match_super_spec(HWND hwnd, const std::wstring& spec, int flag, int type) {
    if (flag == 0 && spec.empty()) return true;
    wchar_t tbuf[512]{}, cbuf[256]{};
    GetWindowTextW(hwnd, tbuf, _countof(tbuf));
    GetClassNameW(hwnd, cbuf, _countof(cbuf));
    std::wstring val;
    switch (flag) {
        case 0: val = tbuf; break;
        case 1: val = cbuf; break;
        case 2: {
            DWORD pid = 0; GetWindowThreadProcessId(hwnd, &pid);
            val = base_name_w(get_proc_name_by_pid(pid));
            break;
        }
        case 3: {
            DWORD pid = 0; GetWindowThreadProcessId(hwnd, &pid);
            val = std::to_wstring(pid);
            break;
        }
        case 4: {
            DWORD tid = GetWindowThreadProcessId(hwnd, nullptr);
            val = std::to_wstring(tid);
            break;
        }
        case 5: val = std::to_wstring(hwnd_to_i32(GetParent(hwnd))); break;
        case 6: val = IsWindowVisible(hwnd) ? L"1" : L"0"; break;
        default: return true;
    }
    if (spec.empty()) return true;
    if (type == 1) return _wcsicmp(val.c_str(), spec.c_str()) == 0;
    return to_lower_w(val).find(to_lower_w(spec)) != std::wstring::npos;
}

} // namespace

// 后台绑定（仅支持窗口 DC / PrintWindow 与消息模式，不注入目标进程）
std::int32_t MachineVision::BindWindow(std::int32_t hwnd_val, std::string_view display, std::string_view mouse,
                                       std::string_view keypad, std::int32_t /*mode*/) {
    if (!bind_enabled_) return 0;
    HWND hwnd = hwnd_from_i32(hwnd_val);
    if (!IsWindow(hwnd)) return 0;

    if (display == "normal") display_mode_ = DisplayMode::Normal;
    else if (display == "gdi") display_mode_ = DisplayMode::Gdi;
    else if (display == "gdi2") display_mode_ = DisplayMode::Gdi2;
    else if (display.rfind("dx", 0) == 0) display_mode_ = DisplayMode::DxSafe;
    else return 0;

    if (mouse == "normal") mouse_mode_ = InputMode::Normal;
    else if (mouse.rfind("windows", 0) == 0 || mouse.rfind("dx", 0) == 0) mouse_mode_ = InputMode::Windows;
    else return 0;

    if (keypad == "normal") keypad_mode_ = InputMode::Normal;
    else if (keypad.rfind("windows", 0) == 0 || keypad.rfind("dx", 0) == 0) keypad_mode_ = InputMode::Windows;
    else return 0;

    bind_hwnd_ = hwnd;
    return 1;
}

std::int32_t MachineVision::BindWindowEx(std::int32_t hwnd, std::string_view display, std::string_view mouse,
                                         std::string_view keypad, std::string_view /*public_desc*/, std::int32_t mode) {
    return BindWindow(hwnd, display, mouse, keypad, mode);
}

std::int32_t MachineVision::UnBindWindow() {
    bind_hwnd_ = nullptr;
    display_mode_ = DisplayMode::Normal;
    mouse_mode_ = InputMode::Normal;
    keypad_mode_ = InputMode::Normal;
    return 1;
}

std::int32_t MachineVision::SwitchBindWindow(std::int32_t hwnd_val) {
    HWND hwnd = hwnd_from_i32(hwnd_val);
    if (!IsWindow(hwnd)) return 0;
    bind_hwnd_ = hwnd;
    return 1;
}

std::int32_t MachineVision::ForceUnBindWindow(std::int32_t hwnd_val) {
    if (bind_hwnd_ && hwnd_from_i32(hwnd_val) == bind_hwnd_) return UnBindWindow();
    return 1;
}

std::int32_t MachineVision::IsBind(std::int32_t hwnd) {
    return (bind_hwnd_ && hwnd_from_i32(hwnd) == bind_hwnd_) ? 1 : 0;
}

std::int32_t MachineVision::GetBindWindow() { return hwnd_to_i32(bind_hwnd_); }
std::int32_t MachineVision::EnableBind(std::int32_t en) { bind_enabled_ = (en != 0); return 1; }
std::int32_t MachineVision::SetInputDm(std::int32_t /*input_dm*/, std::int32_t /*rx*/, std::int32_t /*ry*/) { return 1; }

// ---- Window Search & Enumeration ----
std::int32_t MachineVision::FindWindow(std::string_view class_name, std::string_view title_name) {
    return FindWindowEx(0, class_name, title_name);
}

std::int32_t MachineVision::FindWindowEx(std::int32_t parent, std::string_view class_name, std::string_view title_name) {
    FindCtx ctx;
    ctx.cls_sub = str_to_wide(class_name);
    ctx.title_sub = str_to_wide(title_name);
    ctx.find_one = true;
    if (parent == 0) EnumWindows(enum_wnd_cb, reinterpret_cast<LPARAM>(&ctx));
    else EnumChildWindows(hwnd_from_i32(parent), enum_wnd_cb, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found.empty() ? 0 : hwnd_to_i32(ctx.found[0]);
}

std::int32_t MachineVision::FindWindowByProcess(std::string_view process_name, std::string_view class_name, std::string_view title_name) {
    FindCtx ctx;
    ctx.proc_lower = to_lower_w(str_to_wide(process_name));
    ctx.cls_sub = str_to_wide(class_name);
    ctx.title_sub = str_to_wide(title_name);
    ctx.find_one = true;
    EnumWindows(enum_wnd_cb, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found.empty() ? 0 : hwnd_to_i32(ctx.found[0]);
}

std::int32_t MachineVision::FindWindowByProcessId(std::int32_t process_id, std::string_view class_name, std::string_view title_name) {
    FindCtx ctx;
    ctx.target_pid = static_cast<DWORD>(process_id);
    ctx.cls_sub = str_to_wide(class_name);
    ctx.title_sub = str_to_wide(title_name);
    ctx.find_one = true;
    EnumWindows(enum_wnd_cb, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found.empty() ? 0 : hwnd_to_i32(ctx.found[0]);
}

std::int32_t MachineVision::FindWindowSuper(std::string_view spec1, std::int32_t flag1, std::int32_t type1,
                                            std::string_view spec2, std::int32_t flag2, std::int32_t type2) {
    std::string res = EnumWindowSuper(spec1, flag1, type1, spec2, flag2, type2, 0);
    if (res.empty()) return 0;
    return std::atoi(res.c_str());
}

std::string MachineVision::EnumWindow(std::int32_t parent, std::string_view title, std::string_view class_name, std::int32_t filter) {
    if (enum_window_delay_ > 0) Sleep(static_cast<DWORD>(enum_window_delay_));
    FindCtx ctx;
    ctx.title_sub = str_to_wide(title);
    ctx.cls_sub = str_to_wide(class_name);
    ctx.filter = filter;
    if (parent == 0) EnumWindows(enum_wnd_cb, reinterpret_cast<LPARAM>(&ctx));
    else EnumChildWindows(hwnd_from_i32(parent), enum_wnd_cb, reinterpret_cast<LPARAM>(&ctx));
    std::string out;
    for (std::size_t i = 0; i < ctx.found.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(hwnd_to_i32(ctx.found[i]));
    }
    return out;
}

std::string MachineVision::EnumWindowByProcess(std::string_view process_name, std::string_view title, std::string_view class_name, std::int32_t filter) {
    FindCtx ctx;
    ctx.proc_lower = to_lower_w(str_to_wide(process_name));
    ctx.title_sub = str_to_wide(title);
    ctx.cls_sub = str_to_wide(class_name);
    ctx.filter = filter;
    EnumWindows(enum_wnd_cb, reinterpret_cast<LPARAM>(&ctx));
    std::string out;
    for (std::size_t i = 0; i < ctx.found.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(hwnd_to_i32(ctx.found[i]));
    }
    return out;
}

std::string MachineVision::EnumWindowByProcessId(std::int32_t pid, std::string_view title, std::string_view class_name, std::int32_t filter) {
    FindCtx ctx;
    ctx.target_pid = static_cast<DWORD>(pid);
    ctx.title_sub = str_to_wide(title);
    ctx.cls_sub = str_to_wide(class_name);
    ctx.filter = filter;
    EnumWindows(enum_wnd_cb, reinterpret_cast<LPARAM>(&ctx));
    std::string out;
    for (std::size_t i = 0; i < ctx.found.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(hwnd_to_i32(ctx.found[i]));
    }
    return out;
}

std::string MachineVision::EnumWindowSuper(std::string_view spec1, std::int32_t flag1, std::int32_t type1,
                                           std::string_view spec2, std::int32_t flag2, std::int32_t type2,
                                           std::int32_t sort) {
    struct SuperCtx {
        std::wstring s1, s2;
        int f1, t1, f2, t2;
        std::vector<HWND> found;
    } ctx{str_to_wide(spec1), str_to_wide(spec2), flag1, type1, flag2, type2, {}};

    auto cb = [](HWND hwnd, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<SuperCtx*>(lp);
        if (match_super_spec(hwnd, c->s1, c->f1, c->t1) &&
            match_super_spec(hwnd, c->s2, c->f2, c->t2)) {
            c->found.push_back(hwnd);
        }
        return TRUE;
    };
    EnumWindows(cb, reinterpret_cast<LPARAM>(&ctx));
    if (sort == 1) {
        std::sort(ctx.found.begin(), ctx.found.end(), [](HWND a, HWND b) {
            return hwnd_to_i32(a) < hwnd_to_i32(b);
        });
    }
    std::string out;
    for (std::size_t i = 0; i < ctx.found.size(); ++i) {
        if (i > 0) out.push_back(',');
        out += std::to_string(hwnd_to_i32(ctx.found[i]));
    }
    return out;
}

std::int32_t MachineVision::SetEnumWindowDelay(std::int32_t delay_ms) { enum_window_delay_ = std::max(0, delay_ms); return 1; }

// ---- Window Queries & Manipulation ----
std::int32_t MachineVision::GetWindow(std::int32_t hwnd_val, std::int32_t flag) {
    HWND h = hwnd_from_i32(hwnd_val);
    if (!IsWindow(h)) return 0;
    HWND r = nullptr;
    switch (flag) {
        case 0: r = GetParent(h); break;
        case 1: r = ::GetWindow(h, GW_CHILD); break;
        case 2: r = ::GetWindow(h, GW_HWNDFIRST); break;
        case 3: r = ::GetWindow(h, GW_HWNDLAST); break;
        case 4: r = ::GetWindow(h, GW_HWNDNEXT); break;
        case 5: r = ::GetWindow(h, GW_HWNDPREV); break;
        case 6: r = ::GetWindow(h, GW_OWNER); break;
        case 7: r = GetAncestor(h, GA_ROOT); break;
        default: break;
    }
    return hwnd_to_i32(r);
}

std::int32_t MachineVision::GetWindowState(std::int32_t hwnd_val, std::int32_t flag) {
    HWND h = hwnd_from_i32(hwnd_val);
    switch (flag) {
        case 0: return IsWindow(h) ? 1 : 0;
        case 1: return (::GetForegroundWindow() == h) ? 1 : 0;
        case 2: return IsWindowVisible(h) ? 1 : 0;
        case 3: return IsIconic(h) ? 1 : 0;
        case 4: return IsZoomed(h) ? 1 : 0;
        case 5: return (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) ? 1 : 0;
        case 6: return IsHungAppWindow(h) ? 1 : 0;
        case 7: return IsWindowEnabled(h) ? 1 : 0;
        default: return 0;
    }
}

std::int32_t MachineVision::GetWindowRect(std::int32_t hwnd_val, std::int32_t& x1, std::int32_t& y1, std::int32_t& x2, std::int32_t& y2) {
    RECT rc{};
    if (!::GetWindowRect(hwnd_from_i32(hwnd_val), &rc)) return 0;
    x1 = rc.left; y1 = rc.top; x2 = rc.right; y2 = rc.bottom;
    return 1;
}

std::int32_t MachineVision::GetClientRect(std::int32_t hwnd_val, std::int32_t& x1, std::int32_t& y1, std::int32_t& x2, std::int32_t& y2) {
    HWND h = hwnd_from_i32(hwnd_val);
    RECT rc{};
    if (!::GetClientRect(h, &rc)) return 0;
    POINT tl{rc.left, rc.top}, br{rc.right, rc.bottom};
    ::ClientToScreen(h, &tl);
    ::ClientToScreen(h, &br);
    x1 = tl.x; y1 = tl.y; x2 = br.x; y2 = br.y;
    return 1;
}

std::int32_t MachineVision::GetClientSize(std::int32_t hwnd_val, std::int32_t& width, std::int32_t& height) {
    RECT rc{};
    if (!::GetClientRect(hwnd_from_i32(hwnd_val), &rc)) return 0;
    width = rc.right - rc.left; height = rc.bottom - rc.top;
    return 1;
}

std::string MachineVision::GetWindowTitle(std::int32_t hwnd_val) {
    wchar_t buf[1024]{};
    int n = GetWindowTextW(hwnd_from_i32(hwnd_val), buf, _countof(buf));
    return (n > 0) ? wide_to_utf8(std::wstring_view(buf, n)) : std::string{};
}

std::string MachineVision::GetWindowClass(std::int32_t hwnd_val) {
    wchar_t buf[256]{};
    int n = GetClassNameW(hwnd_from_i32(hwnd_val), buf, _countof(buf));
    return (n > 0) ? wide_to_utf8(std::wstring_view(buf, n)) : std::string{};
}

std::int32_t MachineVision::GetWindowProcessId(std::int32_t hwnd_val) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd_from_i32(hwnd_val), &pid);
    return static_cast<std::int32_t>(pid);
}

std::string MachineVision::GetWindowProcessPath(std::int32_t hwnd_val) {
    DWORD pid = static_cast<DWORD>(GetWindowProcessId(hwnd_val));
    if (!pid) return {};
    return wide_to_utf8(get_proc_name_by_pid(pid));
}

std::int32_t MachineVision::GetWindowThreadId(std::int32_t hwnd_val) {
    return static_cast<std::int32_t>(GetWindowThreadProcessId(hwnd_from_i32(hwnd_val), nullptr));
}

std::int32_t MachineVision::GetForegroundWindow() { return hwnd_to_i32(::GetForegroundWindow()); }

std::int32_t MachineVision::GetForegroundFocus() {
    GUITHREADINFO gti{}; gti.cbSize = sizeof(gti);
    DWORD tid = GetWindowThreadProcessId(::GetForegroundWindow(), nullptr);
    if (GetGUIThreadInfo(tid, &gti) && gti.hwndFocus) return hwnd_to_i32(gti.hwndFocus);
    return hwnd_to_i32(::GetForegroundWindow());
}

std::int32_t MachineVision::GetMousePointWindow() {
    POINT pt{}; ::GetCursorPos(&pt);
    return hwnd_to_i32(WindowFromPoint(pt));
}

std::int32_t MachineVision::GetPointWindow(std::int32_t x, std::int32_t y) {
    POINT pt{x, y};
    return hwnd_to_i32(WindowFromPoint(pt));
}

std::int32_t MachineVision::GetSpecialWindow(std::int32_t flag) {
    if (flag == 0) return hwnd_to_i32(GetDesktopWindow());
    if (flag == 1) return hwnd_to_i32(FindWindowW(L"Shell_TrayWnd", nullptr));
    return 0;
}

std::int32_t MachineVision::SetWindowState(std::int32_t hwnd_val, std::int32_t flag) {
    HWND h = hwnd_from_i32(hwnd_val);
    if (!IsWindow(h)) return 0;
    switch (flag) {
        case 0: PostMessageW(h, WM_CLOSE, 0, 0); return 1;
        case 1: SetForegroundWindow(h); return 1;
        case 2: ShowWindow(h, SW_SHOWMINNOACTIVE); return 1;
        case 3: ShowWindow(h, SW_SHOWMINIMIZED); return 1;
        case 4: ShowWindow(h, SW_SHOWMAXIMIZED); return 1;
        case 5: ShowWindow(h, SW_SHOWNOACTIVATE); return 1;
        case 6: ShowWindow(h, SW_HIDE); return 1;
        case 7: ShowWindow(h, SW_SHOW); return 1;
        case 8: SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); return 1;
        case 9: SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); return 1;
        case 10: EnableWindow(h, FALSE); return 1;
        case 11: EnableWindow(h, TRUE); return 1;
        case 12: ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); return 1;
        case 13: { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); return pid ? TerminateProcess(static_cast<std::int32_t>(pid)) : 0; }
        case 14: FlashWindow(h, TRUE); return 1;
        case 15: SetFocus(h); return 1;
        default: return 0;
    }
}

std::int32_t MachineVision::SetWindowSize(std::int32_t hwnd_val, std::int32_t width, std::int32_t height) {
    return SetWindowPos(hwnd_from_i32(hwnd_val), nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER) ? 1 : 0;
}

std::int32_t MachineVision::SetClientSize(std::int32_t hwnd_val, std::int32_t width, std::int32_t height) {
    HWND hwnd = hwnd_from_i32(hwnd_val);
    RECT wr{}, cr{};
    if (!::GetWindowRect(hwnd, &wr) || !::GetClientRect(hwnd, &cr)) return 0;
    int bw = (wr.right - wr.left) - (cr.right - cr.left);
    int bh = (wr.bottom - wr.top) - (cr.bottom - cr.top);
    return SetWindowPos(hwnd, nullptr, 0, 0, width + bw, height + bh, SWP_NOMOVE | SWP_NOZORDER) ? 1 : 0;
}

std::int32_t MachineVision::SetWindowText(std::int32_t hwnd_val, std::string_view text) {
    return ::SetWindowTextW(hwnd_from_i32(hwnd_val), str_to_wide(text).c_str()) ? 1 : 0;
}

std::int32_t MachineVision::SetWindowTransparent(std::int32_t hwnd_val, std::int32_t v) {
    HWND h = hwnd_from_i32(hwnd_val);
    if (!IsWindow(h)) return 0;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    SetWindowLongPtrW(h, GWL_EXSTYLE, ex | WS_EX_LAYERED);
    return SetLayeredWindowAttributes(h, 0, static_cast<BYTE>(std::clamp(v, 0, 255)), LWA_ALPHA) ? 1 : 0;
}

std::int32_t MachineVision::MoveWindow(std::int32_t hwnd_val, std::int32_t x, std::int32_t y) {
    return SetWindowPos(hwnd_from_i32(hwnd_val), nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER) ? 1 : 0;
}

std::int32_t MachineVision::ClientToScreen(std::int32_t hwnd_val, std::int32_t& x, std::int32_t& y) {
    POINT pt{x, y};
    if (!::ClientToScreen(hwnd_from_i32(hwnd_val), &pt)) return 0;
    x = pt.x; y = pt.y;
    return 1;
}

std::int32_t MachineVision::ScreenToClient(std::int32_t hwnd_val, std::int32_t& x, std::int32_t& y) {
    POINT pt{x, y};
    if (!::ScreenToClient(hwnd_from_i32(hwnd_val), &pt)) return 0;
    x = pt.x; y = pt.y;
    return 1;
}

std::int32_t MachineVision::ShowTaskBarIcon(std::int32_t hwnd_val, std::int32_t is_show) {
    HWND h = hwnd_from_i32(hwnd_val);
    if (!IsWindow(h)) return 0;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (is_show) ex = (ex | WS_EX_APPWINDOW) & ~WS_EX_TOOLWINDOW;
    else ex = (ex | WS_EX_TOOLWINDOW) & ~WS_EX_APPWINDOW;
    SetWindowLongPtrW(h, GWL_EXSTYLE, ex);
    return 1;
}

std::int32_t MachineVision::ShowScrMsg(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view msg, std::string_view color) {
    HDC dc = GetDC(nullptr);
    if (!dc) return 0;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, parse_rgb_hex(color));
    RECT rc{x1, y1, x2, y2};
    std::wstring wt = str_to_wide(msg);
    DrawTextW(dc, wt.c_str(), static_cast<int>(wt.size()), &rc, DT_LEFT | DT_WORDBREAK);
    ReleaseDC(nullptr, dc);
    return 1;
}

// ---- Foobar Overlay Windows ----
static std::int32_t create_foobar_impl(std::unordered_map<HWND, std::unique_ptr<FoobarWindow>>& map,
                                       std::int32_t parent_val, int x, int y, int w, int h, HRGN rgn) {
    if (w <= 0 || h <= 0) { if (rgn) DeleteObject(rgn); return 0; }
    ensure_foobar_class();
    HWND parent = hwnd_from_i32(parent_val);
    int sx = x, sy = y;
    if (parent && IsWindow(parent)) {
        POINT pt{x, y}; ::ClientToScreen(parent, &pt); sx = pt.x; sy = pt.y;
    }
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
                                kFoobarClass, L"", WS_POPUP, sx, sy, w, h,
                                (parent && IsWindow(parent)) ? parent : nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) { if (rgn) DeleteObject(rgn); return 0; }

    auto fb = std::make_unique<FoobarWindow>();
    fb->hwnd = hwnd; fb->width = w; fb->height = h;
    fb->text_rect = {0, 0, w, h};
    HDC scr = GetDC(nullptr);
    fb->mem_dc = CreateCompatibleDC(scr);
    fb->bmp = CreateCompatibleBitmap(scr, w, h);
    SelectObject(fb->mem_dc, fb->bmp);
    ReleaseDC(nullptr, scr);

    RECT rc{0, 0, w, h};
    FillRect(fb->mem_dc, &rc, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(fb.get()));
    SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    if (rgn) SetWindowRgn(hwnd, rgn, TRUE);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);

    map[hwnd] = std::move(fb);
    return hwnd_to_i32(hwnd);
}

std::int32_t MachineVision::CreateFoobarRect(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h) {
    return create_foobar_impl(foobars_, hwnd, x, y, w, h, nullptr);
}
std::int32_t MachineVision::CreateFoobarRoundRect(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h, std::int32_t rw, std::int32_t rh) {
    return create_foobar_impl(foobars_, hwnd, x, y, w, h, CreateRoundRectRgn(0, 0, w, h, rw, rh));
}
std::int32_t MachineVision::CreateFoobarEllipse(std::int32_t hwnd, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h) {
    return create_foobar_impl(foobars_, hwnd, x, y, w, h, CreateEllipticRgn(0, 0, w, h));
}
std::int32_t MachineVision::CreateFoobarCustom(std::int32_t hwnd, std::int32_t x, std::int32_t y,
                                               std::string_view pic, std::string_view trans_color, double sim) {
    ImageBGRA img;
    if (!LoadPictureCached(pic, false, img) || img.empty()) return 0;
    std::int32_t fb_hwnd = CreateFoobarRect(hwnd, x, y, img.width, img.height);
    if (!fb_hwnd) return 0;
    FoobarDrawPic(fb_hwnd, 0, 0, pic, trans_color);
    if (!trans_color.empty()) FoobarSetTrans(fb_hwnd, 1, trans_color, sim);
    FoobarUpdate(fb_hwnd);
    return fb_hwnd;
}

std::int32_t MachineVision::FoobarClose(std::int32_t hwnd_val) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    foobars_.erase(it);
    return 1;
}

std::int32_t MachineVision::FoobarDrawText(std::int32_t hwnd_val, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h,
                                           std::string_view text, std::string_view color, std::int32_t align) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    auto& fb = *it->second;
    SetBkMode(fb.mem_dc, TRANSPARENT);
    SetTextColor(fb.mem_dc, parse_rgb_hex(color));
    HGDIOBJ old = fb.font ? SelectObject(fb.mem_dc, fb.font) : nullptr;
    RECT rc{x, y, x + w, y + h};
    UINT fmt = DT_WORDBREAK | ((align == 1) ? DT_CENTER : (align == 2 ? DT_RIGHT : DT_LEFT));
    std::wstring wt = str_to_wide(text);
    DrawTextW(fb.mem_dc, wt.c_str(), static_cast<int>(wt.size()), &rc, fmt);
    if (old) SelectObject(fb.mem_dc, old);
    return 1;
}

std::int32_t MachineVision::FoobarDrawPic(std::int32_t hwnd_val, std::int32_t x, std::int32_t y,
                                          std::string_view pic, std::string_view /*trans_color*/) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    ImageBGRA img;
    if (!LoadPictureCached(pic, false, img) || img.empty()) return 0;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = img.width;
    bmi.bmiHeader.biHeight = -img.height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    StretchDIBits(it->second->mem_dc, x, y, img.width, img.height, 0, 0, img.width, img.height,
                  img.data.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
    return 1;
}

std::int32_t MachineVision::FoobarDrawLine(std::int32_t hwnd_val, std::int32_t x1, std::int32_t y1,
                                           std::int32_t x2, std::int32_t y2, std::string_view color,
                                           std::int32_t style, std::int32_t width) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    HPEN pen = CreatePen(style == 0 ? PS_DASH : PS_SOLID, std::max(1, width), parse_rgb_hex(color));
    HGDIOBJ old = SelectObject(it->second->mem_dc, pen);
    ::MoveToEx(it->second->mem_dc, x1, y1, nullptr);
    LineTo(it->second->mem_dc, x2, y2);
    SelectObject(it->second->mem_dc, old);
    DeleteObject(pen);
    return 1;
}

std::int32_t MachineVision::FoobarFillRect(std::int32_t hwnd_val, std::int32_t x1, std::int32_t y1,
                                           std::int32_t x2, std::int32_t y2, std::string_view color) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    HBRUSH br = CreateSolidBrush(parse_rgb_hex(color));
    RECT rc{x1, y1, x2, y2};
    FillRect(it->second->mem_dc, &rc, br);
    DeleteObject(br);
    return 1;
}

std::int32_t MachineVision::FoobarTextRect(std::int32_t hwnd_val, std::int32_t x, std::int32_t y, std::int32_t w, std::int32_t h) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    it->second->text_rect = {x, y, x + w, y + h};
    return 1;
}

std::int32_t MachineVision::FoobarPrintText(std::int32_t hwnd_val, std::string_view text, std::string_view color) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    auto& fb = *it->second;
    fb.text_lines.push_back({std::string(text), parse_rgb_hex(color)});
    if (fb.text_lines.size() > 200) fb.text_lines.erase(fb.text_lines.begin());
    if (fb.save_enabled && !fb.save_file.empty()) {
        HANDLE hf = CreateFileW(fb.save_file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ,
                                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            std::string line = fb.save_header + std::string(text) + "\r\n";
            DWORD wr = 0;
            ::WriteFile(hf, line.data(), static_cast<DWORD>(line.size()), &wr, nullptr);
            CloseHandle(hf);
        }
    }
    render_foobar_text_lines(fb);
    return FoobarUpdate(hwnd_val);
}

std::int32_t MachineVision::FoobarClearText(std::int32_t hwnd_val) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    it->second->text_lines.clear();
    RECT rc{0, 0, it->second->width, it->second->height};
    FillRect(it->second->mem_dc, &rc, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    return 1;
}

std::int32_t MachineVision::FoobarTextLineGap(std::int32_t hwnd_val, std::int32_t gap) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    it->second->text_line_gap = std::max(0, gap);
    return 1;
}

std::int32_t MachineVision::FoobarTextPrintDir(std::int32_t hwnd_val, std::int32_t dir) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    it->second->text_print_dir = (dir != 0) ? 1 : 0;
    return 1;
}

std::int32_t MachineVision::FoobarSetFont(std::int32_t hwnd_val, std::string_view font_name, std::int32_t size, std::int32_t flag) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    if (it->second->font) DeleteObject(it->second->font);
    LOGFONTW lf{};
    lf.lfHeight = -size;
    lf.lfWeight = (flag & 1) ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = (flag & 2) ? TRUE : FALSE;
    lf.lfUnderline = (flag & 4) ? TRUE : FALSE;
    lf.lfCharSet = DEFAULT_CHARSET;
    std::wstring fn = str_to_wide(font_name);
    wcsncpy_s(lf.lfFaceName, fn.c_str(), LF_FACESIZE - 1);
    it->second->font = CreateFontIndirectW(&lf);
    return it->second->font ? 1 : 0;
}

std::int32_t MachineVision::FoobarSetTrans(std::int32_t hwnd_val, std::int32_t trans, std::string_view color, double /*sim*/) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    if (trans) SetLayeredWindowAttributes(it->first, parse_rgb_hex(color), 255, LWA_COLORKEY);
    else SetLayeredWindowAttributes(it->first, 0, 255, LWA_ALPHA);
    return 1;
}

std::int32_t MachineVision::FoobarSetSave(std::int32_t hwnd_val, std::string_view file, std::int32_t en, std::string_view header) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    it->second->save_file = ResolvePath(file);
    it->second->save_enabled = (en != 0);
    it->second->save_header.assign(header);
    return 1;
}

std::int32_t MachineVision::FoobarStartGif(std::int32_t hwnd_val, std::int32_t x, std::int32_t y,
                                           std::string_view pic_name, std::int32_t /*repeat_limit*/, std::int32_t /*delay*/) {
    return FoobarDrawPic(hwnd_val, x, y, pic_name, "");
}

std::int32_t MachineVision::FoobarStopGif(std::int32_t hwnd_val, std::int32_t /*x*/, std::int32_t /*y*/, std::string_view /*pic_name*/) {
    return foobars_.count(hwnd_from_i32(hwnd_val)) ? 1 : 0;
}

std::int32_t MachineVision::FoobarUpdate(std::int32_t hwnd_val) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    InvalidateRect(it->first, nullptr, FALSE);
    UpdateWindow(it->first);
    return 1;
}

std::int32_t MachineVision::FoobarLock(std::int32_t hwnd_val) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    it->second->locked = true;
    return 1;
}

std::int32_t MachineVision::FoobarUnlock(std::int32_t hwnd_val) {
    auto it = foobars_.find(hwnd_from_i32(hwnd_val));
    if (it == foobars_.end()) return 0;
    it->second->locked = false;
    return 1;
}

} // namespace mv
