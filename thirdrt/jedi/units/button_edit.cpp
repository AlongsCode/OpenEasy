#include "units.hpp"
#include "edit_mask.hpp"
#include "image_state.hpp"
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <filesystem>

#pragma comment(lib, "shell32")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "comdlg32")

namespace jedi {
namespace {
constexpr int edit_id = 1, button_id = 2;

struct UxThemeApi {
    using OpenFn = HANDLE(WINAPI *)(HWND, LPCWSTR);
    using CloseFn = HRESULT(WINAPI *)(HANDLE);
    using DrawBgFn = HRESULT(WINAPI *)(HANDLE, HDC, int, int, const RECT *, const RECT *);
    using IsActiveFn = BOOL(WINAPI *)();
    OpenFn open{};
    CloseFn close{};
    DrawBgFn draw_bg{};
    IsActiveFn is_active{};
    UxThemeApi() {
        if (HMODULE mod = LoadLibraryW(L"uxtheme.dll")) {
            open = reinterpret_cast<OpenFn>(GetProcAddress(mod, "OpenThemeData"));
            close = reinterpret_cast<CloseFn>(GetProcAddress(mod, "CloseThemeData"));
            draw_bg = reinterpret_cast<DrawBgFn>(GetProcAddress(mod, "DrawThemeBackground"));
            is_active = reinterpret_cast<IsActiveFn>(GetProcAddress(mod, "IsThemeActive"));
        }
    }
    bool active() const { return open && close && draw_bg && (!is_active || is_active()); }
};

const UxThemeApi &uxtheme() {
    static const UxThemeApi api;
    return api;
}

std::wstring dialog_filter(std::string_view filter) {
    if (filter.empty()) {
        constexpr wchar_t defaults[] = L"所有文件\0*.*\0";
        return {defaults, std::size(defaults)};
    }
    auto result = edk::os::to_wide(filter);
    std::replace(result.begin(), result.end(), L'|', L'\0');
    if (result.find(L'\0') == std::wstring::npos)
        result = result + L'\0' + result;
    result.append(2, L'\0');
    return result;
}
int CALLBACK browse_callback(HWND dialog, UINT message, LPARAM, LPARAM parameter) {
    if (message == BFFM_INITIALIZED && parameter)
        SendMessageW(dialog, BFFM_SETSELECTIONW, TRUE, parameter);
    return 0;
}
std::wstring first_file(HDROP drop) {
    auto length = DragQueryFileW(drop, 0, nullptr, 0);
    std::wstring result(static_cast<size_t>(length) + 1, L'\0');
    result.resize(DragQueryFileW(drop, 0, result.data(), static_cast<UINT>(result.size())));
    DragFinish(drop);
    return result;
}
} // namespace

ButtonEdit::ButtonEdit(Kind kind, Indices indices) : Unit({}), kind(kind), index(indices) { version = 1; }
void ButtonEdit::create_children() {
    editor = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 0, 0,
                             window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(edit_id)),
                             GetModuleHandleW(nullptr), nullptr);
    button = CreateWindowExW(0, L"BUTTON", L"…", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0,
                             0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(button_id)),
                             GetModuleHandleW(nullptr), nullptr);
    if (!editor || !button)
        throw std::runtime_error("无法创建带按钮编辑框");
    if (!SetWindowSubclass(editor, edit_proc, 0, reinterpret_cast<DWORD_PTR>(this)))
        throw std::runtime_error("无法注册编辑框的输入处理");
}
LRESULT CALLBACK ButtonEdit::edit_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key,
                                       DWORD_PTR data) {
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, edit_proc, key);
    auto &unit = *reinterpret_cast<ButtonEdit *>(data);
    if (msg == WM_CHAR) {
        try {
            if (apply_edit_mask(hwnd, unit.str(unit.index.edit_mask), static_cast<wchar_t>(wp)))
                return 0;
        } catch (const std::exception &error) {
            edk::host::report_error(error.what());
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

void draw_folder_glyph(HDC dc, const RECT &bounds, bool with_open_arrow, bool disabled) {
    const int cx = (bounds.left + bounds.right) / 2;
    const int cy = (bounds.top + bounds.bottom) / 2;
    const int x0 = cx - 6;
    const int y0 = cy - 4;
    const COLORREF border = disabled ? GetSysColor(COLOR_GRAYTEXT) : RGB(128, 120, 72);
    const COLORREF fill_back = disabled ? GetSysColor(COLOR_BTNFACE) : RGB(246, 224, 130);
    const COLORREF fill_front = disabled ? GetSysColor(COLOR_BTNFACE) : RGB(255, 240, 166);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HBRUSH br_back = CreateSolidBrush(fill_back);
    HBRUSH br_front = CreateSolidBrush(fill_front);
    auto old_pen = SelectObject(dc, pen);
    auto old_br = SelectObject(dc, br_back);
    // 文件夹标签与背板
    const POINT tab[] = {{x0, y0 + 2}, {x0 + 1, y0}, {x0 + 5, y0}, {x0 + 6, y0 + 2},
                         {x0 + 11, y0 + 2}, {x0 + 11, y0 + 9}, {x0, y0 + 9}};
    Polygon(dc, tab, static_cast<int>(std::size(tab)));
    // 打开的前盖
    SelectObject(dc, br_front);
    const POINT front[] = {{x0 + 2, y0 + 4}, {x0 + 13, y0 + 4}, {x0 + 11, y0 + 9}, {x0, y0 + 9}};
    Polygon(dc, front, static_cast<int>(std::size(front)));
    if (with_open_arrow && !disabled) {
        HPEN arrow_pen = CreatePen(PS_SOLID, 1, RGB(30, 90, 190));
        SelectObject(dc, arrow_pen);
        MoveToEx(dc, x0 + 6, y0 + 2, nullptr);
        LineTo(dc, x0 + 10, y0 - 1);
        LineTo(dc, x0 + 12, y0 + 1);
        MoveToEx(dc, x0 + 10, y0 - 1, nullptr);
        LineTo(dc, x0 + 10, y0 + 2);
        SelectObject(dc, pen);
        DeleteObject(arrow_pen);
    }
    SelectObject(dc, old_br);
    SelectObject(dc, old_pen);
    DeleteObject(br_front);
    DeleteObject(br_back);
    DeleteObject(pen);
}

void ButtonEdit::draw_button(const DRAWITEMSTRUCT &item) {
    enum ImageKind { Custom, Default, DropDown, Browse };
    const int image_kind = num(index.image_kind);
    const int parts = std::clamp(num(index.glyph_count), 1, 4);
    const bool down = (item.itemState & ODS_SELECTED) != 0;
    const bool disabled = (item.itemState & ODS_DISABLED) != 0;
    RECT bounds = item.rcItem;
    // 先用编辑框背景填充按钮底色，避免现代圆角主题按钮四角露出灰底
    const bool active_ctrl = IsWindowEnabled(window) != 0;
    SetDCBrushColor(item.hDC, win_color(num(active_ctrl ? index.background : index.disabled_bg)));
    FillRect(item.hDC, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

    bool themed = false;
    if (uxtheme().active()) {
        if (HANDLE theme = uxtheme().open(button, L"BUTTON")) {
            // BP_PUSHBUTTON = 1; PBS_NORMAL=1, PBS_HOT=2, PBS_PRESSED=3, PBS_DISABLED=4
            const int part_state = disabled ? 4 : down ? 3 : 1;
            if (SUCCEEDED(uxtheme().draw_bg(theme, item.hDC, 1, part_state, &bounds, nullptr)))
                themed = true;
            uxtheme().close(theme);
        }
    }
    if (!themed) {
        auto state = DFCS_BUTTONPUSH | (down ? DFCS_PUSHED : 0) | (disabled ? DFCS_INACTIVE : 0) |
                     (num(index.flat_button) ? DFCS_FLAT : 0);
        DrawFrameControl(item.hDC, &bounds, DFC_BUTTON, state);
    }
    InflateRect(&bounds, -2, -2);
    if (down)
        OffsetRect(&bounds, 1, 1);
    if (image_kind == Custom && picture && picture->valid()) {
        const auto width =
            std::min(std::max(1, picture->width() / parts), static_cast<int>(bounds.right - bounds.left));
        const auto height = std::min(picture->height(), static_cast<int>(bounds.bottom - bounds.top));
        const int frame = disabled && parts > 1 ? 1 : down && parts > 2 ? 2 : 0;
        if (width > 0 && height > 0)
            picture->paint(item.hDC, (bounds.left + bounds.right - width) / 2,
                           (bounds.top + bounds.bottom - height) / 2, width, height, 0, parts, frame);
    } else if (image_kind == DropDown) {
        DrawFrameControl(item.hDC, &bounds, DFC_SCROLL, DFCS_SCROLLDOWN | (disabled ? DFCS_INACTIVE : 0));
    } else if (image_kind == Default || (image_kind == Custom && (!picture || !picture->valid()))) {
        if (kind == Kind::Directory)
            draw_folder_glyph(item.hDC, bounds, false, disabled);
        else if (kind == Kind::File)
            draw_folder_glyph(item.hDC, bounds, true, disabled);
        // ComboEdit 默认图标为空白按钮（与原版 EComboEdit 一致）；Browse 模式绘制 “…”
    } else {
        const auto previous = SelectObject(item.hDC, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, GetSysColor(disabled ? COLOR_GRAYTEXT : COLOR_BTNTEXT));
        DrawTextW(item.hDC, L"…", 1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(item.hDC, previous);
    }
    if (item.itemState & ODS_FOCUS)
        DrawFocusRect(item.hDC, &bounds);
}

void ButtonEdit::resize() {
    if (!editor || !button)
        return;
    RECT client{};
    GetClientRect(window, &client);
    const bool themed_border = num(index.border) != 0 && uxtheme().active();
    const int pad = themed_border ? 2 : 0;
    const int btn_pad = themed_border ? 1 : 0;
    const int w = std::max(0, static_cast<int>(client.right));
    const int h = std::max(0, static_cast<int>(client.bottom));
    const int inner_h = std::max(0, h - btn_pad * 2);
    int button_width = num(index.button_width);
    if (button_width < 1)
        button_width = std::max(21, inner_h);
    button_width = num(index.show_button) ? std::clamp(button_width, 0, std::max(0, w - btn_pad * 2)) : 0;
    const int edit_w = std::max(0, w - pad - button_width - (button_width ? btn_pad + 1 : pad));
    const int edit_h = std::max(0, h - pad * 2);
    MoveWindow(editor, pad, pad, edit_w, edit_h, TRUE);
    MoveWindow(button, w - btn_pad - button_width, btn_pad, button_width, inner_h, TRUE);
    ShowWindow(button, button_width ? SW_SHOW : SW_HIDE);
}
void ButtonEdit::set_text(std::wstring_view value) {
    std::wstring text(value);
    str(index.text) = edk::os::from_wide(text);
    if (kind == Kind::File)
        str(FilenameEdit::FileName) = str(index.text);
    writing = true;
    SetWindowTextW(editor, text.c_str());
    writing = false;
}
void ButtonEdit::apply(int property) {
    if (!editor)
        create_children();
    if (property == -1 || property == index.border || property == index.flat) {
        // 启用视觉样式（ComCtl32 6.0 / uxtheme）时自绘现代 EDIT 边框，避免 STATIC+WS_EX_CLIENTEDGE 出现 Win95 凹陷粗边框
        if (uxtheme().active())
            set_border(window, 0);
        else
            set_border(window, num(index.border) && !num(index.flat) ? 1 : 0);
    }
    if (property == -1 || property == index.text ||
        (kind == Kind::File && property == FilenameEdit::FileName)) {
        auto value = (kind == Kind::File &&
                      (property == FilenameEdit::FileName || (property == -1 && str(index.text).empty())))
                         ? str(FilenameEdit::FileName)
                         : str(index.text);
        set_text(edk::os::to_wide(value));
    }
    if (property == -1 || property == index.read_only || property == index.direct_input)
        SendMessageW(editor, EM_SETREADONLY, num(index.read_only) || !num(index.direct_input), 0);
    if (property == -1 || property == index.font) {
        update_font(editor, font, blob(index.font));
        SendMessageW(button, WM_SETFONT,
                     reinterpret_cast<WPARAM>(font ? font : GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    }
    if (property == -1 || property == index.glyph)
        picture = std::make_shared<ImageState>(blob(index.glyph));
    if (kind == Kind::Combo)
        EnableWindow(button, !num(index.read_only) || num(ComboEdit::AlwaysEnableButton));
    if (property == -1 || property == index.flat_button || property == index.glyph ||
        property == index.image_kind || property == index.glyph_count)
        InvalidateRect(button, nullptr, TRUE);
    if (kind == Kind::Combo && (property == -1 || property == ComboEdit::Alignment)) {
        const auto style = GetWindowLongPtrW(editor, GWL_STYLE) & ~(ES_CENTER | ES_RIGHT);
        auto alignment = num(ComboEdit::Alignment);
        SetWindowLongPtrW(editor, GWL_STYLE,
                          style | (alignment == 1   ? ES_RIGHT
                                   : alignment == 2 ? ES_CENTER
                                                    : ES_LEFT));
    }
    if (property == -1 && kind != Kind::Combo && num(index.accept_files))
        DragAcceptFiles(window, TRUE);
    if (property == index.accept_files && index.accept_files >= 0)
        DragAcceptFiles(window, num(index.accept_files) != 0);
    apply_completion(property);
    resize();
    InvalidateRect(editor, nullptr, TRUE);
}
void ButtonEdit::apply_completion(int property) {
    if (kind != Kind::Combo &&
        (property == -1 || (property >= FilenameEdit::FileSystem && property <= FilenameEdit::KeyDrops))) {
        DWORD flags = 0;
        if (num(FilenameEdit::FileSystem) || num(FilenameEdit::FileSysDirs))
            flags = kind == Kind::Directory || num(FilenameEdit::FileSysDirs) ? SHACF_FILESYS_DIRS
                                                                              : SHACF_FILESYSTEM;
        if (num(FilenameEdit::URLHistory))
            flags |= SHACF_URLHISTORY;
        if (num(FilenameEdit::URLMRU))
            flags |= SHACF_URLMRU;
        if (num(FilenameEdit::Suggest))
            flags |= SHACF_AUTOSUGGEST_FORCE_ON;
        else
            flags |= SHACF_AUTOSUGGEST_FORCE_OFF;
        if (num(FilenameEdit::Append))
            flags |= SHACF_AUTOAPPEND_FORCE_ON;
        else
            flags |= SHACF_AUTOAPPEND_FORCE_OFF;
        if (flags & (SHACF_FILESYSTEM | SHACF_FILESYS_DIRS | SHACF_URLALL)) {
            if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
                SHAutoComplete(editor, flags);
                CoUninitialize();
            }
        }
    }
    if (kind == Kind::Combo &&
        (property == -1 || (property >= ComboEdit::Items && property <= ComboEdit::KeyDrops)))
        update_combo_completion();
}
void ButtonEdit::snapshot(int property) {
    if ((kind == Kind::File && (property == FilenameEdit::LongName || property == FilenameEdit::ShortName)) ||
        (kind == Kind::Directory &&
         (property == DirectoryEdit::LongName || property == DirectoryEdit::ShortName))) {
        auto current = window_text(editor);
        std::wstring result(32768, L'\0');
        const bool long_name = property == (kind == Kind::File ? static_cast<int>(FilenameEdit::LongName)
                                                               : static_cast<int>(DirectoryEdit::LongName));
        auto length =
            long_name ? GetLongPathNameW(current.c_str(), result.data(), static_cast<DWORD>(result.size()))
                      : GetShortPathNameW(current.c_str(), result.data(), static_cast<DWORD>(result.size()));
        if (length && length < result.size())
            result.resize(length);
        else
            result = current;
        str(property) = edk::os::from_wide(result);
    }
}
void ButtonEdit::file_dialog() {
    constexpr DWORD option_flags[] = {OFN_READONLY,
                                      OFN_OVERWRITEPROMPT,
                                      OFN_HIDEREADONLY,
                                      OFN_NOCHANGEDIR,
                                      OFN_SHOWHELP,
                                      OFN_NOVALIDATE,
                                      OFN_ALLOWMULTISELECT,
                                      OFN_EXTENSIONDIFFERENT,
                                      OFN_PATHMUSTEXIST,
                                      OFN_FILEMUSTEXIST,
                                      OFN_CREATEPROMPT,
                                      OFN_SHAREAWARE,
                                      OFN_NOREADONLYRETURN,
                                      OFN_NOTESTFILECREATE,
                                      OFN_NONETWORKBUTTON,
                                      OFN_NOLONGNAMES,
                                      0,
                                      OFN_NODEREFERENCELINKS,
                                      OFN_ENABLESIZING,
                                      OFN_DONTADDTORECENT,
                                      OFN_FORCESHOWHIDDEN};
    static_assert(std::size(option_flags) == FilenameEdit::ForceShowHidden - FilenameEdit::FileReadOnly + 1);
    DWORD flags = num(FilenameEdit::OldStyle) ? 0 : OFN_EXPLORER;
    for (int i = FilenameEdit::FileReadOnly; i <= FilenameEdit::ForceShowHidden; ++i)
        if (num(i))
            flags |= option_flags[i - FilenameEdit::FileReadOnly];
    auto title = edk::os::to_wide(str(FilenameEdit::DialogTitle));
    auto initial = edk::os::to_wide(str(FilenameEdit::InitialDir));
    auto extension = edk::os::to_wide(str(FilenameEdit::DefaultExt));
    const int dialog_kind = num(FilenameEdit::DialogKind);
    auto filter =
        dialog_filter(dialog_kind >= 2 && str(FilenameEdit::Filter).empty() ? "图像|*.bmp;*.jpg;*.png;*.gif"
                                                                            : str(FilenameEdit::Filter));
    std::vector<wchar_t> file(32768, L'\0');
    auto previous = window_text(editor);
    std::copy_n(previous.data(), std::min(previous.size(), file.size() - 1), file.data());
    OPENFILENAMEW info{};
    info.lStructSize = sizeof(info);
    info.hwndOwner = GetAncestor(window, GA_ROOT);
    info.lpstrFile = file.data();
    info.nMaxFile = static_cast<DWORD>(file.size());
    info.lpstrFilter = filter.c_str();
    info.nFilterIndex = std::max(1, num(FilenameEdit::FilterIndex));
    info.lpstrInitialDir = initial.empty() ? nullptr : initial.c_str();
    info.lpstrDefExt = extension.empty() ? nullptr : extension.c_str();
    info.lpstrTitle = title.empty() ? nullptr : title.c_str();
    info.Flags = flags;
    if (!(dialog_kind % 2 ? GetSaveFileNameW(&info) : GetOpenFileNameW(&info)))
        return;
    num(FilenameEdit::FilterIndex) = static_cast<int>(info.nFilterIndex);
    const std::wstring first(file.data());
    auto next = first.size() + 1;
    std::vector<std::wstring> paths;
    if ((flags & OFN_ALLOWMULTISELECT) && (flags & OFN_EXPLORER) && file[next]) {
        while (next < file.size() && file[next]) {
            std::wstring fragment(file.data() + next);
            paths.push_back((std::filesystem::path(first) / fragment).native());
            next += fragment.size() + 1;
        }
    } else
        paths.push_back(first);
    std::wstring output, file_list;
    for (const auto &path : paths) {
        if (!file_list.empty())
            file_list += L"\r\n";
        file_list += path;
        if (!output.empty())
            output += L' ';
        const bool quote = num(FilenameEdit::AddQuotes) && path.find(L' ') != std::wstring::npos;
        if (quote)
            output += L'"';
        output += path;
        if (quote)
            output += L'"';
    }
    str(FilenameEdit::DialogFiles) = edk::os::from_wide(file_list);
    set_text(output);
    fire(4);
}
void ButtonEdit::directory_dialog() {
    auto title = edk::os::to_wide(str(DirectoryEdit::DialogText));
    auto initial = edk::os::to_wide(str(DirectoryEdit::InitialDir));
    if (initial.empty())
        initial = window_text(editor);
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    BROWSEINFOW info{};
    info.hwndOwner = GetAncestor(window, GA_ROOT);
    info.lpszTitle = title.c_str();
    info.ulFlags = BIF_RETURNONLYFSDIRS | (num(DirectoryEdit::AllowCreate) ? BIF_NEWDIALOGSTYLE : 0);
    info.lpfn = browse_callback;
    info.lParam = reinterpret_cast<LPARAM>(initial.empty() ? nullptr : initial.c_str());
    if (auto pidl = SHBrowseForFolderW(&info)) {
        wchar_t path[MAX_PATH]{};
        if (SHGetPathFromIDListW(pidl, path)) {
            set_text(path);
            fire(4);
        }
        CoTaskMemFree(pidl);
    }
    if (SUCCEEDED(init))
        CoUninitialize();
}
void ButtonEdit::click() {
    if (!ready || id.design || opening || !IsWindowEnabled(window))
        return;
    if (kind == Kind::Combo) {
        if (num(index.read_only) && !num(ComboEdit::AlwaysEnableButton))
            return;
        fire(0);
        return;
    }
    opening = true;
    struct Reset {
        bool &flag;
        ~Reset() { flag = false; }
    } reset{opening};
    fire(2);
    fire(1);
    if (!IsWindow(window))
        return;
    if (kind == Kind::File)
        file_dialog();
    else
        directory_dialog();
    fire(0);
}
Reply ButtonEdit::message(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        resize();
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        RECT rc{};
        GetClientRect(window, &rc);
        const bool active_ctrl = IsWindowEnabled(window) != 0;
        const bool focused = GetFocus() == editor || GetFocus() == window;
        const COLORREF bg = win_color(num(active_ctrl ? index.background : index.disabled_bg));
        SetDCBrushColor(dc, bg);
        FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        if (num(index.border) != 0 && uxtheme().active()) {
            bool drew = false;
            if (HANDLE theme = uxtheme().open(window, L"EDIT")) {
                // EP_EDITTEXT = 1; ETS_NORMAL=1, ETS_HOT=2, ETS_DISABLED=4, ETS_FOCUSED=5
                // 与原版 VCL EComboEdit 一致，四边均为清晰 1px 主题边框（#ABADB3），不出现 Win11 仅底边线问题
                const int st = !active_ctrl ? 4 : focused ? 5 : 1;
                if (SUCCEEDED(uxtheme().draw_bg(theme, dc, 1, st, &rc, nullptr))) {
                    RECT inner = rc;
                    InflateRect(&inner, -1, -1);
                    SetDCBrushColor(dc, bg);
                    FillRect(dc, &inner, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                    drew = true;
                }
                uxtheme().close(theme);
            }
            if (!drew) {
                HPEN pen = CreatePen(PS_SOLID, 1, focused ? RGB(0, 120, 215) : RGB(171, 173, 179));
                auto old_pen = SelectObject(dc, pen);
                auto old_br = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
                Rectangle(dc, rc.left, rc.top, rc.right, rc.bottom);
                SelectObject(dc, old_br);
                SelectObject(dc, old_pen);
                DeleteObject(pen);
            }
        }
        EndPaint(window, &ps);
        return 0;
    }
    case WM_SETFOCUS:
        SetFocus(editor);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == button_id && HIWORD(wp) == BN_CLICKED)
            click();
        if (LOWORD(wp) == edit_id && (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS))
            InvalidateRect(window, nullptr, FALSE);
        if (LOWORD(wp) == edit_id && HIWORD(wp) == EN_CHANGE && !writing) {
            str(index.text) = edk::os::from_wide(window_text(editor));
            if (kind == Kind::File)
                str(FilenameEdit::FileName) = str(index.text);
            if (kind != Kind::Combo)
                fire(4);
        }
        return 0;
    case WM_DRAWITEM:
        if (wp == button_id) {
            draw_button(*reinterpret_cast<const DRAWITEMSTRUCT *>(lp));
            return TRUE;
        }
        return {};
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
        if (reinterpret_cast<HWND>(lp) == editor) {
            auto dc = reinterpret_cast<HDC>(wp);
            const bool active = IsWindowEnabled(window) != 0;
            auto color = win_color(num(active ? index.background : index.disabled_bg));
            SetTextColor(dc, active ? GetSysColor(COLOR_WINDOWTEXT) : win_color(num(index.disabled_fg)));
            SetBkColor(dc, color);
            SetDCBrushColor(dc, color);
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        return {};
    case WM_DROPFILES: {
        auto name = first_file(reinterpret_cast<HDROP>(wp));
        if (!name.empty()) {
            if (kind == Kind::Directory && !std::filesystem::is_directory(name))
                name = std::filesystem::path(name).parent_path().native();
            set_text(name);
            fire(3);
            fire(4);
        }
        return 0;
    }
    default:
        return {};
    }
}
} // namespace jedi
