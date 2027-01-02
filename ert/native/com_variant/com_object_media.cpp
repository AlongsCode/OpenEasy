#include "com_object_internal.hpp"

namespace krnln::com {

namespace {

int32_t get_font_points(const LOGFONTW& lf) noexcept {
    HDC hdc = GetDC(nullptr);
    int log_y = 96;
    if (hdc) {
        log_y = GetDeviceCaps(hdc, LOGPIXELSY);
        ReleaseDC(nullptr, hdc);
    }
    if (log_y <= 0) {
        return 9;
    }
    const int64_t h = lf.lfHeight < 0 ? -static_cast<int64_t>(lf.lfHeight) : static_cast<int64_t>(lf.lfHeight);
    return static_cast<int32_t>((h * 72 + log_y / 2) / log_y);
}

bool encode_hbitmap_to_bmp(HBITMAP hbmp, SmallBuf<uint8_t, 256>& out) noexcept {
    out.reset();
    if (!hbmp) {
        return false;
    }
    BITMAP bm{};
    if (GetObjectW(hbmp, sizeof(bm), &bm) != sizeof(bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0) {
        return false;
    }
    const uint64_t w = static_cast<uint64_t>(bm.bmWidth);
    const uint64_t h = static_cast<uint64_t>(bm.bmHeight);
    const uint64_t img_bytes64 = w * 4ULL * h;
    constexpr uint32_t kOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    if (img_bytes64 == 0 || img_bytes64 > static_cast<uint64_t>(UINT32_MAX - kOffBits)) {
        return false;
    }
    const size_t img_bytes = static_cast<size_t>(img_bytes64);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bm.bmWidth;
    bmi.bmiHeader.biHeight = bm.bmHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    SmallBuf<uint8_t, 256> pixels;
    if (!pixels.resize_zero(img_bytes)) {
        return false;
    }
    HDC hdc = GetDC(nullptr);
    const int lines = GetDIBits(
        hdc, hbmp, 0, static_cast<UINT>(bm.bmHeight), pixels.data(), &bmi, DIB_RGB_COLORS);
    if (hdc) {
        ReleaseDC(nullptr, hdc);
    }
    if (lines <= 0) {
        return false;
    }

    BITMAPFILEHEADER bfh{};
    bfh.bfType = 0x4D42; // "BM"
    bfh.bfSize = kOffBits + static_cast<uint32_t>(img_bytes);
    bfh.bfOffBits = kOffBits;

    if (!out.reserve(static_cast<size_t>(kOffBits) + img_bytes)) {
        return false;
    }
    return out.append(reinterpret_cast<const uint8_t*>(&bfh), sizeof(bfh)) &&
           out.append(reinterpret_cast<const uint8_t*>(&bmi.bmiHeader), sizeof(bmi.bmiHeader)) &&
           out.append(pixels.data(), img_bytes);
}

HGLOBAL bytes_to_hglobal(const uint8_t* data, size_t len) noexcept {
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, len > 0 ? len : 1u);
    if (!hg) {
        return nullptr;
    }
    void* dst = GlobalLock(hg);
    if (!dst) {
        GlobalFree(hg);
        return nullptr;
    }
    if (len > 0 && data) {
        memcpy(dst, data, len);
    } else {
        static_cast<uint8_t*>(dst)[0] = 0;
    }
    GlobalUnlock(hg);
    return hg;
}

} // namespace

} // namespace krnln::com

using namespace krnln::com;

extern "C" {

int32_t EASY_COM_CDECL easy_com_font_from_ifont(void* unk_raw, EasyFontData* out_font, int32_t* out_err_code) {
    try {
        ensure_com_init_impl();
        LOGFONTW lf{};
        int32_t points = 9;
        int32_t err = 0;

        auto* src = static_cast<IUnknown*>(unk_raw);
        ComPtr<IFont> font;
        if (!src) {
            err = -1;
        } else if (FAILED(src->QueryInterface(IID_IFont, font.put_void())) || !font) {
            err = -6;
        } else {
            HFONT hfont = nullptr;
            CY cy_sz{};
            if (FAILED(font->get_hFont(&hfont)) || FAILED(font->get_Size(&cy_sz))) {
                err = -6;
            } else {
                GetObjectW(hfont, sizeof(lf), &lf);
                const long long pts = llround(currency_to_double(cy_sz));
                points = static_cast<int32_t>(pts < 0 ? -pts : pts);
            }
        }

        if (err != 0) {
            GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(lf), &lf);
            points = get_font_points(lf);
        }

        if (out_err_code) {
            *out_err_code = err;
        }
        if (out_font) {
            size_t flen = 0;
            while (flen < LF_FACESIZE && lf.lfFaceName[flen] != L'\0') {
                ++flen;
            }
            out_font->orient    = lf.lfOrientation;
            out_font->bold      = lf.lfWeight >= FW_BOLD ? 1 : 0;
            out_font->italic    = lf.lfItalic != 0 ? 1 : 0;
            out_font->strikeout = lf.lfStrikeOut != 0 ? 1 : 0;
            out_font->underline = lf.lfUnderline != 0 ? 1 : 0;
            out_font->points    = points;
            out_font->face_name = alloc_host_text_from_wide(lf.lfFaceName, flen);
        }
        return err == 0 ? 1 : 0;
    } catch (...) {
        if (out_err_code) {
            *out_err_code = -6;
        }
        return 0;
    }
}

void* EASY_COM_CDECL easy_com_ifont_from_font(const EasyFontData* font) {
    try {
        if (!font) {
            return nullptr;
        }
        ensure_com_init_impl();

        LOGFONTW stock{};
        GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(stock), &stock);

        WideBuf wface;
        if (font->face_name && *font->face_name != '\0') {
            (void)host_cstr_to_wide(font->face_name, wface);
        }
        if (wface.empty()) {
            (void)wface.assign_cstr(L"宋体");
        }

        FONTDESC fd{};
        fd.cbSizeofstruct = sizeof(FONTDESC);
        fd.lpstrName      = wface.data();
        fd.cySize         = double_to_currency(font->points < 0 ? 0.0 : static_cast<double>(font->points));
        fd.sWeight        = font->bold != 0 ? static_cast<SHORT>(FW_BOLD) : static_cast<SHORT>(FW_NORMAL);
        fd.sCharset       = static_cast<SHORT>(stock.lfCharSet);
        fd.fItalic        = font->italic != 0 ? TRUE : FALSE;
        fd.fUnderline     = font->underline != 0 ? TRUE : FALSE;
        fd.fStrikethrough = font->strikeout != 0 ? TRUE : FALSE;

        ComPtr<IDispatch> fdisp;
        if (FAILED(OleCreateFontIndirect(&fd, IID_IFontDisp, fdisp.put_void())) || !fdisp) {
            return nullptr;
        }
        ComPtr<IUnknown> unk;
        if (FAILED(fdisp->QueryInterface(IID_IUnknown, unk.put_void())) || !unk) {
            return nullptr;
        }
        return unk.detach();
    } catch (...) {
        return nullptr;
    }
}

void EASY_COM_CDECL easy_com_cmd_create_pic_disp_obj(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        if (!dst || s1.dt_data_type != EASY_SDT_BIN) {
            return;
        }
        const uint8_t* bytes = nullptr;
        size_t len = 0;
        (void)read_easy_bin(s1.value.bin_ptr, bytes, len);
        if (!bytes || len == 0 || len > static_cast<size_t>(LONG_MAX)) {
            return;
        }

        ComPtr<IDispatch> pic_disp;

        // Path 1: OleLoadPicture directly for BMP / JPG / GIF / ICO / WMF / EMF.
        HGLOBAL hg = bytes_to_hglobal(bytes, len);
        if (hg) {
            ComPtr<IStream> stm;
            if (SUCCEEDED(CreateStreamOnHGlobal(hg, TRUE, stm.put())) && stm) {
                if (FAILED(OleLoadPicture(
                        stm.get(),
                        static_cast<LONG>(len),
                        FALSE,
                        IID_IPictureDisp,
                        pic_disp.put_void()))) {
                    pic_disp.reset();
                }
            } else {
                GlobalFree(hg);
            }
        }

        // Path 2: Optional host image decoder callback (e.g. PNG / PCX / CUR).
        if (!pic_disp) {
            const EasyComHostApi api = snapshot_host_api();
            if (api.decode_picture_handle) {
                int32_t is_icon = 0;
                void* handle = api.decode_picture_handle(bytes, len, &is_icon);
                if (handle) {
                    PICTDESC pd{};
                    pd.cbSizeofstruct = sizeof(PICTDESC);
                    if (is_icon != 0) {
                        pd.picType = PICTYPE_ICON;
                        pd.icon.hicon = static_cast<HICON>(handle);
                        if (FAILED(OleCreatePictureIndirect(&pd, IID_IPictureDisp, TRUE, pic_disp.put_void()))) {
                            DestroyIcon(static_cast<HICON>(handle));
                        }
                    } else {
                        pd.picType = PICTYPE_BITMAP;
                        pd.bmp.hbitmap = static_cast<HBITMAP>(handle);
                        pd.bmp.hpal = nullptr;
                        if (FAILED(OleCreatePictureIndirect(&pd, IID_IPictureDisp, TRUE, pic_disp.put_void()))) {
                            DeleteObject(static_cast<HBITMAP>(handle));
                        }
                    }
                }
            }
        }

        if (!pic_disp) {
            return;
        }
        ComPtr<IUnknown> unk;
        if (FAILED(pic_disp->QueryInterface(IID_IUnknown, unk.put_void())) || !unk) {
            return;
        }

        free_com_obj_storage(dst);
        dst->unk = unk.detach();
        dst->data = nullptr;
        write_bool(ret, true);
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_create_font_disp_obj(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        write_bool(ret, false);
        ensure_com_init_impl();

        EasyMDataInf s0{};
        EasyMDataInf s1{};
        if (!arg_at(args, argc, 0, s0) || !arg_at(args, argc, 1, s1)) {
            return;
        }
        auto* dst = static_cast<EasyComObjectStorage*>(s0.value.compound_data);
        const auto* input = static_cast<const EasyFontData*>(s1.value.compound_data);
        if (!dst || !input) {
            return;
        }

        void* unk = easy_com_ifont_from_font(input);
        if (!unk) {
            return;
        }
        free_com_obj_storage(dst);
        dst->unk = unk;
        dst->data = nullptr;
        write_bool(ret, true);
    } catch (...) {
        write_bool(ret, false);
    }
}

void EASY_COM_CDECL easy_com_cmd_get_pic(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        ensure_com_init_impl();
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
            const auto* obj = static_cast<const EasyComObjectStorage*>(s0.value.compound_data);
            if (obj->unk) {
                ComPtr<IPicture> pic;
                if (SUCCEEDED(static_cast<IUnknown*>(obj->unk)->QueryInterface(IID_IPicture, pic.put_void())) && pic) {
                    ComPtr<IStream> stm;
                    if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, stm.put())) && stm) {
                        LONG written = 0;
                        if (SUCCEEDED(pic->SaveAsFile(stm.get(), TRUE, &written)) && written > 0) {
                            HGLOBAL hg = nullptr;
                            if (SUCCEEDED(GetHGlobalFromStream(stm.get(), &hg)) && hg) {
                                const void* p = GlobalLock(hg);
                                if (p) {
                                    write_host_bin(ret, static_cast<const uint8_t*>(p), static_cast<size_t>(written));
                                    GlobalUnlock(hg);
                                    return;
                                }
                            }
                        }
                    }

                    // Fallback: extract HBITMAP and serialize as 32-bpp BMP.
                    SHORT pic_type = PICTYPE_NONE;
                    OLE_HANDLE hpic = 0;
                    if (SUCCEEDED(pic->get_Type(&pic_type)) && pic_type == PICTYPE_BITMAP &&
                        SUCCEEDED(pic->get_Handle(&hpic)) && hpic != 0) {
                        SmallBuf<uint8_t, 256> bmp_bytes;
                        auto hbmp = reinterpret_cast<HBITMAP>(static_cast<ULONG_PTR>(hpic));
                        if (encode_hbitmap_to_bmp(hbmp, bmp_bytes)) {
                            write_host_bin(ret, bmp_bytes.data(), bmp_bytes.size());
                            return;
                        }
                    }
                }
            }
        }
        write_host_bin(ret, nullptr, 0);
    } catch (...) {
        write_host_bin(ret, nullptr, 0);
    }
}

void EASY_COM_CDECL easy_com_cmd_get_font(EasyMDataInf* ret, int32_t argc, const EasyMDataInf* args) {
    try {
        if (!ret) {
            return;
        }
        ensure_com_init_impl();

        void* src_unk = nullptr;
        EasyMDataInf s0{};
        if (arg_at(args, argc, 0, s0) && s0.value.compound_data) {
            src_unk = static_cast<const EasyComObjectStorage*>(s0.value.compound_data)->unk;
        }

        auto* out = static_cast<EasyFontData*>(host_malloc(sizeof(EasyFontData)));
        int32_t err = 0;
        if (out) {
            memset(out, 0, sizeof(EasyFontData));
            (void)easy_com_font_from_ifont(src_unk, out, &err);
        } else {
            err = src_unk ? -6 : -1;
        }
        write_compound(ret, host_resolve_win32_type(EASY_ORDINAL_FONT), out);
        set_com_err(err);
    } catch (...) {
        write_null(ret);
    }
}

} // extern "C"
