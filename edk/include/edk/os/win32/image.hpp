#pragma once
#ifndef EDK_OS_WIN32_IMAGE_HPP
#define EDK_OS_WIN32_IMAGE_HPP

// Win32 GDI 图像辅助（DIBSection / HICON / 四模式绘制 / 透明区域 HRGN / NotifyLib 1003+1030..1032 / PicPreviewWnd）。
// 动态查找 Gdi32.dll!GdiAlphaBlend，不链接 msimg32.lib 或 gdiplus.dll。

#ifndef _WIN32
#error "edk/os/win32/image.hpp is Windows-only. Include edk/image.hpp for cross-platform decoding."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "../../image.hpp"
#include "ui_help.hpp"

#if defined(EDK_IMAGE_HEADER_ONLY)
#define EDK_WIN32_IMAGE_LINKAGE static inline
#else
#define EDK_WIN32_IMAGE_LINKAGE inline
#endif

namespace edk::os::win32 {

// Layout modes matching E-Language WinForm / Label `底图方式` (0..3).
// Note: PicPreviewWnd::set_draw_way (CPicWnd) maps way=1 -> Stretch, way=3 -> AutoSize.
enum class ImageDrawMode : int {
    TopLeft   = 0, // 居左上原尺寸
    Tile      = 1, // 平铺
    CenterFit = 2, // 居中保持纵横比不放大
    Stretch   = 3, // 拉伸铺满
};

// ============================================================================
// 1. Dynamic Gdi32.dll!GdiAlphaBlend (Avoids Linking msimg32.lib)
// ============================================================================
inline bool gdi_alpha_blend(
    HDC dst, int dx, int dy, int dw, int dh,
    HDC src, int sx, int sy, int sw, int sh,
    BYTE constAlpha = 255) noexcept
{
    if (!dst || !src || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return false;
    using GdiAlphaBlendFn = BOOL(WINAPI*)(HDC, int, int, int, int, HDC, int, int, int, int, BLENDFUNCTION);
    static const GdiAlphaBlendFn fn = []() noexcept -> GdiAlphaBlendFn {
        HMODULE hGdi = ::GetModuleHandleW(L"gdi32.dll");
        if (!hGdi) return nullptr;
        return reinterpret_cast<GdiAlphaBlendFn>(::GetProcAddress(hGdi, "GdiAlphaBlend"));
    }();
    if (!fn) return false;
    BLENDFUNCTION bf{};
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = constAlpha;
    bf.AlphaFormat = AC_SRC_ALPHA;
    return fn(dst, dx, dy, dw, dh, src, sx, sy, sw, sh, bf) != FALSE;
}

// ============================================================================
// 2. ImageRGBA -> 32-bit Top-Down DIBSection HBITMAP
// ============================================================================
namespace detail {

[[nodiscard]] inline HBITMAP create_topdown_bgra_dib(
    std::uint32_t width,
    std::uint32_t height,
    void** out_bits) noexcept
{
    if (width == 0u || height == 0u || !out_bits) return nullptr;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(width);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(height); // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    *out_bits = nullptr;
    return ::CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, out_bits, nullptr, 0);
}

} // namespace detail

// Creates a 32-bit top-down premultiplied BGRA DIBSection ready for GdiAlphaBlend / BitBlt.
[[nodiscard]] inline HBITMAP create_hbitmap_premul(const edk::image::ImageRGBA& img) noexcept {
    if (img.empty()) return nullptr;
    void* bits = nullptr;
    HBITMAP hbmp = detail::create_topdown_bgra_dib(img.width, img.height, &bits);
    if (!hbmp || !bits) {
        if (hbmp) ::DeleteObject(hbmp);
        return nullptr;
    }
    const std::size_t count = static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height);
    edk::image::rgba_to_bgra_premul(img.rgba, static_cast<std::uint8_t*>(bits), count);
    return hbmp;
}

// Creates a 32-bit top-down opaque BGRA DIBSection composited onto `bg` (safe for GetHBitmap / BS_BITMAP).
[[nodiscard]] inline HBITMAP create_hbitmap_flattened(
    const edk::image::ImageRGBA& img,
    COLORREF bg = RGB(255, 255, 255)) noexcept
{
    if (img.empty()) return nullptr;
    void* bits = nullptr;
    HBITMAP hbmp = detail::create_topdown_bgra_dib(img.width, img.height, &bits);
    if (!hbmp || !bits) {
        if (hbmp) ::DeleteObject(hbmp);
        return nullptr;
    }
    const std::size_t count = static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height);
    edk::image::rgba_to_bgra_flatten(
        img.rgba, static_cast<std::uint8_t*>(bits), count,
        GetRValue(bg), GetGValue(bg), GetBValue(bg));
    return hbmp;
}

// ============================================================================
// 3. HICON / HCURSOR Creation (Native ICO/CUR and PNG/BMP/JPG/GIF -> HICON)
// ============================================================================
[[nodiscard]] inline HICON create_hicon_from_rgba(
    const edk::image::ImageRGBA& img,
    bool as_cursor = false) noexcept
{
    if (img.empty() || img.width > 1024u || img.height > 1024u) return nullptr;
    const std::size_t w = img.width;
    const std::size_t h = img.height;

    void* color_bits = nullptr;
    HBITMAP hColor = detail::create_topdown_bgra_dib(img.width, img.height, &color_bits);
    if (!hColor || !color_bits) {
        if (hColor) ::DeleteObject(hColor);
        return nullptr;
    }

    // CreateIconIndirect expects straight (un-premultiplied) BGRA in the 32-bit color bitmap.
    const std::uint8_t* src = img.rgba.data();
    auto* dst = static_cast<std::uint8_t*>(color_bits);
    const std::size_t pixels = w * h;
    for (std::size_t i = 0; i < pixels; ++i, src += 4, dst += 4) {
        dst[0] = src[2];
        dst[1] = src[1];
        dst[2] = src[0];
        dst[3] = src[3];
    }

    // Build 1-bit AND mask (bit=1 where alpha==0).
    const std::size_t mask_stride = ((w + 15u) / 16u) * 2u; // CreateBitmap requires WORD-aligned rows
    std::vector<std::uint8_t> mask_bits(mask_stride * h, 0u);
    for (std::size_t y = 0; y < h; ++y) {
        std::uint8_t* mrow = mask_bits.data() + y * mask_stride;
        const std::uint8_t* srow = img.rgba.data() + y * w * 4u;
        for (std::size_t x = 0; x < w; ++x) {
            if (srow[x * 4u + 3u] == 0u) {
                mrow[x >> 3] |= static_cast<std::uint8_t>(0x80u >> (x & 7u));
            }
        }
    }
    HBITMAP hMask = ::CreateBitmap(
        static_cast<int>(w), static_cast<int>(h), 1, 1, mask_bits.data());
    if (!hMask) {
        ::DeleteObject(hColor);
        return nullptr;
    }

    ICONINFO ii{};
    ii.fIcon = as_cursor ? FALSE : TRUE;
    ii.xHotspot = as_cursor ? static_cast<DWORD>(img.hotspot_x) : 0u;
    ii.yHotspot = as_cursor ? static_cast<DWORD>(img.hotspot_y) : 0u;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;
    HICON hIcon = ::CreateIconIndirect(&ii);

    ::DeleteObject(hMask);
    ::DeleteObject(hColor);
    return hIcon;
}

EDK_WIN32_IMAGE_LINKAGE HICON create_hicon_from_bytes(
    std::span<const std::uint8_t> data,
    int desired_size = 32)
{
    if (data.empty()) return nullptr;
    const auto fmt = edk::image::sniff_format(data);

    // Fast path for native ICO/CUR: try Win32 CreateIconFromResourceEx first.
    if ((fmt == edk::image::Format::Ico || fmt == edk::image::Format::Cur) && data.size() >= 22u) {
        const std::uint16_t count = edk::image::detail::read_le16(data.data() + 4);
        if (count > 0u && data.size() >= 6u + static_cast<std::size_t>(count) * 16u) {
            const int target = (desired_size > 0) ? desired_size : 32;
            int best_idx = -1;
            int best_score = 0x7FFFFFFF;
            for (std::uint16_t i = 0; i < count; ++i) {
                const std::uint8_t* e = data.data() + 6u + static_cast<std::size_t>(i) * 16u;
                const std::uint32_t bytes = edk::image::detail::read_le32(e + 8);
                const std::uint32_t off = edk::image::detail::read_le32(e + 12);
                if (bytes < 8u || off > data.size() || bytes > data.size() - off) continue;
                const int ew = e[0] ? static_cast<int>(e[0]) : 256;
                const int eh = e[1] ? static_cast<int>(e[1]) : 256;
                const int score = std::abs(ew - target) + std::abs(eh - target);
                if (score < best_score) {
                    best_score = score;
                    best_idx = static_cast<int>(i);
                }
            }
            if (best_idx >= 0) {
                const std::uint8_t* be = data.data() + 6u + static_cast<std::size_t>(best_idx) * 16u;
                const std::uint32_t bytes = edk::image::detail::read_le32(be + 8);
                const std::uint32_t off = edk::image::detail::read_le32(be + 12);
                HICON hIcon = ::CreateIconFromResourceEx(
                    const_cast<PBYTE>(data.data() + off),
                    bytes,
                    TRUE,
                    0x00030000u,
                    target,
                    target,
                    LR_DEFAULTCOLOR);
                if (hIcon) return hIcon;
            }
        }
    }

    // Fallback path (decodes PNG, BMP, JPG, GIF, PCX, or non-standard ICO to HICON).
    edk::image::ImageRGBA img;
    if (!edk::image::decode(data, img, desired_size)) return nullptr;
    return create_hicon_from_rgba(img, false);
}

// ============================================================================
// 4. Unified GDI Drawing Engine (All 4 Modes + GdiAlphaBlend Alpha Support)
// ============================================================================
inline bool draw_image(
    HDC hdc,
    HBITMAP hbmp,
    int imgW,
    int imgH,
    bool hasAlpha,
    const RECT& client,
    const RECT* dirty,
    ImageDrawMode mode,
    COLORREF bgColor = RGB(255, 255, 255),
    bool fillBackground = true) noexcept
{
    if (!hdc) return false;
    const RECT clip = dirty ? *dirty : client;
    const int cw = client.right - client.left;
    const int ch = client.bottom - client.top;
    if (cw <= 0 || ch <= 0) return false;

    auto fill_rect_solid = [&](const RECT& rc) {
        if (rc.right <= rc.left || rc.bottom <= rc.top) return;
        HBRUSH hbr = ::CreateSolidBrush(bgColor);
        if (hbr) {
            ::FillRect(hdc, &rc, hbr);
            ::DeleteObject(hbr);
        }
    };

    if (!hbmp || imgW <= 0 || imgH <= 0) {
        if (fillBackground) fill_rect_solid(clip);
        return false;
    }

    HDC srcDC = ::CreateCompatibleDC(hdc);
    if (!srcDC) return false;
    HGDIOBJ oldBmp = ::SelectObject(srcDC, hbmp);
    if (!oldBmp || oldBmp == HGDI_ERROR) {
        ::DeleteDC(srcDC);
        return false;
    }

    const int prevStretch = ::SetStretchBltMode(hdc, COLORONCOLOR);

    auto blit = [&](int dx, int dy, int dw, int dh) {
        if (dw <= 0 || dh <= 0) return;
        if (hasAlpha) {
            if (!gdi_alpha_blend(hdc, dx, dy, dw, dh, srcDC, 0, 0, imgW, imgH, 255)) {
                ::StretchBlt(hdc, dx, dy, dw, dh, srcDC, 0, 0, imgW, imgH, SRCCOPY);
            }
        } else if (dw == imgW && dh == imgH) {
            ::BitBlt(hdc, dx, dy, dw, dh, srcDC, 0, 0, SRCCOPY);
        } else {
            ::StretchBlt(hdc, dx, dy, dw, dh, srcDC, 0, 0, imgW, imgH, SRCCOPY);
        }
    };

    // If image has alpha, background MUST be painted first behind the translucent pixels.
    if (fillBackground && hasAlpha) {
        fill_rect_solid(clip);
    }

    auto fill_outside = [&](int dx, int dy, int dw, int dh) {
        if (!fillBackground || hasAlpha) return;
        HRGN bgRgn = ::CreateRectRgnIndirect(&clip);
        HRGN imgRgn = ::CreateRectRgn(dx, dy, dx + dw, dy + dh);
        if (bgRgn && imgRgn) {
            ::CombineRgn(bgRgn, bgRgn, imgRgn, RGN_DIFF);
            HBRUSH hbr = ::CreateSolidBrush(bgColor);
            if (hbr) {
                ::FillRgn(hdc, bgRgn, hbr);
                ::DeleteObject(hbr);
            }
        }
        if (imgRgn) ::DeleteObject(imgRgn);
        if (bgRgn) ::DeleteObject(bgRgn);
    };

    switch (mode) {
    case ImageDrawMode::TopLeft:
        blit(client.left, client.top, imgW, imgH);
        fill_outside(client.left, client.top, imgW, imgH);
        break;

    case ImageDrawMode::Tile: {
        const int startX = client.left + ((std::max)(0L, clip.left - client.left) / imgW) * imgW;
        const int startY = client.top + ((std::max)(0L, clip.top - client.top) / imgH) * imgH;
        const int endX = (std::min)(client.right, clip.right);
        const int endY = (std::min)(client.bottom, clip.bottom);
        for (int y = startY; y < endY; y += imgH) {
            for (int x = startX; x < endX; x += imgW) {
                blit(x, y, imgW, imgH);
            }
        }
        break;
    }

    case ImageDrawMode::CenterFit: {
        const double sx = static_cast<double>(cw) / static_cast<double>(imgW);
        const double sy = static_cast<double>(ch) / static_cast<double>(imgH);
        const double scale = (std::min)(1.0, (std::min)(sx, sy));
        const int dw = (std::max)(1, static_cast<int>(std::floor(imgW * scale)));
        const int dh = (std::max)(1, static_cast<int>(std::floor(imgH * scale)));
        const int dx = client.left + (cw - dw) / 2;
        const int dy = client.top + (ch - dh) / 2;
        blit(dx, dy, dw, dh);
        fill_outside(dx, dy, dw, dh);
        break;
    }

    case ImageDrawMode::Stretch:
        blit(client.left, client.top, cw, ch);
        break;
    }

    ::SetStretchBltMode(hdc, prevStretch);
    ::SelectObject(srcDC, oldBmp);
    ::DeleteDC(srcDC);
    return true;
}

inline bool draw_image(
    HDC hdc,
    HBITMAP hbmp,
    int imgW,
    int imgH,
    bool hasAlpha,
    const RECT& client,
    const RECT* dirty,
    int mode,
    COLORREF bgColor = RGB(255, 255, 255),
    bool fillBackground = true) noexcept
{
    const ImageDrawMode m = (mode >= 0 && mode <= 3) ? static_cast<ImageDrawMode>(mode) : ImageDrawMode::TopLeft;
    return draw_image(hdc, hbmp, imgW, imgH, hasAlpha, client, dirty, m, bgColor, fillBackground);
}

// ============================================================================
// 5. ImageRGBA -> HRGN (Window Shape / 置外形图片, Pure GDI ExtCreateRegion)
// ============================================================================
[[nodiscard]] inline HRGN create_region_from_image(
    const edk::image::ImageRGBA& img,
    COLORREF transparentKey = CLR_INVALID) noexcept
{
    if (img.empty()) return nullptr;
    const int w = static_cast<int>(img.width);
    const int h = static_cast<int>(img.height);
    const bool useKey = (transparentKey != CLR_INVALID && transparentKey != 0xFF000000u);
    const std::uint8_t kr = useKey ? GetRValue(transparentKey) : 0u;
    const std::uint8_t kg = useKey ? GetGValue(transparentKey) : 0u;
    const std::uint8_t kb = useKey ? GetBValue(transparentKey) : 0u;

    struct RgnBatch {
        RGNDATAHEADER hdr;
        RECT          runs[2000];
    };

    auto flush = [](HRGN& accum, RgnBatch& batch) -> bool {
        if (batch.hdr.nCount == 0u) return true;
        batch.hdr.nRgnSize = batch.hdr.nCount * static_cast<DWORD>(sizeof(RECT));
        HRGN part = ::ExtCreateRegion(
            nullptr,
            static_cast<DWORD>(sizeof(RGNDATAHEADER)) + batch.hdr.nRgnSize,
            reinterpret_cast<const RGNDATA*>(&batch));
        batch.hdr.nCount = 0u;
        if (!part) return false;
        if (!accum) {
            accum = part;
            return true;
        }
        const int res = ::CombineRgn(accum, accum, part, RGN_OR);
        ::DeleteObject(part);
        return res != ERROR;
    };

    auto is_transparent = [&](const std::uint8_t* px) noexcept -> bool {
        if (px[3] == 0u) return true;
        if (useKey && px[0] == kr && px[1] == kg && px[2] == kb) return true;
        return false;
    };

    RgnBatch batch{};
    batch.hdr.dwSize = sizeof(RGNDATAHEADER);
    batch.hdr.iType = RDH_RECTANGLES;
    HRGN result = nullptr;

    for (int y = 0; y < h; ++y) {
        const std::uint8_t* row = img.rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4u;
        int x = 0;
        while (x < w) {
            while (x < w && is_transparent(row + static_cast<std::size_t>(x) * 4u)) ++x;
            if (x >= w) break;
            const int left = x++;
            while (x < w && !is_transparent(row + static_cast<std::size_t>(x) * 4u)) ++x;
            RECT run{ left, y, x, y + 1 };
            if (batch.hdr.nCount == 0u) {
                batch.hdr.rcBound = run;
            } else {
                ::UnionRect(&batch.hdr.rcBound, &batch.hdr.rcBound, &run);
            }
            batch.runs[batch.hdr.nCount++] = run;
            if (batch.hdr.nCount == 2000u) {
                if (!flush(result, batch)) {
                    if (result) ::DeleteObject(result);
                    return nullptr;
                }
            }
        }
    }

    if (!flush(result, batch)) {
        if (result) ::DeleteObject(result);
        return nullptr;
    }
    return result ? result : ::CreateRectRgn(0, 0, 0, 0);
}

// ============================================================================
// 6. Win32 NotifyLib Image Service Dispatcher (1003 + 1030..1032)
// ============================================================================
EDK_WIN32_IMAGE_LINKAGE edk::abi::notify_ret_t dispatch_notify_image_win32(
    edk::abi::NotifyLib code,
    edk::abi::notify_param_t dwParam1,
    edk::abi::notify_param_t dwParam2,
    bool& handled)
{
    if (code == edk::abi::NotifyLib::NasGetHbitmap) {
        handled = true;
        const auto* ptr = reinterpret_cast<const std::uint8_t*>(dwParam1);
        const auto bytes = static_cast<std::size_t>(dwParam2);
        if (!ptr || bytes == 0u) return 0u;
        edk::image::ImageRGBA img;
        if (!edk::image::decode(std::span<const std::uint8_t>(ptr, bytes), img)) return 0u;
        HBITMAP hbmp = create_hbitmap_flattened(img, RGB(255, 255, 255));
        return hbmp ? edk::abi::NotifyPtr(hbmp) : 0u;
    }
    return edk::image::dispatch_notify_image_crossplatform(code, dwParam1, dwParam2, handled);
}

// ============================================================================
// 7. Win32 PicPreviewWnd (GDI + SetTimer Animated GIF)
// ============================================================================
class PicPreviewWnd : public UnitBase {
public:
    PicPreviewWnd() noexcept = default;
    ~PicPreviewWnd() override {
        clear_frames();
    }

    PicPreviewWnd(const PicPreviewWnd&) = delete;
    PicPreviewWnd& operator=(const PicPreviewWnd&) = delete;

    bool create(
        HWND hParent,
        const RECT& bounds,
        DWORD style = WS_CHILD | WS_VISIBLE | WS_BORDER,
        UINT id = 0,
        COLORREF bgColor = RGB(255, 255, 255))
    {
        stop_timer();
        clear_frames();
        bg_color_ = bgColor;

        if (!ensure_window_class()) return false;
        const int w = (std::max)(0, static_cast<int>(bounds.right - bounds.left));
        const int h = (std::max)(0, static_cast<int>(bounds.bottom - bounds.top));
        HWND hWnd = create_child_window(
            0, "_EL_PicWnd", "", style,
            bounds.left, bounds.top, w, h, hParent, id);
        if (!hWnd) return false;
        if (!attach_hwnd(hWnd, hParent)) {
            ::DestroyWindow(hWnd);
            return false;
        }
        return true;
    }

    void set_bg_color(COLORREF bgColor) noexcept {
        bg_color_ = bgColor;
        if (m_hWnd && ::IsWindow(m_hWnd)) {
            ::InvalidateRect(m_hWnd, nullptr, FALSE);
        }
    }

    // CPicWnd draw way: 0=TopLeft, 1=Stretch, 2=CenterFit, 3=AutoSize.
    void set_draw_way(int way) noexcept {
        if (way < 0 || way > 3) return;
        draw_way_ = way;
        if (draw_way_ == 3) {
            auto_size_window();
        }
        if (m_hWnd && ::IsWindow(m_hWnd)) {
            ::InvalidateRect(m_hWnd, nullptr, FALSE);
        }
    }

    [[nodiscard]] int draw_way() const noexcept { return draw_way_; }

    bool put_data(std::span<const std::uint8_t> data) {
        if (data.empty()) {
            empty_data();
            return true;
        }
        stop_timer();
        clear_frames();

        const auto fmt = edk::image::sniff_format(data);
        if (fmt == edk::image::Format::Unknown) {
            invalidate();
            return false;
        }

        if (fmt == edk::image::Format::Gif) {
            edk::image::AnimatedImage anim;
            if (edk::image::decode_animation(data, anim) && !anim.empty()) {
                pic_w_ = static_cast<int>(anim.width);
                pic_h_ = static_cast<int>(anim.height);
                is_gif_ = true;
                frames_.reserve(anim.frames.size());
                for (const auto& f : anim.frames) {
                    edk::image::ImageRGBA tmp;
                    tmp.width = anim.width;
                    tmp.height = anim.height;
                    tmp.format = edk::image::Format::Gif;
                    tmp.has_alpha = f.has_alpha;
                    tmp.rgba = f.rgba;
                    HBITMAP bmp = create_hbitmap_premul(tmp);
                    if (!bmp) {
                        clear_frames();
                        invalidate();
                        return false;
                    }
                    const UINT clamped = static_cast<UINT>((std::max)(20u, f.delay_ms));
                    frames_.push_back(FrameBitmap{ bmp, clamped, f.has_alpha });
                }
                current_frame_ = 0;
                if (draw_way_ == 3) auto_size_window();
                if (frames_.size() > 1u) play();
                invalidate();
                return true;
            }
        }

        edk::image::ImageRGBA img;
        if (!edk::image::decode(data, img) || img.empty()) {
            invalidate();
            return false;
        }
        HBITMAP bmp = create_hbitmap_premul(img);
        if (!bmp) {
            invalidate();
            return false;
        }
        pic_w_ = static_cast<int>(img.width);
        pic_h_ = static_cast<int>(img.height);
        is_gif_ = (img.format == edk::image::Format::Gif);
        frames_.push_back(FrameBitmap{ bmp, 100u, img.has_alpha });
        current_frame_ = 0;
        if (draw_way_ == 3) auto_size_window();
        invalidate();
        return true;
    }

    void empty_data() noexcept {
        stop_timer();
        clear_frames();
        invalidate();
    }

    void play() noexcept {
        if (frames_.size() <= 1u || !m_hWnd || !::IsWindow(m_hWnd)) return;
        playing_ = true;
        schedule_current_frame_timer();
    }

    void stop() noexcept {
        playing_ = false;
        stop_timer();
    }

    [[nodiscard]] bool is_gif() const noexcept { return is_gif_; }
    [[nodiscard]] bool is_playing() const noexcept { return playing_ && timer_active_; }
    [[nodiscard]] std::size_t frame_count() const noexcept { return frames_.size(); }
    [[nodiscard]] std::size_t current_frame() const noexcept { return current_frame_; }

    [[nodiscard]] SIZE pic_size() const noexcept {
        return SIZE{ pic_w_, pic_h_ };
    }

    // Exact packed 64-bit return format expected by IDE GetPicSize (cx in low 32 bits, cy in high 32 bits).
    [[nodiscard]] std::int64_t packed_pic_size() const noexcept {
        return static_cast<std::int64_t>(static_cast<std::uint32_t>(pic_w_)) |
               (static_cast<std::int64_t>(static_cast<std::uint32_t>(pic_h_)) << 32);
    }

protected:
    bool on_message(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result) override {
        switch (msg) {
        case WM_ERASEBKGND:
            result = 1;
            return true;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = ::BeginPaint(hWnd, &ps);
            if (hdc) {
                paint_to_dc(hWnd, hdc, &ps.rcPaint);
                ::EndPaint(hWnd, &ps);
            }
            result = 0;
            return true;
        }

        case WM_PRINTCLIENT: {
            if (wParam != 0) {
                RECT rc{};
                ::GetClientRect(hWnd, &rc);
                paint_to_dc(hWnd, reinterpret_cast<HDC>(wParam), &rc);
            }
            result = 0;
            return true;
        }

        case WM_TIMER: {
            if (wParam == kGifTimerId && playing_ && frames_.size() > 1u) {
                stop_timer();
                current_frame_ = (current_frame_ + 1u) % frames_.size();
                invalidate();
                schedule_current_frame_timer();
                result = 0;
                return true;
            }
            break;
        }

        default:
            break;
        }
        return UnitBase::on_message(hWnd, msg, wParam, lParam, result);
    }

    void on_nc_destroy(HWND) override {
        playing_ = false;
        timer_active_ = false;
        clear_frames();
    }

private:
    static constexpr UINT_PTR kGifTimerId = 0x45444B47u; // 'EDKG'

    struct FrameBitmap {
        HBITMAP hbmp      = nullptr;
        UINT    delay_ms  = 100u;
        bool    has_alpha = false;
    };

    static bool ensure_window_class() {
        static CustomWindowClass s_cls;
        if (!s_cls.valid()) {
            s_cls.register_class(
                "_EL_PicWnd",
                &::DefWindowProcW,
                nullptr,
                CS_HREDRAW | CS_VREDRAW,
                static_cast<HBRUSH>(::GetStockObject(NULL_BRUSH)));
        }
        return s_cls.valid();
    }

    void paint_to_dc(HWND hWnd, HDC hdc, const RECT* dirty) const noexcept {
        RECT client{};
        ::GetClientRect(hWnd, &client);
        if (frames_.empty()) {
            HBRUSH hbr = ::CreateSolidBrush(bg_color_);
            if (hbr) {
                ::FillRect(hdc, dirty ? dirty : &client, hbr);
                ::DeleteObject(hbr);
            }
            return;
        }
        const auto& f = frames_[current_frame_ % frames_.size()];
        ImageDrawMode mode = ImageDrawMode::TopLeft;
        if (draw_way_ == 1) mode = ImageDrawMode::Stretch;
        else if (draw_way_ == 2) mode = ImageDrawMode::CenterFit;
        draw_image(hdc, f.hbmp, pic_w_, pic_h_, f.has_alpha, client, dirty, mode, bg_color_, true);
    }

    void auto_size_window() noexcept {
        if (!m_hWnd || !::IsWindow(m_hWnd) || pic_w_ <= 0 || pic_h_ <= 0) return;
        RECT rc{ 0, 0, pic_w_, pic_h_ };
        const DWORD style = static_cast<DWORD>(::GetWindowLongPtrW(m_hWnd, GWL_STYLE));
        const DWORD exStyle = static_cast<DWORD>(::GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE));
        ::AdjustWindowRectEx(&rc, style, FALSE, exStyle);
        ::SetWindowPos(
            m_hWnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void schedule_current_frame_timer() noexcept {
        if (!m_hWnd || !::IsWindow(m_hWnd) || frames_.size() <= 1u) return;
        const UINT delay = (std::max)(20u, frames_[current_frame_ % frames_.size()].delay_ms);
        if (::SetTimer(m_hWnd, kGifTimerId, delay, nullptr) != 0) {
            timer_active_ = true;
        }
    }

    void stop_timer() noexcept {
        if (timer_active_ && m_hWnd && ::IsWindow(m_hWnd)) {
            ::KillTimer(m_hWnd, kGifTimerId);
        }
        timer_active_ = false;
    }

    void clear_frames() noexcept {
        for (auto& f : frames_) {
            if (f.hbmp) ::DeleteObject(f.hbmp);
        }
        frames_.clear();
        pic_w_ = 0;
        pic_h_ = 0;
        current_frame_ = 0;
        is_gif_ = false;
    }

    void invalidate() const noexcept {
        if (m_hWnd && ::IsWindow(m_hWnd)) {
            ::InvalidateRect(m_hWnd, nullptr, FALSE);
        }
    }

    std::vector<FrameBitmap> frames_;
    int         pic_w_         = 0;
    int         pic_h_         = 0;
    int         draw_way_      = 0;
    std::size_t current_frame_ = 0;
    COLORREF    bg_color_      = RGB(255, 255, 255);
    bool        is_gif_        = false;
    bool        playing_       = false;
    bool        timer_active_  = false;
};

} // namespace edk::os::win32

#endif // EDK_OS_WIN32_IMAGE_HPP
