#include "../library.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

// 命令 74「截取屏幕区域」

namespace {

#if defined(_WIN32) || defined(__linux__)
constexpr std::size_t kBmpHeaderSize = 54u;

void write_u16_le(std::uint8_t* p, std::uint16_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 8u) & 0xFFu);
}

void write_u32_le(std::uint8_t* p, std::uint32_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 8u) & 0xFFu);
    p[2] = static_cast<std::uint8_t>((v >> 16u) & 0xFFu);
    p[3] = static_cast<std::uint8_t>((v >> 24u) & 0xFFu);
}

void write_bmp24_headers(
    std::uint8_t* dst, std::int32_t width, std::int32_t height, std::uint32_t pixelBytes) noexcept {
    std::memset(dst, 0, kBmpHeaderSize);
    // BITMAPFILEHEADER (14 bytes)
    dst[0] = 'B';
    dst[1] = 'M';
    write_u32_le(dst + 2, static_cast<std::uint32_t>(kBmpHeaderSize) + pixelBytes);
    write_u32_le(dst + 10, static_cast<std::uint32_t>(kBmpHeaderSize));

    // BITMAPINFOHEADER (40 bytes)
    write_u32_le(dst + 14, 40u);
    write_u32_le(dst + 18, static_cast<std::uint32_t>(width));
    write_u32_le(dst + 22, static_cast<std::uint32_t>(height));
    write_u16_le(dst + 26, 1u);
    write_u16_le(dst + 28, 24u);
    write_u32_le(dst + 30, 0u); // BI_RGB
    write_u32_le(dst + 34, pixelBytes);
}

bool compute_bmp24_layout(
    std::int32_t width, std::int32_t height,
    std::size_t& outStride, std::size_t& outPixelBytes) noexcept {
    if (width <= 0 || height <= 0) {
        return false;
    }
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (w > ((std::numeric_limits<std::size_t>::max)() - 3u) / 3u) {
        return false;
    }
    const std::size_t stride = ((w * 3u + 3u) / 4u) * 4u;
    const std::size_t maxTotal = static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)());
    if (stride == 0u || h > (maxTotal - kBmpHeaderSize) / stride) {
        return false;
    }
    outStride = stride;
    outPixelBytes = stride * h;
    return true;
}

bool save_bytes_to_file(std::string_view utf8Path, const std::vector<std::uint8_t>& data) noexcept {
    if (utf8Path.empty() || data.empty()) {
        return false;
    }
    try {
        std::ofstream ofs(edk::os::to_path(utf8Path), std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return false;
        }
        ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        ofs.flush();
        return ofs.good();
    } catch (...) {
        return false;
    }
}
#endif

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

struct X11CaptureApi {
    void* lib = nullptr;
    XDisplay* (*open_display)(const char*) = nullptr;
    int (*close_display)(XDisplay*) = nullptr;
    int (*default_screen)(XDisplay*) = nullptr;
    XWindow (*root_window)(XDisplay*, int) = nullptr;
    int (*display_width)(XDisplay*, int) = nullptr;
    int (*display_height)(XDisplay*, int) = nullptr;
    XImage* (*get_image)(XDisplay*, XDrawable, int, int, unsigned int, unsigned int, unsigned long, int) = nullptr;
    unsigned long (*get_pixel)(XImage*, int, int) = nullptr;
    int (*destroy_image)(XImage*) = nullptr;
    int (*sync)(XDisplay*, int) = nullptr;
    XErrorHandlerFn (*set_error_handler)(XErrorHandlerFn) = nullptr;

    X11CaptureApi() noexcept {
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
        get_image = reinterpret_cast<decltype(get_image)>(::dlsym(lib, "XGetImage"));
        get_pixel = reinterpret_cast<decltype(get_pixel)>(::dlsym(lib, "XGetPixel"));
        destroy_image = reinterpret_cast<decltype(destroy_image)>(::dlsym(lib, "XDestroyImage"));
        sync = reinterpret_cast<decltype(sync)>(::dlsym(lib, "XSync"));
        set_error_handler = reinterpret_cast<decltype(set_error_handler)>(::dlsym(lib, "XSetErrorHandler"));
    }

    bool ready() const noexcept {
        return open_display && close_display && default_screen && root_window &&
               display_width && display_height && get_image;
    }
};
#endif

// ABI 参数布局见本文件的命令声明。
void implement(
    abi::mdata_inf* result, std::int32_t argc,
    abi::mdata_inf* args) {
    if (!result) {
        return;
    }
    *result = {};

    std::int32_t target = 0;
    if (args && argc >= 2 && args[1].m_dtDataType != abi::sdt_null) {
        target = args[1].m_int;
        if (target < 0 || target > 2) {
            result->m_dtDataType = abi::sdt_bool;
            result->m_bool = 0;
            return;
        }
    }

    if (target == 2) {
        result->m_dtDataType = abi::sdt_bin;
        result->m_pBin = nullptr;
    } else {
        result->m_dtDataType = abi::sdt_bool;
        result->m_bool = 0;
    }

    std::string_view filePath;
    if (args && argc >= 3 && args[2].m_dtDataType != abi::sdt_null && args[2].m_pText) {
        filePath = args[2].m_pText;
    }
    if (target == 0 && filePath.empty()) {
        return;
    }

    const eapi::Rect* reqRect = edk::get_compound_param<eapi::Rect>(args, argc, 0);

#if defined(_WIN32)
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    if (!reqRect) {
        left = 0;
        top = 0;
        right = ::GetSystemMetrics(SM_CXSCREEN);
        bottom = ::GetSystemMetrics(SM_CYSCREEN);
    } else {
        if (reqRect->Right <= reqRect->Left || reqRect->Bottom <= reqRect->Top) {
            return;
        }
        int vx = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
        int vy = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
        int vw = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int vh = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vw <= 0 || vh <= 0) {
            vx = 0;
            vy = 0;
            vw = ::GetSystemMetrics(SM_CXSCREEN);
            vh = ::GetSystemMetrics(SM_CYSCREEN);
        }
        left = reqRect->Left < vx ? vx : reqRect->Left;
        top = reqRect->Top < vy ? vy : reqRect->Top;
        right = reqRect->Right > (vx + vw) ? (vx + vw) : reqRect->Right;
        bottom = reqRect->Bottom > (vy + vh) ? (vy + vh) : reqRect->Bottom;
    }

    const std::int32_t width = right - left;
    const std::int32_t height = bottom - top;
    if (width <= 0 || height <= 0) {
        return;
    }

    HDC screenDC = ::GetDC(nullptr);
    if (!screenDC) {
        return;
    }
    HDC memDC = ::CreateCompatibleDC(screenDC);
    if (!memDC) {
        ::ReleaseDC(nullptr, screenDC);
        return;
    }
    HBITMAP hBmp = ::CreateCompatibleBitmap(screenDC, width, height);
    if (!hBmp) {
        ::DeleteDC(memDC);
        ::ReleaseDC(nullptr, screenDC);
        return;
    }

    HGDIOBJ oldObj = ::SelectObject(memDC, hBmp);
    const BOOL bltOk = ::BitBlt(memDC, 0, 0, width, height, screenDC, left, top, SRCCOPY | CAPTUREBLT);
    ::SelectObject(memDC, oldObj);

    if (!bltOk) {
        ::DeleteObject(hBmp);
        ::DeleteDC(memDC);
        ::ReleaseDC(nullptr, screenDC);
        return;
    }

    if (target == 1) {
        bool clipOk = false;
        if (::OpenClipboard(nullptr)) {
            ::EmptyClipboard();
            if (::SetClipboardData(CF_BITMAP, hBmp) != nullptr) {
                clipOk = true;
                hBmp = nullptr; // Ownership transferred to the clipboard.
            }
            ::CloseClipboard();
        }
        if (hBmp) {
            ::DeleteObject(hBmp);
        }
        ::DeleteDC(memDC);
        ::ReleaseDC(nullptr, screenDC);
        result->m_bool = clipOk ? 1 : 0;
        return;
    }

    std::size_t stride = 0u;
    std::size_t pixelBytes = 0u;
    if (!compute_bmp24_layout(width, height, stride, pixelBytes)) {
        ::DeleteObject(hBmp);
        ::DeleteDC(memDC);
        ::ReleaseDC(nullptr, screenDC);
        return;
    }

    std::vector<std::uint8_t> bmp;
    try {
        bmp.assign(kBmpHeaderSize + pixelBytes, 0u);
    } catch (...) {
        ::DeleteObject(hBmp);
        ::DeleteDC(memDC);
        ::ReleaseDC(nullptr, screenDC);
        return;
    }

    write_bmp24_headers(bmp.data(), width, height, static_cast<std::uint32_t>(pixelBytes));

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = width;
    bi.bmiHeader.biHeight = height;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    bi.bmiHeader.biCompression = BI_RGB;
    bi.bmiHeader.biSizeImage = static_cast<DWORD>(pixelBytes);

    const int lines = ::GetDIBits(
        memDC, hBmp, 0, static_cast<UINT>(height), bmp.data() + kBmpHeaderSize, &bi, DIB_RGB_COLORS);

    ::DeleteObject(hBmp);
    ::DeleteDC(memDC);
    ::ReleaseDC(nullptr, screenDC);

    if (lines != height) {
        return;
    }

    if (target == 0) {
        result->m_bool = save_bytes_to_file(filePath, bmp) ? 1 : 0;
    } else {
        result->m_pBin = edk::host::clone_bin(std::span<const std::uint8_t>(bmp.data(), bmp.size()));
    }

#elif defined(__linux__)
    if (target == 1) {
        return;
    }

    static const X11CaptureApi x11;
    if (!x11.ready()) {
        return;
    }
    XDisplay* dpy = x11.open_display(nullptr);
    if (!dpy) {
        return;
    }
    const int screen = x11.default_screen(dpy);
    const XWindow root = x11.root_window(dpy, screen);
    const int sw = x11.display_width(dpy, screen);
    const int sh = x11.display_height(dpy, screen);

    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = sw;
    std::int32_t bottom = sh;
    if (reqRect) {
        if (reqRect->Right <= reqRect->Left || reqRect->Bottom <= reqRect->Top) {
            x11.close_display(dpy);
            return;
        }
        left = reqRect->Left < 0 ? 0 : reqRect->Left;
        top = reqRect->Top < 0 ? 0 : reqRect->Top;
        right = reqRect->Right > sw ? sw : reqRect->Right;
        bottom = reqRect->Bottom > sh ? sh : reqRect->Bottom;
    }

    const std::int32_t width = right - left;
    const std::int32_t height = bottom - top;
    std::size_t stride = 0u;
    std::size_t pixelBytes = 0u;
    if (!compute_bmp24_layout(width, height, stride, pixelBytes)) {
        x11.close_display(dpy);
        return;
    }

    constexpr int kZPixmap = 2;
    XErrorHandlerFn prevHandler = x11.set_error_handler ? x11.set_error_handler(&ignore_x_error) : nullptr;
    XImage* img = x11.get_image(
        dpy, root, left, top, static_cast<unsigned int>(width), static_cast<unsigned int>(height),
        ~0UL, kZPixmap);
    if (x11.sync) {
        x11.sync(dpy, 0);
    }
    if (x11.set_error_handler) {
        x11.set_error_handler(prevHandler);
    }
    if (!img) {
        x11.close_display(dpy);
        return;
    }

    std::vector<std::uint8_t> bmp;
    try {
        bmp.assign(kBmpHeaderSize + pixelBytes, 0u);
    } catch (...) {
        if (x11.destroy_image) {
            x11.destroy_image(img);
        } else if (img->f.destroy_image) {
            img->f.destroy_image(img);
        }
        x11.close_display(dpy);
        return;
    }

    write_bmp24_headers(bmp.data(), width, height, static_cast<std::uint32_t>(pixelBytes));

    const bool hasMasks = (img->red_mask != 0UL || img->green_mask != 0UL || img->blue_mask != 0UL);
    for (std::int32_t y = 0; y < height; ++y) {
        std::uint8_t* dstRow = bmp.data() + kBmpHeaderSize + static_cast<std::size_t>(height - 1 - y) * stride;
        for (std::int32_t x = 0; x < width; ++x) {
            unsigned long pixel = 0UL;
            if (x11.get_pixel) {
                pixel = x11.get_pixel(img, x, y);
            } else if (img->f.get_pixel) {
                pixel = img->f.get_pixel(img, x, y);
            }
            std::uint8_t r = 0u, g = 0u, b = 0u;
            if (hasMasks) {
                r = extract_channel(pixel, img->red_mask);
                g = extract_channel(pixel, img->green_mask);
                b = extract_channel(pixel, img->blue_mask);
            } else {
                r = static_cast<std::uint8_t>((pixel >> 16u) & 0xFFUL);
                g = static_cast<std::uint8_t>((pixel >> 8u) & 0xFFUL);
                b = static_cast<std::uint8_t>(pixel & 0xFFUL);
            }
            const std::size_t off = static_cast<std::size_t>(x) * 3u;
            dstRow[off + 0u] = b;
            dstRow[off + 1u] = g;
            dstRow[off + 2u] = r;
        }
    }

    if (x11.destroy_image) {
        x11.destroy_image(img);
    } else if (img->f.destroy_image) {
        img->f.destroy_image(img);
    }
    x11.close_display(dpy);

    if (target == 0) {
        result->m_bool = save_bytes_to_file(filePath, bmp) ? 1 : 0;
    } else {
        result->m_pBin = edk::host::clone_bin(std::span<const std::uint8_t>(bmp.data(), bmp.size()));
    }

#else
    (void)reqRect;
#endif
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "屏幕区域",
        .m_szExplain = "要截取的屏幕区域，为空则截取整个屏幕。",
        .m_dtType = abi::local_type(1),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "截取到",
        .m_szExplain = "要截取屏幕区域到何处，可以为以下常量值之一：0、#接口常量.到文件； 1、#接口常量.到剪贴板； 2、#接口常量.到字节集。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "位图文件名",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "截取屏幕区域",
    .m_szEgName = "GetScreenBitmap",
    .m_szExplain = "将选定的屏幕区域拷贝到位图文件、剪贴板或字节集中。如拷贝到位图文件或剪贴板，则成功返回真；失败返回假。如拷贝到字节集，则成功返回位图字节集；失败返回空。",
    .m_shtCategory = 3,
    .m_wState = edk::cmd_state_cross(),
    .m_dtRetValType = abi::sdt_all,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 74, eapi_fnGetScreenBitmap,
    implement, command)
