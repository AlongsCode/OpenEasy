#pragma once
#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <locale>
#include <sstream>
#include <string>

namespace ide_placement {
// 全部为屏幕像素，工作区可能有负坐标或任务栏偏移。
inline RECT fit(RECT work, LONG w, LONG h, LONG x, LONG y, bool center) {
    const LONG workW = std::max<LONG>(1, work.right - work.left);
    const LONG workH = std::max<LONG>(1, work.bottom - work.top);
    const LONG minW = std::min<LONG>(480, workW);
    const LONG minH = std::min<LONG>(360, workH);
    w = std::clamp(w, minW, workW);
    h = std::clamp(h, minH, workH);
    x = center ? work.left + (workW - w) / 2 : std::clamp(x, work.left, work.right - w);
    y = center ? work.top + (workH - h) / 2 : std::clamp(y, work.top, work.bottom - h);
    return {x, y, x + w, y + h};
}

struct State {
    RECT normal{}, work{};
    UINT dpi = 96;
    bool maximized = false;

    static UINT window_dpi(HWND hwnd) {
        const UINT d = GetDpiForWindow(hwnd);
        return d > 0 ? d : 96u;
    }

    static void move(HWND hwnd, RECT r) {
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOACTIVATE | SWP_NOZORDER);
    }

    void update(HWND hwnd) {
        if (IsIconic(hwnd)) return; // 保留最小化前的状态
        MONITORINFO mi{sizeof(mi)};
        RECT r{};
        if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi) ||
            !GetWindowRect(hwnd, &r) || IsRectEmpty(&r)) return;
        work = mi.rcWork;
        const bool restoring = maximized && !IsZoomed(hwnd);
        maximized = IsZoomed(hwnd) != FALSE;
        if (maximized) return;
        dpi = window_dpi(hwnd);
        normal = r;
        // 仅在点击还原按钮/双击标题栏还原时居中一次；若正按住左键拖拽标题栏（Aero 拖离最大化），绝不抢回居中。
        if (restoring && (GetKeyState(VK_LBUTTON) & 0x8000) == 0) {
            const auto target = fit(work, r.right - r.left, r.bottom - r.top, 0, 0, true);
            if (!EqualRect(&target, &r)) move(hwnd, target);
        }
    }

    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ctx) {
        if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, proc, id);
        const auto result = DefSubclassProc(hwnd, msg, wp, lp);
        if (msg == WM_WINDOWPOSCHANGED && IsWindow(hwnd)) reinterpret_cast<State*>(ctx)->update(hwnd);
        return result;
    }

    bool prepare(HWND hwnd, const std::string& saved) {
        int zoom = 1, oldDpi = 96;
        LONG x{}, y{}, w{}, h{}, left{}, top{};
        std::string extra;
        std::istringstream in(saved);
        in.imbue(std::locale::classic());
        const bool valid = (in >> zoom >> left >> top >> x >> y >> w >> h >> oldDpi) && !(in >> extra) &&
            (zoom == 0 || zoom == 1) && oldDpi >= 48 && oldDpi <= 960 &&
            w > 0 && h > 0 && w <= 65536 && h <= 65536 &&
            x >= -65536 && x <= 65536 && y >= -65536 && y <= 65536;
        MONITORINFO mi{sizeof(mi)};
        auto mon = valid ? MonitorFromPoint({left, top}, MONITOR_DEFAULTTONULL) : nullptr;
        const bool missing = !mon;
        if (!mon) mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(mon, &mi)) return true;
        const RECT area = mi.rcWork;
        // 先把隐藏的窗口移到目标屏，再取该窗口实际 DPI，避免跨屏时重复缩放。
        if (MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) != mon)
            move(hwnd, fit(area, 640, 480, 0, 0, true));
        if (valid) {
            const int now = static_cast<int>(window_dpi(hwnd));
            w = MulDiv(w, now, oldDpi); h = MulDiv(h, now, oldDpi);
            x = area.left + MulDiv(x, now, oldDpi); y = area.top + MulDiv(y, now, oldDpi);
        } else {
            RECT initial{};
            GetWindowRect(hwnd, &initial);
            const LONG initW = (initial.right > initial.left) ? (initial.right - initial.left) : 1280;
            const LONG initH = (initial.bottom > initial.top) ? (initial.bottom - initial.top) : 800;
            w = std::min(initW, (area.right - area.left) * 9 / 10);
            h = std::min(initH, (area.bottom - area.top) * 9 / 10);
        }
        move(hwnd, fit(area, w, h, x, y, missing || zoom));
        update(hwnd);
        SetWindowSubclass(hwnd, proc, 2, reinterpret_cast<DWORD_PTR>(this));
        return !valid || zoom;
    }

    std::string capture(HWND hwnd) {
        if (IsWindow(hwnd)) update(hwnd);
        if (IsRectEmpty(&normal) || !dpi) return {};
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << maximized << ' ' << work.left << ' ' << work.top << ' '
            << (maximized ? 0 : normal.left - work.left) << ' ' << (maximized ? 0 : normal.top - work.top)
            << ' ' << normal.right - normal.left << ' ' << normal.bottom - normal.top << ' ' << dpi;
        return out.str();
    }
};
} // namespace ide_placement
#endif
