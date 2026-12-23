#include "../library.hpp"

#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 78「取鼠标所在窗口句柄」

namespace {

#if defined(__linux__)
struct XDisplay;
using XWindow = unsigned long;
using XErrorHandlerFn = int (*)(XDisplay*, void*);

int ignore_x_error(XDisplay*, void*) noexcept {
    return 0;
}

struct X11HwndPointApi {
    void* lib = nullptr;
    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*default_screen)(XDisplay*) = nullptr;
    XWindow (*root_window)(XDisplay*, int) = nullptr;
    int (*query_pointer)(XDisplay*, XWindow, XWindow*, XWindow*, int*, int*, int*, int*, unsigned int*) = nullptr;
    int (*sync)(XDisplay*, int) = nullptr;
    XErrorHandlerFn (*set_error_handler)(XErrorHandlerFn) = nullptr;

    X11HwndPointApi() noexcept {
        lib = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!lib) {
            lib = ::dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (!lib) {
            return;
        }
        open_display = reinterpret_cast<decltype(open_display)>(::dlsym(lib, "XOpenDisplay"));
        close_display = reinterpret_cast<decltype(close_display)>(::dlsym(lib, "XCloseDisplay"));
        default_screen = reinterpret_cast<decltype(default_screen)>(::dlsym(lib, "XDefaultScreen"));
        root_window = reinterpret_cast<decltype(root_window)>(::dlsym(lib, "XRootWindow"));
        query_pointer = reinterpret_cast<decltype(query_pointer)>(::dlsym(lib, "XQueryPointer"));
        sync = reinterpret_cast<decltype(sync)>(::dlsym(lib, "XSync"));
        set_error_handler = reinterpret_cast<decltype(set_error_handler)>(::dlsym(lib, "XSetErrorHandler"));
    }

    bool ready() const noexcept {
        return open_display && close_display && default_screen && root_window && query_pointer;
    }
};
#endif

std::int32_t fnGetHwndFromPoint() {
#if defined(_WIN32)
    POINT pt{};
    if (!::GetCursorPos(&pt)) {
        return 0;
    }
    HWND hwnd = ::WindowFromPoint(pt);
    return static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(hwnd));

#elif defined(__linux__)
    static const X11HwndPointApi x11;
    if (!x11.ready()) {
        return 0;
    }
    XDisplay* dpy = x11.open_display(nullptr);
    if (!dpy) {
        return 0;
    }
    const int screen = x11.default_screen(dpy);
    XWindow cur = x11.root_window(dpy, screen);

    XErrorHandlerFn prevHandler = x11.set_error_handler ? x11.set_error_handler(&ignore_x_error) : nullptr;
    for (int depth = 0; depth < 64; ++depth) {
        XWindow rootRet = 0UL;
        XWindow childRet = 0UL;
        int rx = 0, ry = 0, wx = 0, wy = 0;
        unsigned int mask = 0u;
        if (!x11.query_pointer(dpy, cur, &rootRet, &childRet, &rx, &ry, &wx, &wy, &mask)) {
            break;
        }
        if (childRet == 0UL || childRet == cur) {
            break;
        }
        cur = childRet;
    }
    if (x11.sync) {
        x11.sync(dpy, 0);
    }
    if (x11.set_error_handler) {
        x11.set_error_handler(prevHandler);
    }
    x11.close_display(dpy);
    return static_cast<std::int32_t>(cur);

#else
    return 0;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 78, eapi_fnGetHwndFromPoint, fnGetHwndFromPoint,
    (edk::command_desc{"取鼠标所在窗口句柄", "GetHwndFromPoint",
        "取鼠标所在窗口句柄。", 3, edk::cmd_state_cross()}))
