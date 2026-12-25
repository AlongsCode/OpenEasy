#pragma once
#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <sstream>
#include <string>

namespace ide_placement {
// 全部为屏幕像素，工作区可能有负坐标或任务栏偏移。
inline RECT fit(RECT work, LONG w, LONG h, LONG x, LONG y, bool center) {
    w = std::min(w, work.right - work.left);
    h = std::min(h, work.bottom - work.top);
    x = center ? work.left + (work.right - work.left - w) / 2 : std::clamp(x, work.left, work.right - w);
    y = center ? work.top + (work.bottom - work.top - h) / 2 : std::clamp(y, work.top, work.bottom - h);
    return {x, y, x + w, y + h};
}

struct State {
    RECT normal{}, work{};
    UINT dpi = 96;
    bool maximized = false;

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
        dpi = GetDpiForWindow(hwnd);
        normal = r;
        if (restoring) {
            // 只在最大化转普通时定位一次，不干预后续拖动或 DPI 消息。
            const auto target = fit(work, r.right-r.left, r.bottom-r.top, 0, 0, true);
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
        std::istringstream in(saved);
        const bool valid = (in >> zoom >> left >> top >> x >> y >> w >> h >> oldDpi) &&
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
            const int now = GetDpiForWindow(hwnd);
            w = MulDiv(w, now, oldDpi); h = MulDiv(h, now, oldDpi);
            x = area.left + MulDiv(x, now, oldDpi); y = area.top + MulDiv(y, now, oldDpi);
        } else {
            RECT initial{};
            GetWindowRect(hwnd, &initial);
            w = std::min(initial.right-initial.left, (area.right-area.left)*9/10);
            h = std::min(initial.bottom-initial.top, (area.bottom-area.top)*9/10);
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
        out << maximized << ' ' << work.left << ' ' << work.top << ' '
            << (maximized ? 0 : normal.left-work.left) << ' ' << (maximized ? 0 : normal.top-work.top)
            << ' ' << normal.right-normal.left << ' ' << normal.bottom-normal.top << ' ' << dpi;
        return out.str();
    }
};
} // namespace ide_placement
#endif
