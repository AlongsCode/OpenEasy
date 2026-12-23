#include "image_list.hpp"
#include <shlwapi.h>
namespace iext2 {
namespace {
constexpr unsigned mark = 0x4c54494d;
}
Images::Images(edk::bytes_view data) {
    if (data.size() <= 8 || data.size() > UINT_MAX)
        return;
    edk::archive_reader in(data);
    unsigned header;
    in >> header;
    if (header != mark)
        return;
    in >> transparent_;
    auto body = in.read_raw(in.remaining());
    IStream *stream = SHCreateMemStream(body.data(), static_cast<UINT>(body.size()));
    if (stream) {
        list_ = ImageList_Read(stream);
        stream->Release();
    }
}
Images::Images(int w, int h) {
    if (w > 0 && h > 0)
        list_ = ImageList_Create(w, h, ILC_COLOR32 | ILC_MASK, 0, 1);
}
edk::bytes Images::save() const {
    edk::bytes result;
    if (!list_)
        return result;
    IStream *stream{};
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)))
        return result;
    if (ImageList_Write(list_, stream)) {
        HGLOBAL block{};
        STATSTG st{};
        if (SUCCEEDED(stream->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart <= INT_MAX &&
            SUCCEEDED(GetHGlobalFromStream(stream, &block))) {
            if (auto p = static_cast<const unsigned char *>(GlobalLock(block))) {
                edk::archive_writer out(result);
                out << mark << transparent_;
                out.write_raw({p, st.cbSize.LowPart});
                GlobalUnlock(block);
            }
        }
    }
    stream->Release();
    return result;
}
edk::bytes Images::bitmap(int index, int bg) const {
    int w, h;
    if (index < 0 || index >= count() || !ImageList_GetIconSize(list_, &w, &h))
        return {};
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    ReleaseDC(nullptr, screen);
    auto old = SelectObject(dc, bmp);
    RECT r{0, 0, w, h};
    SetDCBrushColor(dc, bg);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    ImageList_Draw(list_, index, dc, 0, 0, ILD_TRANSPARENT);
    SelectObject(dc, old);
    auto data = bitmap_file(bmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    return data;
}
int Images::add(edk::bytes_view bytes, int key) {
    int w, h;
    Image image(bytes);
    if (!list_ || !image.valid() || !ImageList_GetIconSize(list_, &w, &h))
        return -1;
    if (image.height() == h && image.width() % w == 0)
        w = image.width();
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    auto bmp = CreateCompatibleBitmap(screen, w, h);
    ReleaseDC(nullptr, screen);
    auto old = SelectObject(dc, bmp);
    RECT r{0, 0, w, h};
    SetDCBrushColor(dc, key == -16777216 ? RGB(255, 0, 255) : key);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    image.draw(dc, r);
    if (key == -16777216)
        key = GetPixel(dc, 0, 0);
    SelectObject(dc, old);
    int index = ImageList_AddMasked(list_, bmp, key);
    DeleteObject(bmp);
    DeleteDC(dc);
    return index;
}
} // namespace iext2
