#include "../library.hpp"

#include <cstdint>

#if defined(__linux__)
#include <cerrno>
#include <dlfcn.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
#endif

// 命令 22「关闭监视器」

namespace {

#if defined(__linux__)

bool set_monitor_dpms_off() noexcept {
    void* libX11 = ::dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
    void* libXext = ::dlopen("libXext.so.6", RTLD_LAZY | RTLD_LOCAL);
    bool ok = false;

    if (libX11 && libXext) {
        using XOpenDisplayFn = void* (*)(const char*);
        using XCloseDisplayFn = int (*)(void*);
        using XFlushFn = int (*)(void*);
        using DPMSQueryExtensionFn = int (*)(void*, int*, int*);
        using DPMSCapableFn = int (*)(void*);
        using DPMSEnableFn = int (*)(void*);
        using DPMSForceLevelFn = int (*)(void*, unsigned short);

        const auto pXOpenDisplay = reinterpret_cast<XOpenDisplayFn>(::dlsym(libX11, "XOpenDisplay"));
        const auto pXCloseDisplay = reinterpret_cast<XCloseDisplayFn>(::dlsym(libX11, "XCloseDisplay"));
        const auto pXFlush = reinterpret_cast<XFlushFn>(::dlsym(libX11, "XFlush"));
        const auto pDPMSQueryExtension = reinterpret_cast<DPMSQueryExtensionFn>(::dlsym(libXext, "DPMSQueryExtension"));
        const auto pDPMSCapable = reinterpret_cast<DPMSCapableFn>(::dlsym(libXext, "DPMSCapable"));
        const auto pDPMSEnable = reinterpret_cast<DPMSEnableFn>(::dlsym(libXext, "DPMSEnable"));
        const auto pDPMSForceLevel = reinterpret_cast<DPMSForceLevelFn>(::dlsym(libXext, "DPMSForceLevel"));

        if (pXOpenDisplay && pXCloseDisplay && pXFlush &&
            pDPMSQueryExtension && pDPMSCapable && pDPMSForceLevel) {
            if (void* dpy = pXOpenDisplay(nullptr)) {
                int evBase = 0;
                int errBase = 0;
                if (pDPMSQueryExtension(dpy, &evBase, &errBase) && pDPMSCapable(dpy)) {
                    if (pDPMSEnable) {
                        (void)pDPMSEnable(dpy);
                    }
                    constexpr unsigned short kDPMSModeOff = 3;
                    if (pDPMSForceLevel(dpy, kDPMSModeOff) != 0) {
                        pXFlush(dpy);
                        ok = true;
                    }
                }
                pXCloseDisplay(dpy);
            }
        }
    }

    if (libXext) {
        ::dlclose(libXext);
    }
    if (libX11) {
        ::dlclose(libX11);
    }
    return ok;
}

void run_xset_dpms_off() noexcept {
    char arg0[] = "xset";
    char arg1[] = "dpms";
    char arg2[] = "force";
    char arg3[] = "off";
    char* argv[] = { arg0, arg1, arg2, arg3, nullptr };

    pid_t pid = 0;
    if (::posix_spawnp(&pid, "xset", nullptr, nullptr, argv, environ) == 0) {
        int status = 0;
        while (::waitpid(pid, &status, 0) == -1 && errno == EINTR) {
        }
    }
}

#endif

void fnCloseMonitor([[maybe_unused]] std::int32_t 窗口句柄) {
#if defined(_WIN32)
    HWND target = HWND_BROADCAST;
    if (窗口句柄 != 0) {
        HWND candidate = reinterpret_cast<HWND>(static_cast<std::intptr_t>(窗口句柄));
        if (::IsWindow(candidate)) {
            target = candidate;
        }
    }
    DWORD_PTR dwResult = 0;
    const LRESULT sent = ::SendMessageTimeoutW(
        target,
        WM_SYSCOMMAND,
        SC_MONITORPOWER,
        static_cast<LPARAM>(2),
        SMTO_ABORTIFHUNG | SMTO_NORMAL,
        1000,
        &dwResult);
    if (sent == 0 && target != HWND_BROADCAST) {
        ::SendMessageTimeoutW(
            HWND_BROADCAST,
            WM_SYSCOMMAND,
            SC_MONITORPOWER,
            static_cast<LPARAM>(2),
            SMTO_ABORTIFHUNG | SMTO_NORMAL,
            1000,
            &dwResult);
    }

#elif defined(__linux__)
    if (!set_monitor_dpms_off()) {
        run_xset_dpms_off();
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 22, eapi_fnCloseMonitor, fnCloseMonitor,
    (edk::command_desc{"关闭监视器", "CloseMonitor",
        "", 1, edk::cmd_state_cross()}),
    edk::arg("窗口句柄"))
