#pragma once
#ifndef EDK_IMAGE_HPP
#define EDK_IMAGE_HPP

// 跨平台图像解码器（基于内置 stb_image.h 及自带 ICO/CUR/PCX 解码与 BMP 编码），格式码 0..8 对应原版 GetPicDataType。
// 编译模式：
//   - 单 TU 模式：全工程仅一个 .cpp 在 include 前定义 EDK_IMAGE_IMPLEMENTATION
//   - 纯头文件模式：include 前定义 EDK_IMAGE_HEADER_ONLY（解码函数使用内部链接，避免静态库符号冲突）

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "abi.hpp"

#if defined(EDK_IMAGE_HEADER_ONLY)
#define EDK_IMAGE_DECL static inline
#else
#define EDK_IMAGE_DECL
#endif

namespace edk::image {

// 格式编号与原版 GetPicDataType (0..8) 一致
enum class Format : std::int32_t {
    Unknown = 0,
    Jpg     = 1,
    Bmp     = 2,
    Ico     = 3,
    Cur     = 4,
    Gif     = 5,
    Pcx256  = 6,
    Pcx1    = 7,
    Png     = 8,
};

struct DecodeLimits {
    std::uint32_t max_width       = 16384u;
    std::uint32_t max_height      = 16384u;
    std::uint64_t max_pixels      = 64ull * 1024ull * 1024ull;  // 64M pixels
    std::uint32_t max_gif_frames  = 2048u;
    std::size_t   max_total_bytes = 256ull * 1024ull * 1024ull; // 256 MiB
};

struct ImageRGBA {
    std::uint32_t             width     = 0;
    std::uint32_t             height    = 0;
    Format                    format    = Format::Unknown;
    bool                      has_alpha = false;
    std::uint16_t             hotspot_x = 0; // CUR hotspot X
    std::uint16_t             hotspot_y = 0; // CUR hotspot Y
    std::vector<std::uint8_t> rgba;          // Top-down straight RGBA8888 (width * height * 4)

    [[nodiscard]] bool empty() const noexcept {
        return width == 0 || height == 0 || rgba.empty();
    }

    void clear() noexcept {
        width = 0;
        height = 0;
        format = Format::Unknown;
        has_alpha = false;
        hotspot_x = 0;
        hotspot_y = 0;
        rgba.clear();
    }
};

struct AnimationFrame {
    std::vector<std::uint8_t> rgba;       // Full composited RGBA8888 canvas frame
    std::uint32_t             delay_ms  = 100u;
    bool                      has_alpha = false;
};

struct AnimatedImage {
    std::uint32_t               width  = 0;
    std::uint32_t               height = 0;
    std::vector<AnimationFrame> frames;

    [[nodiscard]] bool empty() const noexcept {
        return width == 0 || height == 0 || frames.empty();
    }

    void clear() noexcept {
        width = 0;
        height = 0;
        frames.clear();
    }
};

// ============================================================================
// 2. Always-Inline Magic Sniffer, Names, Pixel Converters & BMP Encoders
// ============================================================================
[[nodiscard]] inline Format sniff_format(std::span<const std::uint8_t> data) noexcept {
    if (data.size() < 6u) return Format::Unknown;
    const std::uint8_t* p = data.data();
    if (p[0] == 'B' && p[1] == 'M') return Format::Bmp;
    if (p[0] == 0xFFu && p[1] == 0xD8u) return Format::Jpg;
    if (p[0] == 0x89u && p[1] == 'P' && p[2] == 'N' && p[3] == 'G') return Format::Png;
    if (p[0] == 0u && p[1] == 0u && p[3] == 0u && (p[4] != 0u || p[5] != 0u)) {
        if (p[2] == 1u) return Format::Ico;
        if (p[2] == 2u) return Format::Cur;
    }
    if (p[0] == 'G' && p[1] == 'I' && p[2] == 'F' && p[3] == '8' &&
        (p[4] == '7' || p[4] == '9') && p[5] == 'a') {
        return Format::Gif;
    }
    if (p[0] == 10u && p[2] == 1u) {
        if (p[1] <= 5u && p[3] == 8u) return Format::Pcx256;
        if (p[1] == 3u && p[3] == 1u) return Format::Pcx1;
    }
    return Format::Unknown;
}

[[nodiscard]] inline Format sniff_format(const std::uint8_t* data, std::size_t bytes) noexcept {
    return (data && bytes > 0u) ? sniff_format(std::span<const std::uint8_t>(data, bytes)) : Format::Unknown;
}

[[nodiscard]] inline constexpr const char* format_name_utf8(Format fmt) noexcept {
    switch (fmt) {
    case Format::Jpg:    return "JPG图片";
    case Format::Bmp:    return "BMP图片";
    case Format::Ico:    return "图标";
    case Format::Cur:    return "鼠标指针";
    case Format::Gif:    return "GIF图片";
    case Format::Pcx256: return "256色PCX图片";
    case Format::Pcx1:   return "单色PCX图片";
    case Format::Png:    return "PNG图片";
    default:             return "无效图片";
    }
}

[[nodiscard]] inline constexpr const char* file_filter_utf8() noexcept {
    return "所有图片文件 (*.JPG;*.PNG;*.BMP;*.GIF;*.ICO;*.CUR)|*.JPG;*.PNG;*.BMP;*.GIF;*.ICO;*.CUR|"
           "JPG图片 (*.JPG)|*.JPG|"
           "PNG图片 (*.PNG)|*.PNG|"
           "BMP图片 (*.BMP)|*.BMP|"
           "GIF图片 (*.GIF)|*.GIF|"
           "图标 (*.ICO)|*.ICO|"
           "鼠标指针 (*.CUR)|*.CUR|"
           "所有文件 (*.*)|*.*||";
}

[[nodiscard]] inline constexpr const char* support_pic_names_utf8() noexcept {
    return "JPG图片、PNG图片、BMP图片、GIF图片、图标、鼠标指针";
}

// Convert straight RGBA8888 to premultiplied BGRA8888.
// Matches Win32 CreateDIBSection (GdiAlphaBlend) and little-endian Cairo CAIRO_FORMAT_ARGB32.
inline void rgba_to_bgra_premul(
    std::span<const std::uint8_t> rgba,
    std::uint8_t* dst_bgra,
    std::size_t pixel_count) noexcept
{
    if (!dst_bgra || pixel_count == 0u) return;
    const std::size_t max_pixels = rgba.size() / 4u;
    const std::size_t n = (pixel_count < max_pixels) ? pixel_count : max_pixels;
    const std::uint8_t* s = rgba.data();
    std::uint8_t* d = dst_bgra;
    for (std::size_t i = 0; i < n; ++i, s += 4, d += 4) {
        const std::uint32_t a = s[3];
        if (a == 255u) {
            d[0] = s[2];
            d[1] = s[1];
            d[2] = s[0];
            d[3] = 255u;
        } else if (a == 0u) {
            d[0] = 0u;
            d[1] = 0u;
            d[2] = 0u;
            d[3] = 0u;
        } else {
            d[0] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(s[2]) * a + 127u) / 255u);
            d[1] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(s[1]) * a + 127u) / 255u);
            d[2] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(s[0]) * a + 127u) / 255u);
            d[3] = static_cast<std::uint8_t>(a);
        }
    }
}

// Composite straight RGBA8888 over opaque background (bg_r, bg_g, bg_b) into opaque BGRA8888.
inline void rgba_to_bgra_flatten(
    std::span<const std::uint8_t> rgba,
    std::uint8_t* dst_bgra,
    std::size_t pixel_count,
    std::uint8_t bg_r,
    std::uint8_t bg_g,
    std::uint8_t bg_b) noexcept
{
    if (!dst_bgra || pixel_count == 0u) return;
    const std::size_t max_pixels = rgba.size() / 4u;
    const std::size_t n = (pixel_count < max_pixels) ? pixel_count : max_pixels;
    const std::uint8_t* s = rgba.data();
    std::uint8_t* d = dst_bgra;
    for (std::size_t i = 0; i < n; ++i, s += 4, d += 4) {
        const std::uint32_t a = s[3];
        if (a == 255u) {
            d[0] = s[2];
            d[1] = s[1];
            d[2] = s[0];
            d[3] = 255u;
        } else if (a == 0u) {
            d[0] = bg_b;
            d[1] = bg_g;
            d[2] = bg_r;
            d[3] = 255u;
        } else {
            const std::uint32_t inv = 255u - a;
            d[0] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(s[2]) * a + static_cast<std::uint32_t>(bg_b) * inv + 127u) / 255u);
            d[1] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(s[1]) * a + static_cast<std::uint32_t>(bg_g) * inv + 127u) / 255u);
            d[2] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(s[0]) * a + static_cast<std::uint32_t>(bg_r) * inv + 127u) / 255u);
            d[3] = 255u;
        }
    }
}

namespace detail {

inline void write_le16(std::uint8_t* p, std::uint16_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
}

inline void write_le32(std::uint8_t* p, std::uint32_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
}

[[nodiscard]] inline std::uint16_t read_le16(const std::uint8_t* p) noexcept {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(p[0]) | (static_cast<std::uint16_t>(p[1]) << 8));
}

[[nodiscard]] inline std::uint32_t read_le32(const std::uint8_t* p) noexcept {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

[[nodiscard]] inline std::int32_t read_le32s(const std::uint8_t* p) noexcept {
    return static_cast<std::int32_t>(read_le32(p));
}

[[nodiscard]] inline bool check_limits(
    std::uint64_t w,
    std::uint64_t h,
    std::uint64_t frames,
    const DecodeLimits& limits) noexcept
{
    if (w == 0u || h == 0u || frames == 0u) return false;
    if (w > limits.max_width || h > limits.max_height) return false;
    if (frames > limits.max_gif_frames) return false;
    if (w > limits.max_pixels / h) return false;
    const std::uint64_t pixels = w * h;
    if (pixels > limits.max_pixels) return false;
    if (pixels > static_cast<std::uint64_t>((std::numeric_limits<std::size_t>::max)()) / 4u) return false;
    const std::uint64_t frame_bytes = pixels * 4u;
    if (frames > static_cast<std::uint64_t>(limits.max_total_bytes) / frame_bytes) return false;
    return true;
}

[[nodiscard]] inline bool scan_has_alpha(std::span<const std::uint8_t> rgba) noexcept {
    const std::size_t n = rgba.size() / 4u;
    const std::uint8_t* p = rgba.data();
    for (std::size_t i = 0; i < n; ++i) {
        if (p[i * 4u + 3u] != 255u) return true;
    }
    return false;
}

} // namespace detail

// Pure-C++ 24-bit bottom-up Windows BMP encoder (alpha flattened over bg_r/g/b).
[[nodiscard]] inline std::vector<std::uint8_t> encode_bmp24(
    const ImageRGBA& img,
    std::uint8_t bg_r = 255u,
    std::uint8_t bg_g = 255u,
    std::uint8_t bg_b = 255u)
{
    if (img.empty() || img.width > 16384u || img.height > 16384u) return {};
    const std::size_t w = img.width;
    const std::size_t h = img.height;
    if (img.rgba.size() < w * h * 4u) return {};

    const std::size_t row_stride = (w * 3u + 3u) & ~std::size_t{3u};
    const std::size_t pixel_bytes = row_stride * h;
    const std::size_t total_bytes = 54u + pixel_bytes;
    if (total_bytes > 0x7FFFFFFFu) return {};

    std::vector<std::uint8_t> out(total_bytes, 0u);
    out[0] = 'B';
    out[1] = 'M';
    detail::write_le32(out.data() + 2, static_cast<std::uint32_t>(total_bytes));
    detail::write_le32(out.data() + 10, 54u);
    detail::write_le32(out.data() + 14, 40u);
    detail::write_le32(out.data() + 18, static_cast<std::uint32_t>(w));
    detail::write_le32(out.data() + 22, static_cast<std::uint32_t>(h));
    detail::write_le16(out.data() + 26, 1u);
    detail::write_le16(out.data() + 28, 24u);
    detail::write_le32(out.data() + 34, static_cast<std::uint32_t>(pixel_bytes));

    for (std::size_t y = 0; y < h; ++y) {
        const std::uint8_t* src = img.rgba.data() + (h - 1u - y) * w * 4u;
        std::uint8_t* dst = out.data() + 54u + y * row_stride;
        for (std::size_t x = 0; x < w; ++x, src += 4, dst += 3) {
            const std::uint32_t a = src[3];
            if (a == 255u) {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
            } else if (a == 0u) {
                dst[0] = bg_b;
                dst[1] = bg_g;
                dst[2] = bg_r;
            } else {
                const std::uint32_t inv = 255u - a;
                dst[0] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(src[2]) * a + static_cast<std::uint32_t>(bg_b) * inv + 127u) / 255u);
                dst[1] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(src[1]) * a + static_cast<std::uint32_t>(bg_g) * inv + 127u) / 255u);
                dst[2] = static_cast<std::uint8_t>((static_cast<std::uint32_t>(src[0]) * a + static_cast<std::uint32_t>(bg_r) * inv + 127u) / 255u);
            }
        }
    }
    return out;
}

// Pure-C++ 32-bit bottom-up Windows BMPv4 encoder (BI_BITFIELDS + explicit BGRA masks, preserves 8-bit alpha).
[[nodiscard]] inline std::vector<std::uint8_t> encode_bmp32(const ImageRGBA& img) {
    if (img.empty() || img.width > 16384u || img.height > 16384u) return {};
    const std::size_t w = img.width;
    const std::size_t h = img.height;
    if (img.rgba.size() < w * h * 4u) return {};

    constexpr std::size_t kFileHdr = 14u;
    constexpr std::size_t kDibV4Hdr = 108u; // BITMAPV4HEADER
    constexpr std::size_t kOffBits = kFileHdr + kDibV4Hdr;
    const std::size_t row_stride = w * 4u;
    const std::size_t pixel_bytes = row_stride * h;
    const std::size_t total_bytes = kOffBits + pixel_bytes;
    if (total_bytes > 0x7FFFFFFFu) return {};

    std::vector<std::uint8_t> out(total_bytes, 0u);
    out[0] = 'B';
    out[1] = 'M';
    detail::write_le32(out.data() + 2, static_cast<std::uint32_t>(total_bytes));
    detail::write_le32(out.data() + 10, static_cast<std::uint32_t>(kOffBits));
    detail::write_le32(out.data() + 14, static_cast<std::uint32_t>(kDibV4Hdr));
    detail::write_le32(out.data() + 18, static_cast<std::uint32_t>(w));
    detail::write_le32(out.data() + 22, static_cast<std::uint32_t>(h));
    detail::write_le16(out.data() + 26, 1u);
    detail::write_le16(out.data() + 28, 32u);
    detail::write_le32(out.data() + 30, 3u); // BI_BITFIELDS
    detail::write_le32(out.data() + 34, static_cast<std::uint32_t>(pixel_bytes));
    detail::write_le32(out.data() + 54, 0x00FF0000u); // bV4RedMask
    detail::write_le32(out.data() + 58, 0x0000FF00u); // bV4GreenMask
    detail::write_le32(out.data() + 62, 0x000000FFu); // bV4BlueMask
    detail::write_le32(out.data() + 66, 0xFF000000u); // bV4AlphaMask
    detail::write_le32(out.data() + 70, 0x73524742u); // LCS_sRGB ('sRGB')

    for (std::size_t y = 0; y < h; ++y) {
        const std::uint8_t* src = img.rgba.data() + (h - 1u - y) * row_stride;
        std::uint8_t* dst = out.data() + kOffBits + y * row_stride;
        for (std::size_t x = 0; x < w; ++x, src += 4, dst += 4) {
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
        }
    }
    return out;
}

// ============================================================================
// 3. Decoder API Declarations (Single-TU or Header-Only)
// ============================================================================
EDK_IMAGE_DECL bool probe_dimensions(
    std::span<const std::uint8_t> data,
    int& width,
    int& height,
    Format* out_format = nullptr,
    int desired_icon_size = 32) noexcept;

EDK_IMAGE_DECL bool decode(
    std::span<const std::uint8_t> data,
    ImageRGBA& out,
    int desired_icon_size = 32,
    const DecodeLimits& limits = {});

EDK_IMAGE_DECL bool decode_animation(
    std::span<const std::uint8_t> data,
    AnimatedImage& out,
    const DecodeLimits& limits = {});

// Cross-platform NotifyLib dispatcher for NasGetPicDataType (1030),
// NasDecodeImageRgba (1031), and NasFreeDecodedImage (1032).
EDK_IMAGE_DECL edk::abi::notify_ret_t dispatch_notify_image_crossplatform(
    edk::abi::NotifyLib code,
    edk::abi::notify_param_t dwParam1,
    edk::abi::notify_param_t dwParam2,
    bool& handled);

// ============================================================================
// 4. Third-Party NotifySys Helpers (Delegates Decoding to Host)
// ============================================================================
[[nodiscard]] inline Format host_get_pic_data_type(
    edk::abi::pfn_notify_sys_t notifySys,
    std::span<const std::uint8_t> data) noexcept
{
    if (!notifySys || data.empty()) return Format::Unknown;
    const auto r = notifySys(
        edk::abi::NotifySys::NasGetPicDataType,
        edk::abi::NotifyPtr(data.data()),
        static_cast<edk::abi::notify_param_t>(data.size()));
    if (r == edk::abi::nr_err || r > 8u) return Format::Unknown;
    return static_cast<Format>(static_cast<std::int32_t>(r));
}

[[nodiscard]] inline bool host_decode_image_rgba(
    edk::abi::pfn_notify_sys_t notifySys,
    std::span<const std::uint8_t> data,
    ImageRGBA& out,
    int desired_icon_size = 32)
{
    out.clear();
    if (!notifySys || data.empty() || data.size() > 0xFFFFFFFFu) return false;

    edk::abi::image_decode_request req{};
    req.data = data.data();
    req.size = static_cast<std::uint32_t>(data.size());
    req.desired_icon_size = static_cast<std::int32_t>(desired_icon_size);

    edk::abi::decoded_image_rgba raw{};
    const auto ok = notifySys(
        edk::abi::NotifySys::NasDecodeImageRgba,
        edk::abi::NotifyPtr(&req),
        edk::abi::NotifyPtr(&raw));
    if (ok == 0u || ok == edk::abi::nr_err || !raw.rgba || raw.width == 0u || raw.height == 0u) {
        if (raw.rgba) {
            notifySys(edk::abi::NotifySys::NasFreeDecodedImage, edk::abi::NotifyPtr(&raw), 0);
        }
        return false;
    }

    const std::uint64_t total = static_cast<std::uint64_t>(raw.width) * static_cast<std::uint64_t>(raw.height) * 4ull;
    bool copied = false;
    if (total <= 256ull * 1024ull * 1024ull) {
        out.width = raw.width;
        out.height = raw.height;
        out.format = static_cast<Format>(raw.format);
        out.has_alpha = (raw.has_alpha != 0u);
        out.hotspot_x = raw.hotspot_x;
        out.hotspot_y = raw.hotspot_y;
        out.rgba.assign(raw.rgba, raw.rgba + static_cast<std::size_t>(total));
        copied = true;
    }
    notifySys(edk::abi::NotifySys::NasFreeDecodedImage, edk::abi::NotifyPtr(&raw), 0);
    return copied;
}

} // namespace edk::image

// ============================================================================
// 5. Implementation Section (Instantiated in Single TU or Header-Only Mode)
// ============================================================================
#if defined(EDK_IMAGE_IMPLEMENTATION) || defined(EDK_IMAGE_HEADER_ONLY)

#ifndef EDK_IMAGE_IMPL_DEFINED_IN_THIS_TU
#define EDK_IMAGE_IMPL_DEFINED_IN_THIS_TU

// Include vendored stb_image.h with local warning suppression and static linkage.
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push, 0)
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif

#ifndef STB_IMAGE_STATIC
#define STB_IMAGE_STATIC
#endif
#ifndef STBI_NO_STDIO
#define STBI_NO_STDIO
#endif
#ifndef STBI_ONLY_JPEG
#define STBI_ONLY_JPEG
#endif
#ifndef STBI_ONLY_PNG
#define STBI_ONLY_PNG
#endif
#ifndef STBI_ONLY_BMP
#define STBI_ONLY_BMP
#endif
#ifndef STBI_ONLY_GIF
#define STBI_ONLY_GIF
#endif
#ifndef STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#endif

#include "detail/stb_image.h"

#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(pop)
#elif defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace edk::image {

namespace detail {

// Fast pre-scan of GIF frame count & canvas size before allocating frames.
static inline bool prescan_gif_frames(
    std::span<const std::uint8_t> data,
    std::uint32_t& out_w,
    std::uint32_t& out_h,
    std::uint32_t& out_frames,
    std::uint32_t max_frames) noexcept
{
    out_w = 0;
    out_h = 0;
    out_frames = 0;
    if (data.size() < 14u) return false;
    const std::uint8_t* p = data.data();
    const std::uint8_t* end = p + data.size();
    if (!((std::memcmp(p, "GIF87a", 6) == 0) || (std::memcmp(p, "GIF89a", 6) == 0))) {
        return false;
    }
    out_w = read_le16(p + 6);
    out_h = read_le16(p + 8);
    const std::uint8_t packed = p[10];
    p += 13;
    if (packed & 0x80u) {
        const std::size_t gct = static_cast<std::size_t>(3u) * (static_cast<std::size_t>(1u) << ((packed & 7u) + 1u));
        if (static_cast<std::size_t>(end - p) < gct) return false;
        p += gct;
    }

    auto skip_subblocks = [&](const std::uint8_t*& cur) -> bool {
        while (cur < end) {
            const std::uint8_t sz = *cur++;
            if (sz == 0u) return true;
            if (static_cast<std::size_t>(end - cur) < sz) return false;
            cur += sz;
        }
        return false;
    };

    while (p < end) {
        const std::uint8_t intro = *p++;
        if (intro == 0x3Bu) break; // Trailer
        if (intro == 0x21u) {      // Extension
            if (p >= end) break;
            ++p; // label
            if (!skip_subblocks(p)) break;
        } else if (intro == 0x2Cu) { // Image Descriptor
            if (static_cast<std::size_t>(end - p) < 10u) break;
            const std::uint8_t img_packed = p[8];
            p += 9;
            if (img_packed & 0x80u) {
                const std::size_t lct = static_cast<std::size_t>(3u) * (static_cast<std::size_t>(1u) << ((img_packed & 7u) + 1u));
                if (static_cast<std::size_t>(end - p) < lct) break;
                p += lct;
            }
            if (p >= end) break;
            ++p; // LZW minimum code size
            ++out_frames;
            if (out_frames > max_frames) return false;
            if (!skip_subblocks(p)) break;
        } else if (intro == 0x00u) {
            continue; // stray padding byte
        } else {
            break;
        }
    }
    return out_w > 0u && out_h > 0u && out_frames > 0u;
}

// Pure-C++ PCX decoder (type 6: 8-bit 256-color / 24-bit 3-plane; type 7: 1-bit mono).
static inline bool probe_pcx(std::span<const std::uint8_t> data, int& w, int& h, Format* out_fmt) noexcept {
    if (data.size() < 128u) return false;
    const std::uint8_t* p = data.data();
    if (p[0] != 10u || p[1] > 5u || p[2] != 1u) return false;
    const int xmin = static_cast<int>(read_le16(p + 4));
    const int ymin = static_cast<int>(read_le16(p + 6));
    const int xmax = static_cast<int>(read_le16(p + 8));
    const int ymax = static_cast<int>(read_le16(p + 10));
    if (xmax < xmin || ymax < ymin) return false;
    w = xmax - xmin + 1;
    h = ymax - ymin + 1;
    if (out_fmt) {
        *out_fmt = (p[3] == 1u && p[65] == 1u) ? Format::Pcx1 : Format::Pcx256;
    }
    return true;
}

static inline bool decode_pcx(
    std::span<const std::uint8_t> data,
    ImageRGBA& out,
    const DecodeLimits& limits)
{
    int iw = 0, ih = 0;
    Format fmt = Format::Unknown;
    if (!probe_pcx(data, iw, ih, &fmt)) return false;
    if (!check_limits(static_cast<std::uint64_t>(iw), static_cast<std::uint64_t>(ih), 1u, limits)) return false;

    const std::uint8_t* p = data.data();
    const std::uint8_t bpp = p[3];
    const std::uint8_t planes = p[65];
    const std::size_t bytes_per_line = read_le16(p + 66);
    if (planes == 0u || bytes_per_line == 0u) return false;
    if (!((bpp == 1u && planes == 1u) || (bpp == 8u && (planes == 1u || planes == 3u)))) return false;

    const std::size_t w = static_cast<std::size_t>(iw);
    const std::size_t h = static_cast<std::size_t>(ih);
    if (bpp == 1u && bytes_per_line * 8u < w) return false;
    if (bpp == 8u && bytes_per_line < w) return false;
    if (bytes_per_line > static_cast<std::size_t>(limits.max_width) * 4u) return false;

    const std::size_t scan_bytes = bytes_per_line * static_cast<std::size_t>(planes);
    std::vector<std::uint8_t> decoded(scan_bytes * h, 0u);
    const std::uint8_t* cur = p + 128u;
    const std::uint8_t* end = p + data.size();

    for (std::size_t y = 0; y < h; ++y) {
        std::uint8_t* row = decoded.data() + y * scan_bytes;
        std::size_t pos = 0;
        while (pos < scan_bytes) {
            if (cur >= end) return false;
            std::uint8_t v = *cur++;
            std::size_t count = 1u;
            if ((v & 0xC0u) == 0xC0u) {
                count = static_cast<std::size_t>(v & 0x3Fu);
                if (cur >= end) return false;
                v = *cur++;
            }
            if (count == 0u) continue;
            const std::size_t take = (std::min)(count, scan_bytes - pos);
            std::memset(row + pos, v, take);
            pos += take;
        }
    }

    out.clear();
    out.width = static_cast<std::uint32_t>(w);
    out.height = static_cast<std::uint32_t>(h);
    out.format = fmt;
    out.has_alpha = false;
    out.rgba.resize(w * h * 4u);

    if (bpp == 1u && planes == 1u) {
        for (std::size_t y = 0; y < h; ++y) {
            const std::uint8_t* row = decoded.data() + y * scan_bytes;
            std::uint8_t* dst = out.rgba.data() + y * w * 4u;
            for (std::size_t x = 0; x < w; ++x, dst += 4) {
                const bool bit = ((row[x >> 3] >> (7u - (x & 7u))) & 1u) != 0u;
                const std::uint8_t c = bit ? 255u : 0u;
                dst[0] = c;
                dst[1] = c;
                dst[2] = c;
                dst[3] = 255u;
            }
        }
        return true;
    }

    if (bpp == 8u && planes == 3u) {
        for (std::size_t y = 0; y < h; ++y) {
            const std::uint8_t* rrow = decoded.data() + y * scan_bytes;
            const std::uint8_t* grow = rrow + bytes_per_line;
            const std::uint8_t* brow = grow + bytes_per_line;
            std::uint8_t* dst = out.rgba.data() + y * w * 4u;
            for (std::size_t x = 0; x < w; ++x, dst += 4) {
                dst[0] = rrow[x];
                dst[1] = grow[x];
                dst[2] = brow[x];
                dst[3] = 255u;
            }
        }
        return true;
    }

    // 8-bit 256-color palette (769 bytes at end starting with 0x0C, or grayscale fallback).
    std::uint8_t palette[256 * 3];
    if (data.size() >= 128u + 769u && *(end - 769) == 0x0Cu) {
        std::memcpy(palette, end - 768, 768u);
    } else if (cur < end && *cur == 0x0Cu && static_cast<std::size_t>(end - cur - 1) >= 768u) {
        std::memcpy(palette, cur + 1, 768u);
    } else {
        for (int i = 0; i < 256; ++i) {
            palette[i * 3 + 0] = static_cast<std::uint8_t>(i);
            palette[i * 3 + 1] = static_cast<std::uint8_t>(i);
            palette[i * 3 + 2] = static_cast<std::uint8_t>(i);
        }
    }

    for (std::size_t y = 0; y < h; ++y) {
        const std::uint8_t* row = decoded.data() + y * scan_bytes;
        std::uint8_t* dst = out.rgba.data() + y * w * 4u;
        for (std::size_t x = 0; x < w; ++x, dst += 4) {
            const std::size_t idx = static_cast<std::size_t>(row[x]) * 3u;
            dst[0] = palette[idx + 0];
            dst[1] = palette[idx + 1];
            dst[2] = palette[idx + 2];
            dst[3] = 255u;
        }
    }
    return true;
}

// Pure-C++ ICO / CUR selector & decoder (handles both embedded PNG and DIB XOR+AND frames).
struct IcoSelection {
    std::uint32_t offset      = 0;
    std::uint32_t bytes       = 0;
    std::uint32_t entry_w     = 0;
    std::uint32_t entry_h     = 0;
    std::uint16_t hotspot_x   = 0;
    std::uint16_t hotspot_y   = 0;
    Format        format      = Format::Unknown;
};

static inline bool select_ico_cur_entry(
    std::span<const std::uint8_t> data,
    int desired_size,
    IcoSelection& sel) noexcept
{
    if (data.size() < 6u) return false;
    const std::uint8_t* p = data.data();
    const std::uint16_t reserved = read_le16(p + 0);
    const std::uint16_t type     = read_le16(p + 2);
    const std::uint16_t count    = read_le16(p + 4);
    if (reserved != 0u || (type != 1u && type != 2u) || count == 0u) return false;
    if (data.size() < 6u + static_cast<std::size_t>(count) * 16u) return false;

    const int target = (desired_size > 0) ? desired_size : 32;
    int best_idx = -1;
    int best_dist = (std::numeric_limits<int>::max)();
    int best_bpp = -1;

    for (std::uint16_t i = 0; i < count; ++i) {
        const std::uint8_t* e = p + 6u + static_cast<std::size_t>(i) * 16u;
        const std::uint32_t bytes  = read_le32(e + 8);
        const std::uint32_t offset = read_le32(e + 12);
        if (bytes < 8u || offset > data.size() || bytes > data.size() - offset) continue;
        const int ew = (e[0] == 0u) ? 256 : static_cast<int>(e[0]);
        const int eh = (e[1] == 0u) ? 256 : static_cast<int>(e[1]);
        const int dist = std::abs(ew - target) + std::abs(eh - target);
        const int bpp = (type == 1u) ? static_cast<int>(read_le16(e + 6)) : 32;
        if (dist < best_dist || (dist == best_dist && bpp > best_bpp)) {
            best_dist = dist;
            best_bpp = bpp;
            best_idx = static_cast<int>(i);
        }
    }
    if (best_idx < 0) return false;

    const std::uint8_t* be = p + 6u + static_cast<std::size_t>(best_idx) * 16u;
    sel.entry_w = (be[0] == 0u) ? 256u : static_cast<std::uint32_t>(be[0]);
    sel.entry_h = (be[1] == 0u) ? 256u : static_cast<std::uint32_t>(be[1]);
    sel.hotspot_x = (type == 2u) ? read_le16(be + 4) : 0u;
    sel.hotspot_y = (type == 2u) ? read_le16(be + 6) : 0u;
    sel.bytes = read_le32(be + 8);
    sel.offset = read_le32(be + 12);
    sel.format = (type == 1u) ? Format::Ico : Format::Cur;
    return true;
}

static inline bool decode_ico_dib_frame(
    std::span<const std::uint8_t> frame,
    const IcoSelection& sel,
    ImageRGBA& out,
    const DecodeLimits& limits)
{
    if (frame.size() < 40u) return false;
    const std::uint8_t* p = frame.data();
    const std::uint32_t header_size = read_le32(p + 0);
    if (header_size < 40u || header_size > frame.size()) return false;

    const std::int32_t raw_w = read_le32s(p + 4);
    const std::int32_t raw_h = read_le32s(p + 8);
    const std::uint16_t bpp  = read_le16(p + 14);
    const std::uint32_t comp = read_le32(p + 16);
    const std::uint32_t clr_used = read_le32(p + 32);
    if (raw_w <= 0 || raw_h == 0) return false;
    if (comp != 0u && comp != 3u) return false; // BI_RGB or BI_BITFIELDS
    if (bpp != 1u && bpp != 4u && bpp != 8u && bpp != 24u && bpp != 32u) return false;

    const bool top_down = (raw_h < 0);
    const std::uint32_t abs_h = static_cast<std::uint32_t>(top_down ? -static_cast<std::int64_t>(raw_h) : raw_h);
    const std::uint32_t w = static_cast<std::uint32_t>(raw_w);
    // In ICO/CUR DIBs, biHeight is normally 2 * actual height (XOR bitmap + AND mask).
    std::uint32_t h = abs_h;
    bool has_and_mask = false;
    if (abs_h == sel.entry_h * 2u || (abs_h % 2u == 0u && abs_h >= 2u)) {
        const std::uint32_t half_h = abs_h / 2u;
        const std::size_t xor_row = ((static_cast<std::size_t>(w) * bpp + 31u) / 32u) * 4u;
        const std::size_t and_row = ((static_cast<std::size_t>(w) + 31u) / 32u) * 4u;
        const std::size_t pal_entries = (bpp <= 8u) ? (clr_used ? clr_used : (1u << bpp)) : 0u;
        const std::size_t needed_with_mask = static_cast<std::size_t>(header_size) + pal_entries * 4u + (xor_row + and_row) * half_h;
        if (needed_with_mask <= frame.size()) {
            h = half_h;
            has_and_mask = true;
        }
    }
    if (!check_limits(w, h, 1u, limits)) return false;

    std::size_t pal_count = 0;
    if (bpp <= 8u) {
        pal_count = (clr_used != 0u) ? static_cast<std::size_t>(clr_used) : (static_cast<std::size_t>(1u) << bpp);
        if (pal_count > 256u) return false;
    }
    const std::size_t pal_bytes = pal_count * 4u;
    const std::size_t xor_stride = ((static_cast<std::size_t>(w) * bpp + 31u) / 32u) * 4u;
    const std::size_t xor_bytes = xor_stride * h;
    const std::size_t and_stride = ((static_cast<std::size_t>(w) + 31u) / 32u) * 4u;
    const std::size_t and_bytes = has_and_mask ? (and_stride * h) : 0u;

    const std::size_t xor_offset = static_cast<std::size_t>(header_size) + pal_bytes;
    if (xor_offset > frame.size() || xor_bytes > frame.size() - xor_offset) return false;
    const std::size_t and_offset = xor_offset + xor_bytes;
    if (has_and_mask && and_bytes > frame.size() - and_offset) {
        has_and_mask = false;
    }

    const std::uint8_t* pal = p + header_size;
    const std::uint8_t* xor_bits = p + xor_offset;
    const std::uint8_t* and_bits = has_and_mask ? (p + and_offset) : nullptr;

    out.clear();
    out.width = w;
    out.height = h;
    out.format = sel.format;
    out.hotspot_x = sel.hotspot_x;
    out.hotspot_y = sel.hotspot_y;
    out.rgba.resize(static_cast<std::size_t>(w) * h * 4u);

    bool any_nonzero_alpha_32 = false;
    if (bpp == 32u) {
        for (std::size_t y = 0; y < h && !any_nonzero_alpha_32; ++y) {
            const std::uint8_t* row = xor_bits + y * xor_stride;
            for (std::size_t x = 0; x < w; ++x) {
                if (row[x * 4u + 3u] != 0u) {
                    any_nonzero_alpha_32 = true;
                    break;
                }
            }
        }
    }

    for (std::size_t y = 0; y < h; ++y) {
        const std::size_t src_y = top_down ? y : (h - 1u - y);
        const std::uint8_t* xrow = xor_bits + src_y * xor_stride;
        const std::uint8_t* arow = and_bits ? (and_bits + src_y * and_stride) : nullptr;
        std::uint8_t* dst = out.rgba.data() + y * w * 4u;

        for (std::size_t x = 0; x < w; ++x, dst += 4) {
            std::uint8_t r = 0, g = 0, b = 0, a = 255;
            if (bpp == 32u) {
                b = xrow[x * 4u + 0u];
                g = xrow[x * 4u + 1u];
                r = xrow[x * 4u + 2u];
                a = any_nonzero_alpha_32 ? xrow[x * 4u + 3u] : 255u;
            } else if (bpp == 24u) {
                b = xrow[x * 3u + 0u];
                g = xrow[x * 3u + 1u];
                r = xrow[x * 3u + 2u];
            } else if (bpp == 8u) {
                const std::size_t idx = xrow[x];
                if (idx < pal_count) {
                    b = pal[idx * 4u + 0u];
                    g = pal[idx * 4u + 1u];
                    r = pal[idx * 4u + 2u];
                }
            } else if (bpp == 4u) {
                const std::uint8_t byte = xrow[x >> 1];
                const std::size_t idx = (x & 1u) ? (byte & 0x0Fu) : ((byte >> 4) & 0x0Fu);
                if (idx < pal_count) {
                    b = pal[idx * 4u + 0u];
                    g = pal[idx * 4u + 1u];
                    r = pal[idx * 4u + 2u];
                }
            } else { // 1-bit
                const std::size_t idx = (xrow[x >> 3] >> (7u - (x & 7u))) & 1u;
                if (idx < pal_count) {
                    b = pal[idx * 4u + 0u];
                    g = pal[idx * 4u + 1u];
                    r = pal[idx * 4u + 2u];
                }
            }

            if (arow && !(bpp == 32u && any_nonzero_alpha_32)) {
                const bool masked = ((arow[x >> 3] >> (7u - (x & 7u))) & 1u) != 0u;
                if (masked) {
                    r = g = b = a = 0u;
                }
            }
            dst[0] = r;
            dst[1] = g;
            dst[2] = b;
            dst[3] = a;
        }
    }

    out.has_alpha = scan_has_alpha(out.rgba);
    return true;
}

static inline bool decode_ico_cur(
    std::span<const std::uint8_t> data,
    ImageRGBA& out,
    int desired_icon_size,
    const DecodeLimits& limits)
{
    IcoSelection sel{};
    if (!select_ico_cur_entry(data, desired_icon_size, sel)) return false;

    const std::span<const std::uint8_t> frame = data.subspan(sel.offset, sel.bytes);
    if (frame.size() >= 8u &&
        frame[0] == 0x89u && frame[1] == 'P' && frame[2] == 'N' && frame[3] == 'G') {
        if (frame.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return false;
        int w = 0, h = 0, comp = 0;
        if (!stbi_info_from_memory(frame.data(), static_cast<int>(frame.size()), &w, &h, &comp)) {
            return false;
        }
        if (w <= 0 || h <= 0 || !check_limits(static_cast<std::uint64_t>(w), static_cast<std::uint64_t>(h), 1u, limits)) {
            return false;
        }
        stbi_uc* pixels = stbi_load_from_memory(frame.data(), static_cast<int>(frame.size()), &w, &h, &comp, 4);
        if (!pixels) return false;
        out.clear();
        out.width = static_cast<std::uint32_t>(w);
        out.height = static_cast<std::uint32_t>(h);
        out.format = sel.format;
        out.hotspot_x = sel.hotspot_x;
        out.hotspot_y = sel.hotspot_y;
        const std::size_t nbytes = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
        out.rgba.assign(pixels, pixels + nbytes);
        stbi_image_free(pixels);
        out.has_alpha = scan_has_alpha(out.rgba);
        return true;
    }

    return decode_ico_dib_frame(frame, sel, out, limits);
}

} // namespace detail

EDK_IMAGE_DECL bool probe_dimensions(
    std::span<const std::uint8_t> data,
    int& width,
    int& height,
    Format* out_format,
    int desired_icon_size) noexcept
{
    width = 0;
    height = 0;
    const Format fmt = sniff_format(data);
    if (out_format) *out_format = fmt;
    if (fmt == Format::Unknown) return false;

    if (fmt == Format::Pcx256 || fmt == Format::Pcx1) {
        return detail::probe_pcx(data, width, height, out_format);
    }

    if (fmt == Format::Ico || fmt == Format::Cur) {
        detail::IcoSelection sel{};
        if (!detail::select_ico_cur_entry(data, desired_icon_size, sel)) return false;
        const auto frame = data.subspan(sel.offset, sel.bytes);
        if (frame.size() >= 8u && frame[0] == 0x89u && frame[1] == 'P' && frame[2] == 'N' && frame[3] == 'G') {
            int comp = 0;
            if (frame.size() <= static_cast<std::size_t>((std::numeric_limits<int>::max)()) &&
                stbi_info_from_memory(frame.data(), static_cast<int>(frame.size()), &width, &height, &comp)) {
                return width > 0 && height > 0;
            }
            return false;
        }
        if (frame.size() >= 12u) {
            const std::int32_t rw = detail::read_le32s(frame.data() + 4);
            const std::int32_t rh = detail::read_le32s(frame.data() + 8);
            if (rw > 0 && rh != 0) {
                const std::uint32_t abs_h = static_cast<std::uint32_t>(rh < 0 ? -static_cast<std::int64_t>(rh) : rh);
                width = static_cast<int>(rw);
                height = static_cast<int>((abs_h == sel.entry_h * 2u || abs_h >= 2u) ? (abs_h / 2u) : abs_h);
                return width > 0 && height > 0;
            }
        }
        width = static_cast<int>(sel.entry_w);
        height = static_cast<int>(sel.entry_h);
        return width > 0 && height > 0;
    }

    if (data.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return false;
    int comp = 0;
    if (!stbi_info_from_memory(data.data(), static_cast<int>(data.size()), &width, &height, &comp)) {
        width = 0;
        height = 0;
        return false;
    }
    return width > 0 && height > 0;
}

EDK_IMAGE_DECL bool decode(
    std::span<const std::uint8_t> data,
    ImageRGBA& out,
    int desired_icon_size,
    const DecodeLimits& limits)
{
    out.clear();
    const Format fmt = sniff_format(data);
    if (fmt == Format::Unknown) return false;

    if (fmt == Format::Ico || fmt == Format::Cur) {
        return detail::decode_ico_cur(data, out, desired_icon_size, limits);
    }

    if (fmt == Format::Pcx256 || fmt == Format::Pcx1) {
        return detail::decode_pcx(data, out, limits);
    }

    if (data.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return false;
    int w = 0, h = 0, comp = 0;
    if (!stbi_info_from_memory(data.data(), static_cast<int>(data.size()), &w, &h, &comp)) {
        return false;
    }
    if (w <= 0 || h <= 0 ||
        !detail::check_limits(static_cast<std::uint64_t>(w), static_cast<std::uint64_t>(h), 1u, limits)) {
        return false;
    }

    stbi_uc* pixels = stbi_load_from_memory(data.data(), static_cast<int>(data.size()), &w, &h, &comp, 4);
    if (!pixels) return false;
    if (w <= 0 || h <= 0 ||
        !detail::check_limits(static_cast<std::uint64_t>(w), static_cast<std::uint64_t>(h), 1u, limits)) {
        stbi_image_free(pixels);
        return false;
    }

    const std::size_t nbytes = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
    out.width = static_cast<std::uint32_t>(w);
    out.height = static_cast<std::uint32_t>(h);
    out.format = fmt;
    out.rgba.assign(pixels, pixels + nbytes);
    stbi_image_free(pixels);
    out.has_alpha = detail::scan_has_alpha(out.rgba);
    return true;
}

EDK_IMAGE_DECL bool decode_animation(
    std::span<const std::uint8_t> data,
    AnimatedImage& out,
    const DecodeLimits& limits)
{
    out.clear();
    if (sniff_format(data) != Format::Gif) return false;
    if (data.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return false;

    std::uint32_t pre_w = 0, pre_h = 0, pre_frames = 0;
    if (!detail::prescan_gif_frames(data, pre_w, pre_h, pre_frames, limits.max_gif_frames)) {
        return false;
    }
    if (!detail::check_limits(pre_w, pre_h, pre_frames, limits)) {
        return false;
    }

    int* delays = nullptr;
    int w = 0, h = 0, z = 0, comp = 0;
    stbi_uc* raw = stbi_load_gif_from_memory(
        data.data(), static_cast<int>(data.size()), &delays, &w, &h, &z, &comp, 4);
    if (!raw) {
        if (delays) std::free(delays);
        return false;
    }
    if (w <= 0 || h <= 0 || z <= 0 ||
        !detail::check_limits(static_cast<std::uint64_t>(w), static_cast<std::uint64_t>(h), static_cast<std::uint64_t>(z), limits)) {
        stbi_image_free(raw);
        if (delays) std::free(delays);
        return false;
    }

    const std::size_t frame_bytes = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
    out.width = static_cast<std::uint32_t>(w);
    out.height = static_cast<std::uint32_t>(h);
    out.frames.resize(static_cast<std::size_t>(z));
    for (int i = 0; i < z; ++i) {
        auto& f = out.frames[static_cast<std::size_t>(i)];
        const stbi_uc* src = raw + static_cast<std::size_t>(i) * frame_bytes;
        f.rgba.assign(src, src + frame_bytes);
        const int d = (delays && delays[i] > 0) ? delays[i] : 100;
        f.delay_ms = static_cast<std::uint32_t>(d);
        f.has_alpha = detail::scan_has_alpha(f.rgba);
    }

    stbi_image_free(raw);
    if (delays) std::free(delays);
    return true;
}

EDK_IMAGE_DECL edk::abi::notify_ret_t dispatch_notify_image_crossplatform(
    edk::abi::NotifyLib code,
    edk::abi::notify_param_t dwParam1,
    edk::abi::notify_param_t dwParam2,
    bool& handled)
{
    switch (code) {
    case edk::abi::NotifyLib::NasGetPicDataType: {
        handled = true;
        const auto* ptr = reinterpret_cast<const std::uint8_t*>(dwParam1);
        const auto bytes = static_cast<std::size_t>(dwParam2);
        return static_cast<edk::abi::notify_ret_t>(static_cast<std::int32_t>(sniff_format(ptr, bytes)));
    }

    case edk::abi::NotifyLib::NasDecodeImageRgba: {
        handled = true;
        const auto* req = reinterpret_cast<const edk::abi::image_decode_request*>(dwParam1);
        auto* out = reinterpret_cast<edk::abi::decoded_image_rgba*>(dwParam2);
        if (!req || !out || !req->data || req->size == 0u) return 0u;
        std::memset(out, 0, sizeof(*out));

        ImageRGBA decoded;
        const int icon_sz = (req->desired_icon_size > 0) ? req->desired_icon_size : 32;
        if (!decode(std::span<const std::uint8_t>(req->data, req->size), decoded, icon_sz) || decoded.empty()) {
            return 0u;
        }
        auto* buf = new (std::nothrow) std::uint8_t[decoded.rgba.size()];
        if (!buf) return 0u;
        std::memcpy(buf, decoded.rgba.data(), decoded.rgba.size());

        out->rgba = buf;
        out->width = decoded.width;
        out->height = decoded.height;
        out->format = static_cast<std::int32_t>(decoded.format);
        out->has_alpha = decoded.has_alpha ? 1u : 0u;
        out->hotspot_x = decoded.hotspot_x;
        out->hotspot_y = decoded.hotspot_y;
        return 1u;
    }

    case edk::abi::NotifyLib::NasFreeDecodedImage: {
        handled = true;
        auto* out = reinterpret_cast<edk::abi::decoded_image_rgba*>(dwParam1);
        if (!out) return 0u;
        delete[] out->rgba;
        std::memset(out, 0, sizeof(*out));
        return 1u;
    }

    default:
        handled = false;
        return edk::abi::nr_ok;
    }
}

} // namespace edk::image

#endif // EDK_IMAGE_IMPL_DEFINED_IN_THIS_TU
#endif // EDK_IMAGE_IMPLEMENTATION || EDK_IMAGE_HEADER_ONLY

#endif // EDK_IMAGE_HPP
