#include "image_list.hpp"
#include <atomic>
#include <cstring>
#include <mutex>
#include <shlwapi.h>
namespace iext2 {
namespace {
constexpr unsigned mark = 0x4c54494d;

uint64_t hash_bytes(edk::bytes_view data) noexcept {
    // Fast 64-bit FNV-1a over 8-byte words + tail
    uint64_t h = 14695981039346656037ull ^ data.size();
    const unsigned char *p = data.data();
    size_t n = data.size();
    while (n >= 8) {
        uint64_t w;
        std::memcpy(&w, p, 8);
        h ^= w;
        h *= 1099511628211ull;
        p += 8;
        n -= 8;
    }
    while (n--) {
        h ^= *p++;
        h *= 1099511628211ull;
    }
    return h;
}

struct ImageListCache {
    std::mutex mtx;
    uint64_t hash{};
    size_t size{};
    int transparent{-16777216};
    HIMAGELIST list{};
};

ImageListCache &mru_cache() {
    static ImageListCache *cache = new ImageListCache();
    return *cache;
}

// Zero-copy IStream directly writing into an edk::bytes buffer starting at base_offset_,
// eliminating CreateStreamOnHGlobal GlobalReAlloc churn and the second full-buffer copy.
class BytesWriteStream final : public IStream {
    std::atomic<ULONG> ref_{1};
    edk::bytes &buf_;
    const size_t base_offset_;
    size_t pos_{0};

  public:
    explicit BytesWriteStream(edk::bytes &buf) : buf_(buf), base_offset_(buf.size()), pos_(0) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ISequentialStream || riid == IID_IStream) {
            *ppv = static_cast<IStream *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref_;
        if (r == 0)
            delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Read(void *pv, ULONG cb, ULONG *pcbRead) override {
        if (!pv)
            return STG_E_INVALIDPOINTER;
        const size_t stream_len = buf_.size() - base_offset_;
        const size_t avail = pos_ < stream_len ? stream_len - pos_ : 0;
        const ULONG n = static_cast<ULONG>(std::min<size_t>(cb, avail));
        if (n) {
            std::memcpy(pv, buf_.data() + base_offset_ + pos_, n);
            pos_ += n;
        }
        if (pcbRead)
            *pcbRead = n;
        return n == cb ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Write(const void *pv, ULONG cb, ULONG *pcbWritten) override {
        if (!pv && cb > 0)
            return STG_E_INVALIDPOINTER;
        if (cb > 0) {
            if (pos_ > INT_MAX - cb || base_offset_ > INT_MAX - (pos_ + cb))
                return STG_E_MEDIUMFULL;
            const size_t phys_pos = base_offset_ + pos_;
            const size_t phys_end = phys_pos + cb;
            if (phys_pos == buf_.size()) {
                buf_.append(pv, cb);
            } else {
                if (phys_end > buf_.size())
                    buf_.resize(phys_end);
                std::memcpy(buf_.mutable_data() + phys_pos, pv, cb);
            }
            pos_ += cb;
        }
        if (pcbWritten)
            *pcbWritten = cb;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER *plibNewPosition) override {
        int64_t base = 0;
        if (dwOrigin == STREAM_SEEK_CUR)
            base = static_cast<int64_t>(pos_);
        else if (dwOrigin == STREAM_SEEK_END)
            base = static_cast<int64_t>(buf_.size() - base_offset_);
        else if (dwOrigin != STREAM_SEEK_SET)
            return STG_E_INVALIDFUNCTION;
        const int64_t next = base + dlibMove.QuadPart;
        if (next < 0)
            return STG_E_INVALIDFUNCTION;
        pos_ = static_cast<size_t>(next);
        if (plibNewPosition)
            plibNewPosition->QuadPart = pos_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER libNewSize) override {
        if (libNewSize.QuadPart > INT_MAX - base_offset_)
            return STG_E_MEDIUMFULL;
        buf_.resize(base_offset_ + static_cast<size_t>(libNewSize.QuadPart));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG *pstatstg, DWORD) override {
        if (!pstatstg)
            return STG_E_INVALIDPOINTER;
        std::memset(pstatstg, 0, sizeof(*pstatstg));
        pstatstg->type = STGTY_STREAM;
        pstatstg->cbSize.QuadPart = buf_.size() - base_offset_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IStream **) override { return E_NOTIMPL; }
};

// Direct zero-GDI+ BMP draw path for standard uncompressed 24/32-bit BMPs (very common from icon extractors).
bool try_draw_bmp_fast(edk::bytes_view bytes, HDC dc, int dst_w, int dst_h, int &out_img_w, int &out_img_h,
                       bool probe_only) {
    if (bytes.size() < sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER))
        return false;
    BITMAPFILEHEADER bf{};
    std::memcpy(&bf, bytes.data(), sizeof(bf));
    if (bf.bfType != 0x4D42)
        return false;
    BITMAPINFOHEADER bi{};
    std::memcpy(&bi, bytes.data() + sizeof(bf), sizeof(bi));
    if (bi.biSize < sizeof(BITMAPINFOHEADER) || bi.biCompression != BI_RGB)
        return false;
    if (bi.biBitCount != 24 && bi.biBitCount != 32)
        return false;
    int sw = bi.biWidth;
    int sh = bi.biHeight < 0 ? -bi.biHeight : bi.biHeight;
    if (sw <= 0 || sh <= 0 || sw > 16384 || sh > 16384)
        return false;
    size_t row_bytes = ((static_cast<size_t>(sw) * bi.biBitCount + 31u) / 32u) * 4u;
    size_t pixel_bytes = row_bytes * static_cast<size_t>(sh);
    if (bf.bfOffBits < sizeof(bf) + bi.biSize || bf.bfOffBits > bytes.size() ||
        pixel_bytes > bytes.size() - bf.bfOffBits)
        return false;
    out_img_w = sw;
    out_img_h = sh;
    if (probe_only)
        return true;
    BITMAPINFO bmi{};
    bmi.bmiHeader = bi;
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    SetStretchBltMode(dc, HALFTONE);
    StretchDIBits(dc, 0, 0, dst_w, dst_h, 0, 0, sw, sh, bytes.data() + bf.bfOffBits, &bmi, DIB_RGB_COLORS, SRCCOPY);
    return true;
}

} // namespace

Images::Images(edk::bytes_view data) {
    if (data.size() <= 8 || data.size() > UINT_MAX)
        return;
    edk::archive_reader in(data);
    unsigned header;
    in >> header;
    if (header != mark)
        return;
    in >> transparent_;
    const uint64_t h = hash_bytes(data);
    {
        auto &cache = mru_cache();
        std::lock_guard guard(cache.mtx);
        if (cache.list && cache.size == data.size() && cache.hash == h && cache.transparent == transparent_) {
            list_ = cache.list;
            cache.list = nullptr;
            cache.size = 0;
            return;
        }
    }
    auto body = in.read_raw(in.remaining());
    IStream *stream = SHCreateMemStream(body.data(), static_cast<UINT>(body.size()));
    if (stream) {
        list_ = ImageList_Read(stream);
        stream->Release();
    }
}
Images::Images(int w, int h) {
    if (w > 0 && h > 0)
        list_ = ImageList_Create(w, h, ILC_COLOR32 | ILC_MASK, 0, 32);
}
edk::bytes Images::save() const {
    edk::bytes result;
    if (!list_)
        return result;
    int w = 0, h = 0;
    const int cnt = ImageList_GetImageCount(list_);
    if (cnt > 0 && ImageList_GetIconSize(list_, &w, &h)) {
        const size_t est = 64u + static_cast<size_t>(cnt) * static_cast<size_t>(w) * static_cast<size_t>(h) * 4u +
                           static_cast<size_t>(cnt) * static_cast<size_t>(w) * static_cast<size_t>(h) / 4u;
        if (est < 128u * 1024u * 1024u)
            result.reserve(est);
    }
    {
        edk::archive_writer out(result);
        out << mark << transparent_;
    }
    auto *stream = new BytesWriteStream(result);
    const BOOL ok = ImageList_Write(list_, stream);
    stream->Release();
    if (!ok)
        result.clear();
    return result;
}
edk::bytes Images::save_and_cache() {
    edk::bytes result = save();
    if (!result.empty() && list_) {
        const uint64_t h = hash_bytes(result);
        auto &cache = mru_cache();
        std::lock_guard guard(cache.mtx);
        if (cache.list)
            ImageList_Destroy(cache.list);
        cache.list = list_;
        cache.hash = h;
        cache.size = result.size();
        cache.transparent = transparent_;
        list_ = nullptr;
    }
    return result;
}
int Images::fast_count(edk::bytes_view data) {
    if (data.size() >= 14) {
        unsigned header = 0;
        std::memcpy(&header, data.data(), 4);
        if (header == mark && data[8] == 'I' && data[9] == 'L') {
            uint16_t cnt = 0;
            std::memcpy(&cnt, data.data() + 12, 2);
            return static_cast<int>(cnt);
        }
    }
    return Images(data).count();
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
    if (!list_ || bytes.empty() || !ImageList_GetIconSize(list_, &w, &h))
        return -1;
    int sw = 0, sh = 0;
    const bool is_fast_bmp = try_draw_bmp_fast(bytes, nullptr, 0, 0, sw, sh, true);
    std::unique_ptr<Image> gdi_img;
    if (is_fast_bmp) {
        if (sh == h && sw % w == 0)
            w = sw;
    } else {
        gdi_img = std::make_unique<Image>(bytes);
        if (!gdi_img->valid())
            return -1;
        if (gdi_img->height() == h && gdi_img->width() % w == 0)
            w = gdi_img->width();
    }
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    auto bmp = CreateCompatibleBitmap(screen, w, h);
    ReleaseDC(nullptr, screen);
    auto old = SelectObject(dc, bmp);
    RECT r{0, 0, w, h};
    SetDCBrushColor(dc, key == -16777216 ? RGB(255, 0, 255) : key);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    if (is_fast_bmp)
        try_draw_bmp_fast(bytes, dc, w, h, sw, sh, false);
    else
        gdi_img->draw(dc, r);
    if (key == -16777216)
        key = GetPixel(dc, 0, 0);
    SelectObject(dc, old);
    int index = ImageList_AddMasked(list_, bmp, key);
    DeleteObject(bmp);
    DeleteDC(dc);
    return index;
}
} // namespace iext2
