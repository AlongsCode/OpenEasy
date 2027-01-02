#pragma once
#include "library.hpp"
#include <algorithm>
namespace THIRDRT_UNIT_NAMESPACE {
namespace editor_detail {
inline bool try_get_on_screen_rect(HWND w, RECT &out_rc) {
    if (!w || !IsWindow(w) || !IsWindowVisible(w) || IsIconic(w))
        return false;
    if (!GetWindowRect(w, &out_rc) || out_rc.right <= out_rc.left || out_rc.bottom <= out_rc.top)
        return false;
    HMONITOR mon = MonitorFromRect(&out_rc, MONITOR_DEFAULTTONULL);
    if (!mon)
        return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi))
        return false;
    RECT inter{};
    if (!IntersectRect(&inter, &out_rc, &mi.rcWork))
        return false;
    if (!IsZoomed(w) && out_rc.top < mi.rcWork.top)
        return false;
    return (inter.right - inter.left) >= std::min<int>(out_rc.right - out_rc.left, 120) &&
           (inter.bottom - inter.top) >= std::min<int>(out_rc.bottom - out_rc.top, 48);
}
inline bool is_window_on_screen(HWND w) {
    RECT rc{};
    return try_get_on_screen_rect(w, rc);
}
inline HWND resolve_dialog_owner(HWND unit_hwnd) {
    if (unit_hwnd && IsWindow(unit_hwnd)) {
        HWND root = GetAncestor(unit_hwnd, GA_ROOT);
        if (is_window_on_screen(root))
            return root;
    }
    if (auto main_h = reinterpret_cast<HWND>(edk::host::notify(edk::abi::NotifySys::NesGetMainHwnd))) {
        if (is_window_on_screen(main_h))
            return main_h;
    }
    return nullptr;
}
inline void center_dialog_on_screen(HWND dlg, HWND owner) {
    RECT dr{};
    if (!GetWindowRect(dlg, &dr))
        return;
    const int dw = dr.right - dr.left;
    const int dh = dr.bottom - dr.top;
    RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    RECT pr{};
    HMONITOR mon = nullptr;
    const bool has_owner = try_get_on_screen_rect(owner, pr);
    if (has_owner) {
        mon = MonitorFromRect(&pr, MONITOR_DEFAULTTONEAREST);
    } else {
        POINT pt{};
        GetCursorPos(&pt);
        mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    }
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi))
            work = mi.rcWork;
    }
    auto compute_origin = [&](int w, int h) -> POINT {
        int x = has_owner ? (pr.left + ((pr.right - pr.left) - w) / 2)
                          : (work.left + ((work.right - work.left) - w) / 2);
        int y = has_owner ? (pr.top + ((pr.bottom - pr.top) - h) / 2)
                          : (work.top + ((work.bottom - work.top) - h) / 2);
        x = std::clamp(x, static_cast<int>(work.left), std::max<int>(work.left, work.right - w));
        y = std::clamp(y, static_cast<int>(work.top), std::max<int>(work.top, work.bottom - h));
        return POINT{x, y};
    };
    const POINT p1 = compute_origin(dw, dh);
    SetWindowPos(dlg, nullptr, p1.x, p1.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT dr2{};
    if (GetWindowRect(dlg, &dr2)) {
        const int dw2 = dr2.right - dr2.left;
        const int dh2 = dr2.bottom - dr2.top;
        if (dw2 != dw || dh2 != dh) {
            const POINT p2 = compute_origin(dw2, dh2);
            SetWindowPos(dlg, nullptr, p2.x, p2.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
}
struct State {
    const wchar_t *title;
    std::wstring text;
    HWND owner{};
};
constexpr int dialog_resource = 9900, text_control = 9901;
inline INT_PTR CALLBACK dialog(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto state = reinterpret_cast<State *>(GetWindowLongPtrW(hwnd, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        state = reinterpret_cast<State *>(lp);
        SetWindowLongPtrW(hwnd, DWLP_USER, lp);
        SetWindowTextW(hwnd, state->title);
        SetDlgItemTextW(hwnd, text_control, state->text.c_str());
        center_dialog_on_screen(hwnd, state->owner);
        return TRUE;
    }
    if (msg == WM_COMMAND && state) {
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        if (LOWORD(wp) == IDOK) {
            HWND field = GetDlgItem(hwnd, text_control);
            state->text.resize(size_t(GetWindowTextLengthW(field)) + 1);
            state->text.resize(GetWindowTextW(field, state->text.data(), int(state->text.size())));
            EndDialog(hwnd, IDOK);
            return TRUE;
        }
    }
    return FALSE;
}
} // namespace editor_detail
inline std::optional<std::wstring> edit_text(HWND owner, const wchar_t *title, std::wstring data) {
    HMODULE module{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&editor_detail::dialog), &module);
    HWND dlg_owner = editor_detail::resolve_dialog_owner(owner);
    editor_detail::State state{title, std::move(data), dlg_owner};
    if (DialogBoxParamW(module, MAKEINTRESOURCEW(editor_detail::dialog_resource), dlg_owner,
                        editor_detail::dialog, reinterpret_cast<LPARAM>(&state)) != IDOK)
        return {};
    return std::move(state.text);
}
} // namespace THIRDRT_UNIT_NAMESPACE