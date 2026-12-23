#pragma once

#include "native.hpp"
#include <objidl.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <mutex>

#ifdef __E_STATIC_LIB
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shlwapi.lib")
#endif

namespace THIRDRT_UNIT_NAMESPACE {
namespace image_detail {

constexpr UINT defaultFrameDelay = 100;

struct GdiPlus {
    ULONG_PTR token{};
    GdiPlus() {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token,&input,nullptr);
    }
    ~GdiPlus() {
        if (token) Gdiplus::GdiplusShutdown(token);
    }
};

inline std::shared_ptr<GdiPlus> acquire_session() {
    static std::mutex mutex;
    static std::weak_ptr<GdiPlus> previous;
    std::lock_guard lock(mutex);
    if (auto session=previous.lock()) return session;
    auto session=std::make_shared<GdiPlus>();
    previous=session;
    return session;
}

} // namespace image_detail

class ImageState {
    std::shared_ptr<image_detail::GdiPlus> session;
    std::unique_ptr<IStream,void(*)(IStream*)> stream{nullptr,[](IStream* value){value->Release();}};
    std::unique_ptr<Gdiplus::Bitmap> bitmap;
    std::vector<UINT> delays;
public:
    explicit ImageState(edk::bytes_view bytes) {
        if (bytes.empty() || bytes.size() > UINT_MAX) return;
        session=image_detail::acquire_session();
        if (!session->token) return;
        stream.reset(SHCreateMemStream(bytes.data(),static_cast<UINT>(bytes.size())));
        if (!stream) return;
        bitmap.reset(Gdiplus::Bitmap::FromStream(stream.get()));
        if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok) { bitmap.reset(); return; }
        const auto size=bitmap->GetPropertyItemSize(PropertyTagFrameDelay);
        if (size) {
            auto buffer=std::make_unique<std::byte[]>(size);
            auto* item=reinterpret_cast<Gdiplus::PropertyItem*>(buffer.get());
            if (bitmap->GetPropertyItem(PropertyTagFrameDelay,size,item) == Gdiplus::Ok && item->value) {
                auto* delay=static_cast<const UINT*>(item->value);
                delays.assign(delay,delay+item->length/sizeof(UINT));
            }
        }
    }
    bool valid() const { return bitmap != nullptr; }
    int width() const { return static_cast<int>(bitmap->GetWidth()); }
    int height() const { return static_cast<int>(bitmap->GetHeight()); }
    HBITMAP copy_bitmap(COLORREF background) const {
        if (!bitmap) return nullptr;
        const Gdiplus::Color color(255,GetRValue(background),GetGValue(background),GetBValue(background));
        HBITMAP copy{};
        return bitmap->GetHBITMAP(color,&copy)==Gdiplus::Ok ? copy : nullptr;
    }
    unsigned count() const { return std::max(1u,bitmap->GetFrameCount(&Gdiplus::FrameDimensionTime)); }
    UINT delay(unsigned frame) const {
        return frame<delays.size() ? std::clamp(delays[frame],2u,6000u)*10 : image_detail::defaultFrameDelay;
    }
    void paint(HDC dc,int x,int y,int w,int h,unsigned frame=0,int portions=1,int portion=0) {
        if (count()>1) bitmap->SelectActiveFrame(&Gdiplus::FrameDimensionTime,frame%count());
        Gdiplus::Graphics graphics(dc);
        const auto sourceWidth=std::max(1,width()/std::max(1,portions));
        graphics.DrawImage(bitmap.get(),Gdiplus::Rect(x,y,w,h),portion*sourceWidth,0,
                           sourceWidth,height(),Gdiplus::UnitPixel);
    }
};

} // namespace THIRDRT_UNIT_NAMESPACE
