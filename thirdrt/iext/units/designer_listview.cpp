#include "designer_internal.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace iext::units::detail {

namespace {

// ============================================================================
// 扁平圆角对话框外观辅助（主色 #2D7FF9、行高 30、圆角 6）
// ============================================================================
constexpr COLORREF kUiAccent   = RGB(45, 127, 249); // #2D7FF9
constexpr COLORREF kUiAccentDn = RGB(24, 106, 224);
constexpr COLORREF kUiText     = RGB(32, 33, 36);
constexpr COLORREF kUiSubText  = RGB(128, 132, 140);
constexpr COLORREF kUiDivider  = RGB(232, 232, 232);
constexpr COLORREF kUiBorder   = RGB(222, 224, 228);
constexpr COLORREF kUiFace     = RGB(242, 243, 245);
constexpr COLORREF kUiFaceHot  = RGB(233, 235, 239);
constexpr COLORREF kUiFaceDown = RGB(224, 226, 231);
constexpr COLORREF kUiDisabled = RGB(176, 178, 184);
constexpr COLORREF kUiRowSel   = RGB(232, 240, 254);

HBRUSH ui_white_brush() {
    static HBRUSH brush = CreateSolidBrush(RGB(255, 255, 255));
    return brush;
}

HFONT ui_font(int height, int weight) {
    LOGFONTW lf{};
    lf.lfHeight = height;
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
    return CreateFontIndirectW(&lf);
}

void ui_fill_round(HDC dc, const RECT& r, int radius, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ old_brush = SelectObject(dc, brush);
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
    DeleteObject(brush);
}

void ui_stroke_round(HDC dc, const RECT& r, int radius, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(pen);
}

// 将子控件窗口裁剪为圆角区域
void ui_round_window(HWND child, int radius) {
    if (!child || !IsWindow(child)) return;
    RECT r{};
    GetClientRect(child, &r);
    if (r.right <= 0 || r.bottom <= 0) return;
    HRGN rgn = CreateRoundRectRgn(0, 0, r.right + 1, r.bottom + 1, radius * 2, radius * 2);
    if (rgn) SetWindowRgn(child, rgn, TRUE);
}

// 按子控件当前位置，在父窗口 DC 上绘制圆角外框
void ui_frame_child(HDC dc, HWND dlg, HWND child, int radius, int expand, COLORREF color) {
    if (!child || !IsWindow(child)) return;
    RECT r{};
    GetWindowRect(child, &r);
    POINT pts[2] = {{r.left, r.top}, {r.right, r.bottom}};
    MapWindowPoints(nullptr, dlg, pts, 2);
    RECT frame{pts[0].x - expand, pts[0].y - expand, pts[1].x + expand, pts[1].y + expand};
    ui_stroke_round(dc, frame, radius, color);
}

void ui_draw_header(HDC dc, HWND dlg, LPCWSTR title, LPCWSTR subtitle, HFONT title_font, HFONT sub_font) {
    RECT client{};
    GetClientRect(dlg, &client);
    FillRect(dc, &client, ui_white_brush());
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old_font = SelectObject(dc, title_font);
    SetTextColor(dc, kUiText);
    RECT rt{24, 16, client.right - 24, 44};
    DrawTextW(dc, title, -1, &rt, DT_SINGLELINE | DT_LEFT | DT_VCENTER);
    SelectObject(dc, sub_font);
    SetTextColor(dc, kUiSubText);
    RECT rs{24, 42, client.right - 24, 64};
    DrawTextW(dc, subtitle, -1, &rs, DT_SINGLELINE | DT_LEFT | DT_VCENTER);
    SelectObject(dc, old_font);
    RECT line{24, 72, client.right - 24, 73};
    HBRUSH divider = CreateSolidBrush(kUiDivider);
    FillRect(dc, &line, divider);
    DeleteObject(divider);
}

void ui_draw_flat_button(const DRAWITEMSTRUCT* dis, const HWND hot) {
    const bool primary = dis->CtlID == IDOK;
    const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    const bool hovered = !disabled && dis->hwndItem == hot;
    RECT r = dis->rcItem;
    if (primary) {
        COLORREF bg = disabled ? RGB(190, 202, 224) : (pressed || hovered ? kUiAccentDn : kUiAccent);
        ui_fill_round(dis->hDC, r, 6, bg);
        SetTextColor(dis->hDC, RGB(255, 255, 255));
    } else {
        COLORREF bg = disabled ? RGB(247, 247, 248) : (pressed ? kUiFaceDown : (hovered ? kUiFaceHot : kUiFace));
        ui_fill_round(dis->hDC, r, 6, bg);
        SetTextColor(dis->hDC, disabled ? kUiDisabled : kUiText);
    }
    wchar_t text[128]{};
    GetWindowTextW(dis->hwndItem, text, 128);
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(dis->hwndItem, WM_GETFONT, 0, 0));
    HGDIOBJ old_font = SelectObject(dis->hDC, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dis->hDC, TRANSPARENT);
    DrawTextW(dis->hDC, text, -1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dis->hDC, old_font);
}

void ui_draw_list_row(const DRAWITEMSTRUCT* dis) {
    const bool selected = (dis->itemState & ODS_SELECTED) != 0;
    RECT r = dis->rcItem;
    FillRect(dis->hDC, &r, ui_white_brush());
    if (dis->itemID == static_cast<UINT>(-1)) return;
    if (selected) {
        RECT pill{r.left + 4, r.top + 2, r.right - 4, r.bottom - 2};
        ui_fill_round(dis->hDC, pill, 5, kUiRowSel);
    }
    wchar_t text[512]{};
    if (SendMessageW(dis->hwndItem, LB_GETTEXT, dis->itemID, reinterpret_cast<LPARAM>(text)) <= 0) return;
    RECT tr{r.left + 14, r.top, r.right - 8, r.bottom};
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, selected ? kUiAccent : kUiText);
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(dis->hwndItem, WM_GETFONT, 0, 0));
    HGDIOBJ old_font = SelectObject(dis->hDC, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    DrawTextW(dis->hDC, text, -1, &tr, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dis->hDC, old_font);
}

// 对话框内悬停按钮跟踪与重绘
void ui_track_hover(HWND dlg, HWND* hot, HWND candidate) {
    if (!hot || *hot == candidate) return;
    HWND old = *hot;
    *hot = candidate;
    if (old && IsWindow(old)) InvalidateRect(old, nullptr, TRUE);
    if (candidate && IsWindow(candidate)) InvalidateRect(candidate, nullptr, TRUE);
    SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 0);
}

HWND ui_button_at(HWND dlg, POINT pt) {
    POINT screen = pt;
    ClientToScreen(dlg, &screen);
    HWND child = ChildWindowFromPointEx(dlg, screen, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
    if (!child) return nullptr;
    if (GetParent(child) != dlg) child = GetParent(child);
    if (!child) return nullptr;
    wchar_t cls[32]{};
    if (GetClassNameW(child, cls, 32) <= 0) return nullptr;
    return lstrcmpiW(cls, L"Button") == 0 ? child : nullptr;
}

// ============================================================================
// 超级列表框 报表列 & 表项编辑器 (ListView::Columns / ListView::Items)
// ============================================================================
struct LvColumnsState {
    HWND owner{};
    HFONT font{};
    HFONT title_font{};
    HFONT sub_font{};
    HWND hot{};
    std::vector<list_view::Column> items;
    int current = -1;
    bool loading = false;

    void save_current(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(items.size())) return;
        auto& c = items[current];
        c.title = get_item_utf8(dlg, IDC_EDIT_TEXT);
        c.width = std::max(0, get_item_int(dlg, IDC_EDIT_NUM1, 80));
        c.image = get_item_int(dlg, IDC_EDIT_NUM2, -1);
        c.alignment = std::clamp(static_cast<int>(SendDlgItemMessageW(dlg, IDC_COMBO_KIND, CB_GETCURSEL, 0, 0)), 0, 2);
        c.imageOnRight = (IsDlgButtonChecked(dlg, IDC_CHK_1) == BST_CHECKED) ? 1 : 0;
    }

    void load_current(HWND dlg) {
        loading = true;
        bool has = (current >= 0 && current < static_cast<int>(items.size()));
        for (int id : {IDC_EDIT_TEXT, IDC_EDIT_NUM1, IDC_EDIT_NUM2, IDC_COMBO_KIND, IDC_CHK_1})
            EnableWindow(GetDlgItem(dlg, id), has);
        EnableWindow(GetDlgItem(dlg, IDC_BTN_DEL), has);
        EnableWindow(GetDlgItem(dlg, IDC_BTN_UP), current > 0);
        EnableWindow(GetDlgItem(dlg, IDC_BTN_DOWN), current >= 0 && current + 1 < static_cast<int>(items.size()));
        if (has) {
            const auto& c = items[current];
            set_item_utf8(dlg, IDC_EDIT_TEXT, c.title);
            set_item_int(dlg, IDC_EDIT_NUM1, c.width);
            set_item_int(dlg, IDC_EDIT_NUM2, c.image);
            SendDlgItemMessageW(dlg, IDC_COMBO_KIND, CB_SETCURSEL, std::clamp(c.alignment, 0, 2), 0);
            CheckDlgButton(dlg, IDC_CHK_1, c.imageOnRight ? BST_CHECKED : BST_UNCHECKED);
        }
        loading = false;
    }

    void refresh_list(HWND dlg, int select_idx) {
        HWND lb = GetDlgItem(dlg, IDC_LIST);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            std::wstring row = std::to_wstring(i) + L": " + edk::os::to_wide(items[i].title) +
                L" (宽=" + std::to_wstring(items[i].width) + L")";
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        current = items.empty() ? -1 : std::clamp(select_idx, 0, static_cast<int>(items.size()) - 1);
        if (current >= 0) SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_current(dlg);
    }
};

INT_PTR CALLBACK lv_cols_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<LvColumnsState*>(GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<LvColumnsState*>(lp);
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        st->font = ui_font(-16, FW_NORMAL);
        st->title_font = ui_font(-22, FW_SEMIBOLD);
        st->sub_font = ui_font(-13, FW_NORMAL);
        size_dialog_client(dlg, 620, 388, st->owner, L"设置超级列表框报表列");
        HWND list = make_ctrl(dlg, st->font, L"LISTBOX", L"",
                              LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
                                  WS_VSCROLL | WS_TABSTOP,
                              0, 25, 89, 318, 234, IDC_LIST);
        make_ctrl(dlg, st->font, L"BUTTON", L"新增列", BS_OWNERDRAW | WS_TABSTOP, 0, 24, 336, 74, 32, IDC_BTN_ADD);
        make_ctrl(dlg, st->font, L"BUTTON", L"删除", BS_OWNERDRAW | WS_TABSTOP, 0, 106, 336, 74, 32, IDC_BTN_DEL);
        make_ctrl(dlg, st->font, L"BUTTON", L"上移", BS_OWNERDRAW | WS_TABSTOP, 0, 188, 336, 74, 32, IDC_BTN_UP);
        make_ctrl(dlg, st->font, L"BUTTON", L"下移", BS_OWNERDRAW | WS_TABSTOP, 0, 270, 336, 74, 32, IDC_BTN_DOWN);

        struct FieldRow {
            int id;
            LPCWSTR label;
            int y;
        };
        for (const FieldRow& row : {FieldRow{IDC_EDIT_TEXT, L"列标题", 88}, FieldRow{IDC_EDIT_NUM1, L"列宽度", 132},
                                    FieldRow{IDC_COMBO_KIND, L"对齐方式", 176},
                                    FieldRow{IDC_EDIT_NUM2, L"图片索引", 220}})
            make_ctrl(dlg, st->font, L"STATIC", row.label, SS_RIGHT, 0, 372, row.y + 6, 84, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 88, 140, 30, IDC_EDIT_TEXT);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 132, 140, 30, IDC_EDIT_NUM1);
        HWND cb = make_ctrl(dlg, st->font, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, 464, 176,
                            140, 160, IDC_COMBO_KIND);
        for (auto* label : {L"左对齐", L"右对齐", L"居中"}) SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 220, 140, 30, IDC_EDIT_NUM2);
        make_ctrl(dlg, st->font, L"BUTTON", L"图片居右显示", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 464, 262, 140, 22, IDC_CHK_1);
        make_ctrl(dlg, st->font, L"BUTTON", L"取消", BS_OWNERDRAW | WS_TABSTOP, 0, 412, 336, 86, 32, IDCANCEL);
        make_ctrl(dlg, st->font, L"BUTTON", L"确定", BS_OWNERDRAW | WS_TABSTOP, 0, 508, 336, 88, 32, IDOK);
        ui_round_window(list, 6);
        for (int id : {IDC_EDIT_TEXT, IDC_EDIT_NUM1, IDC_EDIT_NUM2, IDC_COMBO_KIND})
            ui_round_window(GetDlgItem(dlg, id), 4);
        SendMessageW(dlg, DM_SETDEFID, IDOK, 0);
        st->refresh_list(dlg, 0);
        return TRUE;
    }
    if (msg == WM_DESTROY) {
        if (st) {
            for (HFONT* f : {&st->font, &st->title_font, &st->sub_font})
                if (*f) {
                    DeleteObject(*f);
                    *f = nullptr;
                }
        }
        return FALSE;
    }
    if (msg == WM_ERASEBKGND) {
        RECT r{};
        GetClientRect(dlg, &r);
        FillRect(reinterpret_cast<HDC>(wp), &r, ui_white_brush());
        return TRUE;
    }
    if (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC) {
        SetTextColor(reinterpret_cast<HDC>(wp), kUiText);
        SetBkColor(reinterpret_cast<HDC>(wp), RGB(255, 255, 255));
        return reinterpret_cast<INT_PTR>(ui_white_brush());
    }
    if (msg == WM_MEASUREITEM) {
        auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if (mis && mis->CtlID == IDC_LIST) {
            mis->itemHeight = 30;
            return TRUE;
        }
        return FALSE;
    }
    if (msg == WM_DRAWITEM) {
        auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (!dis) return FALSE;
        if (dis->CtlID == IDC_LIST)
            ui_draw_list_row(dis);
        else
            ui_draw_flat_button(dis, st ? st->hot : nullptr);
        return TRUE;
    }
    if (msg == WM_MOUSEMOVE && st) {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        ui_track_hover(dlg, &st->hot, ui_button_at(dlg, pt));
        return FALSE;
    }
    if (msg == WM_PAINT && st) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(dlg, &ps);
        ui_draw_header(dc, dlg, L"设置超级列表框报表列", L"配置各列的标题、宽度、对齐方式与图标", st->title_font,
                       st->sub_font);
        ui_frame_child(dc, dlg, GetDlgItem(dlg, IDC_LIST), 6, 1, kUiBorder);
        for (int id : {IDC_EDIT_TEXT, IDC_EDIT_NUM1, IDC_EDIT_NUM2, IDC_COMBO_KIND})
            ui_frame_child(dc, dlg, GetDlgItem(dlg, id), 4, 1, kUiBorder);
        EndPaint(dlg, &ps);
        return TRUE;
    }
    if (msg != WM_COMMAND || !st) return FALSE;
    const int id = LOWORD(wp), code = HIWORD(wp);
    if (id == IDC_LIST && code == LBN_SELCHANGE) {
        st->save_current(dlg);
        st->current = static_cast<int>(SendDlgItemMessageW(dlg, IDC_LIST, LB_GETCURSEL, 0, 0));
        st->load_current(dlg);
        return TRUE;
    }
    switch (id) {
    case IDC_BTN_ADD: {
        st->save_current(dlg);
        list_view::Column c{0, -1, 0, 100, edk::os::from_wide(L"新列")};
        int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
        st->items.insert(st->items.begin() + pos, std::move(c));
        st->refresh_list(dlg, pos);
        return TRUE;
    }
    case IDC_BTN_DEL:
        if (st->current >= 0 && st->current < static_cast<int>(st->items.size())) {
            int pos = st->current;
            st->items.erase(st->items.begin() + pos);
            st->refresh_list(dlg, pos);
        }
        return TRUE;
    case IDC_BTN_UP:
        st->save_current(dlg);
        if (st->current > 0) {
            std::swap(st->items[st->current], st->items[st->current - 1]);
            st->refresh_list(dlg, st->current - 1);
        }
        return TRUE;
    case IDC_BTN_DOWN:
        st->save_current(dlg);
        if (st->current >= 0 && st->current + 1 < static_cast<int>(st->items.size())) {
            std::swap(st->items[st->current], st->items[st->current + 1]);
            st->refresh_list(dlg, st->current + 1);
        }
        return TRUE;
    case IDOK: st->save_current(dlg); EndDialog(dlg, IDOK); return TRUE;
    case IDCANCEL: EndDialog(dlg, IDCANCEL); return TRUE;
    }
    return FALSE;
}

struct LvItemsState {
    HWND owner{};
    HFONT font{};
    HFONT title_font{};
    HFONT sub_font{};
    HWND hot{};
    std::vector<list_view::Item> items;
    int current = -1;
    bool loading = false;

    void save_current(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(items.size())) return;
        auto& it = items[current];
        it.title = get_item_utf8(dlg, IDC_EDIT_TEXT);
        it.tip = get_item_utf8(dlg, IDC_EDIT_TIP);
        it.subItem = static_cast<uint8_t>(std::clamp(get_item_int(dlg, IDC_EDIT_NUM1, 0), 0, 255));
        it.image = get_item_int(dlg, IDC_EDIT_NUM2, -1);
        it.stateImage = get_item_int(dlg, IDC_EDIT_NUM3, -1);
        it.data = get_item_int(dlg, IDC_EDIT_NUM4, 0);
    }

    void load_current(HWND dlg) {
        loading = true;
        bool has = (current >= 0 && current < static_cast<int>(items.size()));
        for (int id : {IDC_EDIT_TEXT, IDC_EDIT_TIP, IDC_EDIT_NUM1, IDC_EDIT_NUM2, IDC_EDIT_NUM3, IDC_EDIT_NUM4})
            EnableWindow(GetDlgItem(dlg, id), has);
        EnableWindow(GetDlgItem(dlg, IDC_BTN_DEL), has);
        EnableWindow(GetDlgItem(dlg, IDC_BTN_UP), current > 0);
        EnableWindow(GetDlgItem(dlg, IDC_BTN_DOWN), current >= 0 && current + 1 < static_cast<int>(items.size()));
        if (has) {
            const auto& it = items[current];
            set_item_utf8(dlg, IDC_EDIT_TEXT, it.title);
            set_item_utf8(dlg, IDC_EDIT_TIP, it.tip);
            set_item_int(dlg, IDC_EDIT_NUM1, it.subItem);
            set_item_int(dlg, IDC_EDIT_NUM2, it.image);
            set_item_int(dlg, IDC_EDIT_NUM3, it.stateImage);
            set_item_int(dlg, IDC_EDIT_NUM4, it.data);
        }
        loading = false;
    }

    void refresh_list(HWND dlg, int select_idx) {
        HWND lb = GetDlgItem(dlg, IDC_LIST);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            std::wstring prefix = items[i].subItem == 0 ? L"[主项] " : (L"  [列" + std::to_wstring(items[i].subItem) + L"] ");
            std::wstring row = prefix + edk::os::to_wide(items[i].title);
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        current = items.empty() ? -1 : std::clamp(select_idx, 0, static_cast<int>(items.size()) - 1);
        if (current >= 0) SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_current(dlg);
    }
};

INT_PTR CALLBACK lv_items_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<LvItemsState*>(GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<LvItemsState*>(lp);
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        st->font = ui_font(-16, FW_NORMAL);
        st->title_font = ui_font(-22, FW_SEMIBOLD);
        st->sub_font = ui_font(-13, FW_NORMAL);
        size_dialog_client(dlg, 660, 428, st->owner, L"设置超级列表框表项");
        HWND list = make_ctrl(dlg, st->font, L"LISTBOX", L"",
                              LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
                                  WS_VSCROLL | WS_TABSTOP,
                              0, 25, 89, 318, 234, IDC_LIST);
        make_ctrl(dlg, st->font, L"BUTTON", L"新增行", BS_OWNERDRAW | WS_TABSTOP, 0, 24, 336, 150, 32, IDC_BTN_ADD);
        make_ctrl(dlg, st->font, L"BUTTON", L"新增子列项", BS_OWNERDRAW | WS_TABSTOP, 0, 182, 336, 162, 32, IDC_BTN_ADD2);
        make_ctrl(dlg, st->font, L"BUTTON", L"删除", BS_OWNERDRAW | WS_TABSTOP, 0, 24, 376, 94, 32, IDC_BTN_DEL);
        make_ctrl(dlg, st->font, L"BUTTON", L"上移", BS_OWNERDRAW | WS_TABSTOP, 0, 126, 376, 94, 32, IDC_BTN_UP);
        make_ctrl(dlg, st->font, L"BUTTON", L"下移", BS_OWNERDRAW | WS_TABSTOP, 0, 228, 376, 116, 32, IDC_BTN_DOWN);

        struct FieldRow {
            int id;
            LPCWSTR label;
            int y;
        };
        for (const FieldRow& row :
             {FieldRow{IDC_EDIT_TEXT, L"标题文本", 88}, FieldRow{IDC_EDIT_TIP, L"提示文本", 132},
              FieldRow{IDC_EDIT_NUM1, L"列索引", 176}, FieldRow{IDC_EDIT_NUM2, L"图片索引", 220},
              FieldRow{IDC_EDIT_NUM3, L"状态图片", 264}, FieldRow{IDC_EDIT_NUM4, L"表项数值", 308}})
            make_ctrl(dlg, st->font, L"STATIC", row.label, SS_RIGHT, 0, 372, row.y + 6, 84, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 88, 180, 30, IDC_EDIT_TEXT);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 132, 180, 30, IDC_EDIT_TIP);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 176, 100, 30, IDC_EDIT_NUM1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 220, 100, 30, IDC_EDIT_NUM2);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 264, 100, 30, IDC_EDIT_NUM3);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 0, 464, 308, 100, 30, IDC_EDIT_NUM4);

        make_ctrl(dlg, st->font, L"BUTTON", L"取消", BS_OWNERDRAW | WS_TABSTOP, 0, 472, 376, 86, 32, IDCANCEL);
        make_ctrl(dlg, st->font, L"BUTTON", L"确定", BS_OWNERDRAW | WS_TABSTOP, 0, 564, 376, 80, 32, IDOK);
        ui_round_window(list, 6);
        for (int id : {IDC_EDIT_TEXT, IDC_EDIT_TIP, IDC_EDIT_NUM1, IDC_EDIT_NUM2, IDC_EDIT_NUM3, IDC_EDIT_NUM4})
            ui_round_window(GetDlgItem(dlg, id), 4);
        SendMessageW(dlg, DM_SETDEFID, IDOK, 0);
        st->refresh_list(dlg, 0);
        return TRUE;
    }
    if (msg == WM_DESTROY) {
        if (st) {
            for (HFONT* f : {&st->font, &st->title_font, &st->sub_font})
                if (*f) {
                    DeleteObject(*f);
                    *f = nullptr;
                }
        }
        return FALSE;
    }
    if (msg == WM_ERASEBKGND) {
        RECT r{};
        GetClientRect(dlg, &r);
        FillRect(reinterpret_cast<HDC>(wp), &r, ui_white_brush());
        return TRUE;
    }
    if (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC) {
        SetTextColor(reinterpret_cast<HDC>(wp), kUiText);
        SetBkColor(reinterpret_cast<HDC>(wp), RGB(255, 255, 255));
        return reinterpret_cast<INT_PTR>(ui_white_brush());
    }
    if (msg == WM_MEASUREITEM) {
        auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if (mis && mis->CtlID == IDC_LIST) {
            mis->itemHeight = 30;
            return TRUE;
        }
        return FALSE;
    }
    if (msg == WM_DRAWITEM) {
        auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (!dis) return FALSE;
        if (dis->CtlID == IDC_LIST)
            ui_draw_list_row(dis);
        else
            ui_draw_flat_button(dis, st ? st->hot : nullptr);
        return TRUE;
    }
    if (msg == WM_MOUSEMOVE && st) {
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        ui_track_hover(dlg, &st->hot, ui_button_at(dlg, pt));
        return FALSE;
    }
    if (msg == WM_PAINT && st) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(dlg, &ps);
        ui_draw_header(dc, dlg, L"设置超级列表框表项", L"维护数据行与子列项，可设置图标、状态图与数值", st->title_font,
                       st->sub_font);
        ui_frame_child(dc, dlg, GetDlgItem(dlg, IDC_LIST), 6, 1, kUiBorder);
        for (int id : {IDC_EDIT_TEXT, IDC_EDIT_TIP, IDC_EDIT_NUM1, IDC_EDIT_NUM2, IDC_EDIT_NUM3, IDC_EDIT_NUM4})
            ui_frame_child(dc, dlg, GetDlgItem(dlg, id), 4, 1, kUiBorder);
        EndPaint(dlg, &ps);
        return TRUE;
    }
    if (msg != WM_COMMAND || !st) return FALSE;
    const int id = LOWORD(wp), code = HIWORD(wp);
    if (id == IDC_LIST && code == LBN_SELCHANGE) {
        st->save_current(dlg);
        st->current = static_cast<int>(SendDlgItemMessageW(dlg, IDC_LIST, LB_GETCURSEL, 0, 0));
        st->load_current(dlg);
        return TRUE;
    }
    switch (id) {
    case IDC_BTN_ADD: {
        st->save_current(dlg);
        list_view::Item it{0, -1, -1, 0, 0, edk::os::from_wide(L"新表项"), ""};
        int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
        st->items.insert(st->items.begin() + pos, std::move(it));
        st->refresh_list(dlg, pos);
        return TRUE;
    }
    case IDC_BTN_ADD2: {
        st->save_current(dlg);
        uint8_t next_col = (st->current >= 0) ? static_cast<uint8_t>(std::min(255, st->items[st->current].subItem + 1)) : 1;
        list_view::Item it{next_col, -1, -1, 0, 0, edk::os::from_wide(L"子项"), ""};
        int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
        st->items.insert(st->items.begin() + pos, std::move(it));
        st->refresh_list(dlg, pos);
        return TRUE;
    }
    case IDC_BTN_DEL:
        if (st->current >= 0 && st->current < static_cast<int>(st->items.size())) {
            int pos = st->current;
            st->items.erase(st->items.begin() + pos);
            st->refresh_list(dlg, pos);
        }
        return TRUE;
    case IDC_BTN_UP:
        st->save_current(dlg);
        if (st->current > 0) {
            std::swap(st->items[st->current], st->items[st->current - 1]);
            st->refresh_list(dlg, st->current - 1);
        }
        return TRUE;
    case IDC_BTN_DOWN:
        st->save_current(dlg);
        if (st->current >= 0 && st->current + 1 < static_cast<int>(st->items.size())) {
            std::swap(st->items[st->current], st->items[st->current + 1]);
            st->refresh_list(dlg, st->current + 1);
        }
        return TRUE;
    case IDOK: st->save_current(dlg); EndDialog(dlg, IDOK); return TRUE;
    case IDCANCEL: EndDialog(dlg, IDCANCEL); return TRUE;
    }
    return FALSE;
}

} // namespace

} // namespace iext::units::detail

namespace iext::list_view {

abi::bool_t EDK_WINAPI customize_dialog(abi::hunit_t unit, int property, abi::bool_t* modified, void*) {
    if (!modified) return FALSE;
    *modified = FALSE;
    auto state = window_state(window_of(unit));
    if (!state) return FALSE;
    HWND owner = iext::units::detail::resolve_dialog_owner(state->window);
    try {
        const auto prop = static_cast<Property>(property);
        if (prop == Property::Columns) {
            iext::units::detail::LvColumnsState st{};
            st.owner = owner;
            st.items = read_columns(state->props.columns);
            if (iext::units::detail::run_modal_dialog(owner, 620, 388, iext::units::detail::lv_cols_dlg_proc, reinterpret_cast<LPARAM>(&st))) {
                edk::bytes buf;
                edk::archive_writer out(buf);
                for (const auto& c : st.items) {
                    out << c.imageOnRight << c.image << c.alignment << c.width;
                    out.write_raw({reinterpret_cast<const abi::byte_t*>(c.title.c_str()), c.title.size() + 1});
                }
                state->props.columns = std::move(buf);
                state->fill_columns();
                state->fill_items();
                *modified = TRUE;
            }
            return TRUE;
        }
        if (prop == Property::Items) {
            iext::units::detail::LvItemsState st{};
            st.owner = owner;
            st.items = read_items(state->props.items);
            if (iext::units::detail::run_modal_dialog(owner, 660, 428, iext::units::detail::lv_items_dlg_proc, reinterpret_cast<LPARAM>(&st))) {
                edk::bytes buf;
                edk::archive_writer out(buf);
                for (const auto& it : st.items) {
                    out << it.subItem << it.image << it.stateImage << it.indent << it.data;
                    out.write_raw({reinterpret_cast<const abi::byte_t*>(it.title.c_str()), it.title.size() + 1});
                    out.write_raw({reinterpret_cast<const abi::byte_t*>(it.tip.c_str()), it.tip.size() + 1});
                }
                state->props.items = std::move(buf);
                state->fill_items();
                *modified = TRUE;
            }
            return TRUE;
        }
    } catch (const std::exception&) {
        return FALSE;
    }
    return FALSE;
}

} // namespace iext::list_view
