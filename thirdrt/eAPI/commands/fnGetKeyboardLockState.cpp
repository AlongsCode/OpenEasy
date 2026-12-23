#include "../library.hpp"

#if defined(__linux__)
#include <cstring>
#include <dlfcn.h>
#endif

// 命令 0「取键盘指示灯状态」

namespace {

#if defined(__linux__)
struct XDisplay;

struct XKeyboardStateCompat {
    int key_click_percent;
    int bell_percent;
    unsigned int bell_pitch;
    unsigned int bell_duration;
    unsigned long led_mask;
    int global_auto_repeat;
    char auto_repeats[32];
};

template <typename Fn>
bool loadX11Sym(void* lib, const char* name, Fn& out) noexcept {
    void* sym = ::dlsym(lib, name);
    if (!sym) {
        out = nullptr;
        return false;
    }
    std::memcpy(&out, &sym, sizeof(out));
    return true;
}

bool queryLinuxKeyboardLock(std::int32_t type) noexcept {
    void* lib = ::dlopen("libX11.so.6", RTLD_LAZY);
    if (!lib) {
        lib = ::dlopen("libX11.so", RTLD_LAZY);
    }
    if (!lib) {
        return false;
    }

    using OpenDisplayFn = XDisplay* (*)(const char*);
    using CloseDisplayFn = int (*)(XDisplay*);
    using InternAtomFn = unsigned long (*)(XDisplay*, const char*, int);
    using XkbGetNamedIndicatorFn = int (*)(XDisplay*, unsigned long, int*, int*, void*, int*);
    using XkbGetIndicatorStateFn = int (*)(XDisplay*, unsigned int, unsigned int*);
    using GetKeyboardControlFn = int (*)(XDisplay*, XKeyboardStateCompat*);

    OpenDisplayFn openDisplay = nullptr;
    CloseDisplayFn closeDisplay = nullptr;
    if (!loadX11Sym(lib, "XOpenDisplay", openDisplay) ||
        !loadX11Sym(lib, "XCloseDisplay", closeDisplay)) {
        ::dlclose(lib);
        return false;
    }

    XDisplay* dpy = openDisplay(nullptr);
    if (!dpy) {
        ::dlclose(lib);
        return false;
    }

    bool result = false;
    bool queried = false;

    const char* indicatorName = "Num Lock";
    unsigned int fallbackMask = 0x02u; // Standard X11 PC layout: bit 0=Caps, bit 1=Num, bit 2=Scroll
    if (type == 1) {
        indicatorName = "Caps Lock";
        fallbackMask = 0x01u;
    } else if (type == 2) {
        indicatorName = "Scroll Lock";
        fallbackMask = 0x04u;
    }

    InternAtomFn internAtom = nullptr;
    XkbGetNamedIndicatorFn xkbGetNamedIndicator = nullptr;
    if (loadX11Sym(lib, "XInternAtom", internAtom) &&
        loadX11Sym(lib, "XkbGetNamedIndicator", xkbGetNamedIndicator)) {
        const unsigned long atom = internAtom(dpy, indicatorName, 1);
        if (atom != 0UL) {
            int state = 0;
            if (xkbGetNamedIndicator(dpy, atom, nullptr, &state, nullptr, nullptr) != 0) {
                result = (state != 0);
                queried = true;
            }
        }
    }

    if (!queried) {
        XkbGetIndicatorStateFn xkbGetIndicatorState = nullptr;
        if (loadX11Sym(lib, "XkbGetIndicatorState", xkbGetIndicatorState)) {
            constexpr unsigned int kXkbUseCoreKbd = 0x0100u;
            unsigned int state = 0;
            if (xkbGetIndicatorState(dpy, kXkbUseCoreKbd, &state) == 0) {
                result = (state & fallbackMask) != 0u;
                queried = true;
            }
        }
    }

    if (!queried) {
        GetKeyboardControlFn getKeyboardControl = nullptr;
        if (loadX11Sym(lib, "XGetKeyboardControl", getKeyboardControl)) {
            XKeyboardStateCompat kbState{};
            getKeyboardControl(dpy, &kbState);
            result = (kbState.led_mask & static_cast<unsigned long>(fallbackMask)) != 0UL;
        }
    }

    closeDisplay(dpy);
    ::dlclose(lib);
    return result;
}
#endif

bool fnGetKeyboardLockState(std::optional<std::int32_t> 指示灯类别) {
    const std::int32_t type = 指示灯类别.value_or(0);
#if defined(_WIN32)
    int vk = VK_NUMLOCK;
    if (type == 1) {
        vk = VK_CAPITAL;
    } else if (type == 2) {
        vk = VK_SCROLL;
    }
    return (::GetKeyState(vk) & 1) != 0;
#elif defined(__linux__)
    return queryLinuxKeyboardLock(type);
#else
    (void)type;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 0, eapi_fnGetKeyboardLockState, fnGetKeyboardLockState,
    (edk::command_desc{"取键盘指示灯状态", "GetKeyboardLockState",
        "取得三个键盘提示灯当前状态。开返回真；关返回假。", 1,
        edk::cmd_state_cross()}),
    edk::arg("指示灯类别", "键盘指示灯类别，为以下常量值之一：0、#接口常量.数字锁定键盘灯； 1、#接口常量.大小写锁定键盘灯； 2、#接口常量.滚动锁定键盘灯。"))
