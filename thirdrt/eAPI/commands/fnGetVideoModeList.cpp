#include "../library.hpp"

#include <cstdint>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 67「取显示模式列表」

namespace {

#if defined(__linux__)
struct XDisplay;
struct XRRScreenConfiguration;
using XWindow = unsigned long;

struct XRRScreenSize {
    int width;
    int height;
    int mwidth;
    int mheight;
};

struct X11RandrListApi {
    void* libX11 = nullptr;
    void* libXrandr = nullptr;

    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*default_screen)(XDisplay*) = nullptr;
    XWindow (*root_window)(XDisplay*, int) = nullptr;
    int (*default_depth)(XDisplay*, int) = nullptr;
    int (*display_width)(XDisplay*, int) = nullptr;
    int (*display_height)(XDisplay*, int) = nullptr;

    XRRScreenConfiguration* (*get_screen_info)(XDisplay*, XWindow) = nullptr;
    void (*free_screen_config_info)(XRRScreenConfiguration*) = nullptr;
    XRRScreenSize* (*config_sizes)(XRRScreenConfiguration*, int*) = nullptr;
    short* (*config_rates)(XRRScreenConfiguration*, int, int*) = nullptr;

    X11RandrListApi() noexcept {
        libX11 = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!libX11) {
            libX11 = ::dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (libX11) {
            open_display = reinterpret_cast<decltype(open_display)>(::dlsym(libX11, "XOpenDisplay"));
            close_display = reinterpret_cast<decltype(close_display)>(::dlsym(libX11, "XCloseDisplay"));
            default_screen = reinterpret_cast<decltype(default_screen)>(::dlsym(libX11, "XDefaultScreen"));
            root_window = reinterpret_cast<decltype(root_window)>(::dlsym(libX11, "XRootWindow"));
            default_depth = reinterpret_cast<decltype(default_depth)>(::dlsym(libX11, "XDefaultDepth"));
            display_width = reinterpret_cast<decltype(display_width)>(::dlsym(libX11, "XDisplayWidth"));
            display_height = reinterpret_cast<decltype(display_height)>(::dlsym(libX11, "XDisplayHeight"));
        }

        libXrandr = ::dlopen("libXrandr.so.2", RTLD_LAZY | RTLD_LOCAL);
        if (!libXrandr) {
            libXrandr = ::dlopen("libXrandr.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (libXrandr) {
            get_screen_info = reinterpret_cast<decltype(get_screen_info)>(::dlsym(libXrandr, "XRRGetScreenInfo"));
            free_screen_config_info = reinterpret_cast<decltype(free_screen_config_info)>(::dlsym(libXrandr, "XRRFreeScreenConfigInfo"));
            config_sizes = reinterpret_cast<decltype(config_sizes)>(::dlsym(libXrandr, "XRRConfigSizes"));
            config_rates = reinterpret_cast<decltype(config_rates)>(::dlsym(libXrandr, "XRRConfigRates"));
        }
    }

    bool x11_ready() const noexcept {
        return open_display && close_display && default_screen && root_window && default_depth;
    }

    bool xrandr_ready() const noexcept {
        return get_screen_info && free_screen_config_info && config_sizes && config_rates;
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

    std::vector<eapi::DisplayInfo> modes;

#if defined(_WIN32)
    DWORD index = 0;
    for (;;) {
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        if (!::EnumDisplaySettingsW(nullptr, index++, &dm)) {
            break;
        }
        eapi::DisplayInfo info{};
        info.Width = static_cast<std::int32_t>(dm.dmPelsWidth);
        info.Height = static_cast<std::int32_t>(dm.dmPelsHeight);
        info.Bit = static_cast<std::int32_t>(dm.dmBitsPerPel);
        info.Frequency = static_cast<std::int32_t>(dm.dmDisplayFrequency);
        modes.push_back(info);
    }

#elif defined(__linux__)
    static const X11RandrListApi api;
    if (api.x11_ready()) {
        if (XDisplay* dpy = api.open_display(nullptr)) {
            const int screen = api.default_screen(dpy);
            const XWindow root = api.root_window(dpy, screen);
            const std::int32_t depth = static_cast<std::int32_t>(api.default_depth(dpy, screen));

            if (api.xrandr_ready()) {
                if (XRRScreenConfiguration* cfg = api.get_screen_info(dpy, root)) {
                    int nsizes = 0;
                    const XRRScreenSize* sizes = api.config_sizes(cfg, &nsizes);
                    if (sizes && nsizes > 0) {
                        for (int i = 0; i < nsizes; ++i) {
                            int nrates = 0;
                            const short* rates = api.config_rates(cfg, i, &nrates);
                            if (rates && nrates > 0) {
                                for (int r = 0; r < nrates; ++r) {
                                    modes.push_back(eapi::DisplayInfo{
                                        static_cast<std::int32_t>(sizes[i].width),
                                        static_cast<std::int32_t>(sizes[i].height),
                                        depth,
                                        static_cast<std::int32_t>(rates[r]),
                                    });
                                }
                            } else {
                                modes.push_back(eapi::DisplayInfo{
                                    static_cast<std::int32_t>(sizes[i].width),
                                    static_cast<std::int32_t>(sizes[i].height),
                                    depth,
                                    0,
                                });
                            }
                        }
                    }
                    api.free_screen_config_info(cfg);
                }
            }

            if (modes.empty() && api.display_width && api.display_height) {
                const int w = api.display_width(dpy, screen);
                const int h = api.display_height(dpy, screen);
                if (w > 0 && h > 0) {
                    modes.push_back(eapi::DisplayInfo{
                        static_cast<std::int32_t>(w),
                        static_cast<std::int32_t>(h),
                        depth,
                        0,
                    });
                }
            }

            api.close_display(dpy);
        }
    }
#endif

    (void)edk::set_compound_ary_result(result, modes);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取显示模式列表",
    .m_szEgName = "GetVideoList",
    .m_szExplain = "取系统支持的显示模式列表(Win95/98/Me下无法取得刷新频率)。成功返回显示模式信息数组，失败返回空。",
    .m_shtCategory = 3,
    .m_wState = edk::cmd_state_cross(abi::CommandState::ReturnArray),
    .m_dtRetValType = abi::local_type(9),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 67, eapi_fnGetVideoModeList,
    implement, command)
