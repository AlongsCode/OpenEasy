#include "window_internal.hpp"

#include <commctrl.h>

#include <ctime>

namespace egrid {
namespace {

using window_detail::k_msg_finish_edit;
using window_detail::native_color;

std::wstring dtp_format_from_strftime(std::wstring_view pattern) {
    if (pattern.empty())
        return {};
    std::wstring out;
    std::wstring literal;
    auto flush_literal = [&] {
        if (literal.empty())
            return;
        out.push_back(L'\'');
        for (wchar_t ch : literal) {
            if (ch == L'\'')
                out += L"''";
            else
                out.push_back(ch);
        }
        out.push_back(L'\'');
        literal.clear();
    };
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == L'%' && i + 1 < pattern.size()) {
            const wchar_t spec = pattern[++i];
            switch (spec) {
            case L'Y': flush_literal(); out += L"yyyy"; break;
            case L'y': flush_literal(); out += L"yy"; break;
            case L'm': flush_literal(); out += L"MM"; break;
            case L'd': flush_literal(); out += L"dd"; break;
            case L'H': flush_literal(); out += L"HH"; break;
            case L'M': flush_literal(); out += L"mm"; break;
            case L'S': flush_literal(); out += L"ss"; break;
            case L'B': flush_literal(); out += L"MMMM"; break;
            case L'b': flush_literal(); out += L"MMM"; break;
            case L'%': literal.push_back(L'%'); break;
            default: literal.push_back(L'%'); literal.push_back(spec); break;
            }
        } else {
            literal.push_back(pattern[i]);
        }
    }
    flush_literal();
    return out;
}

LRESULT CALLBACK edit_keyboard(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto &grid = *reinterpret_cast<Grid *>(data);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, &edit_keyboard, key);
        return DefSubclassProc(window, message, wp, lp);
    }
    if (message == WM_GETDLGCODE)
        return DefSubclassProc(window, message, wp, lp) | DLGC_WANTALLKEYS;
    if (message == WM_CHAR && (wp == VK_RETURN || wp == VK_TAB || wp == VK_ESCAPE))
        return 0;
    if (message == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_TAB || wp == VK_ESCAPE)) {
        HWND grid_window = grid.window;
        HWND ed = grid.editor;
        const auto kind = grid.type(grid.editing);
        const bool is_combo = kind == CellType::List || kind == CellType::EditList;
        if (is_combo && ed && IsWindow(ed) && SendMessageW(ed, CB_GETDROPPEDSTATE, 0, 0) != 0)
            SendMessageW(ed, CB_SHOWDROPDOWN, FALSE, 0);
        const LPARAM shift = GetKeyState(VK_SHIFT) < 0 ? 1 : 0;
        SendMessageW(grid_window, k_msg_finish_edit, wp, shift);
        return 0;
    }
    return DefSubclassProc(window, message, wp, lp);
}

} // namespace

std::wstring window_text(HWND window) {
    std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(window)) + 1, L'\0');
    text.resize(GetWindowTextW(window, text.data(), static_cast<int>(text.size())));
    return text;
}

void Grid::begin_edit(wchar_t initial) {
    if (editor || !editable(caret) || !fire(AllowEdit))
        return;
    if (!editable(caret) || !IsWindow(window))
        return;

    const Position p = caret;
    const auto kind = type(p);
    const auto &value = read_cell(p);
    if (kind == CellType::Check) {
        cell(p).checked = !value.checked;
        redraw();
        fire(AfterEdit);
        return;
    }

    edit_font = cell_font(p);
    edit_fg = native_color(color(p, false), COLOR_WINDOWTEXT);
    edit_bg = native_color(color(p, true), COLOR_WINDOW);
    if (!fire(BeforeEdit) || !IsWindow(window) || !editable(p))
        return;
    RECT rect = cell_rect(p);
    auto range = merge_range(p);
    auto end = cell_rect(range.last);
    rect.right = end.right;
    rect.bottom = end.bottom;
    const bool combo = kind == CellType::List || kind == CellType::EditList;
    const bool date = kind == CellType::Date;
    const std::wstring_view date_pattern = date ? std::wstring_view(columns[p.col].date) : std::wstring_view{};
    const bool date_has_time = date && (date_pattern.find(L"%H") != std::wstring_view::npos ||
                                        date_pattern.find(L"%M") != std::wstring_view::npos ||
                                        date_pattern.find(L"%S") != std::wstring_view::npos);
    const bool date_time_only = date_has_time && date_pattern.find(L"%Y") == std::wstring_view::npos &&
                                date_pattern.find(L"%y") == std::wstring_view::npos &&
                                date_pattern.find(L"%m") == std::wstring_view::npos &&
                                date_pattern.find(L"%d") == std::wstring_view::npos &&
                                date_pattern.find(L"%B") == std::wstring_view::npos &&
                                date_pattern.find(L"%b") == std::wstring_view::npos;
    LPCWSTR cls = combo ? WC_COMBOBOXW : date ? DATETIMEPICK_CLASSW : WC_EDITW;
    DWORD flags = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
    if (combo)
        flags |= WS_VSCROLL | (kind == CellType::List ? CBS_DROPDOWN : CBS_DROPDOWNLIST);
    else if (date)
        flags |= date_time_only ? (DTS_TIMEFORMAT | DTS_UPDOWN) : DTS_SHORTDATEFORMAT;
    else
        flags |= ES_AUTOHSCROLL | (read_cell(p).password ? ES_PASSWORD : 0);
    auto text = initial ? std::wstring(1, initial) : read_cell(p).text;
    auto child = CreateWindowExW(0, cls, text.c_str(), flags, rect.left, rect.top,
                                 rect.right - rect.left, rect.bottom - rect.top + (combo ? 132 : 0),
                                 window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!child)
        return;
    editor = child;
    editing = p;
    if (edit_font)
        edit_hfont = CreateFontIndirectW(&*edit_font);
    if (edit_hfont)
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(edit_hfont), TRUE);
    edit_brush = CreateSolidBrush(edit_bg);
    SetWindowSubclass(child, &edit_keyboard, 1, reinterpret_cast<DWORD_PTR>(this));
    if (combo) {
        for (const auto &item : columns[p.col].choices)
            SendMessageW(child, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
        if (kind == CellType::EditList)
            SendMessageW(child, CB_SELECTSTRING, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(text.c_str()));
        else
            SetWindowTextW(child, text.c_str());
        COMBOBOXINFO info{sizeof(info)};
        if (GetComboBoxInfo(child, &info) && info.hwndItem && info.hwndItem != child)
            SetWindowSubclass(info.hwndItem, &edit_keyboard, 1, reinterpret_cast<DWORD_PTR>(this));
    } else if (date) {
        if (date_has_time) {
            const std::wstring dtp_fmt = dtp_format_from_strftime(date_pattern);
            if (!dtp_fmt.empty())
                SendMessageW(child, DTM_SETFORMATW, 0, reinterpret_cast<LPARAM>(dtp_fmt.c_str()));
        }
        SYSTEMTIME existing{};
        GetLocalTime(&existing);
        bool parsed = false;
        unsigned year{}, month{}, day{}, hour{}, minute{}, second{};
        if (date_time_only) {
            const int n = swscanf_s(text.c_str(), L"%u:%u:%u", &hour, &minute, &second);
            if (n >= 2 && hour <= 23 && minute <= 59 && second <= 59) {
                existing.wHour = static_cast<WORD>(hour);
                existing.wMinute = static_cast<WORD>(minute);
                existing.wSecond = n >= 3 ? static_cast<WORD>(second) : 0;
                parsed = true;
            }
        } else if (swscanf_s(text.c_str(), L"%u%*ls", &year) == 1 && year >= 1601 && year <= 9999) {
            std::wstring_view view(text);
            auto first = view.find_first_of(L"-/.");
            if (first != view.npos && swscanf_s(text.c_str() + first + 1, L"%u%*[-/.]%u", &month, &day) == 2 &&
                month >= 1 && month <= 12 && day >= 1 && day <= 31) {
                existing.wYear = static_cast<WORD>(year);
                existing.wMonth = static_cast<WORD>(month);
                existing.wDay = static_cast<WORD>(day);
                existing.wHour = 0;
                existing.wMinute = 0;
                existing.wSecond = 0;
                if (auto space = view.find(L' ', first + 1); space != view.npos) {
                    const int n = swscanf_s(text.c_str() + space + 1, L"%u:%u:%u", &hour, &minute, &second);
                    if (n >= 2 && hour <= 23 && minute <= 59 && second <= 59) {
                        existing.wHour = static_cast<WORD>(hour);
                        existing.wMinute = static_cast<WORD>(minute);
                        existing.wSecond = n >= 3 ? static_cast<WORD>(second) : 0;
                    }
                }
                parsed = true;
            }
        }
        if (parsed)
            SendMessageW(child, DTM_SETSYSTEMTIME, GDT_VALID, reinterpret_cast<LPARAM>(&existing));
    } else
        SendMessageW(child, EM_SETSEL, initial ? 1 : 0, -1);
    SetFocus(child);
    if (combo && initial && kind == CellType::List)
        SendMessageW(child, CB_SETEDITSEL, 0, MAKELPARAM(1, 1));
    // 列表型 / 不可编辑列表型单元格点击进入编辑即展开下拉，键盘直接键入字符时不强弹。
    if (combo && initial == 0)
        SendMessageW(child, CB_SHOWDROPDOWN, TRUE, 0);
}

void Grid::end_edit(bool save) {
    auto child = std::exchange(editor, nullptr);
    if (!child)
        return;
    auto position = std::exchange(editing, {});
    std::wstring text;
    if (save && IsWindow(child)) {
        if (type(position) == CellType::Date) {
            SYSTEMTIME current{};
            if (SendMessageW(child, DTM_GETSYSTEMTIME, 0, reinterpret_cast<LPARAM>(&current)) == GDT_VALID)
                text = format_time(columns[position.col].date, current);
        } else
            text = window_text(child);
    }
    if (IsWindow(child))
        DestroyWindow(child);
    if (auto old = std::exchange(edit_brush, nullptr))
        DeleteObject(old);
    if (auto old = std::exchange(edit_hfont, nullptr))
        DeleteObject(old);
    if (save && valid(position)) {
        write_text(position, std::move(text));
        fire(AfterEdit);
    }
}

void Grid::clipboard(int action) {
    if (action == 2 && !valid(caret))
        return;
    auto area = selected();
    if (action != 2 && !valid(area))
        area = {caret, caret};
    if (action != 2 && !valid(area))
        return;

    if (!OpenClipboard(window))
        return;
    struct ClipboardGuard { ~ClipboardGuard() { CloseClipboard(); } } close;
    if (action == 2) {
        auto handle = GetClipboardData(CF_UNICODETEXT);
        auto raw = handle ? static_cast<const wchar_t *>(GlobalLock(handle)) : nullptr;
        if (!raw)
            return;
        std::wstring text(raw, wcsnlen_s(raw, GlobalSize(handle) / sizeof(wchar_t)));
        GlobalUnlock(handle);
        int row = caret.row, col = caret.col;
        for (size_t start = 0; start <= text.size();) {
            const auto end = text.find_first_of(L"\t\r\n", start);
            Position p{row, col};
            if (editable(p))
                write_text(p, text.substr(start, end == text.npos ? text.npos : end - start));
            if (end == text.npos)
                break;
            start = end + 1;
            if (text[end] == L'\t')
                ++col;
            else {
                ++row;
                col = caret.col;
                if (text[end] == L'\r' && start < text.size() && text[start] == L'\n')
                    ++start;
            }
        }
        return;
    }

    std::wstring text;
    for (int row = area.first.row; row <= area.last.row; ++row) {
        for (int col = area.first.col; col <= area.last.col; ++col) {
            if (col > area.first.col)
                text += L'\t';
            const auto &entry = read_cell({row, col});
            if (entry.password)
                text.append(entry.text.size(), L'*');
            else
                text += entry.text;
        }
        if (row != area.last.row)
            text += L"\r\n";
    }
    const auto size = (text.size() + 1) * sizeof(wchar_t);
    auto mem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!mem)
        return;
    auto raw = GlobalLock(mem);
    if (!raw) {
        GlobalFree(mem);
        return;
    }
    memcpy(raw, text.c_str(), size);
    GlobalUnlock(mem);
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, mem)) {
        GlobalFree(mem);
        return;
    }
    if (action == 0)
        for (int row = area.first.row; row <= area.last.row; ++row)
            for (int col = area.first.col; col <= area.last.col; ++col)
                if (editable({row, col}))
                    write_text({row, col}, {});
}

} // namespace egrid
