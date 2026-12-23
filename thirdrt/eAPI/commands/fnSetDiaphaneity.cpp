#include "../library.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 66「设置窗口透明度」

namespace {

#if defined(__linux__)
struct XDisplay;
using XWindow = unsigned long;
using XAtom = unsigned long;
using XErrorHandlerFn = int (*)(XDisplay*, void*);

int ignore_x_error(XDisplay*, void*) noexcept {
    return 0;
}

struct X11OpacityApi {
    void* lib = nullptr;
    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    XAtom (*intern_atom)(XDisplay*, const char*, int) = nullptr;
    int (*change_property)(XDisplay*, XWindow, XAtom, XAtom, int, int, const unsigned char*, int) = nullptr;
    int (*sync)(XDisplay*, int) = nullptr;
    XErrorHandlerFn (*set_error_handler)(XErrorHandlerFn) = nullptr;

    X11OpacityApi() noexcept {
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
        change_property = reinterpret_cast<decltype(change_property)>(::dlsym(lib, "XChangeProperty"));
        sync = reinterpret_cast<decltype(sync)>(::dlsym(lib, "XSync"));
        set_error_handler = reinterpret_cast<decltype(set_error_handler)>(::dlsym(lib, "XSetErrorHandler"));
    }

    bool ready() const noexcept {
        return open_display && close_display && intern_atom && change_property && sync;
    }
};
#endif

void fnSetDiaphaneity([[maybe_unused]] std::int32_t 窗口句柄,
                      [[maybe_unused]] std::optional<std::int32_t> 透明度) {
    if (窗口句柄 == 0) {
        return;
    }
    const std::int32_t alpha = std::clamp(透明度.value_or(255), 0, 255);

#if defined(_WIN32)
    HWND hwnd = reinterpret_cast<HWND>(static_cast<std::intptr_t>(窗口句柄));
    if (!::IsWindow(hwnd)) {
        return;
    }
    const LONG_PTR exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle | WS_EX_LAYERED);
    ::SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(alpha), LWA_ALPHA);

#elif defined(__linux__)
    static const X11OpacityApi x11;
    if (!x11.ready()) {
        return;
    }
    XDisplay* dpy = x11.open_display(nullptr);
    if (!dpy) {
        return;
    }
    const XAtom opacityAtom = x11.intern_atom(dpy, "_NET_WM_WINDOW_OPACITY", 0);
    if (opacityAtom != 0UL) {
        constexpr XAtom kXaCardinal = 6UL;
        constexpr int kPropModeReplace = 0;
        const std::uint32_t card = (alpha == 255)
            ? 0xFFFFFFFFu
            : static_cast<std::uint32_t>((static_cast<std::uint64_t>(alpha) * 0xFFFFFFFFull + 127ull) / 255ull);
        // X11 format == 32 requires unsigned long storage on LP64.
        const unsigned long propVal = static_cast<unsigned long>(card);
        const XWindow win = static_cast<XWindow>(static_cast<std::uint32_t>(窗口句柄));

        XErrorHandlerFn prevHandler = x11.set_error_handler ? x11.set_error_handler(&ignore_x_error) : nullptr;
        x11.change_property(dpy, win, opacityAtom, kXaCardinal, 32, kPropModeReplace,
            reinterpret_cast<const unsigned char*>(&propVal), 1);
        x11.sync(dpy, 0);
        if (x11.set_error_handler) {
            x11.set_error_handler(prevHandler);
        }
    }
    x11.close_display(dpy);
#else
    (void)alpha;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 66, eapi_fnSetDiaphaneity, fnSetDiaphaneity,
    (edk::command_desc{"设置窗口透明度", "SetDiaphaneity",
        "该命令在Windows 95/98下无效。", 3, edk::cmd_state_cross()}),
    edk::arg("窗口句柄", "要设置透明度的窗口句柄。"),
    edk::arg("透明度", "为0-255之间的整数。0 - 整个窗口透明, 255 - 完全不透明"))
