#include "ai/ai_panel_ui_internal.hpp"
#include "platform/ec_platform_cpp.h"

#include <algui/algui_extras.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <wincodec.h>
#endif

namespace easycore_ide::ai {

namespace detail {

void style_ai_compact_btn(alg_widget btn, bool lt, bool primary, bool danger) {
    if (!btn) return;
    alg_color bg{}, hbg{}, pbg{}, fg{}, bd{}, dis_bg{}, dis_fg{}, dis_bd{};
    if (danger) {
        bg  = lt ? alg_color{214, 56, 68, 255}  : alg_color{204, 68, 82, 255};
        hbg = lt ? alg_color{194, 42, 54, 255}  : alg_color{224, 82, 96, 255};
        pbg = lt ? alg_color{170, 32, 44, 255}  : alg_color{180, 52, 66, 255};
        fg  = {255, 255, 255, 255};
        bd  = {0, 0, 0, 0};
    } else if (primary) {
        bg  = lt ? alg_color{86, 73, 176, 255}  : alg_color{113, 96, 232, 255};
        hbg = lt ? alg_color{100, 87, 191, 255} : alg_color{130, 115, 238, 255};
        pbg = lt ? alg_color{67, 55, 148, 255}  : alg_color{93, 77, 214, 255};
        fg  = {255, 255, 255, 255};
        bd  = lt ? alg_color{73, 61, 158, 255}  : alg_color{145, 132, 238, 255};
    } else {
        bg  = lt ? alg_color{255, 255, 255, 255} : alg_color{48, 48, 52, 255};
        hbg = lt ? alg_color{239, 239, 246, 255} : alg_color{59, 59, 65, 255};
        pbg = lt ? alg_color{226, 226, 236, 255} : alg_color{40, 40, 44, 255};
        fg  = lt ? alg_color{30, 30, 36, 255}    : alg_color{228, 228, 230, 255};
        bd  = lt ? alg_color{198, 198, 208, 255} : alg_color{70, 70, 77, 255};
    }
    dis_bg = lt ? alg_color{239, 239, 243, 255} : alg_color{40, 40, 43, 255};
    dis_fg = lt ? alg_color{154, 154, 166, 255} : alg_color{112, 112, 120, 255};
    dis_bd = lt ? alg_color{220, 220, 228, 255} : alg_color{54, 54, 59, 255};

    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, dis_bg, ALG_STATE_DISABLED);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, fg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, fg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, fg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, dis_fg, ALG_STATE_DISABLED);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, bd, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, bd, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, bd, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, dis_bd, ALG_STATE_DISABLED);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, danger ? 0.0f : 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void style_ai_input_edit(alg_widget ed, bool lt) {
    if (!ed) return;
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{44, 44, 48, 255});
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{204, 206, 218, 255} : alg_color{62, 62, 70, 255}, ALG_STATE_NORMAL);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{166, 168, 184, 255} : alg_color{86, 86, 98, 255}, ALG_STATE_HOVER);
    alg_widget_set_style_color(ed, ALG_STYLE_BORDER_COLOR,
                               lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255}, ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR,
                                   lt ? alg_color{30, 30, 36, 255} : alg_color{228, 228, 230, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_PLACEHOLDER_COLOR,
                                   lt ? alg_color{134, 134, 148, 255} : alg_color{124, 124, 132, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR,
                                   lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_SELECTION_COLOR,
                                   lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_PADDING_X, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_PADDING_Y, 6.0f, ALG_STYLE_ANY_STATE);
}

void style_ai_model_combo(alg_widget cb, bool lt, bool configured) {
    if (!cb) return;
    const alg_color bg = lt ? alg_color{255, 255, 255, 255} : alg_color{46, 46, 51, 255};
    const alg_color hbg = lt ? alg_color{244, 244, 250, 255} : alg_color{56, 56, 64, 255};
    const alg_color pbg = lt ? alg_color{235, 233, 248, 255} : alg_color{60, 56, 82, 255};
    const alg_color fbg = lt ? alg_color{250, 250, 255, 255} : alg_color{52, 52, 60, 255};
    const alg_color dis_bg = lt ? alg_color{239, 239, 244, 255} : alg_color{40, 40, 44, 255};
    const alg_color bd = lt ? alg_color{198, 198, 210, 255} : alg_color{68, 68, 76, 255};
    const alg_color hbd = lt ? alg_color{150, 146, 196, 255} : alg_color{104, 98, 152, 255};
    const alg_color fbd = lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255};
    const alg_color fg = configured
        ? (lt ? alg_color{30, 30, 38, 255} : alg_color{228, 228, 234, 255})
        : (lt ? alg_color{150, 102, 24, 255} : alg_color{242, 201, 125, 255});
    const alg_color dis_fg = lt ? alg_color{146, 146, 158, 255} : alg_color{116, 116, 126, 255};
    const alg_color arrow = lt ? alg_color{96, 96, 112, 255} : alg_color{168, 168, 178, 255};
    const alg_color pop_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{42, 42, 47, 255};
    const alg_color pop_bd = lt ? alg_color{192, 194, 208, 255} : alg_color{78, 78, 88, 255};
    const alg_color hover_bg = lt ? alg_color{238, 238, 246, 255} : alg_color{58, 58, 66, 255};
    const alg_color sel_bg = lt ? alg_color{232, 229, 247, 255} : alg_color{66, 58, 108, 255};

    alg_widget_set_style_color_all(cb, ALG_STYLE_BACKGROUND, bg);
    alg_widget_set_style_color(cb, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(cb, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(cb, ALG_STYLE_BACKGROUND, fbg, ALG_STATE_FOCUSED);
    alg_widget_set_style_color(cb, ALG_STYLE_BACKGROUND, dis_bg, ALG_STATE_DISABLED);
    alg_widget_set_style_color_all(cb, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_color(cb, ALG_STYLE_BORDER_COLOR, hbd, ALG_STATE_HOVER);
    alg_widget_set_style_color(cb, ALG_STYLE_BORDER_COLOR, fbd, ALG_STATE_PRESSED);
    alg_widget_set_style_color(cb, ALG_STYLE_BORDER_COLOR, fbd, ALG_STATE_FOCUSED);
    alg_widget_set_style_color_all(cb, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_color(cb, ALG_STYLE_TEXT_COLOR, dis_fg, ALG_STATE_DISABLED);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_TEXT, fg);
    alg_widget_set_style_color(cb, ALGUI_STYLE_COMBO_TEXT, dis_fg, ALG_STATE_DISABLED);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_ARROW, arrow);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_POPUP_BG, pop_bg);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_POPUP_BORDER, pop_bd);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_HOVER_BG, hover_bg);
    alg_widget_set_style_color_all(cb, ALGUI_STYLE_COMBO_SELECT_BG, sel_bg);
    alg_widget_set_style_number(cb, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALG_STYLE_PADDING_X, 7.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALGUI_STYLE_COMBO_POPUP_ITEMS, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(cb, ALGUI_STYLE_COMBO_POPUP_H, 220.0f, ALG_STYLE_ANY_STATE);
}

float compute_ai_composer_height(const AiSubsystem& st) noexcept {
    return st.pending_images.empty() ? 138.0f : 164.0f;
}

} // namespace detail

namespace {

namespace fs = std::filesystem;

#ifdef _WIN32
bool is_supported_image_ext(const fs::path& p) {
    std::string ext = core::fs_path_to_utf8(p.extension());
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" || ext == ".bmp" || ext == ".gif";
}

template <typename T>
struct ComPtrGuard {
    T* ptr = nullptr;
    ComPtrGuard() = default;
    ~ComPtrGuard() { reset(); }
    ComPtrGuard(const ComPtrGuard&) = delete;
    ComPtrGuard& operator=(const ComPtrGuard&) = delete;
    void reset(T* p = nullptr) noexcept {
        if (ptr) ptr->Release();
        ptr = p;
    }
    T** put() noexcept {
        reset();
        return &ptr;
    }
    T* operator->() const noexcept { return ptr; }
    explicit operator bool() const noexcept { return ptr != nullptr; }
};

struct CoInitGuard {
    HRESULT hr = E_FAIL;
    CoInitGuard() noexcept { hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); }
    ~CoInitGuard() {
        if (hr == S_OK || hr == S_FALSE) ::CoUninitialize();
    }
    bool ok() const noexcept { return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE; }
};

constexpr UINT kAiMaxImageSide = 1600u;

bool wic_encode_source_to_png_attachment(IWICImagingFactory* factory,
                                         IWICBitmapSource* source,
                                         const std::string& label,
                                         core::AiImageAttachment& out_att,
                                         std::string& out_error) {
    if (!factory || !source) {
        out_error = "WIC 图像源无效。";
        return false;
    }
    UINT w = 0, h = 0;
    if (FAILED(source->GetSize(&w, &h)) || w == 0 || h == 0) {
        out_error = "无法读取图像尺寸。";
        return false;
    }

    ComPtrGuard<IWICBitmapScaler> scaler;
    IWICBitmapSource* encode_src = source;
    UINT out_w = w, out_h = h;
    if (w > kAiMaxImageSide || h > kAiMaxImageSide) {
        const double scale = static_cast<double>(kAiMaxImageSide) /
                             static_cast<double>(std::max(w, h));
        out_w = std::max<UINT>(1u, static_cast<UINT>(std::lround(static_cast<double>(w) * scale)));
        out_h = std::max<UINT>(1u, static_cast<UINT>(std::lround(static_cast<double>(h) * scale)));
        if (SUCCEEDED(factory->CreateBitmapScaler(scaler.put())) &&
            SUCCEEDED(scaler->Initialize(source, out_w, out_h, WICBitmapInterpolationModeFant))) {
            encode_src = scaler.ptr;
        } else {
            out_w = w;
            out_h = h;
        }
    }

    ComPtrGuard<IStream> mem_stream;
    if (FAILED(::CreateStreamOnHGlobal(nullptr, TRUE, mem_stream.put()))) {
        out_error = "创建内存流失败。";
        return false;
    }

    ComPtrGuard<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) ||
        FAILED(encoder->Initialize(mem_stream.ptr, WICBitmapEncoderNoCache))) {
        out_error = "初始化 PNG 编码器失败。";
        return false;
    }

    ComPtrGuard<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(frame.put(), nullptr)) ||
        FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(out_w, out_h))) {
        out_error = "创建 PNG 编码帧失败。";
        return false;
    }

    WICPixelFormatGUID pix_fmt = GUID_WICPixelFormat32bppBGRA;
    (void)frame->SetPixelFormat(&pix_fmt);
    if (FAILED(frame->WriteSource(encode_src, nullptr)) ||
        FAILED(frame->Commit()) ||
        FAILED(encoder->Commit())) {
        out_error = "写入 PNG 图像数据失败。";
        return false;
    }

    HGLOBAL hglob = nullptr;
    if (FAILED(::GetHGlobalFromStream(mem_stream.ptr, &hglob)) || !hglob) {
        out_error = "获取 PNG 内存缓冲失败。";
        return false;
    }
    STATSTG stg{};
    if (FAILED(mem_stream->Stat(&stg, STATFLAG_NONAME))) {
        out_error = "读取 PNG 大小失败。";
        return false;
    }
    const uint64_t byte_len = stg.cbSize.QuadPart;
    if (byte_len == 0 || byte_len > 10u * 1024u * 1024u) {
        out_error = "编码后的图片体积无效或超过 10MB 上限。";
        return false;
    }
    const void* locked = ::GlobalLock(hglob);
    if (!locked) {
        out_error = "锁定 PNG 内存失败。";
        return false;
    }
    std::string b64 = core::base64_encode(
        static_cast<const uint8_t*>(locked), static_cast<size_t>(byte_len));
    ::GlobalUnlock(hglob);

    out_att.mime_type = "image/png";
    out_att.base64_data = std::move(b64);
    out_att.label = label.empty() ? "剪贴板截图.png" : label;
    out_att.width = static_cast<int32_t>(out_w);
    out_att.height = static_cast<int32_t>(out_h);
    return true;
}

bool wic_decode_bytes_to_png_attachment(const uint8_t* data,
                                        size_t size,
                                        const std::string& label,
                                        core::AiImageAttachment& out_att,
                                        std::string& out_error) {
    if (!data || size == 0 || size > 32u * 1024u * 1024u) {
        out_error = "图像字节流为空或超过限制。";
        return false;
    }
    CoInitGuard co;
    if (!co.ok()) {
        out_error = "COM 初始化失败。";
        return false;
    }
    ComPtrGuard<IWICImagingFactory> factory;
    if (FAILED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(factory.put())))) {
        out_error = "无法创建 WIC 图像处理组件。";
        return false;
    }
    ComPtrGuard<IWICStream> wic_stream;
    if (FAILED(factory->CreateStream(wic_stream.put())) ||
        FAILED(wic_stream->InitializeFromMemory(
            const_cast<BYTE*>(reinterpret_cast<const BYTE*>(data)),
            static_cast<DWORD>(size)))) {
        out_error = "初始化 WIC 内存流失败。";
        return false;
    }
    ComPtrGuard<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromStream(
            wic_stream.ptr, nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()))) {
        out_error = "WIC 无法解码该图片格式。";
        return false;
    }
    ComPtrGuard<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.put()))) {
        out_error = "读取图像首帧失败。";
        return false;
    }
    return wic_encode_source_to_png_attachment(factory.ptr, frame.ptr, label, out_att, out_error);
}

bool pick_ai_image_files_win32(IdeAiHost& host, std::vector<std::string>& out_paths) {
    out_paths.clear();
    CoInitGuard co;
    if (!co.ok()) return false;
    ComPtrGuard<IFileOpenDialog> dlg;
    if (FAILED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(dlg.put())))) {
        return false;
    }
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        (void)dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT);
    }
    static constexpr COMDLG_FILTERSPEC kSpecs[] = {
        {L"图片文件 (*.png;*.jpg;*.jpeg;*.webp;*.bmp)", L"*.png;*.jpg;*.jpeg;*.webp;*.bmp"},
        {L"所有文件 (*.*)", L"*.*"},
    };
    (void)dlg->SetFileTypes(2u, kSpecs);
    (void)dlg->SetFileTypeIndex(1u);
    (void)dlg->SetTitle(L"选择要附带给 AI 的图片");

    HWND owner = host.main_window() ? static_cast<HWND>(alg_window_native_handle(host.main_window())) : nullptr;
    if (FAILED(dlg->Show(owner))) return false;

    ComPtrGuard<IShellItemArray> items;
    if (FAILED(dlg->GetResults(items.put()))) return false;
    DWORD count = 0;
    if (FAILED(items->GetCount(&count))) return false;
    for (DWORD i = 0; i < count && out_paths.size() < kAiMaxPendingImages; ++i) {
        ComPtrGuard<IShellItem> item;
        if (FAILED(items->GetItemAt(i, item.put()))) continue;
        PWSTR wpath = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &wpath)) && wpath) {
            out_paths.push_back(core::fs_path_to_utf8(fs::path(wpath)));
            ::CoTaskMemFree(wpath);
        }
    }
    return !out_paths.empty();
}
#endif

bool load_image_file_attachment_ui(const std::string& path_utf8,
                                   core::AiImageAttachment& out_att,
                                   std::string& out_error) {
    const fs::path p = core::utf8_to_fs_path(path_utf8);
    const std::string leaf = core::fs_path_to_utf8(p.filename());
#ifdef _WIN32
    std::string ext = core::fs_path_to_utf8(p.extension());
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool is_bmp = (ext == ".bmp");

    CoInitGuard co;
    ComPtrGuard<IWICImagingFactory> factory;
    if (co.ok() && SUCCEEDED(::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                                IID_PPV_ARGS(factory.put())))) {
        ComPtrGuard<IWICBitmapDecoder> decoder;
        if (SUCCEEDED(factory->CreateDecoderFromFilename(
                p.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put()))) {
            ComPtrGuard<IWICBitmapFrameDecode> frame;
            if (SUCCEEDED(decoder->GetFrame(0, frame.put()))) {
                UINT w = 0, h = 0;
                const bool got_sz = SUCCEEDED(frame->GetSize(&w, &h));
                std::error_code ec;
                const uintmax_t fsz = fs::file_size(p, ec);
                const bool need_transcode = is_bmp || (got_sz && (w > kAiMaxImageSide || h > kAiMaxImageSide)) ||
                                            (!ec && fsz > 4u * 1024u * 1024u);
                if (need_transcode) {
                    if (wic_encode_source_to_png_attachment(factory.ptr, frame.ptr, leaf, out_att, out_error)) {
                        return true;
                    }
                }
            }
        }
    }
#endif
    return core::encode_image_file_to_attachment(path_utf8, out_att, out_error, leaf);
}

void append_pending_image_attachments(IdeAiHost& host, std::vector<core::AiImageAttachment>&& added) {
    AiSubsystem* st = host.ai_subsystem();
    if (!st || added.empty()) return;
    size_t accepted = 0;
    for (auto& img : added) {
        if (st->pending_images.size() >= kAiMaxPendingImages) break;
        st->pending_images.push_back(std::move(img));
        ++accepted;
    }
    if (accepted == 0) {
        host.show_toast("单条消息最多附带 4 张图片，请先清除后再添加。", 1);
        return;
    }
    refresh_pending_images_ui(host);
    const auto* prof = core::active_ai_profile(st->settings);
    if (!prof || !prof->supports_vision) {
        host.show_toast("已添加附图（当前模型未勾选「支持图片(视觉)」，可在设置中开启）。", 1);
    } else {
        const auto& last = st->pending_images.back();
        std::string msg = "已添加附图：" + last.label;
        if (last.width > 0 && last.height > 0) {
            msg += " (" + std::to_string(last.width) + "×" + std::to_string(last.height) + ")";
        }
        host.show_toast(msg, 0);
    }
}

#ifdef _WIN32
bool try_paste_clipboard_images(IdeAiHost& host) {
    AiSubsystem* st = host.ai_subsystem();
    if (!st || st->running) return false;

    std::vector<std::string> dropped_image_paths;
    std::vector<uint8_t> raw_png_bytes;
    std::vector<uint8_t> raw_dib_bytes;

    {
        if (!::OpenClipboard(nullptr)) return false;
        struct ClipGuard {
            ~ClipGuard() { ::CloseClipboard(); }
        } clip_guard;

        if (::IsClipboardFormatAvailable(CF_HDROP)) {
            if (HANDLE h = ::GetClipboardData(CF_HDROP)) {
                HDROP hdrop = static_cast<HDROP>(h);
                const UINT cnt = ::DragQueryFileW(hdrop, 0xFFFFFFFFu, nullptr, 0);
                for (UINT i = 0; i < cnt && dropped_image_paths.size() < kAiMaxPendingImages; ++i) {
                    const UINT len = ::DragQueryFileW(hdrop, i, nullptr, 0);
                    if (len == 0 || len > 4096u) continue;
                    std::wstring wbuf(len + 1u, L'\0');
                    if (::DragQueryFileW(hdrop, i, wbuf.data(), len + 1u) > 0) {
                        wbuf.resize(len);
                        fs::path fp(wbuf);
                        if (is_supported_image_ext(fp)) {
                            dropped_image_paths.push_back(core::fs_path_to_utf8(fp));
                        }
                    }
                }
            }
        } else if (!::IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            // 仅当剪贴板无纯文本时拦截位图，避免劫持 Word/Excel 等同时写文本与位图的正常粘贴
            static const UINT kFmtPng = ::RegisterClipboardFormatW(L"PNG");
            if (kFmtPng != 0 && ::IsClipboardFormatAvailable(kFmtPng)) {
                if (HGLOBAL h = static_cast<HGLOBAL>(::GetClipboardData(kFmtPng))) {
                    const SIZE_T sz = ::GlobalSize(h);
                    if (sz > 0 && sz <= 32u * 1024u * 1024u) {
                        if (const void* p = ::GlobalLock(h)) {
                            raw_png_bytes.assign(static_cast<const uint8_t*>(p),
                                                 static_cast<const uint8_t*>(p) + sz);
                            ::GlobalUnlock(h);
                        }
                    }
                }
            } else if (::IsClipboardFormatAvailable(CF_DIB)) {
                if (HGLOBAL h = static_cast<HGLOBAL>(::GetClipboardData(CF_DIB))) {
                    const SIZE_T sz = ::GlobalSize(h);
                    if (sz >= sizeof(BITMAPINFOHEADER) && sz <= 48u * 1024u * 1024u) {
                        if (const void* p = ::GlobalLock(h)) {
                            raw_dib_bytes.assign(static_cast<const uint8_t*>(p),
                                                 static_cast<const uint8_t*>(p) + sz);
                            ::GlobalUnlock(h);
                        }
                    }
                }
            }
        }
    }

    if (!dropped_image_paths.empty()) {
        std::vector<core::AiImageAttachment> loaded;
        std::string last_err;
        for (const auto& fp : dropped_image_paths) {
            core::AiImageAttachment att;
            std::string err;
            if (load_image_file_attachment_ui(fp, att, err)) {
                loaded.push_back(std::move(att));
            } else {
                last_err = err;
            }
        }
        if (!loaded.empty()) {
            append_pending_image_attachments(host, std::move(loaded));
            return true;
        }
        if (!last_err.empty()) {
            host.show_toast("粘贴图片文件失败：" + last_err, 2);
            return true;
        }
        return false;
    }

    if (!raw_png_bytes.empty()) {
        core::AiImageAttachment att;
        std::string err;
        if (wic_decode_bytes_to_png_attachment(raw_png_bytes.data(), raw_png_bytes.size(),
                                               "剪贴板截图.png", att, err)) {
            std::vector<core::AiImageAttachment> one;
            one.push_back(std::move(att));
            append_pending_image_attachments(host, std::move(one));
            return true;
        }
        host.show_toast("解析剪贴板 PNG 失败：" + err, 2);
        return true;
    }

    if (!raw_dib_bytes.empty()) {
        BITMAPINFOHEADER bih{};
        std::memcpy(&bih, raw_dib_bytes.data(), sizeof(bih));
        if (bih.biSize < sizeof(BITMAPINFOHEADER) || bih.biSize > raw_dib_bytes.size()) {
            host.show_toast("剪贴板位图头无效。", 2);
            return true;
        }
        uint32_t palette_bytes = 0;
        if (bih.biBitCount <= 8) {
            const uint32_t colors = bih.biClrUsed ? bih.biClrUsed : (1u << bih.biBitCount);
            palette_bytes = colors * sizeof(RGBQUAD);
        } else if (bih.biCompression == BI_BITFIELDS && bih.biSize == sizeof(BITMAPINFOHEADER)) {
            palette_bytes = 3u * sizeof(DWORD);
        }
        const uint64_t off_bits = sizeof(BITMAPFILEHEADER) + static_cast<uint64_t>(bih.biSize) + palette_bytes;
        const uint64_t total_sz = sizeof(BITMAPFILEHEADER) + raw_dib_bytes.size();
        if (off_bits > total_sz || total_sz > 64ull * 1024ull * 1024ull) {
            host.show_toast("剪贴板位图数据超出限制。", 2);
            return true;
        }
        BITMAPFILEHEADER bfh{};
        bfh.bfType = 0x4D42u;
        bfh.bfSize = static_cast<DWORD>(total_sz);
        bfh.bfOffBits = static_cast<DWORD>(off_bits);
        std::vector<uint8_t> bmp(static_cast<size_t>(total_sz));
        std::memcpy(bmp.data(), &bfh, sizeof(bfh));
        std::memcpy(bmp.data() + sizeof(bfh), raw_dib_bytes.data(), raw_dib_bytes.size());

        core::AiImageAttachment att;
        std::string err;
        if (wic_decode_bytes_to_png_attachment(bmp.data(), bmp.size(), "剪贴板截图.png", att, err)) {
            std::vector<core::AiImageAttachment> one;
            one.push_back(std::move(att));
            append_pending_image_attachments(host, std::move(one));
            return true;
        }
        host.show_toast("解析剪贴板截图失败：" + err, 2);
        return true;
    }

    return false;
}
#endif

} // namespace

namespace detail {

void open_ai_image_picker(IdeAiHost& host) {
    AiSubsystem* st = host.ai_subsystem();
    if (!st || st->running) return;
    if (st->pending_images.size() >= kAiMaxPendingImages) {
        host.show_toast("单条消息最多附带 4 张图片，请先点击「清图」。", 1);
        return;
    }
#ifdef _WIN32
    std::vector<std::string> paths;
    if (!pick_ai_image_files_win32(host, paths)) return;
    std::vector<core::AiImageAttachment> loaded;
    std::string last_err;
    for (const auto& path : paths) {
        core::AiImageAttachment att;
        std::string err;
        if (load_image_file_attachment_ui(path, att, err)) {
            loaded.push_back(std::move(att));
        } else {
            last_err = err;
        }
    }
    if (!loaded.empty()) {
        append_pending_image_attachments(host, std::move(loaded));
    } else if (!last_err.empty()) {
        host.show_toast("加载图片失败：" + last_err, 2);
    }
#else
    host.open_image_file_dialog([&host](const std::string& path) {
        core::AiImageAttachment att;
        std::string err;
        if (load_image_file_attachment_ui(path, att, err)) {
            std::vector<core::AiImageAttachment> one;
            one.push_back(std::move(att));
            append_pending_image_attachments(host, std::move(one));
        } else {
            host.show_toast("加载图片失败：" + err, 2);
        }
    });
#endif
}

bool try_handle_clipboard_paste_shortcut(IdeAiHost& host,
                                         int32_t key,
                                         int32_t shift,
                                         int32_t ctrl,
                                         int32_t alt) {
#ifdef _WIN32
    if (ctrl && !alt && !shift && key == ALG_KEY_NONE &&
        (::GetKeyState('V') & 0x8000) != 0) {
        return try_paste_clipboard_images(host);
    }
#else
    (void)host;
    (void)key;
    (void)shift;
    (void)ctrl;
    (void)alt;
#endif
    return false;
}

} // namespace detail

void refresh_pending_images_ui(IdeAiHost& host) {
    AiSubsystem* st_ptr = host.ai_subsystem();
    if (!st_ptr) return;
    auto& st = *st_ptr;
    const bool has_imgs = !st.pending_images.empty();
    if (st.img_chip_lbl) {
        alg_widget_set_visible(st.img_chip_lbl, has_imgs ? 1 : 0);
        if (has_imgs) {
            std::string summary = "附图(" + std::to_string(st.pending_images.size()) + ")：";
            const auto& first = st.pending_images.front();
            summary += first.label.empty() ? "图片" : first.label;
            if (first.width > 0 && first.height > 0) {
                summary += " " + std::to_string(first.width) + "×" + std::to_string(first.height);
            }
            if (st.pending_images.size() > 1u) {
                summary += " 等";
            }
            alg_widget_set_text(st.img_chip_lbl, summary.c_str());

            std::string tip = "待随下条消息发送的图片附件：";
            for (const auto& img : st.pending_images) {
                tip += "\n- " + (img.label.empty() ? std::string("图片") : img.label);
                if (img.width > 0 && img.height > 0) {
                    tip += " (" + std::to_string(img.width) + "×" + std::to_string(img.height) + ")";
                }
            }
            algui_tooltip_attach(st.img_chip_lbl, tip.c_str());
        }
    }
    if (st.btn_clear_img) {
        alg_widget_set_visible(st.btn_clear_img, has_imgs ? 1 : 0);
        alg_widget_set_enabled(st.btn_clear_img, st.running ? 0 : 1);
    }
    layout_panel_ui(host);
    if (st.root) alg_widget_invalidate(st.root);
}

} // namespace easycore_ide::ai
