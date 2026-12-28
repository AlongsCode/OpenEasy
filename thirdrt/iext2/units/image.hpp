#pragma once
#include "../library.hpp"
#include <objidl.h>
#include <map>
#include <gdiplus.h>
namespace iext2 {
struct Imaging;
class Image {
    // Keep GDI+ alive until the bitmap and its stream have been released.
    std::shared_ptr<Imaging> imaging_;
    IStream *stream_{};
    std::unique_ptr<Gdiplus::Bitmap> image_;
    GUID frames_{};
    mutable unsigned active_frame_{0};
    mutable std::map<unsigned, Gdiplus::Color> top_left_;
    mutable std::map<int, edk::bytes> masks_;
    std::vector<int> delays_;
    unsigned count_{1};
    unsigned select_frame(int frame) const;

  public:
    explicit Image(edk::bytes_view);
    ~Image();
    bool valid() const {
        return image_ && image_->GetLastStatus() == Gdiplus::Ok && width() > 0;
    }
    int width() const {
        return image_ ? image_->GetWidth() : 0;
    }
    int height() const {
        return image_ ? image_->GetHeight() : 0;
    }
    unsigned count() const {
        return count_;
    }
    int frame_delay(int frame) const;
    bool opaque(int frame, int x, int y, int key) const;
    edk::bytes pixels(int frame, int width, int height) const;
    void draw(HDC, RECT, int frame = 0, int key = -1, int alpha = 0, int flip = 0, int angle = 0,
              int brightness = 0, int trend = 0, int depth = 0) const;
};
edk::bytes bitmap_file(HBITMAP);
} // namespace iext2
