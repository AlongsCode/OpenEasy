// 跨平台 edk::image（格式识别/解码/BMP编码/限额校验/1030..1032）与 Win32 GDI/PicPreviewWnd 测试
#include "edk.hpp"
#include "edk/image.hpp"

#if defined(_WINDOWS_) || defined(WINAPI) || defined(WM_USER) || defined(DECLARE_HANDLE) || defined(CP_UTF8)
#error "Header isolation violation: edk.hpp + edk/image.hpp must NOT include <windows.h>!"
#endif

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* msg, int line) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] line " << line << ": " << msg << '\n';
    }
}

#define CHECK(expr, msg) check((expr), (msg), __LINE__)

// Valid 2x2 RGBA PNG:
//   (0,0)=(255,0,0,255), (1,0)=(0,255,0,128), (0,1)=(0,0,255,0), (1,1)=(255,255,255,255)
constexpr std::uint8_t kPng2x2Alpha[] = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xB6, 0x0D,
    0x24, 0x00, 0x00, 0x00, 0x17, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0,
    0x9F, 0xE1, 0x3F, 0x43, 0x03, 0x23, 0x98, 0xFE, 0xCF, 0xF0, 0x1F, 0x00, 0x3D, 0xE2, 0x07, 0x7B,
    0x23, 0x03, 0x54, 0x65, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82
};

// Valid 2x2 4:4:4 baseline JPEG: (240,20,20), (20,240,20), (20,20,240), (240,240,20)
constexpr std::uint8_t kJpg2x2[] = {
    0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x00, 0x00, 0x01,
    0x00, 0x01, 0x00, 0x00, 0xFF, 0xDB, 0x00, 0x43, 0x00, 0x02, 0x01, 0x01, 0x01, 0x01, 0x01, 0x02,
    0x01, 0x01, 0x01, 0x02, 0x02, 0x02, 0x02, 0x02, 0x04, 0x03, 0x02, 0x02, 0x02, 0x02, 0x05, 0x04,
    0x04, 0x03, 0x04, 0x06, 0x05, 0x06, 0x06, 0x06, 0x05, 0x06, 0x06, 0x06, 0x07, 0x09, 0x08, 0x06,
    0x07, 0x09, 0x07, 0x06, 0x06, 0x08, 0x0B, 0x08, 0x09, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x06, 0x08,
    0x0B, 0x0C, 0x0B, 0x0A, 0x0C, 0x09, 0x0A, 0x0A, 0x0A, 0xFF, 0xDB, 0x00, 0x43, 0x01, 0x02, 0x02,
    0x02, 0x02, 0x02, 0x02, 0x05, 0x03, 0x03, 0x05, 0x0A, 0x07, 0x06, 0x07, 0x0A, 0x0A, 0x0A, 0x0A,
    0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A,
    0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A,
    0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0xFF, 0xC0,
    0x00, 0x11, 0x08, 0x00, 0x02, 0x00, 0x02, 0x03, 0x01, 0x11, 0x00, 0x02, 0x11, 0x01, 0x03, 0x11,
    0x01, 0xFF, 0xC4, 0x00, 0x1F, 0x00, 0x00, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
    0x0A, 0x0B, 0xFF, 0xC4, 0x00, 0xB5, 0x10, 0x00, 0x02, 0x01, 0x03, 0x03, 0x02, 0x04, 0x03, 0x05,
    0x05, 0x04, 0x04, 0x00, 0x00, 0x01, 0x7D, 0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21,
    0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23,
    0x42, 0xB1, 0xC1, 0x15, 0x52, 0xD1, 0xF0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17,
    0x18, 0x19, 0x1A, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A,
    0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A,
    0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A,
    0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99,
    0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7,
    0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5,
    0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF1,
    0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA, 0xFF, 0xC4, 0x00, 0x1F, 0x01, 0x00, 0x03,
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0xFF, 0xC4, 0x00, 0xB5, 0x11, 0x00,
    0x02, 0x01, 0x02, 0x04, 0x04, 0x03, 0x04, 0x07, 0x05, 0x04, 0x04, 0x00, 0x01, 0x02, 0x77, 0x00,
    0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13,
    0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xA1, 0xB1, 0xC1, 0x09, 0x23, 0x33, 0x52, 0xF0, 0x15,
    0x62, 0x72, 0xD1, 0x0A, 0x16, 0x24, 0x34, 0xE1, 0x25, 0xF1, 0x17, 0x18, 0x19, 0x1A, 0x26, 0x27,
    0x28, 0x29, 0x2A, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88,
    0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6,
    0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4,
    0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE2,
    0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9,
    0xFA, 0xFF, 0xDA, 0x00, 0x0C, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3F, 0x00, 0xFB,
    0xB7, 0xF6, 0x26, 0xF8, 0x6D, 0xF0, 0xEB, 0x5A, 0xFD, 0x8C, 0xBE, 0x11, 0xEB, 0x1A, 0xC7, 0x80,
    0x74, 0x5B, 0xBB, 0xBB, 0xBF, 0x86, 0x3A, 0x04, 0xD7, 0x57, 0x57, 0x3A, 0x54, 0x32, 0x49, 0x34,
    0x8D, 0xA7, 0x40, 0xCC, 0xEE, 0xCC, 0xA4, 0xB3, 0x12, 0x49, 0x24, 0xF2, 0x49, 0xCD, 0x7F, 0x97,
    0x9F, 0x48, 0x9C, 0x56, 0x27, 0x29, 0xFA, 0x40, 0xF1, 0x76, 0x07, 0x03, 0x37, 0x4A, 0x85, 0x2C,
    0xD3, 0x1F, 0x0A, 0x74, 0xE0, 0xDC, 0x21, 0x08, 0x43, 0x17, 0x56, 0x31, 0x84, 0x23, 0x1B, 0x46,
    0x31, 0x8C, 0x52, 0x51, 0x8A, 0x49, 0x24, 0x92, 0x49, 0x24, 0x77, 0x53, 0xE0, 0x7E, 0x0B, 0xCF,
    0x69, 0xAC, 0xCB, 0x32, 0xCB, 0x30, 0xF5, 0xF1, 0x15, 0xD7, 0xB4, 0xAB, 0x56, 0xA5, 0x1A, 0x73,
    0xA9, 0x52, 0xA4, 0xFD, 0xE9, 0xD4, 0xA9, 0x39, 0x45, 0xCA, 0x73, 0x9C, 0x9B, 0x94, 0xA5, 0x26,
    0xE5, 0x29, 0x36, 0xDB, 0x6D, 0x9F, 0xFF, 0xD9
};

// Valid 2x2 static GIF89a with transparent index 3: (255,0,0,255), transparent, (0,255,0,255), (0,0,255,255)
constexpr std::uint8_t kGifStatic2x2[] = {
    0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x02, 0x00, 0x02, 0x00, 0x81, 0x00, 0x00, 0xFF, 0x00, 0x00,
    0x00, 0xFF, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x21, 0xF9, 0x04, 0x01, 0x00, 0x00, 0x03,
    0x00, 0x2C, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0x08, 0x07, 0x00, 0x01, 0x0C,
    0x08, 0x20, 0x20, 0x20, 0x00, 0x3B
};

// Valid 2x2 2-frame animated GIF89a: frame 0 red (50ms), frame 1 blue (80ms)
constexpr std::uint8_t kGifAnim2x2[] = {
    0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x02, 0x00, 0x02, 0x00, 0x81, 0x00, 0x00, 0xFF, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0xFF, 0x0B, 0x4E, 0x45, 0x54, 0x53,
    0x43, 0x41, 0x50, 0x45, 0x32, 0x2E, 0x30, 0x03, 0x01, 0x00, 0x00, 0x00, 0x21, 0xF9, 0x04, 0x00,
    0x05, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0x08, 0x06,
    0x00, 0x01, 0x08, 0x04, 0x10, 0x10, 0x00, 0x21, 0xF9, 0x04, 0x01, 0x08, 0x00, 0x01, 0x00, 0x2C,
    0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x81, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x06, 0x00, 0x01, 0x08, 0x04, 0x10, 0x10, 0x00, 0x3B
};

// Build a valid 2x2 32-bit DIB ICO or CUR (type=1 ICO, type=2 CUR with hotspot).
std::vector<std::uint8_t> make_ico_cur_dib(std::uint16_t type, std::uint16_t hx = 0, std::uint16_t hy = 0) {
    // 6-byte ICONDIR + 16-byte ICONDIRENTRY + 40-byte BITMAPINFOHEADER + 16-byte XOR (2x2 BGRA) + 8-byte AND mask
    const std::uint32_t dib_size = 40u + 16u + 8u;
    std::vector<std::uint8_t> buf(22u + dib_size, 0u);
    edk::image::detail::write_le16(buf.data() + 0, 0u);
    edk::image::detail::write_le16(buf.data() + 2, type);
    edk::image::detail::write_le16(buf.data() + 4, 1u);
    buf[6] = 2u; // width
    buf[7] = 2u; // height
    edk::image::detail::write_le16(buf.data() + 10, type == 2u ? hx : 1u);
    edk::image::detail::write_le16(buf.data() + 12, type == 2u ? hy : 32u);
    edk::image::detail::write_le32(buf.data() + 14, dib_size);
    edk::image::detail::write_le32(buf.data() + 18, 22u);

    std::uint8_t* dib = buf.data() + 22u;
    edk::image::detail::write_le32(dib + 0, 40u);
    edk::image::detail::write_le32(dib + 4, 2u);
    edk::image::detail::write_le32(dib + 8, 4u); // 2 * height (XOR + AND)
    edk::image::detail::write_le16(dib + 12, 1u);
    edk::image::detail::write_le16(dib + 14, 32u);

    // Bottom-up XOR rows: row 0 (bottom: y=1) = blue transparent, white opaque; row 1 (top: y=0) = red opaque, green semi
    std::uint8_t* x = dib + 40u;
    // y=1, x=0: (0,0,255,0) in BGRA
    x[0] = 255; x[1] = 0; x[2] = 0; x[3] = 0;
    // y=1, x=1: (255,255,255,255)
    x[4] = 255; x[5] = 255; x[6] = 255; x[7] = 255;
    // y=0, x=0: (255,0,0,255) in BGRA -> B=0, G=0, R=255, A=255
    x[8] = 0; x[9] = 0; x[10] = 255; x[11] = 255;
    // y=0, x=1: (0,255,0,128) in BGRA -> B=0, G=255, R=0, A=128
    x[12] = 0; x[13] = 255; x[14] = 0; x[15] = 128;
    return buf;
}

// Build a valid ICO wrapping embedded PNG bytes (Vista+ style).
std::vector<std::uint8_t> make_ico_embedded_png() {
    const std::uint32_t png_sz = static_cast<std::uint32_t>(sizeof(kPng2x2Alpha));
    std::vector<std::uint8_t> buf(22u + png_sz, 0u);
    edk::image::detail::write_le16(buf.data() + 0, 0u);
    edk::image::detail::write_le16(buf.data() + 2, 1u);
    edk::image::detail::write_le16(buf.data() + 4, 1u);
    buf[6] = 2u;
    buf[7] = 2u;
    edk::image::detail::write_le16(buf.data() + 10, 1u);
    edk::image::detail::write_le16(buf.data() + 12, 32u);
    edk::image::detail::write_le32(buf.data() + 14, png_sz);
    edk::image::detail::write_le32(buf.data() + 18, 22u);
    std::memcpy(buf.data() + 22u, kPng2x2Alpha, png_sz);
    return buf;
}

// Build a valid 2x2 PCX-256 (format 6) with VGA palette.
std::vector<std::uint8_t> make_pcx256_2x2() {
    std::vector<std::uint8_t> buf(128u, 0u);
    buf[0] = 10u; // ZSoft
    buf[1] = 5u;  // v3.0
    buf[2] = 1u;  // RLE
    buf[3] = 8u;  // 8 bpp
    edk::image::detail::write_le16(buf.data() + 8, 1u);  // xmax = 1 -> w = 2
    edk::image::detail::write_le16(buf.data() + 10, 1u); // ymax = 1 -> h = 2
    buf[65] = 1u; // 1 plane
    edk::image::detail::write_le16(buf.data() + 66, 2u); // bytes_per_line = 2
    // Pixel indices: row0=[0,1], row1=[2,3]
    buf.push_back(0u);
    buf.push_back(1u);
    buf.push_back(2u);
    buf.push_back(3u);
    // Palette marker + 256*3 RGB entries
    buf.push_back(0x0Cu);
    const std::size_t pal_start = buf.size();
    buf.resize(pal_start + 768u, 0u);
    buf[pal_start + 0] = 255; // idx 0 = red
    buf[pal_start + 4] = 255; // idx 1 = green
    buf[pal_start + 8] = 255; // idx 2 = blue
    buf[pal_start + 9] = 255; buf[pal_start + 10] = 255; buf[pal_start + 11] = 255; // idx 3 = white
    return buf;
}

// Build a valid 2x2 PCX-1 monochrome (format 7).
std::vector<std::uint8_t> make_pcx1_2x2() {
    std::vector<std::uint8_t> buf(128u, 0u);
    buf[0] = 10u;
    buf[1] = 3u; // version 3 for Pcx1 magic
    buf[2] = 1u;
    buf[3] = 1u; // 1 bpp
    edk::image::detail::write_le16(buf.data() + 8, 1u);
    edk::image::detail::write_le16(buf.data() + 10, 1u);
    buf[65] = 1u;
    edk::image::detail::write_le16(buf.data() + 66, 1u); // bytes_per_line = 1
    // Row 0: bit7=1 (white), bit6=0 (black) -> 0x80
    // Row 1: bit7=0 (black), bit6=1 (white) -> 0x40
    buf.push_back(0x80u);
    buf.push_back(0x40u);
    return buf;
}

edk::abi::notify_ret_t EDK_WINAPI mock_image_notify_sys(
    edk::abi::NotifySys msg,
    edk::abi::notify_param_t p1,
    edk::abi::notify_param_t p2)
{
    bool handled = false;
    const auto r = edk::image::dispatch_notify_image_crossplatform(
        static_cast<edk::abi::NotifyLib>(edk::abi::Raw(msg)), p1, p2, handled);
    return handled ? r : 0u;
}

void test_layer1_cross_platform() {
    using namespace edk::image;

    // PNG（8-bit Alpha）解码与 BMP24/BMP32 编码往返
    {
        int w = 0, h = 0;
        Format f = Format::Unknown;
        ImageRGBA img;
        CHECK(probe_dimensions(kPng2x2Alpha, w, h, &f) && w == 2 && h == 2 && f == Format::Png, "PNG 尺寸探测");
        CHECK(decode(kPng2x2Alpha, img) && img.has_alpha &&
              img.rgba[0] == 255 && img.rgba[3] == 255 && img.rgba[5] == 255 && img.rgba[7] == 128 &&
              img.rgba[10] == 255 && img.rgba[11] == 0 && img.rgba[12] == 255, "PNG 2x2 RGBA 像素");

        const auto bmp24 = encode_bmp24(img, 200, 100, 50);
        ImageRGBA dec24;
        CHECK(sniff_format(bmp24) == Format::Bmp && decode(bmp24, dec24) && !dec24.has_alpha &&
              dec24.rgba[8] == 200 && dec24.rgba[9] == 100 && dec24.rgba[10] == 50, "BMP24 透明像素按背景色铺平");

        const auto bmp32 = encode_bmp32(img);
        ImageRGBA dec32;
        CHECK(decode(bmp32, dec32) && dec32.has_alpha && dec32.rgba[7] == 128 && dec32.rgba[11] == 0, "BMP32 Alpha 往返");
    }

    // JPG、静态透明 GIF、2 帧动画 GIF
    {
        ImageRGBA jpg, gif;
        CHECK(sniff_format(kJpg2x2) == Format::Jpg && decode(kJpg2x2, jpg) &&
              jpg.width == 2 && jpg.height == 2 && !jpg.has_alpha && jpg.rgba[0] > 180 && jpg.rgba[1] < 80, "JPG 解码");

        CHECK(sniff_format(kGifStatic2x2) == Format::Gif && decode(kGifStatic2x2, gif) &&
              gif.has_alpha && gif.rgba[0] == 255 && gif.rgba[7] == 0 && gif.rgba[9] == 255 && gif.rgba[14] == 255,
              "静态透明 GIF 解码");

        AnimatedImage anim;
        CHECK(decode_animation(kGifAnim2x2, anim) && anim.frames.size() == 2 &&
              anim.frames[0].delay_ms == 50 && anim.frames[1].delay_ms == 80 &&
              anim.frames[0].rgba[0] == 255 && anim.frames[1].rgba[2] == 255, "2 帧动画 GIF 帧延迟与像素");
    }

    // ICO（DIB 与内嵌 PNG）及 CUR（热点坐标）
    {
        ImageRGBA ico1, ico2, curImg;
        CHECK(decode(make_ico_cur_dib(1u), ico1, 32) && ico1.format == Format::Ico && ico1.has_alpha &&
              ico1.rgba[0] == 255 && ico1.rgba[7] == 128 && ico1.rgba[11] == 0, "ICO(DIB) 解码");
        CHECK(decode(make_ico_embedded_png(), ico2, 32) && ico2.format == Format::Ico && ico2.has_alpha &&
              ico2.rgba[7] == 128 && ico2.rgba[11] == 0, "ICO(内嵌PNG) 解码");
        CHECK(decode(make_ico_cur_dib(2u, 7u, 9u), curImg, 32) && curImg.format == Format::Cur &&
              curImg.hotspot_x == 7 && curImg.hotspot_y == 9, "CUR 热点坐标保留");
    }

    // PCX-256 (6) 与 PCX-1 单色 (7)
    {
        ImageRGBA p6, p7;
        CHECK(decode(make_pcx256_2x2(), p6) && p6.format == Format::Pcx256 &&
              p6.rgba[0] == 255 && p6.rgba[5] == 255 && p6.rgba[10] == 255 && p6.rgba[12] == 255, "PCX-256 解码");
        CHECK(decode(make_pcx1_2x2(), p7) && p7.format == Format::Pcx1 &&
              p7.rgba[0] == 255 && p7.rgba[4] == 0 && p7.rgba[8] == 0 && p7.rgba[12] == 255, "PCX-1 单色解码");
    }

    // 截断数据、超大尺寸炸弹与 DecodeLimits 限额拒绝
    {
        ImageRGBA bad;
        const std::uint8_t garbage[] = {1, 2, 3, 4, 5, 6, 7, 8};
        CHECK(sniff_format(std::span<const std::uint8_t>{}) == Format::Unknown && !decode(garbage, bad) &&
              !decode(std::span<const std::uint8_t>(kPng2x2Alpha, 20), bad) &&
              !decode(std::span<const std::uint8_t>(kJpg2x2, 16), bad), "空/乱码/截断图像拒绝");

        std::vector<std::uint8_t> pngBomb(std::begin(kPng2x2Alpha), std::end(kPng2x2Alpha));
        pngBomb[16] = 0; pngBomb[17] = 0; pngBomb[18] = 0xFF; pngBomb[19] = 0xFF;
        pngBomb[20] = 0; pngBomb[21] = 0; pngBomb[22] = 0xFF; pngBomb[23] = 0xFF;
        CHECK(!decode(pngBomb, bad), "PNG 65535x65535 尺寸炸弹拒绝");

        std::vector<std::uint8_t> gifBomb(std::begin(kGifAnim2x2), std::end(kGifAnim2x2));
        edk::image::detail::write_le16(gifBomb.data() + 6, 20000u);
        edk::image::detail::write_le16(gifBomb.data() + 8, 20000u);
        AnimatedImage badAnim;
        CHECK(!decode_animation(gifBomb, badAnim), "GIF 20000x20000 尺寸炸弹拒绝");

        DecodeLimits tight{}; tight.max_width = 1u;
        DecodeLimits oneFrame{}; oneFrame.max_gif_frames = 1u;
        CHECK(!decode(kPng2x2Alpha, bad, 32, tight) && !decode_animation(kGifAnim2x2, badAnim, oneFrame),
              "DecodeLimits 宽高与帧数限制");
    }

    // NotifySys / NotifyLib 1030..1032 宿主解码往返
    {
        CHECK(host_get_pic_data_type(&mock_image_notify_sys, kPng2x2Alpha) == Format::Png, "1030 识别格式");
        ImageRGBA hostOut;
        CHECK(host_decode_image_rgba(&mock_image_notify_sys, make_ico_cur_dib(2u, 5u, 6u), hostOut, 32) &&
              hostOut.format == Format::Cur && hostOut.has_alpha && hostOut.hotspot_x == 5 && hostOut.hotspot_y == 6,
              "1031/1032 宿主解码保留 Alpha 与热点");
    }
}

} // namespace

#ifdef _WIN32
#include "edk/os/win32/image.hpp"

namespace {

namespace winui = edk::os::win32;

void test_layer2_win32_image() {
    edk::image::ImageRGBA png;
    CHECK(edk::image::decode(kPng2x2Alpha, png), "Win32 前置 PNG 解码");

    // 预乘与铺平 DIBSection 像素校验
    HBITMAP hPremul = winui::create_hbitmap_premul(png);
    BITMAP bm{};
    if (hPremul && ::GetObjectW(hPremul, sizeof(bm), &bm) && bm.bmBits) {
        const auto* px = static_cast<const std::uint8_t*>(bm.bmBits);
        CHECK(bm.bmWidth == 2 && bm.bmHeight == 2 &&
              px[4] == 0 && px[5] == 128 && px[6] == 0 && px[7] == 128 &&
              px[8] == 0 && px[9] == 0 && px[10] == 0 && px[11] == 0, "预乘 HBITMAP BGRA 像素");
        ::DeleteObject(hPremul);
    } else {
        CHECK(false, "create_hbitmap_premul 失败");
    }

    HBITMAP hFlat = winui::create_hbitmap_flattened(png, RGB(200, 100, 50));
    if (hFlat && ::GetObjectW(hFlat, sizeof(bm), &bm) && bm.bmBits) {
        const auto* px = static_cast<const std::uint8_t*>(bm.bmBits);
        CHECK(px[8] == 50 && px[9] == 100 && px[10] == 200 && px[11] == 255, "铺平 HBITMAP 背景色填充");
        ::DeleteObject(hFlat);
    } else {
        CHECK(false, "create_hbitmap_flattened 失败");
    }

    // NasGetHbitmap (1003) 与 ICO/PNG 转 HICON
    {
        bool handled = false;
        HBITMAP h = reinterpret_cast<HBITMAP>(winui::dispatch_notify_image_win32(
            edk::abi::NotifyLib::NasGetHbitmap, edk::abi::NotifyPtr(kPng2x2Alpha), sizeof(kPng2x2Alpha), handled));
        CHECK(handled && h != nullptr, "1003 NasGetHbitmap(PNG)");
        if (h) ::DeleteObject(h);

        auto check_icon = [](HICON hi, const char* msg) {
            ICONINFO ii{};
            CHECK(hi && ::GetIconInfo(hi, &ii) && ii.fIcon, msg);
            if (ii.hbmColor) ::DeleteObject(ii.hbmColor);
            if (ii.hbmMask) ::DeleteObject(ii.hbmMask);
            if (hi) ::DestroyIcon(hi);
        };
        check_icon(winui::create_hicon_from_bytes(make_ico_cur_dib(1u), 16), "ICO -> HICON");
        check_icon(winui::create_hicon_from_bytes(kPng2x2Alpha, 16), "PNG -> HICON");
    }

    // draw_image 四种模式 + 实际离屏 GdiAlphaBlend 混色校验
    {
        HBITMAP hSrc = winui::create_hbitmap_premul(png);
        void* dstBits = nullptr;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = 8; bmi.bmiHeader.biHeight = -8;
        bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
        HBITMAP hDst = ::CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &dstBits, nullptr, 0);
        HDC memDC = ::CreateCompatibleDC(nullptr);
        HGDIOBJ oldDst = ::SelectObject(memDC, hDst);
        const RECT rc{0, 0, 8, 8};
        const auto* outPx = static_cast<const std::uint8_t*>(dstBits);

        CHECK(winui::draw_image(memDC, hSrc, 2, 2, true, rc, &rc, winui::ImageDrawMode::TopLeft, RGB(0, 0, 200), true),
              "draw_image TopLeft");
        ::GdiFlush();
        const std::uint8_t* row1 = outPx + 8 * 4;
        CHECK(outPx[2] == 255 && outPx[5] >= 120 && outPx[5] <= 136 && outPx[4] >= 90 && outPx[4] <= 110 &&
              row1[0] == 200 && row1[2] == 0, "GdiAlphaBlend 混色与透明背景透出");

        CHECK(winui::draw_image(memDC, hSrc, 2, 2, true, rc, &rc, winui::ImageDrawMode::Tile, RGB(10, 20, 30), true),
              "draw_image Tile");
        ::GdiFlush();
        CHECK(outPx[2 * 4 + 2] == 255, "Tile 平铺重复");

        CHECK(winui::draw_image(memDC, hSrc, 2, 2, true, rc, &rc, winui::ImageDrawMode::CenterFit, RGB(10, 20, 30), true),
              "draw_image CenterFit");
        ::GdiFlush();
        CHECK(outPx[(3 * 8 + 3) * 4 + 2] == 255 && outPx[0] == 30, "CenterFit 居中偏移与边框填充");

        CHECK(winui::draw_image(memDC, hSrc, 2, 2, true, rc, &rc, winui::ImageDrawMode::Stretch, RGB(10, 20, 30), true),
              "draw_image Stretch");

        ::SelectObject(memDC, oldDst);
        ::DeleteDC(memDC);
        ::DeleteObject(hDst);
        ::DeleteObject(hSrc);
    }

    // create_region_from_image（Alpha 剔除与色键剔除）
    {
        HRGN rgnAlpha = winui::create_region_from_image(png, CLR_INVALID);
        CHECK(rgnAlpha && ::PtInRegion(rgnAlpha, 0, 0) && ::PtInRegion(rgnAlpha, 1, 0) &&
              !::PtInRegion(rgnAlpha, 0, 1) && ::PtInRegion(rgnAlpha, 1, 1), "Alpha 区域裁剪");
        if (rgnAlpha) ::DeleteObject(rgnAlpha);

        HRGN rgnKey = winui::create_region_from_image(png, RGB(255, 0, 0));
        CHECK(rgnKey && !::PtInRegion(rgnKey, 0, 0) && ::PtInRegion(rgnKey, 1, 1), "色键区域裁剪");
        if (rgnKey) ::DeleteObject(rgnKey);
    }

    // PicPreviewWnd：PNG、WM_PRINTCLIENT、AutoSize、动画 GIF 定时器翻帧、empty_data、1008 清理
    {
        HWND hHost = winui::create_window(0, "STATIC", "PicHost", WS_POPUP, 0, 0, 200, 200, nullptr, nullptr);
        winui::WindowRegistry reg;
        auto preview = std::make_unique<winui::PicPreviewWnd>();
        auto* rawPreview = preview.get();
        CHECK(rawPreview->create(hHost, RECT{10, 10, 90, 90}, WS_CHILD | WS_VISIBLE | WS_BORDER, 114, RGB(255, 255, 255)) &&
              winui::get_class_name(rawPreview->m_hWnd) == "_EL_PicWnd", "创建 _EL_PicWnd");

        const auto hunit = reg.register_existing(std::move(preview));
        CHECK(hunit != 0 && reg.get_native(hunit) == rawPreview->m_hWnd, "WindowRegistry 注册预览窗");

        rawPreview->set_draw_way(2);
        CHECK(rawPreview->put_data(kPng2x2Alpha) &&
              rawPreview->packed_pic_size() == ((std::int64_t{2} << 32) | 2), "PNG 载入与尺寸打包");

        HDC screenDC = ::GetDC(nullptr), memDC = ::CreateCompatibleDC(screenDC);
        HBITMAP memBmp = ::CreateCompatibleBitmap(screenDC, 80, 80);
        HGDIOBJ old = ::SelectObject(memDC, memBmp);
        ::SendMessageW(rawPreview->m_hWnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(memDC), PRF_CLIENT);
        ::SelectObject(memDC, old); ::DeleteObject(memBmp); ::DeleteDC(memDC); ::ReleaseDC(nullptr, screenDC);

        rawPreview->set_draw_way(3);
        RECT clientRc{};
        ::GetClientRect(rawPreview->m_hWnd, &clientRc);
        CHECK((clientRc.right - clientRc.left) == 2 && (clientRc.bottom - clientRc.top) == 2, "draw_way=3 自动缩放到 2x2");

        CHECK(rawPreview->put_data(kGifAnim2x2) && rawPreview->is_gif() &&
              rawPreview->frame_count() == 2 && rawPreview->is_playing() && rawPreview->current_frame() == 0,
              "动画 GIF 载入播放");
        ::SendMessageW(rawPreview->m_hWnd, WM_TIMER, 0x45444B47u, 0);
        CHECK(rawPreview->current_frame() == 1, "GIF WM_TIMER 步进到帧 1");
        ::SendMessageW(rawPreview->m_hWnd, WM_TIMER, 0x45444B47u, 0);
        CHECK(rawPreview->current_frame() == 0, "GIF WM_TIMER 循环回帧 0");

        rawPreview->empty_data();
        CHECK(rawPreview->pic_size().cx == 0 && rawPreview->frame_count() == 0 && !rawPreview->is_playing(),
              "empty_data 清空状态与定时器");

        HWND picHwnd = rawPreview->m_hWnd;
        CHECK(reg.destroy(hunit, true) && !::IsWindow(picHwnd) && reg.empty(), "1008 销毁预览窗");
        ::DestroyWindow(hHost);
        CHECK(winui::active_parent_reflector_count() == 0, "无反射器泄漏");
    }
}

} // namespace
#endif // _WIN32

int main() {
    test_layer1_cross_platform();
#ifdef _WIN32
    test_layer2_win32_image();
#endif
    std::printf("=== test_edk_image: PASS=%d FAIL=%d ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
