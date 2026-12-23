#include "runtime.hpp"
#include <atomic>
#include <cstdio>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "windowscodecs.lib")
#include <numbers>
#include <intrin.h>
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "gdi32.lib")

namespace dx {
namespace {
using namespace std;
struct Screen;
struct Surface : Object {
    weak_ptr<Screen> owner;
    weak_ptr<Surface> next, prev;
    HDC dc{};
    HBITMAP bmp{};
    HFONT font{};
    uint32_t *bits{};
    int w{}, h{}, locks{};
    RECT clip{};
    COLORREF key{};
    bool texture{};
    wstring file, name, face;
    vector<unsigned char> mask;
    ~Surface() { release(); }
    void release() {
        if (dc)
            DeleteDC(exchange(dc, nullptr));
        if (bmp)
            DeleteObject(exchange(bmp, nullptr));
        if (font)
            DeleteObject(exchange(font, nullptr));
        bits = nullptr;
        w = h = 0;
        locks = 0;
        mask.clear();
        file.clear();
        face.clear();
    }
    bool make(int width, int height) {
        if (width <= 0 || height <= 0 || width > 32768 || height > 32768 || int64_t(width) * height > 67108864)
            return false;
        BITMAPINFO bi{};
        auto &b = bi.bmiHeader;
        b.biSize = sizeof(b);
        b.biWidth = width;
        b.biHeight = -height;
        b.biPlanes = 1;
        b.biBitCount = 32;
        void *data = nullptr;
        auto image = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &data, nullptr, 0);
        if (!image)
            return false;
        auto ctx = CreateCompatibleDC(nullptr);
        if (!ctx || !SelectObject(ctx, image)) {
            if (ctx)
                DeleteDC(ctx);
            DeleteObject(image);
            return false;
        }
        release();
        dc = ctx;
        bmp = image;
        bits = static_cast<uint32_t *>(data);
        w = width;
        h = height;
        key = 0;
        clip = {0, 0, w, h};
        SetBkMode(dc, TRANSPARENT);
        SetStretchBltMode(dc, COLORONCOLOR);
        return true;
    }
    bool decode(const wstring &path) {
        using Microsoft::WRL::ComPtr;
        struct Apartment {
            HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            ~Apartment() {
                if (SUCCEEDED(status))
                    CoUninitialize();
            }
        } apartment;
        if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE)
            return false;
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        UINT width{}, height{};
        if (FAILED(
                CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
            FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                      WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) ||
            FAILED(factory->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, nullptr,
                                         0, WICBitmapPaletteTypeCustom)) ||
            !make(int(width), int(height)))
            return false;
        if (FAILED(converter->CopyPixels(nullptr, width * 4, width * height * 4, (BYTE *)bits)))
            return false;
        file = path;
        return true;
    }
    bool load(wstring path) {
        auto image = static_cast<HBITMAP>(
            LoadImageW(nullptr, path.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION));
        if (!image)
            return decode(path);
        BITMAP b{};
        GetObjectW(image, sizeof(b), &b);
        auto src = CreateCompatibleDC(nullptr);
        bool ok = src && SelectObject(src, image) && make(b.bmWidth, b.bmHeight) &&
                  BitBlt(dc, 0, 0, w, h, src, 0, 0, SRCCOPY);
        if (src)
            DeleteDC(src);
        DeleteObject(image);
        if (ok)
            file = move(path);
        return ok;
    }
    bool save(const wstring &path) {
        if (!bits || path.empty())
            return false;
        FILE *stream = nullptr;
        if (_wfopen_s(&stream, path.c_str(), L"wb"))
            return false;
        GdiFlush();
        BITMAPFILEHEADER f{};
        BITMAPINFOHEADER b{};
        b.biSize = sizeof(b);
        b.biWidth = w;
        b.biHeight = -h;
        b.biPlanes = 1;
        b.biBitCount = 32;
        b.biSizeImage = w * h * 4;
        f.bfType = 0x4d42;
        f.bfOffBits = sizeof(f) + sizeof(b);
        f.bfSize = f.bfOffBits + b.biSizeImage;
        bool ok = fwrite(&f, sizeof(f), 1, stream) && fwrite(&b, sizeof(b), 1, stream) &&
                  fwrite(bits, b.biSizeImage, 1, stream);
        return fclose(stream) == 0 && ok;
    }
    bool fill(COLORREF c) {
        RECT r{0, 0, w, h};
        SetDCBrushColor(dc, c);
        return dc && FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    }
    bool copy(Surface &s) {
        if (&s == this)
            return true;
        if (!s.dc || !make(s.w, s.h))
            return false;
        file = s.file;
        key = s.key;
        mask = s.mask;
        owner = s.owner;
        return BitBlt(dc, 0, 0, w, h, s.dc, 0, 0, SRCCOPY);
    }
};
using Pic = shared_ptr<Surface>;
struct Screen : Object {
    HWND wnd{};
    Pic front, back;
    int depth = 32, fps{}, frames{}, sequence{};
    bool full{}, multi = true, vram{};
    ULONGLONG epoch{};
    array<PALETTEENTRY, 256> colors{};
    HPALETTE palette{};
    vector<weak_ptr<Surface>> pages;
    ~Screen() {
        if (palette)
            DeleteObject(palette);
    }
    void apply() {
        struct {
            WORD ver, count;
            PALETTEENTRY items[256];
        } p{0x300, 256};
        memcpy(p.items, colors.data(), sizeof(p.items));
        if (!palette)
            palette = CreatePalette(reinterpret_cast<LOGPALETTE *>(&p));
        else
            SetPaletteEntries(palette, 0, 256, p.items);
    }
    bool present(bool stretch, bool showFps) {
        if (!back || !back->dc || !front || !IsWindow(wnd))
            return false;
        RECT client{};
        GetClientRect(wnd, &client);
        const int w = back->w, h = back->h;
        BitBlt(front->dc, 0, 0, w, h, back->dc, 0, 0, SRCCOPY);
        auto now = GetTickCount64();
        ++frames;
        if (now - epoch >= 1000) {
            fps = int(1000ull * frames / (now - epoch));
            epoch = now;
            frames = 0;
        }
        if (showFps) {
            auto s = to_wstring(fps);
            SetTextColor(front->dc, RGB(255, 255, 255));
            TextOutW(front->dc, 2, 2, s.data(), int(s.size()));
        }
        HDC dc = GetDC(wnd);
        if (!dc)
            return false;
        bool ok = StretchBlt(dc, 0, 0, stretch || full ? client.right : w, stretch || full ? client.bottom : h,
                             front->dc, 0, 0, w, h, SRCCOPY);
        ReleaseDC(wnd, dc);
        return ok;
    }
};
struct Layer : Object {
    Pic image;
    int x{}, y{};
};
struct Sprite : Object {
    Pic image;
    int x{}, y{}, vx{}, vy{}, width{}, height{}, total{}, frame{}, delay{}, status{}, type{}, sx{}, sy{}, shadow{},
        alpha = 256, tw{}, th{};
    bool hit{};
    double angle{};
    float scale = 1;
    weak_ptr<Sprite> next, prev;
    RECT src() const {
        int cols = image->w / width;
        int l = frame % cols * width, t = frame / cols * height;
        return {l, t, l + width, t + height};
    }
};
inline uint32_t pixel(COLORREF c) { return RGB(GetBValue(c), GetGValue(c), GetRValue(c)); }
inline uint32_t blend(uint32_t s, uint32_t d, int a) {
    unsigned b = 256 - a;
    return ((((s & 0xff00ff) * a + (d & 0xff00ff) * b) >> 8) & 0xff00ff) |
           ((((s & 0x00ff00) * a + (d & 0x00ff00) * b) >> 8) & 0x00ff00);
}
bool draw(Surface &s, Surface &d, int x, int y, RECT r, int mode, int w = 0, int h = 0, int alpha = 128,
          double angle = 0) {
    if (!s.dc || !d.dc)
        return false;
    if (r.right <= r.left || r.bottom <= r.top || int64_t(r.right) - r.left > 65536 ||
        int64_t(r.bottom) - r.top > 65536)
        return false;
    int sw = r.right - r.left, sh = r.bottom - r.top;
    if (!w)
        w = sw;
    if (!h)
        h = sh;
    if (w <= 0 || h <= 0 || w > 65536 || h > 65536)
        return false;
    bool key = (mode >= 134 && mode <= 135) || mode == 137 || mode == 139 || mode == 141 || mode == 143 ||
               mode == 145 || mode == 147 || mode == 148 || mode == 149 || mode == 152 || mode == 155;
    if (&s == &d && mode > 133) {
        Surface tmp;
        return tmp.copy(s) && draw(tmp, d, x, y, r, mode, w, h, alpha, angle);
    }
    if (mode == 132 || mode == 133 || mode == 150 || mode == 151)
        return w == sw && h == sh ? BitBlt(d.dc, x, y, w, h, s.dc, r.left, r.top, SRCCOPY)
                                  : StretchBlt(d.dc, x, y, w, h, s.dc, r.left, r.top, sw, sh, SRCCOPY);
    if ((mode == 134 || mode == 135 || mode == 149 || mode == 152) && r.left >= 0 && r.top >= 0 && r.right <= s.w &&
        r.bottom <= s.h)
        return TransparentBlt(d.dc, x, y, w, h, s.dc, r.left, r.top, sw, sh, s.key);
    if (mode == 148 && s.mask.empty())
        return false;
    GdiFlush();
    int left = max<int>(x, d.clip.left), top = max<int>(y, d.clip.top);
    int right = int(min<int64_t>(int64_t(x) + w, d.clip.right)),
        bottom = int(min<int64_t>(int64_t(y) + h, d.clip.bottom));
    const double c = cos(angle), sn = sin(angle);
    const auto transparent = pixel(s.key);
    alpha = clamp(alpha, 0, 256);
    for (int j = top; j < bottom; ++j)
        for (int i = left; i < right; ++i) {
            int u = int(int64_t(i - x) * sw / w), v = int(int64_t(j - y) * sh / h);
            if (mode == 136 || mode == 137)
                u = sw - u - 1;
            if (mode == 138 || mode == 139)
                v = sh - v - 1;
            if (mode >= 154) {
                double dx = (i - x + .5 - w * .5), dy = (j - y + .5 - h * .5);
                u = int(floor((dx * c + dy * sn) * sw / w + sw * .5));
                v = int(floor((-dx * sn + dy * c) * sh / h + sh * .5));
                if (unsigned(u) >= unsigned(sw) || unsigned(v) >= unsigned(sh))
                    continue;
            }
            u += r.left;
            v += r.top;
            if (unsigned(u) >= unsigned(s.w) || unsigned(v) >= unsigned(s.h))
                continue;
            auto k = v * s.w + u;
            auto color = s.bits[k] & 0xffffff;
            if (key && color == transparent)
                continue;
            auto &p = d.bits[j * d.w + i];
            if (mode >= 140 && mode <= 143)
                p = blend(color, p, alpha);
            else if (mode >= 144 && mode <= 147)
                p = blend(0, p, mode > 145 ? 128 : alpha);
            else if (mode == 148)
                p = blend(color, p, s.mask[k] + (s.mask[k] == 255));
            else if (mode == 153)
                p = blend(color, 0, alpha);
            else
                p = color;
        }
    return true;
}
RECT area(Surface &s, RECT *r) { return r ? *r : RECT{0, 0, s.w, s.h}; }
bool screen(int id, V &o, Args a, const shared_ptr<Screen> &ptr) {
    auto &s = *ptr;
    int x = a.n(1), y = a.n(2), z = a.n(3), q = a.n(4);
    if (id == 63 || id == 64 || id == 92) {
        HWND hwnd = id == 92 ? s.wnd : a.hwnd(1);
        if (!IsWindow(hwnd))
            return false;
        auto f = make_shared<Surface>(), b = make_shared<Surface>();
        int w = id == 92 ? x : y, h = id == 92 ? y : z;
        if (!b->make(w, h) || !f->make(w, h))
            return false;
        f->owner = b->owner = ptr;
        s.front = f;
        s.back = b;
        s.wnd = hwnd;
        s.epoch = GetTickCount64();
        s.full = id == 63 || (id == 92 && s.full);
        s.depth = id == 64 ? 32 : (id == 92 ? z : q);
        s.apply();
        return true;
    }
    if (id >= 85 && id <= 87) {
        DEVMODEW m{};
        m.dmSize = sizeof m;
        int i = 0;
        while (EnumDisplaySettingsW(nullptr, i, &m)) {
            if (id == 86 && i == x) {
                a.put(2, m.dmPelsWidth);
                a.put(3, m.dmPelsHeight);
                a.put(4, m.dmBitsPerPel);
                return true;
            }
            if (id == 87 && x == m.dmPelsWidth && y == m.dmPelsHeight && z == m.dmBitsPerPel)
                return true;
            ++i;
        }
        if (id == 85)
            o.m_int = i;
        return false;
    }
    switch (id) {
    case 65: {
        Surface src;
        return s.back && src.load(a.str(1)) && draw(src, *s.back, 0, 0, area(src, nullptr), 132);
    }
    case 66: {
        auto image = (HBITMAP)LoadImageW(nullptr, a.str(1).c_str(), IMAGE_BITMAP, 0, 0,
                                         LR_LOADFROMFILE | LR_CREATEDIBSECTION);
        if (!image)
            return false;
        HDC dc = CreateCompatibleDC(nullptr);
        SelectObject(dc, image);
        RGBQUAD colors[256]{};
        auto n = GetDIBColorTable(dc, 0, 256, colors);
        DeleteDC(dc);
        DeleteObject(image);
        for (unsigned i = 0; i < n; ++i)
            s.colors[i] = {colors[i].rgbRed, colors[i].rgbGreen, colors[i].rgbBlue, 0};
        s.apply();
        return n > 0;
    }
    case 67:
        return s.back && s.back->fill(x);
    case 68:
        return s.back && s.front && s.back->dc && s.front->dc;
    case 69:
        return s.present(y, z);
    case 70:
    case 71:
        if (unsigned(x) >= 256)
            return false;
        if (id == 70) {
            s.colors[x] = {BYTE(y), BYTE(z), BYTE(q), 0};
            s.apply();
        } else {
            auto c = s.colors[x];
            a.put(2, c.peRed);
            a.put(3, c.peGreen);
            a.put(4, c.peBlue);
        }
        return true;
    case 72:
    case 73: {
        if (!a.has(3) || unsigned(x) >= 256 || y < 0 || y > 256 - x)
            return false;
        auto *raw =
            (int *)(id == 72 ? a.data[3].m_pAryData : (a.data[3].m_ppAryData ? *a.data[3].m_ppAryData : nullptr));
        if (!raw || raw[0] != 1 || raw[1] < y)
            return false;
        auto list = reinterpret_cast<int **>(raw + 2);
        for (int i = 0; i < y; ++i) {
            int *e = list[i];
            if (!e)
                return false;
            auto &c = s.colors[x + i];
            if (id == 72)
                c = {BYTE(e[0]), BYTE(e[1]), BYTE(e[2]), BYTE(e[3])};
            else {
                e[0] = c.peRed;
                e[1] = c.peGreen;
                e[2] = c.peBlue;
                e[3] = c.peFlags;
            }
        }
        s.apply();
        return true;
    }
    case 74:
    case 78:
        s.colors.fill({BYTE(x), BYTE(y), BYTE(z), 0});
        s.apply();
        return true;
    case 75:
        s.apply();
        return s.palette != nullptr;
    case 76:
    case 99:
        return s.present(true, false);
    case 77:
    case 98: {
        if (!s.front)
            return false;
        HDC dc = GetDC(s.wnd);
        if (!dc)
            return false;
        bool ok = PatBlt(dc, 0, 0, s.front->w, s.front->h, BLACKNESS);
        ReleaseDC(s.wnd, dc);
        return ok;
    }
    case 79:
        o.m_int = s.back ? s.back->w : 0;
        break;
    case 80:
        o.m_int = s.back ? s.back->h : 0;
        break;
    case 81:
        o.m_int = s.depth;
        break;
    case 82:
    case 83:
        give(o, id == 82 ? s.front : s.back);
        break;
    case 84:
        o.m_int = int(INT_PTR(s.palette));
        break;
    case 88: {
        using Fn = HRESULT(WINAPI *)();
        static auto sync = []() {
            auto m = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            return m ? (Fn)GetProcAddress(m, "DwmFlush") : nullptr;
        }();
        if (!sync || FAILED(sync()))
            Sleep(1);
        return true;
    }
    case 89:
        s.vram = x;
        break;
    case 90:
        s.multi = x;
        break;
    case 91:
        return s.multi;
    case 93:
        o.m_int = x;
        break;
    case 94:
        if (auto p = object<Surface>(a, 1))
            s.pages.push_back(p);
        break;
    case 95:
    case 96: {
        auto which = object<Surface>(a, 1);
        erase_if(s.pages, [&](auto &p) {
            auto page = p.lock();
            if (!page)
                return true;
            if (id == 95 || page == which) {
                page->release();
                return true;
            }
            return false;
        });
        break;
    }
    case 97:
        return x == 0;
    case 100:
        return s.full;
    case 101:
        o.m_int = int(INT_PTR(s.wnd));
        break;
    case 103:
    case 104: {
        bool ok = true;
        for (auto &p : s.pages)
            if (auto page = p.lock()) {
                if (id == 103 && !page->name.empty())
                    ok &= page->save(page->name);
                if (id == 104 && !page->file.empty())
                    ok &= page->load(page->file);
            }
        return ok;
    }
    case 105:
        o.m_int = ++s.sequence;
        break;
    case 106:
        o.m_int = s.fps;
        break;
    }
    return false;
}

bool page(int id, V &o, Args a, Surface &s) {
    int x = a.n(1), y = a.n(2), z = a.n(3), q = a.n(4), k = a.n(5);
    if (id == 110 || id == 111) {
        auto owner = object<Screen>(a, 1);
        if (!owner || !(id == 110 ? s.make(y, z) : s.load(a.str(2))))
            return false;
        s.owner = owner;
        return true;
    }
    if (id == 191 || id == 192) {
        auto src = id == 192 ? object<Surface>(a, 1) : dynamic_pointer_cast<Surface>(get(x));
        return src && s.copy(*src);
    }
    if (id == 186)
        return s.load(a.str(1));
    if (!s.dc)
        return false;
    auto dc = s.dc;
    if (id >= 132 && id <= 155) {
        auto dst = object<Surface>(a, 1);
        if (!dst)
            return false;
        RECT r = area(s, a.ptr<RECT>(4));
        int w = 0, h = 0;
        double theta = 0;
        if (id == 151 || id == 152) {
            w = k;
            h = a.n(6);
            if (w <= 0 || h <= 0)
                return false;
        }
        if (id == 149 || id == 150 || id >= 154) {
            double scale = a.f(id < 154 ? 5 : 6);
            if (!(scale > 0 && scale <= 4096))
                return false;
            if (id >= 154) {
                theta = a.f(5) * numbers::pi / 180.;
                if (!isfinite(theta))
                    return false;
            }
            w = int(clamp<double>((double(r.right) - r.left) * scale, 1, 65537));
            h = int(clamp<double>((double(r.bottom) - r.top) * scale, 1, 65537));
        }
        return draw(s, *dst, y, z, r, id, w, h, a.has(5) && id != 149 && id != 150 ? k : 128, theta);
    }
    if (id >= 115 && id <= 123) {
        COLORREF color = (id == 121 || id == 122 || id <= 116) ? q : (id == 123 ? a.n(6) : k);
        int old = SaveDC(dc);
        if (!old)
            return false;
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, color);
        SelectObject(dc, GetStockObject(id == 118 || id == 122 ? DC_BRUSH : NULL_BRUSH));
        SetDCBrushColor(dc, color);
        if (id == 120)
            SetROP2(dc, R2_NOT);
        BOOL ok = FALSE;
        if (id == 117 || id == 118)
            ok = Rectangle(dc, x, y, z, q);
        else if (id == 123)
            ok = RoundRect(dc, x, y, z, q, k, k);
        else if (id == 121 || id == 122)
            ok = Ellipse(dc, x - z, y - z, x + z + 1, y + z + 1);
        else {
            if (id == 115) {
                q = y;
                y = x;
                x = z;
            }
            if (id == 116) {
                q = z;
                z = y;
                y = q;
            }
            MoveToEx(dc, x, y, nullptr);
            ok = LineTo(dc, z, q);
            if (id != 120)
                SetPixelV(dc, z, q, color);
        }
        RestoreDC(dc, old);
        return ok;
    }
    auto byref = [&](int i) -> RECT * {
        return a.has(i) && a.data[i].m_ppCompoundData ? static_cast<RECT *>(*a.data[i].m_ppCompoundData) : nullptr;
    };
    switch (id) {
    case 112:
        return SetPixelV(dc, x, y, z);
    case 113:
        if (unsigned(x) < unsigned(s.w) && unsigned(y) < unsigned(s.h)) {
            GdiFlush();
            auto &p = s.bits[y * s.w + x];
            p = blend(pixel(z), p, clamp(q, 0, 256));
            return true;
        }
        break;
    case 114:
        o.m_int = GetPixel(dc, x, y);
        break;
    case 124:
        return s.fill(x);
    case 125:
        return PatBlt(dc, x, y, z - x, q - y, DSTINVERT);
    case 126: {
        auto str = a.str(4);
        SetTextColor(dc, z);
        return TextOutW(dc, x, y, str.c_str(), int(str.size()));
    }
    case 127: {
        auto str = a.str(1);
        SetTextColor(dc, y);
        RECT r = area(s, a.ptr<RECT>(3));
        return DrawTextW(dc, str.data(), int(str.size()), &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX) > 0;
    }
    case 128:
        return s.save(a.str(1));
    case 129:
    case 130: {
        RECT *p = byref(id == 129 ? 4 : 1);
        if (!p)
            return false;
        RECT r{};
        if (!IntersectRect(&r, p, &s.clip))
            return false;
        if (id == 129) {
            auto dst = object<Surface>(a, 1);
            if (!dst || !a.data[2].m_pInt || !a.data[3].m_pInt)
                return false;
            LONG u = *a.data[2].m_pInt + r.left - p->left, v = *a.data[3].m_pInt + r.top - p->top;
            RECT target{u, v, u + r.right - r.left, v + r.bottom - r.top}, clipped{};
            if (!IntersectRect(&clipped, &target, &dst->clip))
                return false;
            r.left += clipped.left - u;
            r.top += clipped.top - v;
            r.right += clipped.right - target.right;
            r.bottom += clipped.bottom - target.bottom;
            a.put(2, clipped.left);
            a.put(3, clipped.top);
        }
        *p = r;
        return true;
    }
    case 131: {
        auto src = dynamic_pointer_cast<Surface>(get(x));
        if (!src || src->w != s.w || src->h != s.h)
            return false;
        GdiFlush();
        s.mask.resize(s.w * s.h);
        for (size_t i = 0; i < s.mask.size(); ++i)
            s.mask[i] = BYTE(src->bits[i]);
        return true;
    }
    case 156:
        s.key = x;
        return true;
    case 157:
        s.key = GetPixel(dc, 0, 0);
        return s.key != CLR_INVALID;
    case 158:
        o.m_int = s.key;
        break;
    case 159:
        return s.dc != nullptr;
    case 160: {
        auto name = a.str(1);
        auto font = CreateFontW(z, y, 0, 0, q, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, name.c_str());
        if (!font)
            return false;
        SelectObject(dc, font);
        if (s.font)
            DeleteObject(s.font);
        s.font = font;
        s.face = name;
        return true;
    }
    case 161:
        return s.font && SelectObject(dc, s.font);
    case 162:
        GdiFlush();
        ++s.locks;
        return true;
    case 163:
        if (s.locks) {
            --s.locks;
            return true;
        }
        break;
    case 164:
        o.m_int = int(INT_PTR(dc));
        break;
    case 165:
        return GdiFlush();
    case 166:
        s.texture = x;
        break;
    case 167:
        return s.texture;
    case 168:
        o.m_int = s.w;
        break;
    case 169:
        o.m_int = s.h;
        break;
    case 170:
        o.m_int = s.w * 4;
        break;
    case 171:
    case 190:
        o.m_int = *a.ptr<int>(0);
        break;
    case 172:
        if (auto r = byref(1))
            *r = s.clip;
        break;
    case 173: {
        RECT full{0, 0, s.w, s.h};
        auto r = area(s, a.ptr<RECT>(1));
        IntersectRect(&s.clip, &full, &r);
        SelectClipRgn(dc, nullptr);
        IntersectClipRect(dc, s.clip.left, s.clip.top, s.clip.right, s.clip.bottom);
        break;
    }
    case 174:
    case 177:
    case 189:
        o.m_pText = edk::host::clone_text(edk::os::from_wide(id == 174 ? s.file : id == 177 ? s.face : s.name));
        break;
    case 175:
        give(o, s.owner.lock());
        break;
    case 176:
        o.m_int = 1;
        break;
    case 178: {
        auto *raw = static_cast<int *>(edk::host::alloc(8 + s.mask.size()));
        if (!raw)
            return false;
        raw[0] = 1;
        raw[1] = int(s.mask.size());
        if (!s.mask.empty())
            memcpy(raw + 2, s.mask.data(), s.mask.size());
        o.m_pAryData = raw;
        break;
    }
    case 179: {
        auto raw = a.has(1) ? static_cast<int *>(a.data[1].m_pAryData) : nullptr;
        if (!raw || raw[0] != 1 || raw[1] != s.w * s.h)
            return false;
        auto bytes = (BYTE *)(raw + 2);
        s.mask.assign(bytes, bytes + raw[1]);
        return true;
    }
    case 180:
        s.next = object<Surface>(a, 1);
        break;
    case 181:
        s.prev = object<Surface>(a, 1);
        break;
    case 182:
    case 183:
        give(o, (id == 182 ? s.next : s.prev).lock());
        break;
    case 184:
        o.m_int = IsProcessorFeaturePresent(PF_MMX_INSTRUCTIONS_AVAILABLE);
        break;
    case 185:
        a.put(1, 32);
        a.put(2, 8);
        a.put(3, 0);
        break;
    case 187:
        SetStretchBltMode(dc, COLORONCOLOR);
        break;
    case 188:
        s.name = to_wstring(x) + L".bmp";
        break;
    }
    return false;
}
bool layer(int id, Args a, Layer &l) {
    int x = a.n(1), y = a.n(2);
    if (id == 2) {
        auto p = make_shared<Surface>();
        if (!p->load(a.str(2)))
            return false;
        p->owner = object<Screen>(a, 1);
        l.image = p;
        return true;
    }
    if (id == 3) {
        l.image = object<Surface>(a, 1);
        return l.image && l.image->dc;
    }
    if (!l.image || !l.image->dc)
        return false;
    auto &s = *l.image;
    if (id <= 8) {
        l.x = (l.x + (id == 6 ? -x : id == 7 || id == 8 ? x : 0)) % s.w;
        l.y = (l.y + (id == 4 ? -x : id == 5 ? x : id == 8 ? y : 0)) % s.h;
        return true;
    }
    auto d = object<Surface>(a, 1);
    if (!d || !d->dc)
        return false;
    int startX = (l.x + y) % s.w, startY = (l.y + a.n(3)) % s.h;
    for (int j = startY > 0 ? startY - s.h : startY; j < d->h; j += s.h)
        for (int i = startX > 0 ? startX - s.w : startX; i < d->w; i += s.w)
            if (!draw(s, *d, i, j, area(s, nullptr), id == 11 ? 134 : 132))
                return false;
    return true;
}
bool sprite(int id, V &o, Args a, Sprite &p) {
    int x = a.n(1), y = a.n(2);
    switch (id) {
    case 247: {
        auto img = make_shared<Surface>();
        if (!img->load(a.str(2)))
            return false;
        int w = a.n(3), h = a.n(4), num = a.n(5);
        if (w <= 0 || h <= 0 || num <= 0 || num > (img->w / w) * (img->h / h))
            return false;
        img->owner = object<Screen>(a, 1);
        img->key = GetPixel(img->dc, 0, 0);
        p.image = img;
        p.width = p.tw = w;
        p.height = p.th = h;
        p.frame = 0;
        p.total = num;
        return true;
    }
    case 248:
        p.x = x;
        p.y = y;
        break;
    case 249:
        o.m_int = p.x;
        break;
    case 250:
        o.m_int = p.y;
        break;
    case 251:
        p.vx = x;
        p.vy = y;
        break;
    case 252:
        o.m_int = p.vx;
        break;
    case 253:
        o.m_int = p.vy;
        break;
    case 254:
        p.frame = clamp(x, 0, max(0, p.total - 1));
        break;
    case 255:
        o.m_int = p.frame;
        break;
    case 256:
        o.m_int = p.total;
        break;
    case 257:
        p.delay = x;
        break;
    case 258:
        o.m_int = p.delay;
        break;
    case 259:
        p.status = x;
        break;
    case 260:
        o.m_int = p.status;
        break;
    case 261:
        p.type = x;
        break;
    case 262:
        o.m_int = p.type;
        break;
    case 263:
        p.angle = a.real(1);
        break;
    case 264:
        o.m_double = p.angle;
        break;
    case 265:
        p.scale = a.f(1);
        break;
    case 266:
        o.m_float = p.scale;
        break;
    case 267:
        p.sx = x;
        p.sy = y;
        break;
    case 268:
        p.shadow = x;
        break;
    case 269:
        o.m_int = p.shadow;
        break;
    case 270:
        p.alpha = x;
        break;
    case 271:
        o.m_int = p.alpha;
        break;
    case 272:
        p.tw = x;
        break;
    case 273:
        o.m_int = p.tw;
        break;
    case 274:
        p.th = x;
        break;
    case 275:
        o.m_int = p.th;
        break;
    case 276:
        p.next = object<Sprite>(a, 1);
        break;
    case 277:
        give(o, p.next.lock());
        break;
    case 278:
        p.prev = object<Sprite>(a, 1);
        break;
    case 279:
        give(o, p.prev.lock());
        break;
    case 280:
    case 281: {
        auto b = object<Sprite>(a, 1);
        if (!b || !p.image || !b->image)
            return false;
        RECT a1{p.x, p.y, p.x + p.width, p.y + p.height}, a2{b->x, b->y, b->x + b->width, b->y + b->height}, r{};
        p.hit = IntersectRect(&r, &a1, &a2);
        if (id == 281 && p.hit) {
            auto l = p.src(), m = b->src();
            p.hit = false;
            for (int j = r.top; j < r.bottom && !p.hit; ++j)
                for (int i = r.left; i < r.right && !p.hit; ++i)
                    p.hit = GetPixel(p.image->dc, i - p.x + l.left, j - p.y + l.top) != p.image->key &&
                            GetPixel(b->image->dc, i - b->x + m.left, j - b->y + m.top) != b->image->key;
        }
        return p.hit;
    }
    case 282:
        return p.hit;
    case 283: {
        auto dest = object<Surface>(a, 1);
        if (!p.image || !dest || !isfinite(p.angle) || !(p.scale > 0 && p.scale <= 1024) || p.tw < 1 ||
            p.tw > 32768 || p.th < 1 || p.th > 32768)
            return false;
        auto r = p.src();
        int u = p.x - y, v = p.y - a.n(3), w = int(p.tw * p.scale), h = int(p.th * p.scale);
        if (p.shadow)
            draw(*p.image, *dest, u + p.sx, v + p.sy, r, 145, w, h, p.shadow);
        return draw(*p.image, *dest, u, v, r,
                    p.angle         ? 155
                    : p.alpha < 256 ? 143
                    : a.n(4) == 0   ? 151
                                    : 152,
                    w, h, p.alpha, p.angle * numbers::pi / 180.);
    }
    }
    return false;
}
} // namespace
Ref visual(int id) {
    if (id == 0)
        return make_shared<Layer>();
    if (id == 61)
        return make_shared<Screen>();
    if (id == 107)
        return make_shared<Surface>();
    return make_shared<Sprite>();
}
void graphics(int id, V &o, Args a) {
    bool ok = false;
    if (id < 12) {
        if (auto p = object<Layer>(a))
            ok = layer(id, a, *p);
    } else if (id < 107) {
        if (auto p = object<Screen>(a))
            ok = screen(id, o, a, p);
    } else if (id < 193) {
        if (auto p = object<Surface>(a))
            ok = page(id, o, a, *p);
    } else if (auto p = object<Sprite>(a))
        ok = sprite(id, o, a, *p);
    if (ok)
        o.m_bool = 1;
}
} // namespace dx
