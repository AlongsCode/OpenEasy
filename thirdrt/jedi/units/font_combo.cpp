#include "units.hpp"

namespace jedi {
namespace {
int CALLBACK insert_font(const LOGFONTW *font, const TEXTMETRICW *, DWORD type, LPARAM state) {
    auto &combo = *reinterpret_cast<FontComboBox *>(state);
    if (font->lfFaceName[0] != L'@' && combo.permits(*font, type)) {
        auto name = reinterpret_cast<LPARAM>(font->lfFaceName);
        if (SendMessageW(combo.window, CB_FINDSTRINGEXACT, -1, name) == CB_ERR) {
            auto idx = SendMessageW(combo.window, CB_ADDSTRING, 0, name);
            if (idx != CB_ERR && idx != CB_ERRSPACE) {
                SendMessageW(combo.window, CB_SETITEMDATA, static_cast<WPARAM>(idx),
                             (type & TRUETYPE_FONTTYPE) ? 1 : 0);
            }
        }
    }
    return TRUE;
}

std::wstring combo_item_text(HWND window, int index) {
    if (index < 0)
        return {};
    auto length = SendMessageW(window, CB_GETLBTEXTLEN, static_cast<WPARAM>(index), 0);
    if (length == CB_ERR || length <= 0)
        return {};
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    auto written = SendMessageW(window, CB_GETLBTEXT, static_cast<WPARAM>(index),
                                reinterpret_cast<LPARAM>(text.data()));
    if (written == CB_ERR)
        return {};
    text.resize(static_cast<size_t>(written));
    return text;
}

void draw_tt_badge(HDC dc, const RECT &item_rect, bool selected) {
    const int box_h = std::min(13, static_cast<int>(item_rect.bottom - item_rect.top) - 2);
    if (box_h < 8)
        return;
    const int box_w = 14;
    const int x = item_rect.left + 3;
    const int y = item_rect.top + ((item_rect.bottom - item_rect.top) - box_h) / 2;
    RECT r{x, y, x + box_w, y + box_h};
    const COLORREF bg = selected ? RGB(230, 240, 255) : RGB(248, 250, 255);
    const COLORREF border = selected ? RGB(180, 210, 255) : RGB(110, 145, 195);
    HBRUSH br = CreateSolidBrush(bg);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    auto old_br = SelectObject(dc, br);
    auto old_pen = SelectObject(dc, pen);
    Rectangle(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, old_br);
    SelectObject(dc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);

    // 迷你 "TT" 矢量标记（深蓝 + 浅蓝双 T，贴近原版 TFontComboBox 视觉）
    HPEN t1 = CreatePen(PS_SOLID, 1, RGB(20, 60, 140));
    HPEN t2 = CreatePen(PS_SOLID, 1, RGB(70, 130, 200));
    old_pen = SelectObject(dc, t1);
    MoveToEx(dc, r.left + 2, r.top + 3, nullptr);
    LineTo(dc, r.left + 8, r.top + 3);
    MoveToEx(dc, r.left + 5, r.top + 3, nullptr);
    LineTo(dc, r.left + 5, r.bottom - 3);
    SelectObject(dc, t2);
    MoveToEx(dc, r.left + 6, r.top + 5, nullptr);
    LineTo(dc, r.left + 12, r.top + 5);
    MoveToEx(dc, r.left + 9, r.top + 5, nullptr);
    LineTo(dc, r.left + 9, r.bottom - 2);
    SelectObject(dc, old_pen);
    DeleteObject(t1);
    DeleteObject(t2);
}
} // namespace

bool FontComboBox::permits(const LOGFONTW &candidate, DWORD type) {
    if (num(Ansi) && candidate.lfCharSet != ANSI_CHARSET)
        return false;
    if (num(TrueType) && !(type & TRUETYPE_FONTTYPE))
        return false;
    if (num(FixedPitch) && (candidate.lfPitchAndFamily & 0x03) != FIXED_PITCH)
        return false;
    if (num(NonOem) && candidate.lfCharSet == OEM_CHARSET)
        return false;
    return !num(Oem) || candidate.lfCharSet == OEM_CHARSET;
}

void FontComboBox::refresh_fonts() {
    SendMessageW(window, WM_SETREDRAW, FALSE, 0);
    SendMessageW(window, CB_RESETCONTENT, 0, 0);
    LOGFONTW query{};
    query.lfCharSet = DEFAULT_CHARSET;
    if (HDC dc = GetDC(window)) {
        EnumFontFamiliesExW(dc, &query, insert_font, reinterpret_cast<LPARAM>(this), 0);
        ReleaseDC(window, dc);
    }
    SendMessageW(window, WM_SETREDRAW, TRUE, 0);
}

void FontComboBox::sync_selection() {
    if (!window)
        return;
    const int sel = static_cast<int>(SendMessageW(window, CB_GETCURSEL, 0, 0));
    num(Index) = sel;
    str(Name) = edk::os::from_wide(combo_item_text(window, sel));
}

void FontComboBox::snapshot(int property) {
    if (property == Name || property == Index) {
        sync_selection();
        return;
    }
    if (property == Background || property == TextColor || property == Highlight ||
        property == HighlightText) {
        num(property) = static_cast<int>(win_color(num(property)));
    }
}

void FontComboBox::apply(int property) {
    if (property == -1 || property == Font) {
        set_font(Font);
        if (HDC dc = GetDC(window)) {
            TEXTMETRICW metrics{};
            auto previous = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
            GetTextMetricsW(dc, &metrics);
            SelectObject(dc, previous);
            ReleaseDC(window, dc);
            SendMessageW(window, CB_SETITEMHEIGHT, 0, std::max(16L, metrics.tmHeight + 3));
        }
    }
    if (property == -1 || (property >= Ansi && property <= Oem))
        refresh_fonts();
    if (property == -1 || property == Name || property == Index || (property >= Ansi && property <= Oem)) {
        int index = num(Index);
        if (property != Index && !str(Name).empty()) {
            auto name = edk::os::to_wide(str(Name));
            auto by_name =
                SendMessageW(window, CB_FINDSTRINGEXACT, -1, reinterpret_cast<LPARAM>(name.c_str()));
            if (by_name != CB_ERR)
                index = static_cast<int>(by_name);
        }
        const int count = static_cast<int>(SendMessageW(window, CB_GETCOUNT, 0, 0));
        if (count > 0) {
            if (index < 0)
                index = 0;
            else if (index >= count)
                index = count - 1;
        } else {
            index = -1;
        }
        SendMessageW(window, CB_SETCURSEL, static_cast<WPARAM>(index), 0);
        sync_selection();
    }
    InvalidateRect(window, nullptr, TRUE);
}

Reply FontComboBox::parent(UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_COMMAND && HIWORD(wp) == CBN_SELCHANGE) {
        sync_selection();
        fire(0);
    }
    if (message != WM_DRAWITEM)
        return {};
    auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(lp);
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    SetDCBrushColor(item.hDC, win_color(num(selected ? Highlight : Background)));
    FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (item.itemID == UINT_MAX)
        return TRUE;
    auto name = combo_item_text(window, static_cast<int>(item.itemID));
    if (name.empty())
        return TRUE;
    const bool is_truetype = SendMessageW(window, CB_GETITEMDATA, item.itemID, 0) == 1;
    if (is_truetype)
        draw_tt_badge(item.hDC, item.rcItem, selected);
    HFONT preview{};
    if (num(Preview)) {
        LOGFONTW candidate{};
        GetObjectW(font ? font : GetStockObject(DEFAULT_GUI_FONT), sizeof(candidate), &candidate);
        wcsncpy_s(candidate.lfFaceName, name.c_str(), _TRUNCATE);
        preview = CreateFontIndirectW(&candidate);
    }
    auto previous =
        SelectObject(item.hDC, preview ? preview : (font ? font : GetStockObject(DEFAULT_GUI_FONT)));
    SetTextColor(item.hDC, win_color(num(selected ? HighlightText : TextColor)));
    SetBkMode(item.hDC, TRANSPARENT);
    RECT text = item.rcItem;
    text.left += is_truetype ? 21 : 4;
    DrawTextW(item.hDC, name.c_str(), -1, &text, DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(item.hDC, previous);
    if (preview)
        DeleteObject(preview);
    if (item.itemState & ODS_FOCUS)
        DrawFocusRect(item.hDC, &item.rcItem);
    return TRUE;
}
} // namespace jedi
