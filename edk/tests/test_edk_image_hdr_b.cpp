// 多 TU header-only 链接测试（TU B）
#define EDK_IMAGE_HEADER_ONLY
#include "edk/image.hpp"
#ifdef _WIN32
#include "edk/os/win32/image.hpp"
#endif

#include <vector>

bool run_header_only_tu_b() {
    edk::image::ImageRGBA src;
    src.width = 2;
    src.height = 2;
    src.rgba = {
        10, 20, 30, 255,   40, 50, 60, 255,
        70, 80, 90, 255,   100, 110, 120, 255
    };
    const auto bmp = edk::image::encode_bmp32(src);
    edk::image::ImageRGBA dec;
    if (!edk::image::decode(bmp, dec) || dec.width != 2 || dec.height != 2) return false;
#ifdef _WIN32
    HICON hicon = edk::os::win32::create_hicon_from_bytes(bmp, 16);
    if (!hicon) return false;
    ::DestroyIcon(hicon);
#endif
    return true;
}
