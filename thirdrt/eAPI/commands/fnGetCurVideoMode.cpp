#include "../library.hpp"

#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 68「取当前显示模式」

namespace {

#if defined(__linux__)
struct XDisplay;
struct XRRScreenConfiguration;
using XWindow = unsigned long;
using XRotation = unsigned short;
using XSizeID = unsigned short;

struct XRRScreenSize {
    int width;
    int height;
    int mwidth;
    int mheight;
};

struct X11CurVideoApi {
    void* libX11 = nullptr;
    void* libXrandr = nullptr;

    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*default_screen)(XDisplay*) = nullptr;
    XWindow (*root_window)(XDisplay*, int) = nullptr;
    int (*display_width)(XDisplay*, int) = nullptr;
    int (*display_height)(XDisplay*, int) = nullptr;
    int (*default_depth)(XDisplay*, int) = nullptr;

    XRRScreenConfiguration* (*get_screen_info)(XDisplay*, XWindow) = nullptr;
    void (*free_screen_config_info)(XRRScreenConfiguration*) = nullptr;
    XRRScreenSize* (*config_sizes)(XRRScreenConfiguration*, int*) = nullptr;
    XSizeID (*config_current_configuration)(XRRScreenConfiguration*, XRotation*) = nullptr;
    short (*config_current_rate)(XRRScreenConfiguration*) = nullptr;

    X11CurVideoApi() noexcept {
        libX11 = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!libX11) {
            libX11 = ::dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (libX11) {
            open_display = reinterpret_cast<decltype(open_display)>(::dlsym(libX11, "XOpenDisplay"));
            close_display = reinterpret_cast<decltype(close_display)>(::dlsym(libX11, "XCloseDisplay"));
            default_screen = reinterpret_cast<decltype(default_screen)>(::dlsym(libX11, "XDefaultScreen"));
            root_window = reinterpret_cast<decltype(root_window)>(::dlsym(libX11, "XRootWindow"));
            display_width = reinterpret_cast<decltype(display_width)>(::dlsym(libX11, "XDisplayWidth"));
            display_height = reinterpret_cast<decltype(display_height)>(::dlsym(libX11, "XDisplayHeight"));
            default_depth = reinterpret_cast<decltype(default_depth)>(::dlsym(libX11, "XDefaultDepth"));
        }

        libXrandr = ::dlopen("libXrandr.so.2", RTLD_LAZY | RTLD_LOCAL);
        if (!libXrandr) {
            libXrandr = ::dlopen("libXrandr.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (libXrandr) {
            get_screen_info = reinterpret_cast<decltype(get_screen_info)>(::dlsym(libXrandr, "XRRGetScreenInfo"));
            free_screen_config_info = reinterpret_cast<decltype(free_screen_config_info)>(::dlsym(libXrandr, "XRRFreeScreenConfigInfo"));
            config_sizes = reinterpret_cast<decltype(config_sizes)>(::dlsym(libXrandr, "XRRConfigSizes"));
            config_current_configuration = reinterpret_cast<decltype(config_current_configuration)>(::dlsym(libXrandr, "XRRConfigCurrentConfiguration"));
            config_current_rate = reinterpret_cast<decltype(config_current_rate)>(::dlsym(libXrandr, "XRRConfigCurrentRate"));
        }
    }

    bool x11_ready() const noexcept {
        return open_display && close_display && default_screen && root_window &&
               display_width && display_height && default_depth;
    }
};
#endif

// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    if (!result) {
        return;
    }
    *result = {};

    eapi::DisplayInfo info{};

#if defined(_WIN32)
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (::EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {
        info.Width = static_cast<std::int32_t>(dm.dmPelsWidth);
        info.Height = static_cast<std::int32_t>(dm.dmPelsHeight);
        info.Bit = static_cast<std::int32_t>(dm.dmBitsPerPel);
        info.Frequency = static_cast<std::int32_t>(dm.dmDisplayFrequency);
    } else if (HDC hdc = ::GetDC(nullptr)) {
        info.Width = ::GetDeviceCaps(hdc, HORZRES);
        info.Height = ::GetDeviceCaps(hdc, VERTRES);
        info.Bit = ::GetDeviceCaps(hdc, BITSPIXEL);
        info.Frequency = ::GetDeviceCaps(hdc, VREFRESH);
        ::ReleaseDC(nullptr, hdc);
    }

#elif defined(__linux__)
    static const X11CurVideoApi api;
    if (api.x11_ready()) {
        if (XDisplay* dpy = api.open_display(nullptr)) {
            const int screen = api.default_screen(dpy);
            const XWindow root = api.root_window(dpy, screen);
            info.Width = static_cast<std::int32_t>(api.display_width(dpy, screen));
            info.Height = static_cast<std::int32_t>(api.display_height(dpy, screen));
            info.Bit = static_cast<std::int32_t>(api.default_depth(dpy, screen));

            if (api.get_screen_info && api.free_screen_config_info) {
                if (XRRScreenConfiguration* cfg = api.get_screen_info(dpy, root)) {
                    if (api.config_current_rate) {
                        info.Frequency = static_cast<std::int32_t>(api.config_current_rate(cfg));
                    }
                    if (api.config_sizes && api.config_current_configuration) {
                        XRotation rot = 1;
                        const XSizeID curId = api.config_current_configuration(cfg, &rot);
                        int nsizes = 0;
                        const XRRScreenSize* sizes = api.config_sizes(cfg, &nsizes);
                        if (sizes && static_cast<int>(curId) < nsizes) {
                            const bool rotated = (rot & (2u | 8u)) != 0u;
                            info.Width = static_cast<std::int32_t>(
                                rotated ? sizes[curId].height : sizes[curId].width);
                            info.Height = static_cast<std::int32_t>(
                                rotated ? sizes[curId].width : sizes[curId].height);
                        }
                    }
                    api.free_screen_config_info(cfg);
                }
            }

            api.close_display(dpy);
        }
    }
#endif

    (void)edk::set_compound_result(result, info);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取当前显示模式",
    .m_szEgName = "GetCurVideo",
    .m_szExplain = "取系统当前的显示模式(Win95/98/Me下无法取得刷新频率)。",
    .m_shtCategory = 3,
    .m_wState = edk::cmd_state_cross(),
    .m_dtRetValType = abi::local_type(9),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 68, eapi_fnGetCurVideoMode,
    implement, command)
