#pragma once

// 跨平台图像解码器实现体（由 edk/image.hpp 在定义 EDK_IMAGE_IMPLEMENTATION 或 EDK_IMAGE_HEADER_ONLY 时引入）。

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <span>

#include "image_types.hpp"
#include "image_stb_wrap.hpp"
#include "image_formats.hpp"

#ifndef EDK_IMAGE_IMPL_DEFINED_IN_THIS_TU
#define EDK_IMAGE_IMPL_DEFINED_IN_THIS_TU

namespace edk::image {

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
