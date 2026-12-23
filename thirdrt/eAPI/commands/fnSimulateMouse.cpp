#include "../library.hpp"

#include <array>

#if defined(__linux__)
#include <cstring>
#include <dlfcn.h>
#endif

// 命令 2「模拟鼠标点击」

namespace {

#if defined(__linux__)
struct XDisplay;

template <typename Fn>
bool loadSym(void* lib, const char* name, Fn& out) noexcept {
    void* sym = ::dlsym(lib, name);
    if (!sym) {
        out = nullptr;
        return false;
    }
    std::memcpy(&out, &sym, sizeof(out));
    return true;
}
#endif

void fnSimulateMouse(
    std::int32_t X坐标,
    std::int32_t Y坐标,
    std::optional<std::int32_t> 点击类型) {
    const std::int32_t type = 点击类型.value_or(0);
#if defined(_WIN32)
    ::SetCursorPos(X坐标, Y坐标);

    DWORD downFlag = MOUSEEVENTF_LEFTDOWN;
    DWORD upFlag = MOUSEEVENTF_LEFTUP;
    int clicks = 1;
    switch (type) {
    case 1:
        clicks = 2;
        break;
    case 2:
        downFlag = MOUSEEVENTF_RIGHTDOWN;
        upFlag = MOUSEEVENTF_RIGHTUP;
        break;
    case 3:
        downFlag = MOUSEEVENTF_RIGHTDOWN;
        upFlag = MOUSEEVENTF_RIGHTUP;
        clicks = 2;
        break;
    default:
        break;
    }

    std::array<INPUT, 4> inputs{};
    UINT count = 0;
    for (int i = 0; i < clicks; ++i) {
        inputs[count].type = INPUT_MOUSE;
        inputs[count].mi.dwFlags = downFlag;
        ++count;
        inputs[count].type = INPUT_MOUSE;
        inputs[count].mi.dwFlags = upFlag;
        ++count;
    }
    ::SendInput(count, inputs.data(), sizeof(INPUT));

#elif defined(__linux__)
    void* x11 = ::dlopen("libX11.so.6", RTLD_LAZY);
    if (!x11) {
        x11 = ::dlopen("libX11.so", RTLD_LAZY);
    }
    if (!x11) {
        return;
    }
    void* xtst = ::dlopen("libXtst.so.6", RTLD_LAZY);
    if (!xtst) {
        xtst = ::dlopen("libXtst.so", RTLD_LAZY);
    }
    if (!xtst) {
        ::dlclose(x11);
        return;
    }

    using OpenDisplayFn = XDisplay* (*)(const char*);
    using CloseDisplayFn = int (*)(XDisplay*);
    using FlushFn = int (*)(XDisplay*);
    using FakeMotionEventFn = int (*)(XDisplay*, int, int, int, unsigned long);
    using FakeButtonEventFn = int (*)(XDisplay*, unsigned int, int, unsigned long);

    OpenDisplayFn openDisplay = nullptr;
    CloseDisplayFn closeDisplay = nullptr;
    FlushFn flush = nullptr;
    FakeMotionEventFn fakeMotionEvent = nullptr;
    FakeButtonEventFn fakeButtonEvent = nullptr;

    if (loadSym(x11, "XOpenDisplay", openDisplay) &&
        loadSym(x11, "XCloseDisplay", closeDisplay) &&
        loadSym(x11, "XFlush", flush) &&
        loadSym(xtst, "XTestFakeMotionEvent", fakeMotionEvent) &&
        loadSym(xtst, "XTestFakeButtonEvent", fakeButtonEvent)) {
        if (XDisplay* dpy = openDisplay(nullptr)) {
            unsigned int button = 1u; // Left button
            int clicks = 1;
            switch (type) {
            case 1:
                clicks = 2;
                break;
            case 2:
                button = 3u; // Right button
                break;
            case 3:
                button = 3u;
                clicks = 2;
                break;
            default:
                break;
            }

            fakeMotionEvent(dpy, -1, X坐标, Y坐标, 0UL);
            for (int i = 0; i < clicks; ++i) {
                fakeButtonEvent(dpy, button, 1, 0UL);
                fakeButtonEvent(dpy, button, 0, 0UL);
            }
            flush(dpy);
            closeDisplay(dpy);
        }
    }

    ::dlclose(xtst);
    ::dlclose(x11);

#else
    (void)X坐标;
    (void)Y坐标;
    (void)type;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 2, eapi_fnSimulateMouse, fnSimulateMouse,
    (edk::command_desc{"模拟鼠标点击", "SimulateMouse",
        "模拟鼠标的点击。", 1,
        edk::cmd_state_cross()}),
    edk::arg("X坐标"),
    edk::arg("Y坐标"),
    edk::arg("点击类型", "模拟鼠标点击的类型，可以为以下常量值之一：0、#接口常量.左键单击；1、#接口常量.左键双击；2、#接口常量.右键单击；3、#接口常量.右键双击。"))
