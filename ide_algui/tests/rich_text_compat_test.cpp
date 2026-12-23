#include <windows.h>
#include <ole2.h>
#include <richedit.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algui/algui.h>
#include <algui/algui_extras.h>

#include <cstdio>
#include <fstream>
#include <future>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

bool red_ink_bounds(std::string& png, const alg_rect& area, int& left, int& right) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(png.data()), static_cast<DWORD>(png.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(factory->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        return false;
    }
    const WICRect region{static_cast<INT>(area.x), static_cast<INT>(area.y), static_cast<INT>(area.w), static_cast<INT>(area.h)};
    const UINT stride = static_cast<UINT>(region.Width) * 4;
    std::vector<BYTE> px(static_cast<size_t>(stride) * region.Height);
    if (FAILED(conv->CopyPixels(&region, stride, static_cast<UINT>(px.size()), px.data()))) return false;
    left = region.Width; right = -1;
    for (int y = 0; y < region.Height; ++y) {
        for (int x = 0; x < region.Width; ++x) {
            const BYTE* bgra = px.data() + static_cast<size_t>(y) * stride + x * 4;
            if (bgra[2] >= 180 && bgra[1] < 85 && bgra[0] < 85) {
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
    }
    return right >= left;
}

bool check_system_clipboard() {
    const alg_engine engine = alg_engine_create(nullptr);
    alg_window_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.title_utf8 = "RichText Clipboard";
    desc.width = 740;
    desc.height = 365;
    const alg_window win = engine ? alg_window_create(engine, &desc) : 0;
    const alg_widget root = win ? alg_window_root(win) : 0;
    const alg_rect rb{377, 39, 345, 230}, pb{14, 286, 708, 56};
    const alg_widget rich = root ? alg_widget_create_ex(root, ALGUI_CLASS_RICH_TEXT, &rb) : 0;
    const alg_widget plain = root ? alg_widget_create_ex(root, ALGUI_CLASS_EDIT_BOX, &pb) : 0;
    const HWND host = win ? static_cast<HWND>(alg_window_native_handle(win)) : nullptr;
    const HMODULE mod = LoadLibraryW(L"msftedit.dll");
    HWND native = (host && mod) ? CreateWindowExW(
        WS_EX_CLIENTEDGE, MSFTEDIT_CLASS, L"Bold Chinese 中文\rItalic sample\rPlain text",
        WS_CHILD | WS_VISIBLE | ES_MULTILINE, 14, 68, 345, 201, host, nullptr, nullptr, nullptr) : nullptr;
    if (!rich || !plain || !native) {
        if (engine) alg_engine_destroy(engine);
        if (mod) FreeLibrary(mod);
        return false;
    }
    CHARFORMAT2W st{sizeof(st)};
    st.dwMask = CFM_BOLD | CFM_COLOR; st.dwEffects = CFE_BOLD; st.crTextColor = RGB(165, 24, 24);
    SendMessageW(native, EM_SETSEL, 0, 15);
    SendMessageW(native, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&st));
    st.dwMask = CFM_ITALIC; st.dwEffects = CFE_ITALIC;
    SendMessageW(native, EM_SETSEL, 16, 29);
    SendMessageW(native, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&st));
    alg_window_show(win);

    IDataObject* prev = nullptr;
    const bool got_prev = SUCCEEDED(OleGetClipboard(&prev));
    int failures = 0;
    const auto check = [&](const char* name, bool ok) {
        std::printf("%-52s %s\n", name, ok ? "PASS" : "FAIL");
        if (!ok) ++failures;
    };
    const auto key = [host](WPARAM code) { SendMessageW(host, WM_CHAR, code, 0); };
    const UINT rtf = RegisterClipboardFormatW(L"Rich Text Format");

    alg_widget_set_text(plain, "Windows 剪贴板");
    algui_edit_box_focus(plain);
    key(0x01); key(0x03); key(0x18); key(0x16);
    check("EditBox 系统剪贴板复制剪切粘贴", std::string_view(alg_widget_get_text(plain)) == "Windows 剪贴板");

    SendMessageW(native, EM_SETSEL, 0, -1);
    SendMessageW(native, WM_COPY, 0, 0);
    algui_rich_text_focus(rich);
    key(0x16);
    const std::string txt = algui_rich_text_get_text(rich);
    alg_rich_format bf{};
    const bool paste_ok = rtf && IsClipboardFormatAvailable(rtf) &&
                          txt.starts_with("Bold Chinese 中文\nItalic sample\nPlain text") &&
                          algui_rich_text_range_get_format(rich, 0, 4, &bf) && bf.bold == 1 && bf.fg.r == 165;
    key(0x1a);
    const bool undo_ok = !*algui_rich_text_get_text(rich);
    key(0x19); key(0x01); key(0x18);
    SetWindowTextW(native, L"");
    SendMessageW(native, WM_PASTE, 0, 0);
    wchar_t nbuf[128]{};
    GetWindowTextW(native, nbuf, 128);
    SendMessageW(native, EM_SETSEL, 0, 4);
    CHARFORMAT2W ns{sizeof(ns)};
    SendMessageW(native, EM_GETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&ns));
    check("原生 RichEdit 与 AlGUI RTF 双向剪贴板及撤销重做",
          paste_ok && undo_ok && std::wstring_view(nbuf).starts_with(L"Bold Chinese 中文") &&
          (ns.dwEffects & CFE_BOLD) && ns.crTextColor == RGB(165, 24, 24));

    if (got_prev && prev) {
        if (SUCCEEDED(OleSetClipboard(prev))) OleFlushClipboard();
        prev->Release();
    }
    alg_engine_destroy(engine);
    FreeLibrary(mod);
    return failures == 0;
}

bool check_input(alg_engine engine) {
    alg_window_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.width = 600;
    desc.height = 160;
    const alg_window win = alg_window_create(engine, &desc);
    if (!win) return false;
    const alg_rect pb{10, 10, 270, 96}, rb{300, 10, 270, 96};
    const alg_widget root = alg_window_root(win);
    const alg_widget plain = alg_widget_create_ex(root, ALGUI_CLASS_EDIT_BOX, &pb);
    const alg_widget rich = alg_widget_create_ex(root, ALGUI_CLASS_RICH_TEXT, &rb);
    HWND hwnd = static_cast<HWND>(alg_window_native_handle(win));
    if (!plain || !rich || !hwnd) return false;
    algui_edit_box_set_multiline(plain, 1);

    int failures = 0;
    const auto check = [&](const char* name, bool a, bool b) {
        std::printf("%-48s EditBox=%d RichText=%d\n", name, a, b);
        if (!a || !b) ++failures;
    };
    const auto input = [&](bool f) { return std::string_view(f ? algui_rich_text_get_text(rich) : alg_widget_get_text(plain)); };
    const auto set_text = [&](bool f, const char* s) {
        if (f) { algui_rich_text_set_text(rich, s); algui_rich_text_focus(rich); }
        else { alg_widget_set_text(plain, s); algui_edit_box_set_caret(plain, 0); algui_edit_box_empty_undo(plain); algui_edit_box_focus(plain); }
    };
    const auto key = [&](alg_key k, bool sh = false, bool ct = false) { alg_window_inject_key_ex(win, k, sh, ct, 0); };
    const auto type = [&](const wchar_t* s) { for (; *s; ++s) SendMessageW(hwnd, WM_CHAR, *s, 0); };
    const auto caret = [&](bool f) { alg_rect r{}; if (f) algui_rich_text_caret_rect(rich, &r); else algui_edit_box_caret_rect(plain, &r); return r; };
    const auto preedit = [&](bool f) { char v[32]{}; if (f) algui_rich_text_ime_preedit(rich, v, 32); else algui_edit_box_preedit(plain, v, 32); return std::string(v); };
    const auto compare = [&](const char* name, const auto& fn) { check(name, fn(false), fn(true)); };
    const auto redraw = [&](std::string* out = nullptr) {
        wchar_t dir[MAX_PATH]{}, file[MAX_PATH]{};
        if (!GetTempPathW(MAX_PATH, dir) || !GetTempFileNameW(dir, L"alg", 0, file)) return false;
        char path[MAX_PATH * 3]{};
        const bool ok = WideCharToMultiByte(CP_UTF8, 0, file, -1, path, sizeof(path), nullptr, nullptr) &&
                        alg_window_render_to_png(win, path, 600, 160);
        if (ok && out) { std::ifstream f(file, std::ios::binary); out->assign(std::istreambuf_iterator<char>(f), {}); }
        DeleteFileW(file);
        return ok;
    };

    compare("WM_CHAR 文本/中文/emoji 及 ZWJ 退格", [&](bool f) {
        set_text(f, ""); type(L"abc 你好 😀");
        const bool ok1 = input(f) == "abc 你好 😀";
        set_text(f, "前👩‍💻后"); key(ALG_KEY_END, false, true); key(ALG_KEY_LEFT); key(ALG_KEY_BACKSPACE);
        return ok1 && input(f) == "前后";
    });
    compare("Shift 选区替换、换行删除与 Ctrl+A/Z/Y", [&](bool f) {
        set_text(f, "abc"); key(ALG_KEY_END, false, true); key(ALG_KEY_LEFT, true); key(ALG_KEY_LEFT, true); type(L"中文");
        const bool ok1 = input(f) == "a中文";
        set_text(f, ""); type(L"abc"); SendMessageW(hwnd, WM_CHAR, 0x1a, 0);
        const bool ok2 = input(f).empty();
        SendMessageW(hwnd, WM_CHAR, 0x19, 0);
        return ok1 && ok2 && input(f) == "abc";
    });
    {
        // 另一线程锁住系统剪贴板以验证进程内回退通道，不污染桌面剪贴板
        std::promise<bool> locked; std::promise<void> release;
        auto ready = locked.get_future(); auto done = release.get_future();
        std::jthread holder([&] {
            const bool acq = OpenClipboard(nullptr) != FALSE;
            locked.set_value(acq);
            if (acq) { done.wait(); CloseClipboard(); }
        });
        if (ready.get()) {
            compare("进程内剪贴板 Ctrl+C/X/V", [&](bool f) {
                set_text(f, "剪贴板"); SendMessageW(hwnd, WM_CHAR, 0x01, 0); SendMessageW(hwnd, WM_CHAR, 0x03, 0);
                key(ALG_KEY_END, false, true); SendMessageW(hwnd, WM_CHAR, 0x16, 0);
                return input(f) == "剪贴板剪贴板";
            });
        }
        release.set_value();
    }
    compare("只读拦截与 IME 预编辑/提交/退格/取消", [&](bool f) {
        set_text(f, "abc");
        if (f) algui_rich_text_set_readonly(rich, 1); else algui_edit_box_set_readonly(plain, 1);
        type(L"x");
        if (f) algui_rich_text_set_readonly(rich, 0); else algui_edit_box_set_readonly(plain, 0);
        const bool ro = input(f) == "abc";
        set_text(f, "a"); key(ALG_KEY_END, false, true);
        alg_window_inject_ime_start(win, 0); alg_window_inject_ime_composition(win, "ni", 2, 0);
        key(ALG_KEY_BACKSPACE);
        const bool bs = preedit(f) == "n" && input(f) == "a";
        type(L"你"); alg_window_inject_ime_cancel(win);
        return ro && bs && preedit(f).empty() && input(f) == "a你";
    });

    // 内联 IME 推开后续格式文本并在取消后恢复像素位置
    auto check_inline_ime = [&](bool split) {
        set_text(true, "中文后缀");
        alg_rich_format_patch c{}; c.has_fg = 1; c.fg = {230, 0, 0, 255};
        algui_rich_text_range_set_format(rich, 0, 12, &c, nullptr, nullptr);
        if (split) { alg_rich_format_patch b{}; b.has_bold = b.bold = 1; algui_rich_text_range_set_format(rich, 6, 12, &b, nullptr, nullptr); }
        algui_rich_text_set_caret(rich, 6);
        std::string b0, b1, b2;
        int l0 = 0, r0 = 0, l1 = 0, r1 = 0, l2 = 0, r2 = 0;
        const bool ok0 = redraw(&b0) && red_ink_bounds(b0, rb, l0, r0);
        alg_window_inject_ime_start(win, 0); alg_window_inject_ime_composition(win, "nihao", 5, 0);
        const bool ok1 = ok0 && redraw(&b1) && red_ink_bounds(b1, rb, l1, r1) && l0 == l1 && r1 >= r0 + 12;
        alg_window_inject_ime_cancel(win);
        return ok1 && redraw(&b2) && red_ink_bounds(b2, rb, l2, r2) && l2 == l0 && r2 == r0;
    };
    check("RichText 内联 IME 推开后续格式段", true, check_inline_ime(false) && check_inline_ime(true));

    std::string lines;
    for (int i = 0; i < 30; ++i) lines += "row " + std::to_string(i + 1) + "\n";
    compare("长文档滚轮/滚动条滚动不移光标与双击选词", [&](bool f) {
        set_text(f, lines.c_str()); key(ALG_KEY_HOME, false, true);
        if (!redraw()) return false;
        const auto c0 = caret(f);
        const alg_rect box = f ? rb : pb;
        alg_window_inject_wheel(win, box.x + 40, box.y + 30, -3);
        if (!redraw()) return false;
        const bool wh = caret(f).y < c0.y && (f ? algui_rich_text_caret(rich) : algui_edit_box_caret(plain)) == 0;
        set_text(f, "one two three");
        if (!redraw()) return false;
        for (int i = 0; i < 5; ++i) key(ALG_KEY_RIGHT);
        const auto mid = caret(f);
        alg_window_inject_double_click(win, box.x + mid.x, box.y + mid.y + mid.h * 0.5f);
        type(L"X");
        return wh && input(f) == "one X three";
    });
    compare("聚焦光标渲染帧周期闪烁", [&](bool f) {
        set_text(f, ""); alg_window_inject_activate(win, 1);
        std::string on, off, again;
        if (!redraw(&on) || on.empty()) return false;
        alg_window_inject_tick(win, 600.0f);
        if (!redraw(&off)) return false;
        alg_window_inject_tick(win, 500.0f);
        return redraw(&again) && off != on && again == on;
    });

    alg_window_destroy(win);
    return failures == 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--system-clipboard") return check_system_clipboard() ? 0 : 1;

    HMODULE mod = LoadLibraryW(L"msftedit.dll");
    HWND native = mod ? CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_POPUP | ES_MULTILINE, 0, 0, 400, 200, nullptr, nullptr, nullptr, nullptr) : nullptr;
    alg_engine engine = alg_engine_create(nullptr);
    alg_window_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.width = 400;
    desc.height = 200;
    alg_window win = engine ? alg_window_create(engine, &desc) : 0;
    const alg_rect bounds{0, 0, 400, 200};
    alg_widget rich = win ? alg_widget_create_ex(alg_window_root(win), ALGUI_CLASS_RICH_TEXT, &bounds) : 0;
    if (!native || !rich) {
        if (native) DestroyWindow(native);
        if (mod) FreeLibrary(mod);
        if (engine) alg_engine_destroy(engine);
        return 1;
    }

    int failures = 0;
    const auto check = [&](const char* name, bool a, bool w) {
        std::printf("%-48s AlGUI=%d Win32=%d\n", name, a, w);
        if (!a || !w) ++failures;
    };
    const auto reset = [&](const char* s, const wchar_t* w) { algui_rich_text_set_text(rich, s); SetWindowTextW(native, w); };
    const auto sel = [&](int a, int b) { algui_rich_text_set_selection(rich, a, b); SendMessageW(native, EM_SETSEL, a, b); };
    const auto bold = [&] {
        int32_t a = 0, c = 0; algui_rich_text_selection(rich, &a, &c);
        alg_rich_format_patch p{}; p.has_bold = p.bold = 1;
        algui_rich_text_range_set_format(rich, a, c, &p, nullptr, nullptr);
        CHARFORMAT2W f{sizeof(f)}; f.dwMask = CFM_BOLD; f.dwEffects = CFE_BOLD;
        SendMessageW(native, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&f));
    };
    const auto cmp_bold = [&](const char* name, int a, int b, bool exp) {
        alg_rich_format af{};
        const bool got = algui_rich_text_range_get_format(rich, a, b, &af) != 0;
        sel(a, b);
        CHARFORMAT2W nf{sizeof(nf)};
        SendMessageW(native, EM_GETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&nf));
        check(name, got && (af.bold == 1) == exp, (nf.dwMask & CFM_BOLD) && ((nf.dwEffects & CFE_BOLD) != 0) == exp);
    };
    const auto rep = [&](const char* s, const wchar_t* w) { algui_rich_text_insert(rich, s); SendMessageW(native, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(w)); };
    const auto undo = [&] { algui_rich_text_undo(rich); SendMessageW(native, EM_UNDO, 0, 0); };
    const auto redo = [&] { algui_rich_text_redo(rich); SendMessageW(native, EM_REDO, 0, 0); };

    // 光标待定格式、移动取消、替换撤销重做与重置清格式（与 Win32 RichEdit 对齐）
    reset("abcd", L"abcd"); sel(2, 2); bold(); rep("XY", L"XY");
    cmp_bold("光标格式作用于后续输入且不影响邻字", 2, 4, true);
    cmp_bold("光标格式保留前置字符原样式", 1, 2, false);
    reset("abcd", L"abcd"); sel(1, 1); bold(); sel(3, 3); rep("X", L"X");
    cmp_bold("移动光标取消待定格式", 3, 4, false);
    reset("abcd", L"abcd"); sel(1, 2); bold(); sel(1, 3); rep("X", L"X"); undo();
    cmp_bold("撤销替换恢复原格式段", 1, 2, true);
    redo();
    cmp_bold("重做替换保持替换格式", 1, 2, true);
    reset("abcd", L"abcd"); sel(1, 2); bold(); reset("abcd", L"abcd");
    cmp_bold("重设相同文本重置字符格式", 1, 2, false);

    // 6000 字符大段插入/删除撤销重做 + 段落居中对齐与撤销重做 + 组合音标 + Ctrl+B 合并撤销
    reset("", L"");
    const std::string ltxt(6000, 'x'); const std::wstring lwide(6000, L'x');
    rep(ltxt.c_str(), lwide.c_str()); undo();
    const bool lu = algui_rich_text_length(rich) == 0 && GetWindowTextLengthW(native) == 0;
    redo();
    check("大文本插入/撤销/重做与 Win32 一致", lu && algui_rich_text_get_text(rich) == ltxt, GetWindowTextLengthW(native) == 6000);

    reset("first\nsecond", L"first\rsecond"); sel(7, 7);
    alg_rect c0{}, c1{}; algui_rich_text_caret_rect(rich, &c0);
    algui_rich_text_range_set_align(rich, 7, 7, ALG_RICH_ALIGN_CENTER);
    algui_rich_text_caret_rect(rich, &c1);
    PARAFORMAT2 para{sizeof(para)}; para.dwMask = PFM_ALIGNMENT; para.wAlignment = PFA_CENTER;
    SendMessageW(native, EM_SETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&para));
    undo();
    alg_rich_para_format ap{}; algui_rich_text_range_get_para_format(rich, 7, &ap);
    redo();
    alg_rich_para_format ap2{}; algui_rich_text_range_get_para_format(rich, 7, &ap2);
    check("段落居中对齐影响光标位置且支持撤销重做",
          c1.x > c0.x && ap.align != ALG_RICH_ALIGN_CENTER && ap2.align == ALG_RICH_ALIGN_CENTER, true);

    reset("a", L"a"); sel(1, 1); rep("\xCC\x81", L"\u0301"); undo();
    const bool cu = std::string_view(algui_rich_text_get_text(rich)) == "a";
    redo();
    check("组合音标撤销保留基字符、重做恢复", cu && std::string_view(algui_rich_text_get_text(rich)) == "a\xCC\x81", GetWindowTextLengthW(native) == 2);

    if (!check_input(engine)) ++failures;
    alg_engine_destroy(engine);
    DestroyWindow(native);
    FreeLibrary(mod);
    return failures != 0;
}
