#include <algui/algui.h>
#include <algui/algui_extras.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

constexpr char kPng[] =
    "89504e470d0a1a0a0000000d49484452000000080000000808020000004b6d29dc000000154944415478da63"
    "bc23a7c1800d3031e00083530200e80801326ef1fbcc0000000049454e44ae426082";
constexpr char kJpeg[] =
    "ffd8ffe000104a46494600010100000100010000ffdb004300080606070605080707070909080a0c140d0c0b"
    "0b0c1912130f141d1a1f1e1d1a1c1c20242e2720222c231c1c2837292c30313434341f27393d38323c2e3334"
    "32ffdb0043010909090c0b0c180d0d1832211c21323232323232323232323232323232323232323232323232"
    "3232323232323232323232323232323232323232323232323232ffc000110800080008030122000211010311"
    "01ffc4001500010100000000000000000000000000000007ffc4001410010000000000000000000000000000"
    "0000ffc4001501010100000000000000000000000000000507ffc40014110100000000000000000000000000"
    "000000ffda000c03010002110311003f009d80a80b7fffd9";
constexpr std::string_view kObject = "\xef\xbf\xbc";

std::string decode_hex(std::string_view hex) {
    std::string out;
    auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (size_t i = 0; i < hex.size(); i += 2) out.push_back(static_cast<char>(digit(hex[i]) * 16 + digit(hex[i + 1])));
    return out;
}

#ifdef _WIN32
bool publish_external_rtf(alg_window win, const std::string& rtf) {
    const UINT fmt = RegisterClipboardFormatW(L"Rich Text Format");
    const HWND owner = static_cast<HWND>(alg_window_native_handle(win));
    if (!fmt || !OpenClipboard(owner)) return false;
    const HGLOBAL blk = GlobalAlloc(GMEM_MOVEABLE, rtf.size() + 1);
    bool ok = false;
    if (blk) {
        if (void* mem = GlobalLock(blk)) {
            rtf.copy(static_cast<char*>(mem), rtf.size());
            static_cast<char*>(mem)[rtf.size()] = '\0';
            GlobalUnlock(blk);
            ok = EmptyClipboard() && SetClipboardData(fmt, blk);
        }
        if (!ok) GlobalFree(blk);
    }
    CloseClipboard();
    return ok;
}
#endif

} // namespace

int main() {
    alg_engine engine = alg_engine_create(nullptr);
    alg_window_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.title_utf8 = "AlGUI RTF";
    desc.width = 480;
    desc.height = 220;
    const alg_window win = engine ? alg_window_create(engine, &desc) : 0;
    const alg_rect b0{0, 0, 480, 110}, b1{0, 110, 480, 110};
    const alg_widget src = win ? alg_widget_create_ex(alg_window_root(win), ALGUI_CLASS_RICH_TEXT, &b0) : 0;
    const alg_widget dst = win ? alg_widget_create_ex(alg_window_root(win), ALGUI_CLASS_RICH_TEXT, &b1) : 0;
    if (!src || !dst) { if (engine) alg_engine_destroy(engine); return 1; }
    alg_window_show(win);

    int failures = 0;
    auto check = [&](const char* label, bool ok) { std::printf("%-52s %s\n", label, ok ? "PASS" : "FAIL"); if (!ok) ++failures; };
    auto text = [](alg_widget w) { return std::string_view(algui_rich_text_get_text(w)); };
    auto insert = [](alg_widget w, std::string_view r) { return algui_rich_text_insert_rtf(w, r.data(), r.size()) != 0; };
    auto caret = [](alg_widget w, int at) { algui_rich_text_set_caret(w, at); alg_rect r{}; algui_rich_text_caret_rect(w, &r); return r; };

    const std::string jpeg = decode_hex(kJpeg), png = decode_hex(kPng);
    const std::string rtf =
        "{\\rtf1\\ansi\\ansicpg936\\uc1{\\fonttbl{\\f0\\fnil Arial;}}{\\colortbl;\\red220\\green30\\blue40;}"
        "{\\*\\generator ignore {nested}}\\pard\\qc{\\f0\\fs24\\cf1\\b A{\\i B}}\\'d6\\'d0\\u-10179?\\u-8704? "
        "{\\pict\\pngblip\\picwgoal480\\pichgoal600 " + std::string(kPng) + "}"
        "{\\pict\\jpegblip\\picwgoal360\\pichgoal480\\bin" + std::to_string(jpeg.size()) + " " + jpeg + "}Z\\par\\pard tail}";
    const std::string exp = "AB\xe4\xb8\xad\xf0\x9f\x98\x80 " + std::string(kObject) + std::string(kObject) + "Z\ntail";
    constexpr int png_s = 10, jpg_s = 13, img_e = 16;

    alg_rich_format fa{sizeof(fa)}, fb{sizeof(fb)}, fn{sizeof(fn)};
    alg_rich_para_format p0{sizeof(p0)}, p1{sizeof(p1)};
    const bool imp = insert(src, rtf) && text(src) == exp;
    const auto r_b = caret(src, png_s), r_m = caret(src, jpg_s), r_e = caret(src, img_e);
    check("RTF 导入 PNG/JPEG、GBK/代理对与字符/段落格式",
          imp && algui_rich_text_range_get_format(src, 0, 1, &fa) && fa.bold == 1 && fa.fg.r == 220 &&
          algui_rich_text_range_get_format(src, 1, 2, &fb) && fb.italic == 1 &&
          algui_rich_text_range_get_format(src, 2, 5, &fn) && fn.bold != 1 &&
          algui_rich_text_range_get_para_format(src, 0, &p0) && p0.align == ALG_RICH_ALIGN_CENTER &&
          algui_rich_text_range_get_para_format(src, img_e + 2, &p1) && p1.align == ALG_RICH_ALIGN_LEFT &&
          std::abs(r_m.x - r_b.x - 32.f) < 1.f && std::abs(r_e.x - r_m.x - 24.f) < 1.f && r_b.h >= 40.f);

    const bool u0 = algui_rich_text_undo(src) && text(src).empty() && algui_rich_text_redo(src) && text(src) == exp;
    caret(src, jpg_s); algui_rich_text_backspace(src, 0);
    const bool bs = text(src) == exp.substr(0, png_s) + exp.substr(jpg_s) && algui_rich_text_undo(src) && text(src) == exp;
    caret(src, jpg_s); algui_rich_text_delete_forward(src, 0);
    check("RTF 整体及单图退格/前删撤销重做",
          u0 && bs && text(src) == exp.substr(0, jpg_s) + exp.substr(img_e) && algui_rich_text_undo(src) && text(src) == exp);

    algui_rich_text_select_all(src);
    const bool cp = algui_rich_text_copy(src) && algui_rich_text_paste(dst) && text(dst) == exp &&
                    algui_rich_text_undo(dst) && text(dst).empty() && algui_rich_text_redo(dst) && text(dst) == exp;
#ifdef _WIN32
    algui_rich_text_set_text(dst, "");
    const bool ext = publish_external_rtf(win, rtf) && algui_rich_text_paste(dst) && text(dst) == exp;
#else
    const bool ext = true;
#endif
    check("跨控件与系统剪贴板二进制 RTF 粘贴及单步撤销", cp && ext);

    algui_rich_text_set_selection(dst, png_s, img_e);
    const bool ins_img = algui_rich_text_insert_image(dst, png.data(), png.size(), 20.f, 0) &&
                         std::abs(caret(dst, jpg_s).x - caret(dst, png_s).x - 20.f) < 1.f &&
                         algui_rich_text_undo(dst) && text(dst) == exp;
    algui_rich_text_select_all(dst);
    const bool rej_bad = !insert(dst, "{\\rtf1 missing") && !algui_rich_text_insert_image(dst, "BM", 2, 0, 0) && text(dst) == exp;
    algui_rich_text_set_readonly(dst, 1);
    const bool ro = !insert(dst, rtf) && !algui_rich_text_paste(dst) && text(dst) == exp;
    algui_rich_text_set_readonly(dst, 0);
    algui_rich_text_set_text(dst, "");
    check("直接插图等比缩放、畸形输入/只读保护与大字号行高",
          ins_img && rej_bad && ro && insert(dst, "{\\rtf1\\fs48 Large\\par\\fs20 Small}") &&
          caret(dst, 0).h > caret(dst, 6).h + 5.f);

    alg_engine_destroy(engine);
    return failures != 0;
}
