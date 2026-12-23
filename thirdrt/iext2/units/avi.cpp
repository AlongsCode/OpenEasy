#include "controls.hpp"
#include <vfw.h>
namespace iext2 {
struct Avi {
    PAVISTREAM stream{};
    PGETFRAME decoder{};
    LONG start{}, frames{}, position{};
    double milliseconds{};
    bool playing{};
    Avi() {
        AVIFileInit();
    }
    ~Avi() {
        if (decoder)
            AVIStreamGetFrameClose(decoder);
        if (stream)
            AVIStreamRelease(stream);
        AVIFileExit();
    }
    bool open(const std::wstring &path) {
        if (AVIStreamOpenFromFileW(&stream, path.c_str(), streamtypeVIDEO, 0, OF_READ | OF_SHARE_DENY_WRITE,
                                   nullptr) != AVIERR_OK)
            return false;
        AVISTREAMINFOW info{};
        if (AVIStreamInfoW(stream, &info, sizeof info) != AVIERR_OK || !info.dwRate)
            return false;
        start = AVIStreamStart(stream);
        frames = AVIStreamLength(stream);
        milliseconds = 1000.0 * info.dwScale / info.dwRate;
        decoder = AVIStreamGetFrameOpen(stream, nullptr);
        return decoder && frames > 0;
    }
    void draw(HDC target, RECT area, int mode, int key) const {
        if (!decoder)
            return;
        auto info = static_cast<const BITMAPINFOHEADER *>(AVIStreamGetFrame(decoder, start + position));
        if (!info || info->biWidth <= 0 || !info->biHeight)
            return;
        int w = info->biWidth, h = std::abs(info->biHeight);
        auto colors = info->biClrUsed;
        if (!colors && info->biBitCount <= 8)
            colors = 1u << info->biBitCount;
        auto pixels = reinterpret_cast<const uint8_t *>(info) + info->biSize + colors * sizeof(RGBQUAD);
        if (info->biCompression == BI_BITFIELDS && info->biSize == sizeof(BITMAPINFOHEADER))
            pixels += 3 * sizeof(DWORD);
        HDC dc = CreateCompatibleDC(target);
        auto image = CreateCompatibleBitmap(target, w, h);
        auto old = SelectObject(dc, image);
        StretchDIBits(dc, 0, 0, w, h, 0, 0, w, h, pixels, reinterpret_cast<const BITMAPINFO *>(info),
                      DIB_RGB_COLORS, SRCCOPY);
        int dw = mode == 1 ? area.right : w, dh = mode == 1 ? area.bottom : h,
            x = mode == 2 ? (area.right - dw) / 2 : 0, y = mode == 2 ? (area.bottom - dh) / 2 : 0;
        TransparentBlt(target, x, y, dw, dh, dc, 0, 0, w, h, key == default_color ? GetPixel(dc, 0, 0) : key);
        SelectObject(dc, old);
        DeleteObject(image);
        DeleteDC(dc);
    }
};
void SuperAnimateBox::apply(int p) {
    if (p == -1 || p == AVIFileName) {
        KillTimer(window, 1);
        clip.reset();
        if (!str(AVIFileName).empty()) {
            auto next = std::make_shared<Avi>();
            if (next->open(edk::os::to_wide(str(AVIFileName))))
                clip = std::move(next);
        }
        p = -1;
    }
    if (clip) {
        if (p == -1 || p == CurrentFrame)
            clip->position = std::clamp(num(CurrentFrame) - 1, 0, int(clip->frames - 1));
        if (p == -1 || p == Play) {
            if (num(Play) == 0)
                clip->playing = true;
            else if (num(Play) == 1) {
                clip->position = 0;
                clip->playing = false;
            } else
                clip->playing = num(Play) == 3;
        }
        if (p == -1 || p == Speed || p == Play) {
            KillTimer(window, 1);
            double speed = std::get<double>(props[Speed]);
            if (clip->playing && !id.design && speed > 0)
                SetTimer(window, 1, UINT(std::clamp(clip->milliseconds * speed, 10.0, double(USER_TIMER_MAXIMUM))),
                         nullptr);
        }
    }
    InvalidateRect(window, nullptr, FALSE);
}
void SuperAnimateBox::snapshot(int p) {
    if (p == Frames)
        num(Frames) = clip ? clip->frames : 0;
    if (p == Play && !id.design)
        num(Play) = clip && clip->playing ? 0 : 1;
    if (p == CurrentFrame && clip)
        num(CurrentFrame) = clip->position + 1;
}
Reply SuperAnimateBox::message(UINT m, WPARAM w, LPARAM) {
    if (m == WM_TIMER && w == 1 && clip && clip->playing) {
        if (++clip->position >= clip->frames) {
            if (num(PlayOnce)) {
                clip->position = clip->frames - 1;
                clip->playing = false;
                KillTimer(window, 1);
            } else
                clip->position = 0;
        }
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m != WM_PAINT)
        return {};
    PAINTSTRUCT ps{};
    auto dc = BeginPaint(window, &ps);
    RECT r{};
    GetClientRect(window, &r);
    int bg = num(BackColor);
    SetDCBrushColor(dc, bg == default_color ? GetSysColor(COLOR_BTNFACE) : bg);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    if (clip)
        clip->draw(dc, r, num(PlayPositon), num(TransColor));
    EndPaint(window, &ps);
    return 0;
}
} // namespace iext2
