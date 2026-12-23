#include "../library.hpp"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 77「取窗口类名」

namespace {

#if defined(__linux__)
struct XDisplay;
using XWindow = unsigned long;
using XAtom = unsigned long;
using XErrorHandlerFn = int (*)(XDisplay*, void*);

int ignore_x_error(XDisplay*, void*) noexcept {
    return 0;
}

struct X11ClassNameApi {
    void* lib = nullptr;
    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*get_window_property)(
        XDisplay*, XWindow, XAtom, long, long, int, XAtom,
        XAtom*, int*, unsigned long*, unsigned long*, unsigned char**) = nullptr;
    int (*xfree)(void*) = nullptr;
    int (*sync)(XDisplay*, int) = nullptr;
    XErrorHandlerFn (*set_error_handler)(XErrorHandlerFn) = nullptr;

    X11ClassNameApi() noexcept {
        lib = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!lib) {
            lib = ::dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (!lib) {
            return;
        }
        open_display = reinterpret_cast<decltype(open_display)>(::dlsym(lib, "XOpenDisplay"));
        close_display = reinterpret_cast<decltype(close_display)>(::dlsym(lib, "XCloseDisplay"));
        get_window_property = reinterpret_cast<decltype(get_window_property)>(::dlsym(lib, "XGetWindowProperty"));
        xfree = reinterpret_cast<decltype(xfree)>(::dlsym(lib, "XFree"));
        sync = reinterpret_cast<decltype(sync)>(::dlsym(lib, "XSync"));
        set_error_handler = reinterpret_cast<decltype(set_error_handler)>(::dlsym(lib, "XSetErrorHandler"));
    }

    bool ready() const noexcept {
        return open_display && close_display && get_window_property && xfree;
    }
};
#endif

std::string fnGetClassName([[maybe_unused]] std::int32_t 窗口句柄) {
    if (窗口句柄 == 0) {
        return {};
    }

#if defined(_WIN32)
    HWND hwnd = reinterpret_cast<HWND>(static_cast<std::intptr_t>(窗口句柄));
    if (!::IsWindow(hwnd)) {
        return {};
    }
    wchar_t buf[512]{};
    const int got = ::GetClassNameW(hwnd, buf, static_cast<int>(std::size(buf)));
    if (got <= 0) {
        return {};
    }
    return edk::os::from_wide(std::wstring_view(buf, static_cast<std::size_t>(got)));

#elif defined(__linux__)
    static const X11ClassNameApi x11;
    if (!x11.ready()) {
        return {};
    }
    XDisplay* dpy = x11.open_display(nullptr);
    if (!dpy) {
        return {};
    }

    constexpr XAtom kXaWmClass = 67UL;
    constexpr XAtom kAnyPropertyType = 0UL;
    const XWindow win = static_cast<XWindow>(static_cast<std::uint32_t>(窗口句柄));

    XErrorHandlerFn prevHandler = x11.set_error_handler ? x11.set_error_handler(&ignore_x_error) : nullptr;

    XAtom actualType = 0UL;
    int actualFormat = 0;
    unsigned long nitems = 0UL;
    unsigned long bytesAfter = 0UL;
    unsigned char* prop = nullptr;

    std::string className;
    const int status = x11.get_window_property(
        dpy, win, kXaWmClass, 0L, 4096L, 0, kAnyPropertyType,
        &actualType, &actualFormat, &nitems, &bytesAfter, &prop);
    if (status == 0 && prop && actualFormat == 8 && nitems > 0UL) {
        // WM_CLASS stores "<res_name>\0<res_class>\0". Prefer res_class, fallback to res_name.
        const std::string_view raw(reinterpret_cast<const char*>(prop), static_cast<std::size_t>(nitems));
        const std::size_t firstNul = raw.find('\0');
        if (firstNul != std::string_view::npos && firstNul + 1u < raw.size()) {
            std::string_view second = raw.substr(firstNul + 1u);
            const std::size_t secondNul = second.find('\0');
            if (secondNul != std::string_view::npos) {
                second = second.substr(0u, secondNul);
            }
            if (!second.empty()) {
                className.assign(second);
            }
        }
        if (className.empty()) {
            const std::string_view first =
                (firstNul != std::string_view::npos) ? raw.substr(0u, firstNul) : raw;
            className.assign(first);
        }
    }
    if (prop) {
        x11.xfree(prop);
    }

    if (x11.sync) {
        x11.sync(dpy, 0);
    }
    if (x11.set_error_handler) {
        x11.set_error_handler(prevHandler);
    }
    x11.close_display(dpy);
    return className;

#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 77, eapi_fnGetClassName, fnGetClassName,
    (edk::command_desc{"取窗口类名", "GetClassName",
        "取指定窗口的类名。成功返回窗口类名，失败返回空。", 3, edk::cmd_state_cross()}),
    edk::arg("窗口句柄"))
