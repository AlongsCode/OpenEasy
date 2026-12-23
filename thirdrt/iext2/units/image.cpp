#include "image.hpp"
#include <shlwapi.h>
#include <mutex>
namespace iext2 {
struct Imaging {
    ULONG_PTR token{};
    Imaging() {
        Gdiplus::GdiplusStartupInput in;
        Gdiplus::GdiplusStartup(&token, &in, nullptr);
    }
    ~Imaging() {
        if (token)
            Gdiplus::GdiplusShutdown(token);
    }
};
// A function-local Imaging object would call GdiplusShutdown under the DLL
// loader lock. Only the images own this session, so the last image closes it.
static std::shared_ptr<Imaging> acquire_imaging() {
    static std::mutex mutex;
    static std::weak_ptr<Imaging> active;
    std::lock_guard guard(mutex);
    auto session = active.lock();
    if (!session) {
        session = std::make_shared<Imaging>();
        active = session;
    }
    return session;
}
Image::Image(edk::bytes_view bytes) {
    if (bytes.empty() || bytes.size() > UINT_MAX)
        return;
    imaging_ = acquire_imaging();
    if (!imaging_->token)
        return;
    stream_ = SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size()));
    if (!stream_)
        return;
    image_.reset(Gdiplus::Bitmap::FromStream(stream_));
    if (!image_ || image_->GetLastStatus() != Gdiplus::Ok) {
        image_.reset();
        return;
    }
    if (auto n = image_->GetFrameDimensionsCount()) {
        std::vector<GUID> dimensions(n);
        if (image_->GetFrameDimensionsList(dimensions.data(), n) == Gdiplus::Ok) {
            frames_ = dimensions.front();
            count_ = std::max(1u, image_->GetFrameCount(&frames_));
        }
    }
}
Image::~Image() {
    image_.reset();
    if (stream_)
        stream_->Release();
}
void Image::draw(HDC dc, RECT r, int frame, int key, int alpha, int flip, int angle, int brightness, int trend,
                 int depth) const {
    if (!image_ || r.right <= r.left || r.bottom <= r.top)
        return;
    using namespace Gdiplus;
    if (count_ > 1)
        image_->SelectActiveFrame(&frames_, std::max(0, frame) % count_);
    ImageAttributes attr;
    if (key != -1) {
        Color color;
        if (key == -16777216)
            image_->GetPixel(0, 0, &color);
        else
            color.SetFromCOLORREF(key);
        attr.SetColorKey(color, color);
    }
    float mix = std::clamp(depth / 100.0f, 0.0f, 1.0f);
    float light = std::clamp(brightness / 255.0f, -1.0f, 1.0f);
    ColorMatrix m{};
    for (int i = 0; i < 3; ++i)
        m.m[i][i] = 1 - mix;
    m.m[3][3] = std::clamp(1 - alpha / 100.0f, 0.0f, 1.0f);
    m.m[4][4] = 1;
    m.m[4][0] = light + mix * GetRValue(trend) / 255;
    m.m[4][1] = light + mix * GetGValue(trend) / 255;
    m.m[4][2] = light + mix * GetBValue(trend) / 255;
    attr.SetColorMatrix(&m);
    Graphics g(dc);
    auto w = r.right - r.left, h = r.bottom - r.top;
    g.TranslateTransform(r.left + w / 2.0f, r.top + h / 2.0f);
    g.RotateTransform(static_cast<float>(angle));
    g.ScaleTransform(flip & 1 ? -1.f : 1.f, flip & 2 ? -1.f : 1.f);
    g.DrawImage(image_.get(), Rect(-w / 2, -h / 2, w, h), 0, 0, width(), height(), UnitPixel, &attr);
}
bool Image::opaque(int frame, int x, int y, int key) const {
    if (x < 0 || y < 0 || x >= width() || y >= height())
        return false;
    auto it = masks_.find(frame);
    if (it == masks_.end())
        it = masks_.emplace(frame, pixels(frame, width(), height())).first;
    const auto &bytes = it->second;
    if (bytes.empty())
        return false;
    auto color = [&](size_t pos) { return RGB(bytes[pos + 2], bytes[pos + 1], bytes[pos]); };
    size_t pos = (size_t(y) * width() + x) * 4;
    return bytes[pos + 3] && (key == -1 || color(pos) != (key == -16777216 ? color(0) : COLORREF(key)));
}
edk::bytes Image::pixels(int frame, int w, int h) const {
    if (!image_ || w <= 0 || h <= 0)
        return {};
    if (count_ > 1)
        image_->SelectActiveFrame(&frames_, frame % count_);
    Gdiplus::Bitmap surface(w, h, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(&surface);
        g.DrawImage(image_.get(), 0, 0, w, h);
    }
    Gdiplus::BitmapData bitmap{};
    Gdiplus::Rect rect(0, 0, w, h);
    if (surface.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bitmap) != Gdiplus::Ok)
        throw edk::archive_error("Cannot read frame pixels");
    edk::bytes bytes;
    bytes.resize(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y)
        memcpy(&bytes[size_t(y) * w * 4], static_cast<uint8_t *>(bitmap.Scan0) + y * bitmap.Stride, size_t(w) * 4);
    surface.UnlockBits(&bitmap);
    return bytes;
}
edk::bytes bitmap_file(HBITMAP bitmap) {
    BITMAP bm{};
    if (!GetObjectW(bitmap, sizeof bm, &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0)
        return {};
    BITMAPINFO bi{};
    auto &h = bi.bmiHeader;
    h.biSize = sizeof h;
    h.biWidth = bm.bmWidth;
    h.biHeight = bm.bmHeight;
    h.biPlanes = 1;
    h.biBitCount = 32;
    h.biCompression = BI_RGB;
    size_t size = size_t(h.biWidth) * h.biHeight * 4;
    BITMAPFILEHEADER f{};
    f.bfType = 0x4d42;
    f.bfOffBits = sizeof f + sizeof h;
    if (size > UINT_MAX - f.bfOffBits)
        return {};
    f.bfSize = static_cast<DWORD>(size) + f.bfOffBits;
    edk::bytes out;
    out.resize(f.bfSize);
    memcpy(&out[0], &f, sizeof f);
    memcpy(&out[sizeof f], &h, sizeof h);
    HDC dc = GetDC(nullptr);
    int read = GetDIBits(dc, bitmap, 0, h.biHeight, &out[f.bfOffBits], &bi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, dc);
    return read == h.biHeight ? out : edk::bytes{};
}
} // namespace iext2
