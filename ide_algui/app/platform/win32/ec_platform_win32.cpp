#include "../ec_platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string>

// 只查询格式，避免工具栏刷新时打开剪贴板或触发大块文本的延迟渲染。
extern "C" int32_t ec_clipboard_has_text(void) {
    return IsClipboardFormatAvailable(CF_UNICODETEXT) || IsClipboardFormatAvailable(CF_TEXT);
}

namespace {

std::wstring utf8_to_wide(const char* utf8, size_t len) {
    if (!utf8 || len == 0) return {};
    const int need = ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(len), nullptr, 0);
    if (need <= 0) return {};
    std::wstring w(static_cast<size_t>(need), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(len), w.data(), need);
    return w;
}

} // namespace

/* ---- 原生窗体设计宿主 ------------------------------------------------------ */
struct ec_design_form {
    HWND     hwnd = nullptr;
    uint32_t bg_rgb = 0xF0F0F0u;
    int32_t  show_grid = 1;
};

namespace {

LRESULT CALLBACK ec_design_form_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* form = reinterpret_cast<ec_design_form*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(hwnd, &ps);
        RECT rc{};
        ::GetClientRect(hwnd, &rc);
        const uint32_t rgb = form ? form->bg_rgb : 0xF0F0F0u;
        HBRUSH bg = ::CreateSolidBrush(RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
        ::FillRect(hdc, &rc, bg);
        ::DeleteObject(bg);
        if (!form || form->show_grid) {
            for (int y = 8; y < rc.bottom - 4; y += 8) {
                for (int x = 8; x < rc.right - 4; x += 8) {
                    ::SetPixel(hdc, x, y, RGB(90, 96, 112));
                }
            }
        }
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_NCHITTEST) return HTCLIENT;
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

extern "C" ec_design_form* ec_design_form_create(alg_native_handle host_handle,
                                                 const ec_design_form_desc* desc) {
    if (host_handle.kind != ALG_NATIVE_WIN32 || host_handle.handle == 0 || !desc) return nullptr;
    HINSTANCE inst = ::GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &ec_design_form_wndproc;
    wc.hInstance = inst;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"AlGUI.EasyCoreDesignForm";
    ::RegisterClassExW(&wc);

    auto* form = new ec_design_form{};
    form->bg_rgb = desc->bg_rgb;
    form->show_grid = desc->show_grid;
    const std::wstring title = desc->title_utf8
        ? utf8_to_wide(desc->title_utf8, std::strlen(desc->title_utf8))
        : L"_启动窗口";
    form->hwnd = ::CreateWindowExW(
        0, L"AlGUI.EasyCoreDesignForm", title.c_str(),
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN |
            WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
        0, 0, std::max(1, desc->width), std::max(1, desc->height),
        reinterpret_cast<HWND>(host_handle.handle), nullptr, inst, form);
    if (!form->hwnd) {
        delete form;
        return nullptr;
    }
    ::SendMessageW(form->hwnd, WM_NCACTIVATE, TRUE, 0);
    return form;
}

extern "C" void ec_design_form_sync(ec_design_form* form, alg_native_handle host_handle,
                                    const ec_design_form_desc* desc) {
    if (!form || !form->hwnd || !::IsWindow(form->hwnd) || !desc) return;
    form->bg_rgb = desc->bg_rgb;
    form->show_grid = desc->show_grid;
    RECT rc{0, 0, desc->width, desc->height};
    if (host_handle.kind == ALG_NATIVE_WIN32 && host_handle.handle != 0) {
        ::GetClientRect(reinterpret_cast<HWND>(host_handle.handle), &rc);
    }
    const int pw = std::max<int>(1, static_cast<int>(rc.right - rc.left));
    const int ph = std::max<int>(1, static_cast<int>(rc.bottom - rc.top));
    ::MoveWindow(form->hwnd, 0, 0, pw, ph, TRUE);
    if (desc->title_utf8) {
        const std::wstring title = utf8_to_wide(desc->title_utf8, std::strlen(desc->title_utf8));
        ::SetWindowTextW(form->hwnd, title.c_str());
    }
    ::InvalidateRect(form->hwnd, nullptr, TRUE);
}

extern "C" void ec_design_form_destroy(ec_design_form* form) {
    if (!form) return;
    if (form->hwnd && ::IsWindow(form->hwnd)) {
        ::DestroyWindow(form->hwnd);
    }
    delete form;
}
