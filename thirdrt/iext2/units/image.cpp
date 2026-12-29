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
    ~Imaging() = default;
};
// Keep a single process-lifetime GDI+ session initialized once instead of
// calling GdiplusStartup/GdiplusShutdown (spawning/joining the GDI+ worker
// thread) on every single Image decode, and never call GdiplusShutdown under
// DLL loader lock at process exit.
static std::shared_ptr<Imaging> acquire_imaging() {
    static std::once_flag once;
    static std::shared_ptr<Imaging> session;
    std::call_once(once, [] { session = std::make_shared<Imaging>(); });
    return session;
}
static constexpr bool is_auto_key(int key) noexcept {
    return key == -2 || key == -16777216;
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
    if (count_ > 1) {
        delays_.assign(count_, 0);
        if (auto size = image_->GetPropertyItemSize(PropertyTagFrameDelay)) {
            std::vector<uint8_t> buf(size);
            auto *item = reinterpret_cast<Gdiplus::PropertyItem *>(buf.data());
            if (image_->GetPropertyItem(PropertyTagFrameDelay, size, item) == Gdiplus::Ok && item->value &&
                item->length >= count_ * sizeof(UINT)) {
                auto *vals = static_cast<const UINT *>(item->value);
                for (unsigned i = 0; i < count_; ++i)
                    delays_[i] = static_cast<int>(vals[i]) * 10;
            }
        }
    }
}
Image::~Image() {
    image_.reset();
    if (stream_)
        stream_->Release();
}
unsigned Image::select_frame(int frame) const {
    if (count_ <= 1)
        return 0;
    unsigned idx = static_cast<unsigned>(std::max(0, frame)) % count_;
    if (idx != active_frame_) {
        image_->SelectActiveFrame(&frames_, idx);
        active_frame_ = idx;
    }
    return idx;
}
int Image::frame_delay(int frame) const {
    if (delays_.empty())
        return 0;
    return delays_[static_cast<unsigned>(std::max(0, frame)) % delays_.size()];
}
void Image::draw(HDC dc, RECT r, int frame, int key, int alpha, int flip, int angle, int brightness, int trend,
                 int depth) const {
    if (!image_ || r.right <= r.left || r.bottom <= r.top)
        return;
    using namespace Gdiplus;
    unsigned idx = select_frame(frame);
    ImageAttributes attr;
    bool has_attr = false;
    if (key != -1) {
        Color color;
        bool apply_key = true;
        if (is_auto_key(key)) {
            auto it = top_left_.find(idx);
            if (it == top_left_.end()) {
                image_->GetPixel(0, 0, &color);
                it = top_left_.emplace(idx, color).first;
            }
            color = it->second;
            apply_key = color.GetA() != 0;
        } else {
            color.SetFromCOLORREF(key);
        }
        if (apply_key) {
            attr.SetColorKey(color, color);
            has_attr = true;
        }
    }
    if (alpha != 0 || brightness != 0 || depth != 0) {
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
        has_attr = true;
    }
    Graphics g(dc);
    auto w = r.right - r.left, h = r.bottom - r.top;
    if (angle == 0 && w == width() && h == height())
        g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    if (angle != 0 || flip != 0) {
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.TranslateTransform(r.left + w / 2.0f, r.top + h / 2.0f);
        if (angle != 0)
            g.RotateTransform(static_cast<float>(angle));
        if (flip != 0)
            g.ScaleTransform(flip & 1 ? -1.f : 1.f, flip & 2 ? -1.f : 1.f);
        g.TranslateTransform(-w / 2.0f, -h / 2.0f);
        g.DrawImage(image_.get(), Rect(0, 0, w, h), 0, 0, width(), height(), UnitPixel, has_attr ? &attr : nullptr);
    } else {
        g.DrawImage(image_.get(), Rect(r.left, r.top, w, h), 0, 0, width(), height(), UnitPixel,
                    has_attr ? &attr : nullptr);
    }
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
    if (!bytes[pos + 3])
        return false;
    if (key == -1)
        return true;
    if (is_auto_key(key))
        return !bytes[3] || color(pos) != color(0);
    return color(pos) != COLORREF(key);
}
edk::bytes Image::pixels(int frame, int w, int h) const {
    if (!image_ || w <= 0 || h <= 0)
        return {};
    select_frame(frame);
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
