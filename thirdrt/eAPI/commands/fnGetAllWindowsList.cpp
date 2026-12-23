#include "../library.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 75「取所有窗口列表」

namespace {

#if defined(__linux__)
struct XDisplay;
using XWindow = unsigned long;
using XAtom = unsigned long;

struct X11WinListApi {
    void* lib = nullptr;
    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*default_screen)(XDisplay*) = nullptr;
    XWindow (*root_window)(XDisplay*, int) = nullptr;
    XAtom (*intern_atom)(XDisplay*, const char*, int) = nullptr;
    int (*get_window_property)(
        XDisplay*, XWindow, XAtom, long, long, int, XAtom,
        XAtom*, int*, unsigned long*, unsigned long*, unsigned char**) = nullptr;
    int (*query_tree)(XDisplay*, XWindow, XWindow*, XWindow*, XWindow**, unsigned int*) = nullptr;
    int (*xfree)(void*) = nullptr;

    X11WinListApi() noexcept {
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
        intern_atom = reinterpret_cast<decltype(intern_atom)>(::dlsym(lib, "XInternAtom"));
        get_window_property = reinterpret_cast<decltype(get_window_property)>(::dlsym(lib, "XGetWindowProperty"));
        query_tree = reinterpret_cast<decltype(query_tree)>(::dlsym(lib, "XQueryTree"));
        xfree = reinterpret_cast<decltype(xfree)>(::dlsym(lib, "XFree"));
    }

    bool ready() const noexcept {
        return open_display && close_display && default_screen && root_window &&
               intern_atom && get_window_property && xfree;
    }
};
#endif

std::vector<std::string> fnGetAllWindowsList() {
    std::vector<std::string> result;

#if defined(_WIN32)
    ::EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        if (::IsWindowVisible(hwnd)) {
            auto* out = reinterpret_cast<std::vector<std::string>*>(lParam);
            const auto handleVal = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(hwnd));
            out->push_back(std::to_string(handleVal));
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&result));

#elif defined(__linux__)
    static const X11WinListApi x11;
    if (!x11.ready()) {
        return result;
    }
    XDisplay* dpy = x11.open_display(nullptr);
    if (!dpy) {
        return result;
    }
    const int screen = x11.default_screen(dpy);
    const XWindow root = x11.root_window(dpy, screen);

    const XAtom clientListAtom = x11.intern_atom(dpy, "_NET_CLIENT_LIST", 1);
    if (clientListAtom != 0UL) {
        constexpr XAtom kXaWindow = 33UL;
        XAtom actualType = 0UL;
        int actualFormat = 0;
        unsigned long nitems = 0UL;
        unsigned long bytesAfter = 0UL;
        unsigned char* prop = nullptr;

        const int status = x11.get_window_property(
            dpy, root, clientListAtom, 0L, 65536L, 0, kXaWindow,
            &actualType, &actualFormat, &nitems, &bytesAfter, &prop);
        if (status == 0 && prop && actualFormat == 32 && nitems > 0UL) {
            const auto* wins = reinterpret_cast<const unsigned long*>(prop);
            result.reserve(static_cast<std::size_t>(nitems));
            for (unsigned long i = 0UL; i < nitems; ++i) {
                result.push_back(std::to_string(static_cast<std::int32_t>(wins[i])));
            }
        }
        if (prop) {
            x11.xfree(prop);
        }
    }

    if (result.empty() && x11.query_tree) {
        XWindow rootRet = 0UL;
        XWindow parentRet = 0UL;
        XWindow* children = nullptr;
        unsigned int nchildren = 0u;
        if (x11.query_tree(dpy, root, &rootRet, &parentRet, &children, &nchildren) != 0 &&
            children && nchildren > 0u) {
            result.reserve(static_cast<std::size_t>(nchildren));
            for (unsigned int i = 0u; i < nchildren; ++i) {
                result.push_back(std::to_string(static_cast<std::int32_t>(children[i])));
            }
        }
        if (children) {
            x11.xfree(children);
        }
    }

    x11.close_display(dpy);
#endif

    return result;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 75, eapi_fnGetAllWindowsList, fnGetAllWindowsList,
    (edk::command_desc{"取所有窗口列表", "GetAllWindowsList",
        "取当前打开的所有窗口列表。成功返回窗口句柄数组，失败返回空。", 3,
        edk::cmd_state_cross(abi::CommandState::ReturnArray)}))
