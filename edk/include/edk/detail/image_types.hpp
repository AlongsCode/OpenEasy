#pragma once

// 跨平台图像类型、格式识别、像素转换、BMP 编码、解码器声明与宿主 NotifySys 封装（零 <windows.h> 依赖）。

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

#include "../abi.hpp"

#ifndef EDK_IMAGE_DECL
#if defined(EDK_IMAGE_HEADER_ONLY)
#define EDK_IMAGE_DECL static inline
#else
#define EDK_IMAGE_DECL
#endif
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
// Always-Inline Magic Sniffer, Names, Pixel Converters & BMP Encoders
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
// Decoder API Declarations (Single-TU or Header-Only)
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
// Third-Party NotifySys Helpers (Delegates Decoding to Host)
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
