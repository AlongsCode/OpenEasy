#include "../library.hpp"

#include <cstdint>
#include <optional>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 70「屏幕单位转换」

namespace {

#if defined(__linux__)
struct XDisplay;

struct X11DpiApi {
    void* lib = nullptr;
    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*default_screen)(XDisplay*) = nullptr;
    int (*display_width)(XDisplay*, int) = nullptr;
    int (*display_width_mm)(XDisplay*, int) = nullptr;

    X11DpiApi() noexcept {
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
        display_width = reinterpret_cast<decltype(display_width)>(::dlsym(lib, "XDisplayWidth"));
        display_width_mm = reinterpret_cast<decltype(display_width_mm)>(::dlsym(lib, "XDisplayWidthMM"));
    }

    bool ready() const noexcept {
        return open_display && close_display && default_screen && display_width && display_width_mm;
    }
};
#endif

double query_screen_dpi() noexcept {
#if defined(_WIN32)
    if (HDC hdc = ::GetDC(nullptr)) {
        const int px = ::GetDeviceCaps(hdc, LOGPIXELSX);
        ::ReleaseDC(nullptr, hdc);
        if (px > 0) {
            return static_cast<double>(px);
        }
    }
    return 96.0;
#elif defined(__linux__)
    static const X11DpiApi x11;
    if (x11.ready()) {
        if (XDisplay* dpy = x11.open_display(nullptr)) {
            const int screen = x11.default_screen(dpy);
            const int wPx = x11.display_width(dpy, screen);
            const int wMm = x11.display_width_mm(dpy, screen);
            x11.close_display(dpy);
            if (wPx > 0 && wMm > 0) {
                return static_cast<double>(wPx) * 25.4 / static_cast<double>(wMm);
            }
        }
    }
    return 96.0;
#else
    return 96.0;
#endif
}

double fnChangeUnit(
    double 源单位值,
    std::optional<std::int32_t> 源单位,
    std::optional<std::int32_t> 目的单位) {
    const std::int32_t src = 源单位.value_or(0);
    const std::int32_t dst = 目的单位.value_or(2);
    if (src < 0 || src > 3 || dst < 0 || dst > 3) {
        return 0.0;
    }
    if (src == dst) {
        return 源单位值;
    }
    if (src == 2 && dst == 3) {
        return 源单位值 * 0.1;
    }
    if (src == 3 && dst == 2) {
        return 源单位值 * 10.0;
    }

    const double dpi = (src == 0 || dst == 0) ? query_screen_dpi() : 96.0;

    double inches = 0.0;
    switch (src) {
    case 0: inches = 源单位值 / dpi; break;
    case 1: inches = 源单位值; break;
    case 2: inches = 源单位值 / 25.4; break;
    case 3: inches = 源单位值 / 2.54; break;
    default: return 0.0;
    }

    switch (dst) {
    case 0: return inches * dpi;
    case 1: return inches;
    case 2: return inches * 25.4;
    case 3: return inches * 2.54;
    default: return 0.0;
    }
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 70, eapi_fnChangeUnit, fnChangeUnit,
    (edk::command_desc{"屏幕单位转换", "ChangeUnit",
        "", 3, edk::cmd_state_cross()}),
    edk::arg("源单位值", "要转换的源单位值。"),
    edk::arg("源单位", "单位类型，为以下常量值之一：0、#接口常量.像素；1、#接口常量.英寸；2、#接口常量.毫米；3、#接口常量.厘米。"),
    edk::arg("目的单位", "单位类型，为以下常量值之一：0、#接口常量.像素；1、#接口常量.英寸；2、#接口常量.毫米；3、#接口常量.厘米。"))
