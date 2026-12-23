#include "../library.hpp"

#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 71「取当前鼠标处颜色值」

namespace {

#if defined(__linux__)
struct XDisplay;
using XWindow = unsigned long;
using XDrawable = unsigned long;
using XErrorHandlerFn = int (*)(XDisplay*, void*);

struct XImage {
    int width;
    int height;
    int xoffset;
    int format;
    char* data;
    int byte_order;
    int bitmap_unit;
    int bitmap_bit_order;
    int bitmap_pad;
    int depth;
    int bytes_per_line;
    int bits_per_pixel;
    unsigned long red_mask;
    unsigned long green_mask;
    unsigned long blue_mask;
    char* obdata;
    struct Funcs {
        void* create_image;
        int (*destroy_image)(XImage*);
        unsigned long (*get_pixel)(XImage*, int, int);
        int (*put_pixel)(XImage*, int, int, unsigned long);
        XImage* (*sub_image)(XImage*, int, int, unsigned int, unsigned int);
        int (*add_pixel)(XImage*, long);
    } f;
};

int ignore_x_error(XDisplay*, void*) noexcept {
    return 0;
}

std::uint8_t extract_channel(unsigned long pixel, unsigned long mask) noexcept {
    if (mask == 0UL) {
        return 0u;
    }
    unsigned long m = mask;
    unsigned int shift = 0u;
    while ((m & 1UL) == 0UL) {
        m >>= 1u;
        ++shift;
    }
    const unsigned long val = (pixel & mask) >> shift;
    if (m == 255UL) {
        return static_cast<std::uint8_t>(val);
    }
    if (m == 0UL) {
        return 0u;
    }
    return static_cast<std::uint8_t>((val * 255UL + (m / 2UL)) / m);
}

struct X11ColorApi {
    void* lib = nullptr;
    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*default_screen)(XDisplay*) = nullptr;
    XWindow (*root_window)(XDisplay*, int) = nullptr;
    int (*display_width)(XDisplay*, int) = nullptr;
    int (*display_height)(XDisplay*, int) = nullptr;
    int (*query_pointer)(XDisplay*, XWindow, XWindow*, XWindow*, int*, int*, int*, int*, unsigned int*) = nullptr;
    XImage* (*get_image)(XDisplay*, XDrawable, int, int, unsigned int, unsigned int, unsigned long, int) = nullptr;
    unsigned long (*get_pixel)(XImage*, int, int) = nullptr;
    int (*destroy_image)(XImage*) = nullptr;
    int (*sync)(XDisplay*, int) = nullptr;
    XErrorHandlerFn (*set_error_handler)(XErrorHandlerFn) = nullptr;

    X11ColorApi() noexcept {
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
        display_width = reinterpret_cast<decltype(display_width)>(::dlsym(lib, "XDisplayWidth"));
        display_height = reinterpret_cast<decltype(display_height)>(::dlsym(lib, "XDisplayHeight"));
        query_pointer = reinterpret_cast<decltype(query_pointer)>(::dlsym(lib, "XQueryPointer"));
        get_image = reinterpret_cast<decltype(get_image)>(::dlsym(lib, "XGetImage"));
        get_pixel = reinterpret_cast<decltype(get_pixel)>(::dlsym(lib, "XGetPixel"));
        destroy_image = reinterpret_cast<decltype(destroy_image)>(::dlsym(lib, "XDestroyImage"));
        sync = reinterpret_cast<decltype(sync)>(::dlsym(lib, "XSync"));
        set_error_handler = reinterpret_cast<decltype(set_error_handler)>(::dlsym(lib, "XSetErrorHandler"));
    }

    bool ready() const noexcept {
        return open_display && close_display && default_screen && root_window &&
               display_width && display_height && query_pointer && get_image;
    }
};
#endif

bool fnGetPointRGB(
    [[maybe_unused]] edk::byref<std::int32_t> R值,
    [[maybe_unused]] edk::byref<std::int32_t> G值,
    [[maybe_unused]] edk::byref<std::int32_t> B值) {
#if defined(_WIN32)
    POINT pt{};
    if (!::GetCursorPos(&pt)) {
        return false;
    }
    HDC hdc = ::GetDC(nullptr);
    if (!hdc) {
        return false;
    }
    const COLORREF color = ::GetPixel(hdc, pt.x, pt.y);
    ::ReleaseDC(nullptr, hdc);
    if (color == CLR_INVALID) {
        return false;
    }
    R值.set(static_cast<std::int32_t>(GetRValue(color)));
    G值.set(static_cast<std::int32_t>(GetGValue(color)));
    B值.set(static_cast<std::int32_t>(GetBValue(color)));
    return true;

#elif defined(__linux__)
    static const X11ColorApi x11;
    if (!x11.ready()) {
        return false;
    }
    XDisplay* dpy = x11.open_display(nullptr);
    if (!dpy) {
        return false;
    }
    const int screen = x11.default_screen(dpy);
    const XWindow root = x11.root_window(dpy, screen);
    const int sw = x11.display_width(dpy, screen);
    const int sh = x11.display_height(dpy, screen);

    XWindow rootRet = 0;
    XWindow childRet = 0;
    int rootX = 0, rootY = 0, winX = 0, winY = 0;
    unsigned int mask = 0;
    if (!x11.query_pointer(dpy, root, &rootRet, &childRet, &rootX, &rootY, &winX, &winY, &mask)) {
        x11.close_display(dpy);
        return false;
    }
    if (rootX < 0 || rootY < 0 || rootX >= sw || rootY >= sh) {
        x11.close_display(dpy);
        return false;
    }

    constexpr int kZPixmap = 2;
    XErrorHandlerFn prevHandler = x11.set_error_handler ? x11.set_error_handler(&ignore_x_error) : nullptr;
    XImage* img = x11.get_image(dpy, root, rootX, rootY, 1u, 1u, ~0UL, kZPixmap);
    if (x11.sync) {
        x11.sync(dpy, 0);
    }
    if (x11.set_error_handler) {
        x11.set_error_handler(prevHandler);
    }
    if (!img) {
        x11.close_display(dpy);
        return false;
    }

    unsigned long pixel = 0UL;
    if (x11.get_pixel) {
        pixel = x11.get_pixel(img, 0, 0);
    } else if (img->f.get_pixel) {
        pixel = img->f.get_pixel(img, 0, 0);
    }

    std::uint8_t r = 0u, g = 0u, b = 0u;
    if (img->red_mask != 0UL || img->green_mask != 0UL || img->blue_mask != 0UL) {
        r = extract_channel(pixel, img->red_mask);
        g = extract_channel(pixel, img->green_mask);
        b = extract_channel(pixel, img->blue_mask);
    } else {
        r = static_cast<std::uint8_t>((pixel >> 16u) & 0xFFUL);
        g = static_cast<std::uint8_t>((pixel >> 8u) & 0xFFUL);
        b = static_cast<std::uint8_t>(pixel & 0xFFUL);
    }

    if (x11.destroy_image) {
        x11.destroy_image(img);
    } else if (img->f.destroy_image) {
        img->f.destroy_image(img);
    }
    x11.close_display(dpy);

    R值.set(static_cast<std::int32_t>(r));
    G值.set(static_cast<std::int32_t>(g));
    B值.set(static_cast<std::int32_t>(b));
    return true;

#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 71, eapi_fnGetPointRGB, fnGetPointRGB,
    (edk::command_desc{"取当前鼠标处颜色值", "GetPointRGB",
        "取当前鼠标所在位置的RGB值。", 3, edk::cmd_state_cross()}),
    edk::arg("R值", "要取得的R值。"),
    edk::arg("G值", "要取得的G值。"),
    edk::arg("B值", "要取得的B值。"))
