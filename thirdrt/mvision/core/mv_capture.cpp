#include "mvision.hpp"
#include <gdiplus.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdiplus.lib")

namespace mv {

// ---- Encoding Utilities ----
bool is_valid_utf8(std::string_view s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    std::size_t n = s.size();
    for (std::size_t i = 0; i < n;) {
        unsigned char c = p[i];
        if (c < 0x80) { ++i; continue; }
        int len = 0;
        if ((c & 0xE0) == 0xC0) { len = 2; if (c < 0xC2) return false; }
        else if ((c & 0xF0) == 0xE0) { len = 3; }
        else if ((c & 0xF8) == 0xF0) { len = 4; if (c > 0xF4) return false; }
        else return false;
        if (i + len > n) return false;
        for (int k = 1; k < len; ++k) {
            if ((p[i + k] & 0xC0) != 0x80) return false;
        }
        if (len == 3 && c == 0xE0 && p[i + 1] < 0xA0) return false;
        if (len == 3 && c == 0xED && p[i + 1] >= 0xA0) return false;
        if (len == 4 && c == 0xF0 && p[i + 1] < 0x90) return false;
        if (len == 4 && c == 0xF4 && p[i + 1] >= 0x90) return false;
        i += len;
    }
    return true;
}

std::wstring str_to_wide(std::string_view s) {
    if (s.empty()) return {};
    UINT cp = is_valid_utf8(s) ? CP_UTF8 : 936;
    DWORD flags = (cp == CP_UTF8) ? MB_ERR_INVALID_CHARS : 0;
    int n = MultiByteToWideChar(cp, flags, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0 && cp == CP_UTF8) {
        cp = CP_ACP;
        n = MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    }
    if (n <= 0) return {};
    std::wstring w(n, L'\0');
    MultiByteToWideChar(cp, (cp == CP_UTF8) ? MB_ERR_INVALID_CHARS : 0,
                        s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string wide_to_utf8(std::wstring_view w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string wide_to_gbk(std::wstring_view w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(936, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(n, '\0');
    WideCharToMultiByte(936, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string gbk_to_utf8(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(936, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::string(s);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(936, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return wide_to_utf8(w);
}

std::string utf8_to_gbk(std::string_view s) {
    if (s.empty()) return {};
    return wide_to_gbk(str_to_wide(s));
}

// ---- ImageBGRA Helpers ----
void ImageBGRA::clear_alpha() noexcept {
    if (empty()) return;
    for (int y = 0; y < height; ++y) {
        std::uint8_t* p = data.data() + static_cast<std::size_t>(y) * stride;
        for (int x = 0; x < width; ++x) p[x * 4 + 3] = 0;
    }
}

void ImageBGRA::to_gray_inplace() noexcept {
    if (empty()) return;
    for (int y = 0; y < height; ++y) {
        std::uint32_t* r = row(y);
        for (int x = 0; x < width; ++x) {
            std::uint32_t px = r[x];
            unsigned b = px & 0xFFu;
            unsigned g = (px >> 8) & 0xFFu;
            unsigned rd = (px >> 16) & 0xFFu;
            unsigned gray = (85u * (b + g + rd)) >> 8;
            r[x] = gray | (gray << 8) | (gray << 16);
        }
    }
}

// ---- Encrypted Resource Format (ROOM XOR interop) ----
bool is_encrypted_res(const std::uint8_t* data, std::size_t size) noexcept {
    if (!data || size < 8) return false;
    return data[0] == 'D' && data[1] == 'S' && data[2] == 'D' && data[3] == 'M';
}

bool decrypt_res(std::vector<std::uint8_t>& buf, std::string_view pwd, std::size_t& out_offset, std::size_t& out_len) {
    if (buf.size() < 8 || !is_encrypted_res(buf.data(), buf.size())) return false;
    if (pwd.empty() || pwd.size() > 64) return false;
    std::uint8_t tag[4] = {buf[4], buf[5], buf[6], buf[7]};
    for (int i = 0; i < 4; ++i) tag[i] ^= static_cast<std::uint8_t>(pwd[i % pwd.size()]);
    if (std::memcmp(tag, "ROOM", 4) == 0) {
        std::size_t payload = buf.size() - 8;
        for (std::size_t i = 0; i < payload; ++i) {
            buf[8 + i] ^= static_cast<std::uint8_t>(pwd[i % pwd.size()]);
        }
        out_offset = 8;
        out_len = payload;
        return true;
    }
    return false;
}

bool encrypt_res(const std::uint8_t* data, std::size_t size, std::string_view pwd, std::vector<std::uint8_t>& out) {
    if (!data || pwd.empty() || pwd.size() > 64) return false;
    out.resize(8 + size);
    out[0] = 'D'; out[1] = 'S'; out[2] = 'D'; out[3] = 'M';
    static constexpr char kTag[4] = {'R', 'O', 'O', 'M'};
    for (int i = 0; i < 4; ++i) {
        out[4 + i] = static_cast<std::uint8_t>(kTag[i]) ^ static_cast<std::uint8_t>(pwd[i % pwd.size()]);
    }
    for (std::size_t i = 0; i < size; ++i) {
        out[8 + i] = data[i] ^ static_cast<std::uint8_t>(pwd[i % pwd.size()]);
    }
    return true;
}

// ---- GDI+ Lazy Init ----
static void ensure_gdiplus() {
    static std::once_flag flag;
    std::call_once(flag, []() {
        Gdiplus::GdiplusStartupInput input;
        static ULONG_PTR token = 0;
        Gdiplus::GdiplusStartup(&token, &input, nullptr);
    });
}

static bool get_encoder_clsid(const wchar_t* mime, CLSID* out) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<std::uint8_t> buf(size);
    auto* codecs = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    Gdiplus::GetImageEncoders(num, size, codecs);
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(codecs[i].MimeType, mime) == 0) {
            *out = codecs[i].Clsid;
            return true;
        }
    }
    return false;
}

// ---- BMP Loader & Encoder ----
bool load_bmp_from_memory(const std::uint8_t* data, std::size_t size, ImageBGRA& out) {
    if (!data || size < sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) return false;
    BITMAPFILEHEADER bfh{};
    BITMAPINFOHEADER bih{};
    std::memcpy(&bfh, data, sizeof(bfh));
    std::memcpy(&bih, data + sizeof(bfh), sizeof(bih));
    if (bfh.bfType != 0x4D42) return false;
    if (bih.biCompression != BI_RGB) return false;
    if (bih.biBitCount != 24 && bih.biBitCount != 32) return false;
    int w = bih.biWidth;
    int h = bih.biHeight;
    bool bottom_up = true;
    if (h < 0) { bottom_up = false; h = -h; }
    if (w <= 0 || h <= 0 || w > 32768 || h > 32768) return false;
    if (bfh.bfOffBits > size) return false;

    std::size_t src_stride = (bih.biBitCount == 24)
        ? ((static_cast<std::size_t>(w) * 3 + 3) & ~std::size_t(3))
        : (static_cast<std::size_t>(w) * 4);
    if (bfh.bfOffBits + src_stride * static_cast<std::size_t>(h) > size) return false;

    out.width = w;
    out.height = h;
    out.stride = w * 4;
    out.data.resize(static_cast<std::size_t>(out.stride) * h);

    const std::uint8_t* pixels = data + bfh.bfOffBits;
    for (int y = 0; y < h; ++y) {
        int src_y = bottom_up ? (h - 1 - y) : y;
        const std::uint8_t* sp = pixels + static_cast<std::size_t>(src_y) * src_stride;
        std::uint8_t* dp = out.data.data() + static_cast<std::size_t>(y) * out.stride;
        if (bih.biBitCount == 24) {
            for (int x = 0; x < w; ++x) {
                dp[x * 4 + 0] = sp[x * 3 + 0];
                dp[x * 4 + 1] = sp[x * 3 + 1];
                dp[x * 4 + 2] = sp[x * 3 + 2];
                dp[x * 4 + 3] = 0;
            }
        } else {
            for (int x = 0; x < w; ++x) {
                dp[x * 4 + 0] = sp[x * 4 + 0];
                dp[x * 4 + 1] = sp[x * 4 + 1];
                dp[x * 4 + 2] = sp[x * 4 + 2];
                dp[x * 4 + 3] = 0;
            }
        }
    }
    return true;
}

bool encode_bmp_24(const ImageBGRA& img, std::vector<std::uint8_t>& out_bmp) {
    if (img.empty()) return false;
    std::size_t row_bytes = (static_cast<std::size_t>(img.width) * 3 + 3) & ~std::size_t(3);
    std::size_t img_bytes = row_bytes * static_cast<std::size_t>(img.height);
    std::size_t hdr_size = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    out_bmp.assign(hdr_size + img_bytes, 0);

    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42;
    bfh.bfOffBits = static_cast<DWORD>(hdr_size);
    bfh.bfSize = static_cast<DWORD>(out_bmp.size());

    BITMAPINFOHEADER bih{};
    bih.biSize = sizeof(BITMAPINFOHEADER);
    bih.biWidth = img.width;
    bih.biHeight = img.height;
    bih.biPlanes = 1;
    bih.biBitCount = 24;
    bih.biCompression = BI_RGB;
    bih.biSizeImage = static_cast<DWORD>(img_bytes);

    std::memcpy(out_bmp.data(), &bfh, sizeof(bfh));
    std::memcpy(out_bmp.data() + sizeof(bfh), &bih, sizeof(bih));
    for (int y = 0; y < img.height; ++y) {
        const std::uint8_t* sp = img.data.data() + static_cast<std::size_t>(img.height - 1 - y) * img.stride;
        std::uint8_t* dp = out_bmp.data() + hdr_size + static_cast<std::size_t>(y) * row_bytes;
        for (int x = 0; x < img.width; ++x) {
            dp[x * 3 + 0] = sp[x * 4 + 0];
            dp[x * 3 + 1] = sp[x * 4 + 1];
            dp[x * 3 + 2] = sp[x * 4 + 2];
        }
    }
    return true;
}

bool save_bmp_24(const std::wstring& path, const ImageBGRA& img) {
    std::vector<std::uint8_t> bmp;
    if (!encode_bmp_24(img, bmp)) return false;
    HANDLE hf = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = ::WriteFile(hf, bmp.data(), static_cast<DWORD>(bmp.size()), &written, nullptr);
    CloseHandle(hf);
    return ok && written == bmp.size();
}

bool save_image_gdiplus(const std::wstring& path, const ImageBGRA& img, const wchar_t* mime, int jpg_quality) {
    if (img.empty()) return false;
    ensure_gdiplus();
    CLSID clsid{};
    if (!get_encoder_clsid(mime, &clsid)) return false;

    Gdiplus::Bitmap bmp(img.width, img.height, img.stride, PixelFormat32bppRGB,
                        const_cast<BYTE*>(img.data.data()));
    Gdiplus::EncoderParameters params{};
    ULONG q = static_cast<ULONG>(std::clamp(jpg_quality, 1, 100));
    Gdiplus::EncoderParameters* pparams = nullptr;
    if (wcscmp(mime, L"image/jpeg") == 0) {
        params.Count = 1;
        params.Parameter[0].Guid = Gdiplus::EncoderQuality;
        params.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
        params.Parameter[0].NumberOfValues = 1;
        params.Parameter[0].Value = &q;
        pparams = &params;
    }
    return bmp.Save(path.c_str(), &clsid, pparams) == Gdiplus::Ok;
}

// 32/64 位托管缓冲句柄表（Win32 直接用指针，Win64 超 31 位地址分配伪句柄避免截断）
std::int32_t MachineVision::RegisterOwnedBuffer(std::vector<std::uint8_t>&& buf) {
    if (buf.empty()) return 0;
    std::lock_guard<std::mutex> lk(buf_mutex_);
    std::uintptr_t raw = reinterpret_cast<std::uintptr_t>(buf.data());
    std::int32_t key = 0;
    if constexpr (sizeof(void*) == 4) {
        key = static_cast<std::int32_t>(raw);
    } else {
        if (raw <= 0x7FFFFFFFull) key = static_cast<std::int32_t>(raw);
        else {
            key = next_buf_handle_++;
            if (next_buf_handle_ <= 0x10000000) next_buf_handle_ = 0x10000001;
        }
    }
    owned_bufs_[key] = std::move(buf);
    return key;
}

const std::uint8_t* MachineVision::ResolveBufferPtr(std::int32_t handle_or_addr, std::size_t size, std::size_t* out_avail) const {
    if (handle_or_addr == 0) return nullptr;
    {
        std::lock_guard<std::mutex> lk(buf_mutex_);
        auto it = owned_bufs_.find(handle_or_addr);
        if (it != owned_bufs_.end()) {
            if (out_avail) *out_avail = it->second.size();
            return (size == 0 || it->second.size() >= size) ? it->second.data() : nullptr;
        }
    }
    // 回退按原始指针解释
    if (out_avail) *out_avail = size;
    return reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(static_cast<std::uint32_t>(handle_or_addr)));
}

bool MachineVision::FreeOwnedBuffer(std::int32_t handle) {
    std::lock_guard<std::mutex> lk(buf_mutex_);
    return owned_bufs_.erase(handle) > 0;
}

// ---- Low-level GDI / PrintWindow Capture ----
static bool capture_from_hdc(HDC hdc_src, int sx, int sy, int w, int h, ImageBGRA& out) {
    if (!hdc_src || w <= 0 || h <= 0) return false;
    HDC memdc = CreateCompatibleDC(hdc_src);
    if (!memdc) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hbmp = CreateDIBSection(memdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hbmp || !bits) {
        if (hbmp) DeleteObject(hbmp);
        DeleteDC(memdc);
        return false;
    }
    HGDIOBJ old = SelectObject(memdc, hbmp);
    BOOL ok = BitBlt(memdc, 0, 0, w, h, hdc_src, sx, sy, SRCCOPY | CAPTUREBLT);
    SelectObject(memdc, old);

    if (ok) {
        out.width = w;
        out.height = h;
        out.stride = w * 4;
        out.data.resize(static_cast<std::size_t>(out.stride) * h);
        std::memcpy(out.data.data(), bits, out.data.size());
        out.clear_alpha();
    }
    DeleteObject(hbmp);
    DeleteDC(memdc);
    return ok != FALSE;
}

static bool capture_via_print_window(HWND hwnd, int x1, int y1, int w, int h, ImageBGRA& out, bool full_content) {
    if (!IsWindow(hwnd) || w <= 0 || h <= 0) return false;
    RECT wr{}, cr{};
    if (!::GetWindowRect(hwnd, &wr) || !::GetClientRect(hwnd, &cr)) return false;
    POINT cp{0, 0};
    ::ClientToScreen(hwnd, &cp);
    int win_w = wr.right - wr.left;
    int win_h = wr.bottom - wr.top;
    if (win_w <= 0 || win_h <= 0) return false;

    HDC scr = GetDC(nullptr);
    HDC memdc = CreateCompatibleDC(scr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = win_w;
    bmi.bmiHeader.biHeight = -win_h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbmp = CreateDIBSection(memdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hbmp || !bits) {
        if (hbmp) DeleteObject(hbmp);
        DeleteDC(memdc);
        ReleaseDC(nullptr, scr);
        return false;
    }
    HGDIOBJ old = SelectObject(memdc, hbmp);
    UINT flags = full_content ? 2u /* PW_RENDERFULLCONTENT */ : 0u;
    BOOL ok = PrintWindow(hwnd, memdc, flags);
    if (!ok && full_content) ok = PrintWindow(hwnd, memdc, 0);
    SelectObject(memdc, old);

    int off_x = cp.x - wr.left;
    int off_y = cp.y - wr.top;
    if (ok) {
        out.width = w;
        out.height = h;
        out.stride = w * 4;
        out.data.assign(static_cast<std::size_t>(out.stride) * h, 0);
        const auto* src = static_cast<const std::uint8_t*>(bits);
        int src_stride = win_w * 4;
        for (int row = 0; row < h; ++row) {
            int sy = off_y + y1 + row;
            if (sy < 0 || sy >= win_h) continue;
            int sx0 = off_x + x1;
            int copy_start = std::max(0, -sx0);
            int copy_end = std::min(w, win_w - sx0);
            if (copy_end > copy_start) {
                std::memcpy(out.data.data() + static_cast<std::size_t>(row) * out.stride + copy_start * 4,
                            src + static_cast<std::size_t>(sy) * src_stride + (sx0 + copy_start) * 4,
                            static_cast<std::size_t>(copy_end - copy_start) * 4);
            }
        }
        out.clear_alpha();
    }
    DeleteObject(hbmp);
    DeleteDC(memdc);
    ReleaseDC(nullptr, scr);
    return ok != FALSE;
}

void MachineVision::ApplyExcludeRegions(ImageBGRA& img, int ox, int oy) const {
    if (exclude_rects_.empty() || img.empty()) return;
    for (const auto& er : exclude_rects_) {
        int ex1 = std::max(0, er.x1 - ox);
        int ey1 = std::max(0, er.y1 - oy);
        int ex2 = std::min(img.width, er.x2 - ox);
        int ey2 = std::min(img.height, er.y2 - oy);
        if (ex1 >= ex2 || ey1 >= ey2) continue;
        for (int y = ey1; y < ey2; ++y) {
            std::memset(img.row(y) + ex1, 0, static_cast<std::size_t>(ex2 - ex1) * 4);
        }
    }
}

bool MachineVision::CaptureRegion(int x1, int y1, int x2, int y2, ImageBGRA& out, int& ox, int& oy) {
    // 1) 锁定帧缓存
    if (lock_display_mode_ != 0 && !locked_frame_.empty()) {
        int rx1 = std::max(0, x1);
        int ry1 = std::max(0, y1);
        int rx2 = std::min(locked_frame_.width, x2);
        int ry2 = std::min(locked_frame_.height, y2);
        if (rx1 >= rx2 || ry1 >= ry2) return false;
        ox = rx1; oy = ry1;
        out.width = rx2 - rx1; out.height = ry2 - ry1; out.stride = out.width * 4;
        out.data.resize(static_cast<std::size_t>(out.stride) * out.height);
        for (int y = 0; y < out.height; ++y) {
            std::memcpy(out.data.data() + static_cast<std::size_t>(y) * out.stride,
                        locked_frame_.data.data() + static_cast<std::size_t>(ry1 + y) * locked_frame_.stride + static_cast<std::size_t>(rx1) * 4,
                        static_cast<std::size_t>(out.width) * 4);
        }
        ApplyExcludeRegions(out, ox, oy);
        return true;
    }

    // 2) pic:<file> 或 mem:<addr>,<size>
    if (display_input_.rfind("pic:", 0) == 0 || display_input_.rfind("mem:", 0) == 0) {
        bool is_mem = (display_input_[0] == 'm');
        std::string_view spec(display_input_.data() + 4, display_input_.size() - 4);
        ImageBGRA src;
        if (!LoadPictureCached(spec, is_mem, src) || src.empty()) return false;
        int rx1 = std::max(0, x1);
        int ry1 = std::max(0, y1);
        int rx2 = std::min(src.width, x2);
        int ry2 = std::min(src.height, y2);
        if (rx1 >= rx2 || ry1 >= ry2) return false;
        ox = rx1;
        oy = ry1;
        if (rx1 == 0 && ry1 == 0 && rx2 == src.width && ry2 == src.height) {
            out = std::move(src);
        } else {
            out.width = rx2 - rx1;
            out.height = ry2 - ry1;
            out.stride = out.width * 4;
            out.data.resize(static_cast<std::size_t>(out.stride) * out.height);
            for (int y = 0; y < out.height; ++y) {
                std::memcpy(out.data.data() + static_cast<std::size_t>(y) * out.stride,
                            src.data.data() + static_cast<std::size_t>(ry1 + y) * src.stride + static_cast<std::size_t>(rx1) * 4,
                            static_cast<std::size_t>(out.width) * 4);
            }
        }
        ApplyExcludeRegions(out, ox, oy);
        if (display_debug_) last_capture_ = out;
        return true;
    }

    if (display_delay_ > 0) Sleep(static_cast<DWORD>(display_delay_));

    // 3) 屏幕或绑定窗口
    int max_w = 0, max_h = 0;
    int base_sx = 0, base_sy = 0;
    if (bind_hwnd_ && IsWindow(bind_hwnd_)) {
        RECT cr{};
        ::GetClientRect(bind_hwnd_, &cr);
        max_w = cr.right;
        max_h = cr.bottom;
        POINT pt{0, 0};
        ::ClientToScreen(bind_hwnd_, &pt);
        base_sx = pt.x;
        base_sy = pt.y;
    } else {
        base_sx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        base_sy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        max_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        max_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (max_w <= 0 || max_h <= 0) {
            base_sx = 0; base_sy = 0;
            max_w = GetSystemMetrics(SM_CXSCREEN);
            max_h = GetSystemMetrics(SM_CYSCREEN);
        }
    }

    int rx1 = std::max(0, x1);
    int ry1 = std::max(0, y1);
    int rx2 = std::min(max_w, x2);
    int ry2 = std::min(max_h, y2);
    if (rx1 >= rx2 || ry1 >= ry2) return false;
    ox = rx1;
    oy = ry1;
    int w = rx2 - rx1;
    int h = ry2 - ry1;

    bool ok = false;
    if (bind_hwnd_ && IsWindow(bind_hwnd_)) {
        if (display_mode_ == DisplayMode::Gdi) {
            HDC hdc = GetDC(bind_hwnd_);
            ok = capture_from_hdc(hdc, rx1, ry1, w, h, out);
            if (hdc) ReleaseDC(bind_hwnd_, hdc);
        } else if (display_mode_ == DisplayMode::Gdi2 || display_mode_ == DisplayMode::DxSafe) {
            ok = capture_via_print_window(bind_hwnd_, rx1, ry1, w, h, out, true);
            if (!ok) {
                HDC hdc = GetDC(bind_hwnd_);
                ok = capture_from_hdc(hdc, rx1, ry1, w, h, out);
                if (hdc) ReleaseDC(bind_hwnd_, hdc);
            }
        } else {
            HDC scr = GetDC(nullptr);
            ok = capture_from_hdc(scr, base_sx + rx1, base_sy + ry1, w, h, out);
            if (scr) ReleaseDC(nullptr, scr);
        }
    } else {
        HDC scr = GetDC(nullptr);
        ok = capture_from_hdc(scr, base_sx + rx1, base_sy + ry1, w, h, out);
        if (scr) ReleaseDC(nullptr, scr);
    }

    if (ok) {
        ApplyExcludeRegions(out, ox, oy);
        last_capture_ = out;
        ULONGLONG now = GetTickCount64();
        ++fps_frames_;
        if (last_fps_tick_ == 0) last_fps_tick_ = now;
        else if (now - last_fps_tick_ >= 1000) {
            last_fps_ = static_cast<int>((fps_frames_ * 1000ULL) / (now - last_fps_tick_));
            fps_frames_ = 0;
            last_fps_tick_ = now;
        }
    }
    return ok;
}

std::int32_t MachineVision::Capture(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view file) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    return save_bmp_24(ResolvePath(file), img) ? 1 : 0;
}

std::int32_t MachineVision::CapturePng(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view file) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    return save_image_gdiplus(ResolvePath(file), img, L"image/png") ? 1 : 0;
}

std::int32_t MachineVision::CaptureJpg(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::string_view file, std::int32_t quality) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    return save_image_gdiplus(ResolvePath(file), img, L"image/jpeg", quality) ? 1 : 0;
}

std::int32_t MachineVision::CaptureGif(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                       std::string_view file, std::int32_t delay, std::int32_t time) {
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    if (delay > 0 && time > delay) {
        Sleep(static_cast<DWORD>(std::min(delay, time)));
        CaptureRegion(x1, y1, x2, y2, img, ox, oy);
    }
    return save_image_gdiplus(ResolvePath(file), img, L"image/gif") ? 1 : 0;
}

std::int32_t MachineVision::CapturePre(std::string_view file) {
    if (last_capture_.empty()) return 0;
    return save_bmp_24(ResolvePath(file), last_capture_) ? 1 : 0;
}

std::int32_t MachineVision::GetScreenData(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2) {
    if (last_screen_data_handle_ != 0) {
        FreeOwnedBuffer(last_screen_data_handle_);
        last_screen_data_handle_ = 0;
    }
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::int32_t h = RegisterOwnedBuffer(std::move(img.data));
    last_screen_data_handle_ = h;
    return h;
}

std::int32_t MachineVision::FreeScreenData(std::int32_t handle) {
    if (handle == 0) return 0;
    if (handle == last_screen_data_handle_) last_screen_data_handle_ = 0;
    if (handle == last_screen_bmp_handle_) last_screen_bmp_handle_ = 0;
    return FreeOwnedBuffer(handle) ? 1 : 0;
}

std::int32_t MachineVision::GetScreenDataBmp(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                                             std::int32_t& data, std::int32_t& size) {
    data = 0; size = 0;
    if (last_screen_bmp_handle_ != 0) {
        FreeOwnedBuffer(last_screen_bmp_handle_);
        last_screen_bmp_handle_ = 0;
    }
    ImageBGRA img; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, img, ox, oy)) return 0;
    std::vector<std::uint8_t> bmp;
    if (!encode_bmp_24(img, bmp)) return 0;
    size = static_cast<std::int32_t>(bmp.size());
    data = RegisterOwnedBuffer(std::move(bmp));
    last_screen_bmp_handle_ = data;
    return (data != 0) ? 1 : 0;
}

std::int32_t MachineVision::IsDisplayDead(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::int32_t t) {
    ImageBGRA a, b; int ox = 0, oy = 0;
    if (!CaptureRegion(x1, y1, x2, y2, a, ox, oy)) return 1;
    if (t > 0) Sleep(static_cast<DWORD>(t) * 1000u);
    if (!CaptureRegion(x1, y1, x2, y2, b, ox, oy)) return 1;
    if (a.width != b.width || a.height != b.height) return 0;
    return (a.data == b.data) ? 1 : 0;
}

std::int32_t MachineVision::ImageToBmp(std::string_view pic_name, std::string_view bmp_name) {
    ensure_gdiplus();
    std::wstring src = ResolvePath(pic_name);
    Gdiplus::Bitmap bmp(src.c_str());
    if (bmp.GetLastStatus() != Gdiplus::Ok) return 0;
    int w = static_cast<int>(bmp.GetWidth());
    int h = static_cast<int>(bmp.GetHeight());
    if (w <= 0 || h <= 0) return 0;

    Gdiplus::Rect rc(0, 0, w, h);
    Gdiplus::BitmapData bd{};
    if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) return 0;
    ImageBGRA out;
    out.width = w; out.height = h; out.stride = w * 4;
    out.data.resize(static_cast<std::size_t>(out.stride) * h);
    for (int y = 0; y < h; ++y) {
        std::memcpy(out.data.data() + static_cast<std::size_t>(y) * out.stride,
                    static_cast<const std::uint8_t*>(bd.Scan0) + static_cast<std::size_t>(y) * bd.Stride,
                    static_cast<std::size_t>(w) * 4);
    }
    bmp.UnlockBits(&bd);
    return save_bmp_24(ResolvePath(bmp_name), out) ? 1 : 0;
}

// ---- Display Config & Exclude Regions ----
std::int32_t MachineVision::SetExcludeRegion(std::int32_t type, std::string_view info) {
    exclude_rects_.clear();
    if (type == 0 || info.empty()) return 1;
    if (type == 1) {
        std::size_t pos = 0;
        while (pos <= info.size()) {
            std::size_t bar = info.find('|', pos);
            std::string tok((bar == std::string_view::npos) ? info.substr(pos) : info.substr(pos, bar - pos));
            ExcludeRect er{};
            if (std::sscanf(tok.c_str(), "%d,%d,%d,%d", &er.x1, &er.y1, &er.x2, &er.y2) == 4) {
                exclude_rects_.push_back(er);
            }
            if (bar == std::string_view::npos) break;
            pos = bar + 1;
        }
        return 1;
    }
    return 1;
}

std::int32_t MachineVision::LockDisplay(std::int32_t lock) {
    lock_display_mode_ = lock;
    if (lock == 0) {
        locked_frame_ = ImageBGRA{};
        return 1;
    }
    int w = GetScreenWidth(), h = GetScreenHeight();
    if (bind_hwnd_ && IsWindow(bind_hwnd_)) {
        RECT cr{}; ::GetClientRect(bind_hwnd_, &cr);
        w = cr.right; h = cr.bottom;
    }
    int saved = lock_display_mode_;
    lock_display_mode_ = 0;
    int ox = 0, oy = 0;
    bool ok = CaptureRegion(0, 0, w, h, locked_frame_, ox, oy);
    lock_display_mode_ = ok ? saved : 0;
    return ok ? 1 : 0;
}

std::int32_t MachineVision::EnableDisplayDebug(std::int32_t enable_debug) { display_debug_ = (enable_debug != 0); return 1; }
std::int32_t MachineVision::EnableGetColorByCapture(std::int32_t en) { get_color_by_capture_ = (en != 0); return 1; }
std::int32_t MachineVision::SetDisplayDelay(std::int32_t t) { display_delay_ = std::max(0, t); return 1; }
std::int32_t MachineVision::SetDisplayRefreshDelay(std::int32_t t) { display_refresh_delay_ = std::max(0, t); return 1; }
std::int32_t MachineVision::GetFps() { return last_fps_; }

std::string MachineVision::GetDisplayInfo() {
    switch (display_mode_) {
        case DisplayMode::Normal: return "normal";
        case DisplayMode::Gdi:    return "gdi";
        case DisplayMode::Gdi2:   return "gdi2";
        case DisplayMode::DxSafe: return "dx.safe.printwindow";
        default:                  return "normal";
    }
}

} // namespace mv
