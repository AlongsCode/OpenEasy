// 多 TU header-only 链接测试（TU A）
#define EDK_IMAGE_HEADER_ONLY
#include "edk/image.hpp"
#ifdef _WIN32
#include "edk/os/win32/image.hpp"
#endif

#include <cstdio>
#include <vector>

extern bool run_header_only_tu_b();

int main() {
    edk::image::ImageRGBA src;
    src.width = 2;
    src.height = 2;
    src.rgba = {
        255, 0, 0, 255,   0, 255, 0, 128,
        0, 0, 255, 0,     255, 255, 255, 255
    };
    const auto bmp = edk::image::encode_bmp24(src);
    edk::image::ImageRGBA dec;
    if (!edk::image::decode(bmp, dec) || dec.width != 2 || dec.height != 2) {
        std::puts("[FAIL] header_only TU A decode failed");
        return 1;
    }
#ifdef _WIN32
    HBITMAP hbmp = edk::os::win32::create_hbitmap_flattened(dec, RGB(255, 255, 255));
    if (!hbmp) {
        std::puts("[FAIL] header_only TU A HBITMAP failed");
        return 1;
    }
    ::DeleteObject(hbmp);
#endif
    if (!run_header_only_tu_b()) {
        std::puts("[FAIL] header_only TU B failed");
        return 1;
    }
    std::puts("=== test_edk_image_header_only (2 TUs, 0 LNK2005): PASS ===");
    return 0;
}
