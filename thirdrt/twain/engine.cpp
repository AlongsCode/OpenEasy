#include "arguments.hpp"
#include "components.hpp"
#include "scanner.hpp"
#include <vfw.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
namespace twain_components {
namespace {
namespace native = twain_native;
using namespace native;
using Microsoft::WRL::ComPtr;
edk::bytes bmp(edk::bytes_view dib) {
    BITMAPINFOHEADER h{};
    if (dib.size() < sizeof(h) || dib.size() > 268435456)
        return {};
    memcpy(&h, dib.data(), sizeof(h));
    if (h.biSize < sizeof(h) || h.biSize > dib.size() || h.biWidth <= 0 || h.biWidth > 32768 || !h.biHeight ||
        h.biHeight < -32768 || h.biHeight > 32768 || h.biPlanes != 1)
        return {};
    if (h.biCompression != BI_RGB && h.biCompression != BI_BITFIELDS)
        return {};
    switch (h.biBitCount) {
    case 1:
    case 4:
    case 8:
    case 16:
    case 24:
    case 32:
        break;
    default:
        return {};
    }
    auto colors = h.biClrUsed ? h.biClrUsed : (h.biBitCount <= 8 ? 1u << h.biBitCount : 0);
    if (colors > 65536)
        return {};
    size_t offset = h.biSize + 4 * colors + (h.biSize == 40 && h.biCompression == BI_BITFIELDS ? 12 : 0);
    size_t bytes = size_t((h.biWidth * h.biBitCount + 31) / 32) * 4 * abs(h.biHeight);
    if (offset + bytes > dib.size())
        return {};
    BITMAPFILEHEADER header{0x4D42, (DWORD)(14 + offset + bytes), 0, 0, (DWORD)(14 + offset)};
    edk::bytes result(header.bfSize);
    memcpy(result.mutable_data(), &header, 14);
    memcpy(result.mutable_data() + 14, dib.data(), offset + bytes);
    return result;
}
edk::bytes bitmap(edk::bytes_view in) {
    if (in.size() < 54 || in[0] != 'B' || in[1] != 'M')
        return {};
    auto out = bmp(in.subspan(14));
    if (out.empty() || memcmp(out.data() + 10, in.data() + 10, 4))
        return {};
    return out;
}
// WIC streams make compressed frames self-contained and independent of VfW codecs.
edk::bytes transcode(edk::bytes_view data, bool encode) {
    if (data.empty() || data.size() > 268435456)
        return {};
    struct Com {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ~Com() {
            if (SUCCEEDED(hr))
                CoUninitialize();
        }
    } com;
    ComPtr<IWICImagingFactory> f;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> src;
    ComPtr<IStream> out;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> dst;
    UINT w = 0, h = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) ||
        FAILED(f->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE *>(data.data()), (DWORD)data.size())) ||
        FAILED(f->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec)) ||
        FAILED(dec->GetFrame(0, &src)) || FAILED(src->GetSize(&w, &h)) || !w || !h ||
        uint64_t(w) * h > 60000000 || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &out)) ||
        FAILED(f->CreateEncoder(encode ? GUID_ContainerFormatPng : GUID_ContainerFormatBmp, nullptr, &enc)) ||
        FAILED(enc->Initialize(out.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(enc->CreateNewFrame(&dst, nullptr)) || FAILED(dst->Initialize(nullptr)) ||
        FAILED(dst->SetSize(w, h)))
        return {};
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    if (FAILED(dst->SetPixelFormat(&fmt)) || FAILED(dst->WriteSource(src.Get(), nullptr)) ||
        FAILED(dst->Commit()) || FAILED(enc->Commit()))
        return {};
    STATSTG st{};
    if (FAILED(out->Stat(&st, STATFLAG_NONAME)) || st.cbSize.QuadPart > 268435456 ||
        FAILED(out->Seek({}, STREAM_SEEK_SET, nullptr)))
        return {};
    edk::bytes result(st.cbSize.LowPart);
    ULONG got = 0;
    if (FAILED(out->Read(result.mutable_data(), (ULONG)result.size(), &got)) || got != result.size())
        return {};
    return result;
}
struct Device : Unit {
    bool video, busy{}, capturing{};
    Manager manager;
    HWND cap{};
    std::vector<std::pair<int, std::string>> drivers;
    edk::bytes image, raw;
    Device(bool cam)
        : Unit({0, 0, 0, 0, std::string(), 1, 0, 0, 0, std::string(), 0, std::string(), -1, 0, 0., 0., 0., 0.,
                0}),
          video(cam) {}
    LPCWSTR window_class() const override { return L"STATIC"; }
    DWORD style() override { return WS_CLIPCHILDREN | SS_NOTIFY; }
    void convert(abi::pfn_cnv_t, intptr_t) override {}
    void archive(edk::archive_reader *r, edk::archive_writer *w) override {
        if (r) {
            auto a = r->read_raw(r->remaining());
            raw = edk::bytes(a.data(), a.size());
        }
        if (w)
            w->write_raw(raw);
    }
    void disconnect() {
        if (IsWindow(cap)) {
            capSetCallbackOnVideoStream(cap, nullptr);
            capCaptureAbort(cap);
            capDriverDisconnect(cap);
            DestroyWindow(cap);
        }
        cap = nullptr;
    }
    ~Device() override { disconnect(); }
    void apply(int i) override {
        if (i == 10 && !busy) {
            if (video)
                disconnect();
            select(num(10));
        }
    }
    void snapshot(int i) override {
        if (i >= 8 && i <= 10 && !busy && !num(8) && !id.design)
            init();
    }
    bool init() {
        if (video) {
            drivers.clear();
            for (int j = 0; j < 10; j++) {
                wchar_t name[128]{}, ver[128]{};
                if (capGetDriverDescriptionW(j, name, 128, ver, 128))
                    drivers.emplace_back(j, edk::os::from_wide(name));
            }
            num(8) = (int)drivers.size();
        } else {
            if (!manager.open(GetAncestor(window, GA_ROOT))) {
                str(11) = "未能加载或打开对应位宽的 TWAIN 数据源管理器";
                return false;
            }
            num(8) = (int)manager.sources.size();
        }
        if (!num(8)) {
            str(11) = "未找到可用的设备来源";
            return false;
        }
        select(num(10) > 0 && num(10) <= num(8) ? num(10) : 1);
        return true;
    }
    void select(int n) {
        if (n < 1 || n > num(8)) {
            num(10) = 0;
            str(9).clear();
            return;
        }
        num(10) = n;
        str(11).clear();
        if (video)
            str(9) = drivers[n - 1].second;
        else {
            auto &name = manager.sources[n - 1].ProductName;
            str(9).assign(name, strnlen(name, sizeof(name)));
        }
    }
    void send(edk::bytes data) {
        if (data.size() < 54)
            return;
        image = std::move(data);
        InvalidateRect(window, nullptr, TRUE);
        if (!ready || id.design)
            return;
        abi::event_notify2 e{};
        e.m_dwFormId = id.form;
        e.m_dwUnitId = id.unit;
        e.m_nArgCount = video ? 1 : 3;
        auto &a = e.m_arg[0].m_inf;
        a.m_dtDataType = abi::sdt_bin;
        a.m_pBin = edk::host::clone_bin(image);
        if (!a.m_pBin)
            return;
        BITMAPINFOHEADER h{};
        memcpy(&h, image.data() + 14, 40);
        for (int i = 1; i <= 2; i++) {
            e.m_arg[i].m_inf.m_dtDataType = abi::sdt_int;
            e.m_arg[i].m_inf.m_int = i == 1 ? h.biWidth : abs(h.biHeight);
        }
        edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&e));
        edk::host::free(a.m_pBin);
    }
    static LRESULT CALLBACK frame(HWND child, LPVIDEOHDR v) {
        try {
            auto d = std::dynamic_pointer_cast<Device>(find(GetParent(child)));
            if (!d || !v || !v->lpData || v->dwBytesUsed > 268435456)
                return 0;
            int n = capGetVideoFormatSize(child);
            if (n < 40 || n > 1048576)
                return 0;
            edk::bytes b(n + v->dwBytesUsed);
            if (!capGetVideoFormat(child, b.mutable_data(), n))
                return 0;
            memcpy(b.mutable_data() + n, v->lpData, v->dwBytesUsed);
            d->send(bmp(b));
        } catch (...) {
            return 0;
        }
        return 1;
    }
    bool camera() {
        if (IsWindow(cap))
            return true;
        if (!init())
            return false;
        RECT r{};
        GetClientRect(window, &r);
        cap = capCreateCaptureWindowW(L"Capture", WS_CHILD | WS_VISIBLE, 0, 0, r.right, r.bottom, window, 1);
        if (!cap || !capDriverConnect(cap, drivers[num(10) - 1].first)) {
            disconnect();
            return false;
        }
        capPreviewScale(cap, TRUE);
        capSetCallbackOnVideoStream(cap, frame);
        return true;
    }
    Reply message(UINT m, WPARAM, LPARAM lp) override {
        if (m == WM_SIZE && cap)
            MoveWindow(cap, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
        if (m == WM_DESTROY)
            disconnect();
        if (m != WM_PAINT || image.empty())
            return {};
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        RECT r{};
        GetClientRect(window, &r);
        BITMAPFILEHEADER head{};
        memcpy(&head, image.data(), 14);
        auto info = (BITMAPINFO *)(image.data() + 14);
        StretchDIBits(dc, 0, 0, r.right, r.bottom, 0, 0, info->bmiHeader.biWidth,
                      abs(info->bmiHeader.biHeight), image.data() + head.bfOffBits, info, DIB_RGB_COLORS,
                      SRCCOPY);
        EndPaint(window, &ps);
        return 0;
    }
    bool save(std::string_view path) {
        if (image.empty() || path.empty())
            return false;
        std::ofstream f(std::filesystem::path(edk::os::to_wide(path)), std::ios::binary);
        return bool(f.write((const char *)image.data(), image.size()).flush());
    }
    bool video_cmd(int op, Arguments a) {
        if (op == 15) {
            auto data = bitmap(a.bytes(1));
            if (data.empty())
                return false;
            image = std::move(data);
            InvalidateRect(window, nullptr, TRUE);
            return true;
        }
        if (op == 16)
            return !capturing;
        if (op == 12)
            return cap && capCaptureStop(cap);
        if (op == 11 && !cap && !image.empty())
            return save(a.text(1));
        if (!camera())
            return false;
        switch (op) {
        case 4:
            return capDlgVideoSource(cap);
        case 5:
            return capDlgVideoFormat(cap);
        case 6:
            return capDlgVideoDisplay(cap);
        case 7:
            return capPreviewRate(cap, std::max(1, a.integer(2, 50))) && capPreview(cap, a.integer(1));
        case 8:
            return capOverlay(cap, a.integer(1));
        case 9: {
            auto path = edk::os::to_wide(a.text(2));
            if (path.empty() || !capFileSetCaptureFile(cap, path.c_str()))
                return false;
            CAPTUREPARMS par{};
            if (!capCaptureGetSetup(cap, &par, sizeof(par)))
                return false;
            if (!a.integer(1)) {
                par.dwRequestMicroSecPerFrame = std::clamp(a.integer(3), 1, 60000) * 1000;
                par.fMakeUserHitOKToCapture = a.integer(4);
                par.fAbortLeftMouse = a.integer(5);
                par.fAbortRightMouse = a.integer(6);
                par.fLimitEnabled = a.integer(7) > 0;
                par.wTimeLimit = std::max(0, a.integer(7));
            }
            par.fCaptureAudio = FALSE;
            if (!capCaptureSetSetup(cap, &par, sizeof(par)))
                return false;
            capturing = true;
            auto result = capCaptureSequence(cap);
            capturing = false;
            return result;
        }
        case 10:
            return capDlgVideoCompression(cap);
        case 11: {
            auto path = edk::os::to_wide(a.text(1));
            return !path.empty() && capGrabFrameNoStop(cap) && capFileSaveDIB(cap, path.c_str());
        }
        default:
            return false;
        }
    }
    void run(int op, abi::mdata_inf &out, Arguments a) {
        if (id.design || video != (op >= 4))
            return;
        if (op == 2) {
            out.m_bool = save(a.text(1));
            return;
        }
        if (op == 12 || op == 16) {
            out.m_bool = video_cmd(op, a);
            return;
        }
        if (busy)
            return;
        busy = true;
        struct Reset {
            bool &flag;
            ~Reset() { flag = false; }
        } reset{busy};
        str(11).clear();
        if (op == 13 || op == 14) {
            auto result = transcode(a.bytes(1), op == 13);
            if (!result.empty())
                out.m_pBin = edk::host::clone_bin(result);
            else
                str(11) = "无法转换图像";
            return;
        }
        if (video)
            out.m_bool = video_cmd(op, a);
        else if (op == 3)
            out.m_bool = init();
        else if (op == 0) {
            out.m_int = -1;
            if (!init())
                return;
            auto n = manager.select(a.integer(1) != 0, a.integer(2, -1));
            if (n > 0) {
                num(8) = (int)manager.sources.size();
                select(n);
            }
            out.m_int = n > 0 ? 1 : n == 0 ? 2 : -1;
            return;
        } else if (op == 1 && init()) {
            auto data = bmp(manager.scan(num(10), a.integer(1) != 0, props));
            if (!data.empty()) {
                send(std::move(data));
                out.m_bool = 1;
            }
        }
        if (!out.m_bool && str(11).empty())
            str(11) = "设备操作未完成或当前驱动不支持";
    }
};
struct Scanner : Device {
    Scanner() : Device(false) {}
};
struct Video : Device {
    Video() : Device(true) {}
};
} // namespace
abi::hunit_t EDK_WINAPI Type0::twain_TwainControl_CreateUnit(abi::byte_t *data, int size, abi::dword_t style,
                                                             abi::handle_t parent, std::uint32_t id,
                                                             abi::handle_t, int x, int y, int w, int h,
                                                             abi::dword_t form, abi::dword_t unit,
                                                             abi::handle_t, abi::bool_t design) {
    return native::create(native::make<Scanner>, data, size, style, static_cast<HWND>(parent), id, x, y, w, h,
                          form, unit, design != FALSE);
}
abi::pfn_interface_t EDK_WINAPI Type0::GetInterface(abi::InterfaceId id) {
    return native::interface_for(id, twain_TwainControl_CreateUnit,
                                 reinterpret_cast<abi::pfn_interface_t>(&native::convert_for<Scanner>));
}
abi::hunit_t EDK_WINAPI Type2::twain_capControl_CreateUnit(abi::byte_t *data, int size, abi::dword_t style,
                                                           abi::handle_t parent, std::uint32_t id,
                                                           abi::handle_t, int x, int y, int w, int h,
                                                           abi::dword_t form, abi::dword_t unit,
                                                           abi::handle_t, abi::bool_t design) {
    return native::create(native::make<Video>, data, size, style, static_cast<HWND>(parent), id, x, y, w, h,
                          form, unit, design != FALSE);
}
abi::pfn_interface_t EDK_WINAPI Type2::GetInterface(abi::InterfaceId id) {
    return native::interface_for(id, twain_capControl_CreateUnit,
                                 reinterpret_cast<abi::pfn_interface_t>(&native::convert_for<Video>));
}
void call(int cmd, abi::mdata_inf *out, int count, abi::mdata_inf *data) noexcept {
    abi::mdata_inf fallback{};
    if (!out)
        out = &fallback;
    *out = {};
    native::Arguments args{data, count};
    try {
        if (auto unit = args.unit<Device>())
            unit->run(cmd, *out, args);
    } catch (...) {
        *out = {};
    }
}
} // namespace twain_components
extern "C" abi::pfn_interface_t EDK_WINAPI twain_GetInterface_TwainControl(abi::InterfaceId id) {
    return twain_components::Type0::GetInterface(id);
}
extern "C" abi::pfn_interface_t EDK_WINAPI twain_GetInterface_capControl(abi::InterfaceId id) {
    return twain_components::Type2::GetInterface(id);
}
