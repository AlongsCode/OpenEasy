#pragma once

// 纯 C++ GIF 帧数预扫、PCX（256 色 / 单色）与 ICO / CUR（内嵌 PNG 与 DIB XOR+AND）解码实现。

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <vector>

#include "image_types.hpp"
#include "image_stb_wrap.hpp"

namespace edk::image::detail {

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

} // namespace edk::image::detail
