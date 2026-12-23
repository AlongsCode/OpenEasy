#include "../library.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 76「取窗口标题」

namespace {

#if defined(__linux__)
struct XDisplay;
using XWindow = unsigned long;
using XAtom = unsigned long;
using XErrorHandlerFn = int (*)(XDisplay*, void*);

int ignore_x_error(XDisplay*, void*) noexcept {
    return 0;
}

struct X11WinTextApi {
    void* lib = nullptr;
    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    XAtom (*intern_atom)(XDisplay*, const char*, int) = nullptr;
    int (*get_window_property)(
        XDisplay*, XWindow, XAtom, long, long, int, XAtom,
        XAtom*, int*, unsigned long*, unsigned long*, unsigned char**) = nullptr;
    int (*xfree)(void*) = nullptr;
    int (*sync)(XDisplay*, int) = nullptr;
    XErrorHandlerFn (*set_error_handler)(XErrorHandlerFn) = nullptr;

    X11WinTextApi() noexcept {
        lib = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!lib) {
            lib = ::dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (!lib) {
            return;
        }
        open_display = reinterpret_cast<decltype(open_display)>(::dlsym(lib, "XOpenDisplay"));
        close_display = reinterpret_cast<decltype(close_display)>(::dlsym(lib, "XCloseDisplay"));
        intern_atom = reinterpret_cast<decltype(intern_atom)>(::dlsym(lib, "XInternAtom"));
        get_window_property = reinterpret_cast<decltype(get_window_property)>(::dlsym(lib, "XGetWindowProperty"));
        xfree = reinterpret_cast<decltype(xfree)>(::dlsym(lib, "XFree"));
        sync = reinterpret_cast<decltype(sync)>(::dlsym(lib, "XSync"));
        set_error_handler = reinterpret_cast<decltype(set_error_handler)>(::dlsym(lib, "XSetErrorHandler"));
    }

    bool ready() const noexcept {
        return open_display && close_display && intern_atom && get_window_property && xfree;
    }
};

std::string read_x11_text_prop(const X11WinTextApi& x11, XDisplay* dpy, XWindow win, XAtom propAtom) {
    if (propAtom == 0UL) {
        return {};
    }
    constexpr XAtom kAnyPropertyType = 0UL;
    XAtom actualType = 0UL;
    int actualFormat = 0;
    unsigned long nitems = 0UL;
    unsigned long bytesAfter = 0UL;
    unsigned char* prop = nullptr;

    std::string out;
    const int status = x11.get_window_property(
        dpy, win, propAtom, 0L, 16384L, 0, kAnyPropertyType,
        &actualType, &actualFormat, &nitems, &bytesAfter, &prop);
    if (status == 0 && prop && actualFormat == 8 && nitems > 0UL) {
        std::size_t len = static_cast<std::size_t>(nitems);
        const char* chars = reinterpret_cast<const char*>(prop);
        while (len > 0u && chars[len - 1u] == '\0') {
            --len;
        }
        out.assign(chars, len);
    }
    if (prop) {
        x11.xfree(prop);
    }
    return out;
}
#endif

std::string fnGetWindowText([[maybe_unused]] std::int32_t 窗口句柄) {
    if (窗口句柄 == 0) {
        return {};
    }

#if defined(_WIN32)
    HWND hwnd = reinterpret_cast<HWND>(static_cast<std::intptr_t>(窗口句柄));
    if (!::IsWindow(hwnd)) {
        return {};
    }
    const int len = ::GetWindowTextLengthW(hwnd);
    if (len <= 0) {
        return {};
    }
    std::wstring buf(static_cast<std::size_t>(len) + 1u, L'\0');
    const int got = ::GetWindowTextW(hwnd, buf.data(), len + 1);
    if (got <= 0) {
        return {};
    }
    buf.resize(static_cast<std::size_t>(got));
    return edk::os::from_wide(buf);

#elif defined(__linux__)
    static const X11WinTextApi x11;
    if (!x11.ready()) {
        return {};
    }
    XDisplay* dpy = x11.open_display(nullptr);
    if (!dpy) {
        return {};
    }

    const XWindow win = static_cast<XWindow>(static_cast<std::uint32_t>(窗口句柄));
    XErrorHandlerFn prevHandler = x11.set_error_handler ? x11.set_error_handler(&ignore_x_error) : nullptr;

    const XAtom netWmName = x11.intern_atom(dpy, "_NET_WM_NAME", 1);
    std::string title = read_x11_text_prop(x11, dpy, win, netWmName);
    if (title.empty()) {
        constexpr XAtom kXaWmName = 39UL;
        title = read_x11_text_prop(x11, dpy, win, kXaWmName);
    }

    if (x11.sync) {
        x11.sync(dpy, 0);
    }
    if (x11.set_error_handler) {
        x11.set_error_handler(prevHandler);
    }
    x11.close_display(dpy);
    return title;

#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 76, eapi_fnGetWindowText, fnGetWindowText,
    (edk::command_desc{"取窗口标题", "GetWindowText",
        "取指定窗口的标题。成功返回窗口标题，失败返回空。", 3, edk::cmd_state_cross()}),
    edk::arg("窗口句柄"))
