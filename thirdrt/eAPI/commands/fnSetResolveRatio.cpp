#include "../library.hpp"

#include <cstdint>
#include <limits>
#include <optional>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 69「设置屏幕分辨率」

namespace {

#if defined(__linux__)
struct XDisplay;
struct XRRScreenConfiguration;
using XWindow = unsigned long;
using XDrawable = unsigned long;
using XTime = unsigned long;
using XRotation = unsigned short;
using XSizeID = unsigned short;
using XErrorHandlerFn = int (*)(XDisplay*, void*);

thread_local bool g_x11_res_error = false;

int capture_x_error(XDisplay*, void*) noexcept {
    g_x11_res_error = true;
    return 0;
}

struct XRRScreenSize {
    int width;
    int height;
    int mwidth;
    int mheight;
};

struct X11SetResApi {
    void* libX11 = nullptr;
    void* libXrandr = nullptr;

    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*default_screen)(XDisplay*) = nullptr;
    XWindow (*root_window)(XDisplay*, int) = nullptr;
    int (*sync)(XDisplay*, int) = nullptr;
    XErrorHandlerFn (*set_error_handler)(XErrorHandlerFn) = nullptr;

    XRRScreenConfiguration* (*get_screen_info)(XDisplay*, XWindow) = nullptr;
    void (*free_screen_config_info)(XRRScreenConfiguration*) = nullptr;
    XRRScreenSize* (*config_sizes)(XRRScreenConfiguration*, int*) = nullptr;
    short* (*config_rates)(XRRScreenConfiguration*, int, int*) = nullptr;
    XSizeID (*config_current_configuration)(XRRScreenConfiguration*, XRotation*) = nullptr;
    short (*config_current_rate)(XRRScreenConfiguration*) = nullptr;
    int (*set_screen_config)(XDisplay*, XRRScreenConfiguration*, XDrawable, int, XRotation, XTime) = nullptr;
    int (*set_screen_config_and_rate)(XDisplay*, XRRScreenConfiguration*, XDrawable, int, XRotation, short, XTime) = nullptr;

    X11SetResApi() noexcept {
        libX11 = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!libX11) {
            libX11 = ::dlopen("libX11.so", RTLD_LAZY | RTLD_LOCAL);
        }
        if (libX11) {
            open_display = reinterpret_cast<decltype(open_display)>(::dlsym(libX11, "XOpenDisplay"));
            close_display = reinterpret_cast<decltype(close_display)>(::dlsym(libX11, "XCloseDisplay"));
            default_screen = reinterpret_cast<decltype(default_screen)>(::dlsym(libX11, "XDefaultScreen"));
            root_window = reinterpret_cast<decltype(root_window)>(::dlsym(libX11, "XRootWindow"));
            sync = reinterpret_cast<decltype(sync)>(::dlsym(libX11, "XSync"));
            set_error_handler = reinterpret_cast<decltype(set_error_handler)>(::dlsym(libX11, "XSetErrorHandler"));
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
            config_current_configuration = reinterpret_cast<decltype(config_current_configuration)>(::dlsym(libXrandr, "XRRConfigCurrentConfiguration"));
            config_current_rate = reinterpret_cast<decltype(config_current_rate)>(::dlsym(libXrandr, "XRRConfigCurrentRate"));
            set_screen_config = reinterpret_cast<decltype(set_screen_config)>(::dlsym(libXrandr, "XRRSetScreenConfig"));
            set_screen_config_and_rate = reinterpret_cast<decltype(set_screen_config_and_rate)>(::dlsym(libXrandr, "XRRSetScreenConfigAndRate"));
        }
    }

    bool ready() const noexcept {
        return open_display && close_display && default_screen && root_window && sync &&
               get_screen_info && free_screen_config_info && config_sizes &&
               config_current_configuration && (set_screen_config_and_rate || set_screen_config);
    }
};
#endif

bool fnSetResolveRatio(
    [[maybe_unused]] std::int32_t 宽度,
    [[maybe_unused]] std::int32_t 高度,
    [[maybe_unused]] std::optional<std::int32_t> 位数,
    [[maybe_unused]] std::optional<std::int32_t> 刷新频率) {
    if (宽度 <= 0 || 高度 <= 0) {
        return false;
    }

#if defined(_WIN32)
    const DWORD reqWidth = static_cast<DWORD>(宽度);
    const DWORD reqHeight = static_cast<DWORD>(高度);
    const bool hasBit = 位数.has_value() && *位数 > 0;
    const bool hasFreq = 刷新频率.has_value() && *刷新频率 > 0;
    const DWORD reqBit = hasBit ? static_cast<DWORD>(*位数) : 0u;
    const DWORD reqFreq = hasFreq ? static_cast<DWORD>(*刷新频率) : 0u;

    DEVMODEW cur{};
    cur.dmSize = sizeof(cur);
    const bool haveCur = ::EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &cur) != 0;

    DEVMODEW chosen{};
    bool found = false;
    DWORD bestScore = 0;

    DWORD idx = 0;
    for (;;) {
        DEVMODEW cand{};
        cand.dmSize = sizeof(cand);
        if (!::EnumDisplaySettingsW(nullptr, idx++, &cand)) {
            break;
        }
        if (cand.dmPelsWidth != reqWidth || cand.dmPelsHeight != reqHeight) {
            continue;
        }
        if (hasBit && cand.dmBitsPerPel != reqBit) {
            continue;
        }
        if (hasFreq && cand.dmDisplayFrequency != reqFreq) {
            continue;
        }
        DWORD score = 1u;
        if (!hasBit && haveCur && cand.dmBitsPerPel == cur.dmBitsPerPel) {
            score += 4u;
        }
        if (!hasFreq && haveCur && cand.dmDisplayFrequency == cur.dmDisplayFrequency) {
            score += 2u;
        }
        if (!found || score > bestScore) {
            chosen = cand;
            bestScore = score;
            found = true;
        }
    }

    if (!found) {
        chosen = {};
        chosen.dmSize = sizeof(chosen);
        chosen.dmPelsWidth = reqWidth;
        chosen.dmPelsHeight = reqHeight;
        chosen.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        if (hasBit) {
            chosen.dmBitsPerPel = reqBit;
            chosen.dmFields |= DM_BITSPERPEL;
        }
        if (hasFreq) {
            chosen.dmDisplayFrequency = reqFreq;
            chosen.dmFields |= DM_DISPLAYFREQUENCY;
        }
    }

    if (::ChangeDisplaySettingsW(&chosen, CDS_TEST) != DISP_CHANGE_SUCCESSFUL) {
        return false;
    }
    return ::ChangeDisplaySettingsW(&chosen, 0) == DISP_CHANGE_SUCCESSFUL;

#elif defined(__linux__)
    static const X11SetResApi api;
    if (!api.ready()) {
        return false;
    }
    XDisplay* dpy = api.open_display(nullptr);
    if (!dpy) {
        return false;
    }
    const int screen = api.default_screen(dpy);
    const XWindow root = api.root_window(dpy, screen);
    XRRScreenConfiguration* cfg = api.get_screen_info(dpy, root);
    if (!cfg) {
        api.close_display(dpy);
        return false;
    }

    bool ok = false;
    XRotation curRot = 1;
    (void)api.config_current_configuration(cfg, &curRot);
    const short curRate = api.config_current_rate ? api.config_current_rate(cfg) : 0;

    int nsizes = 0;
    const XRRScreenSize* sizes = api.config_sizes(cfg, &nsizes);
    int matchedSize = -1;
    if (sizes && nsizes > 0) {
        for (int i = 0; i < nsizes; ++i) {
            if (sizes[i].width == 宽度 && sizes[i].height == 高度) {
                matchedSize = i;
                break;
            }
        }
    }

    if (matchedSize >= 0) {
        bool rateValid = true;
        short targetRate = 0;
        if (刷新频率.has_value() && *刷新频率 > 0) {
            if (*刷新频率 > static_cast<std::int32_t>((std::numeric_limits<short>::max)())) {
                rateValid = false;
            } else {
                targetRate = static_cast<short>(*刷新频率);
                if (api.config_rates) {
                    int nrates = 0;
                    const short* rates = api.config_rates(cfg, matchedSize, &nrates);
                    if (rates && nrates > 0) {
                        bool rateSupported = false;
                        for (int r = 0; r < nrates; ++r) {
                            if (rates[r] == targetRate) {
                                rateSupported = true;
                                break;
                            }
                        }
                        if (!rateSupported) {
                            rateValid = false;
                        }
                    }
                }
            }
        } else if (api.config_rates) {
            int nrates = 0;
            const short* rates = api.config_rates(cfg, matchedSize, &nrates);
            if (rates && nrates > 0) {
                targetRate = rates[0];
                for (int r = 0; r < nrates; ++r) {
                    if (rates[r] == curRate) {
                        targetRate = curRate;
                        break;
                    }
                }
            }
        }

        if (rateValid) {
            constexpr XTime kCurrentTime = 0UL;
            g_x11_res_error = false;
            XErrorHandlerFn prevHandler =
                api.set_error_handler ? api.set_error_handler(&capture_x_error) : nullptr;
            int status = -1;
            if (targetRate > 0 && api.set_screen_config_and_rate) {
                status = api.set_screen_config_and_rate(
                    dpy, cfg, root, matchedSize, curRot, targetRate, kCurrentTime);
            } else if (api.set_screen_config) {
                status = api.set_screen_config(dpy, cfg, root, matchedSize, curRot, kCurrentTime);
            }
            api.sync(dpy, 0);
            if (api.set_error_handler) {
                api.set_error_handler(prevHandler);
            }
            ok = (status == 0 && !g_x11_res_error);
        }
    }

    api.free_screen_config_info(cfg);
    api.close_display(dpy);
    return ok;

#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 69, eapi_fnSetResolveRatio, fnSetResolveRatio,
    (edk::command_desc{"设置屏幕分辨率", "SetResolveRatio",
        "", 3, edk::cmd_state_cross()}),
    edk::arg("宽度", "屏幕显示区域的宽度，单位为像素点。"),
    edk::arg("高度", "屏幕显示区域的高度，单位为像素点。"),
    edk::arg("位数", "每像素的位数。"),
    edk::arg("刷新频率", "屏幕的刷新频率。"))
