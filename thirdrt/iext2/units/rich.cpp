#include "rich.hpp"
#include <commdlg.h>
#include <fstream>
#include <filesystem>
namespace iext2 {
LPCWSTR rich_class() {
    static const auto module = LoadLibraryW(L"Msftedit.dll");
    return module ? L"RICHEDIT50W" : nullptr;
}
namespace {
DWORD CALLBACK read_cb(DWORD_PTR p, LPBYTE out, LONG cap, LONG *actual) {
    auto &input = *reinterpret_cast<std::string_view *>(p);
    *actual = static_cast<LONG>(std::min<size_t>(cap, input.size()));
    if (*actual)
        memcpy(out, input.data(), *actual);
    input.remove_prefix(*actual);
    return 0;
}
DWORD CALLBACK write_cb(DWORD_PTR p, LPBYTE data, LONG n, LONG *actual) {
    try {
        reinterpret_cast<std::string *>(p)->append(reinterpret_cast<const char *>(data), n);
        *actual = n;
        return 0;
    } catch (...) {
        *actual = 0;
        return 1;
    }
}
} // namespace
std::string rich_read(HWND w, bool rtf, bool selection) {
    std::string out;
    EDITSTREAM stream{reinterpret_cast<DWORD_PTR>(&out), 0, write_cb};
    SendMessageW(w, EM_STREAMOUT, (rtf ? SF_RTF : SF_TEXT | SF_UNICODE) | (selection ? SFF_SELECTION : 0),
                 (LPARAM)&stream);
    if (rtf)
        return out;
    std::wstring wide(out.size() / 2, L'\0');
    if (!wide.empty())
        memcpy(wide.data(), out.data(), wide.size() * 2);
    return edk::os::from_wide(wide);
}
void rich_write(HWND w, std::string_view input, bool rtf, bool selection) {
    std::wstring wide;
    if (!rtf) {
        wide = edk::os::to_wide(input);
        input = {reinterpret_cast<const char *>(wide.data()), wide.size() * 2};
    }
    EDITSTREAM stream{reinterpret_cast<DWORD_PTR>(&input), 0, read_cb};
    SendMessageW(w, EM_STREAMIN, (rtf ? SF_RTF : SF_TEXT | SF_UNICODE) | (selection ? SFF_SELECTION : 0),
                 (LPARAM)&stream);
}
std::string translate_rich(std::string_view text, bool to_rtf) {
    auto w = CreateWindowExW(0, rich_class(), L"", WS_POPUP | ES_MULTILINE, 0, 0, 0, 0, nullptr, nullptr, nullptr,
                             nullptr);
    if (!w)
        return {};
    std::unique_ptr<HWND__, decltype(&DestroyWindow)> guard(w, DestroyWindow);
    rich_write(w, text, !to_rtf);
    return rich_read(w, to_rtf);
}
std::string choose_document(HWND owner, std::string &content, bool &rtf) {
    wchar_t path[32768]{};
    OPENFILENAMEW dialog{sizeof dialog};
    dialog.hwndOwner = owner;
    dialog.lpstrFile = path;
    dialog.nMaxFile = std::size(path);
    dialog.lpstrFilter = L"文本和 RTF 文档\0*.txt;*.rtf\0所有文件\0*.*\0";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog))
        return {};
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file)
        return {};
    content.assign(std::istreambuf_iterator<char>(file), {});
    rtf = content.starts_with("{\\rtf");
    if (!rtf) {
        auto ext = std::filesystem::path(path).extension().wstring();
        if (_wcsicmp(ext.c_str(), L".txt") && import_registered(owner, path, content))
            rtf = true;
        else if (content.starts_with("\xff\xfe") && (content.size() % 2) == 0) {
            std::wstring wide((content.size() - 2) / 2, L'\0');
            memcpy(wide.data(), content.data() + 2, wide.size() * 2);
            content = edk::os::from_wide(wide);
        } else if (content.starts_with("\xef\xbb\xbf")) {
            auto utf8 = std::string_view(content).substr(3);
            int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), int(utf8.size()), nullptr, 0);
            if (n == 0 && !utf8.empty())
                return {};
            std::wstring wide(n, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), wide.data(), n);
            content = edk::os::from_wide(wide);
        } else if (content.find('\0') != std::string::npos)
            return {};
    }
    return edk::os::from_wide(path);
}
void RichEdit::apply(int p) {
    auto selected = [&](int n) { return p < 0 || p == n; };
    if (p < 0)
        SendMessageW(window, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE);
    if (selected(Border))
        set_border(window, num(Border));
    if (selected(BackColor))
        SendMessageW(window, EM_SETBKGNDCOLOR, num(BackColor) == default_color, num(BackColor));
    if (selected(MaxAllowLength))
        SendMessageW(window, EM_EXLIMITTEXT, 0, num(MaxAllowLength) ? num(MaxAllowLength) : INT_MAX);
    if (selected(ReadOnly))
        SendMessageW(window, EM_SETREADONLY, num(ReadOnly), 0);
    if (p == AllowMultiLines || p == AutoNextLine || p == HideSel)
        restyle(ES_MULTILINE | ES_AUTOHSCROLL | ES_NOHIDESEL | WS_HSCROLL | WS_VSCROLL);
    if (selected(Context))
        rich_write(window, str(Context), num(ContextType) != 0);
    if (p < 0 || p == SelStart || p == SelLength) {
        CHARRANGE range{num(SelStart), num(SelLength) < 0 ? -1 : num(SelStart) + num(SelLength)};
        SendMessageW(window, EM_EXSETSEL, 0, (LPARAM)&range);
    }
    if (p == SelText)
        rich_write(window, str(SelText), num(ContextType) != 0, true);
    if (p == Modified)
        SendMessageW(window, EM_SETMODIFY, num(Modified), 0);
}
void RichEdit::snapshot(int p) {
    if (p == SelStart || p == SelLength) {
        CHARRANGE range{};
        SendMessageW(window, EM_EXGETSEL, 0, (LPARAM)&range);
        num(SelStart) = range.cpMin;
        num(SelLength) = range.cpMax - range.cpMin;
    }
    if (p == Context || p == SelText)
        str(p) = rich_read(window, num(ContextType) != 0, p == SelText);
    if (p == Modified)
        num(Modified) = SendMessageW(window, EM_GETMODIFY, 0, 0) != 0;
}
Reply RichEdit::parent(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND && HIWORD(w) == EN_CHANGE)
        fire(0);
    if (m == WM_NOTIFY && reinterpret_cast<NMHDR *>(l)->code == EN_SELCHANGE)
        fire(1);
    return {};
}
CharFormatData *char_format(HWND w, bool sel) {
    CHARFORMATW f{sizeof f};
    SendMessageW(w, EM_GETCHARFORMAT, sel ? SCF_SELECTION : SCF_DEFAULT, (LPARAM)&f);
    auto p = static_cast<CharFormatData *>(edk::host::alloc(sizeof(CharFormatData)));
    if (!p)
        return nullptr;
    *p = {edk::host::clone_text(edk::os::from_wide(f.szFaceName)), f.yHeight / 20, f.yOffset / 20,
          int(f.dwEffects & 31), f.dwEffects & CFE_AUTOCOLOR ? default_color : int(f.crTextColor)};
    return p;
}
void set_char_format(HWND w, bool sel, const CharFormatData *p) {
    if (!p)
        return;
    CHARFORMATW f{sizeof f};
    f.dwMask = CFM_FACE | CFM_SIZE | CFM_OFFSET | CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT |
               CFM_PROTECTED | CFM_COLOR;
    f.dwEffects = p->effects & 31;
    f.crTextColor = p->color;
    if (p->color == default_color)
        f.dwEffects |= CFE_AUTOCOLOR;
    f.yHeight = p->points * 20;
    f.yOffset = p->offset * 20;
    if (p->face)
        wcsncpy_s(f.szFaceName, edk::os::to_wide(p->face).c_str(), _TRUNCATE);
    SendMessageW(w, EM_SETCHARFORMAT, sel ? SCF_SELECTION : SCF_DEFAULT, (LPARAM)&f);
}
ParaFormatData *para_format(HWND w) {
    PARAFORMAT f{sizeof f};
    SendMessageW(w, EM_GETPARAFORMAT, 0, (LPARAM)&f);
    auto p = static_cast<ParaFormatData *>(edk::host::alloc(sizeof(ParaFormatData)));
    if (p)
        *p = {f.wNumbering == PFN_BULLET, f.dxStartIndent / 20, f.dxOffset / 20, f.dxRightIndent / 20,
              f.wAlignment == PFA_CENTER  ? 2
              : f.wAlignment == PFA_RIGHT ? 3
                                          : 1};
    return p;
}
void set_para_format(HWND w, const ParaFormatData *p) {
    if (!p)
        return;
    PARAFORMAT f{sizeof f};
    f.dwMask = PFM_NUMBERING | PFM_STARTINDENT | PFM_OFFSET | PFM_RIGHTINDENT | PFM_ALIGNMENT;
    f.wNumbering = p->bullet ? PFN_BULLET : 0;
    f.dxStartIndent = p->first * 20;
    f.dxOffset = p->indent * 20;
    f.dxRightIndent = p->right * 20;
    f.wAlignment = p->alignment == 2 ? PFA_CENTER : p->alignment == 3 ? PFA_RIGHT : PFA_LEFT;
    SendMessageW(w, EM_SETPARAFORMAT, 0, (LPARAM)&f);
}
} // namespace iext2
