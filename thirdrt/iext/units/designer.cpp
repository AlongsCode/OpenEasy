#include "bars.hpp"
#include "tree.hpp"
#include "../list_view/window.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace iext::units {
namespace detail {

enum CtrlId : int {
    IDC_LIST = 1001,
    IDC_BTN_ADD = 1002,
    IDC_BTN_ADD2 = 1003,
    IDC_BTN_DEL = 1004,
    IDC_BTN_UP = 1005,
    IDC_BTN_DOWN = 1006,
    IDC_EDIT_TEXT = 1010,
    IDC_EDIT_TIP = 1011,
    IDC_EDIT_NUM1 = 1012,
    IDC_EDIT_NUM2 = 1013,
    IDC_EDIT_NUM3 = 1014,
    IDC_EDIT_NUM4 = 1015,
    IDC_COMBO_KIND = 1020,
    IDC_PIC = 1040,
    IDC_CHK_1 = 1030,
    IDC_CHK_2 = 1031,
    IDC_CHK_3 = 1032,
    IDC_CHK_4 = 1033,
    IDC_CHK_5 = 1034,
};

HWND resolve_dialog_owner(HWND unit_hwnd) {
    if (auto main_h = reinterpret_cast<HWND>(edk::host::notify(abi::NotifySys::NesGetMainHwnd))) {
        if (IsWindow(main_h) && IsWindowVisible(main_h)) return main_h;
    }
    if (unit_hwnd && IsWindow(unit_hwnd)) {
        HWND root = GetAncestor(unit_hwnd, GA_ROOT);
        if (root && IsWindow(root)) {
            RECT rc{};
            if (GetWindowRect(root, &rc) && rc.left > -10000 && rc.top > -10000) return root;
        }
    }
    return nullptr;
}

void center_dialog(HWND dlg, HWND owner) {
    RECT dr{};
    GetWindowRect(dlg, &dr);
    int dw = dr.right - dr.left;
    int dh = dr.bottom - dr.top;
    RECT pr{};
    if (owner && IsWindow(owner) && IsWindowVisible(owner) && GetWindowRect(owner, &pr) &&
        pr.left > -10000 && pr.top > -10000) {
        int x = pr.left + ((pr.right - pr.left) - dw) / 2;
        int y = pr.top + ((pr.bottom - pr.top) - dh) / 2;
        SetWindowPos(dlg, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        SetWindowPos(dlg, nullptr, (sw - dw) / 2, (sh - dh) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

HFONT create_ui_font() {
    LOGFONTW lf{};
    lf.lfHeight = -14;
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
    return CreateFontIndirectW(&lf);
}

HWND make_ctrl(HWND parent, HFONT font, LPCWSTR cls, LPCWSTR text, DWORD style, DWORD ex_style,
               int x, int y, int w, int h, int id) {
    HWND ctrl = CreateWindowExW(ex_style, cls, text, style | WS_CHILD | WS_VISIBLE,
                                x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                GetModuleHandleW(nullptr), nullptr);
    if (ctrl && font) SendMessageW(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    return ctrl;
}

std::string get_item_utf8(HWND dlg, int id) {
    HWND h = GetDlgItem(dlg, id);
    if (!h) return {};
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return {};
    std::wstring w(static_cast<size_t>(len) + 1, L'\0');
    int got = GetWindowTextW(h, w.data(), len + 1);
    w.resize(static_cast<size_t>(std::max(0, got)));
    return edk::os::from_wide(w);
}

int get_item_int(HWND dlg, int id, int fallback = 0) {
    std::string s = get_item_utf8(dlg, id);
    if (s.empty()) return fallback;
    char* end = nullptr;
    long v = std::strtol(s.c_str(), &end, 10);
    return (end && end != s.c_str()) ? static_cast<int>(v) : fallback;
}

void set_item_utf8(HWND dlg, int id, const std::string& utf8) {
    SetDlgItemTextW(dlg, id, edk::os::to_wide(utf8).c_str());
}

void set_item_int(HWND dlg, int id, int v) {
    SetDlgItemTextW(dlg, id, std::to_wstring(v).c_str());
}

bool run_modal_dialog(HWND owner, int width_px, int height_px, DLGPROC proc, LPARAM param) {
    // Convert pixel size approximately to dialog units (with 9pt font: 1px ~ 0.67 dlu X, 0.625 dlu Y)
    // We resize explicitly in WM_INITDIALOG to exact pixels anyway.
    alignas(4) struct {
        DLGTEMPLATE tmpl;
        WORD menu;
        WORD wndClass;
        WORD title;
    } mem{};
    mem.tmpl.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    mem.tmpl.cx = static_cast<short>(width_px / 2);
    mem.tmpl.cy = static_cast<short>(height_px / 2);
    HMODULE mod = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&run_modal_dialog), &mod);
    return DialogBoxIndirectParamW(mod, &mem.tmpl, owner, proc, param) == IDOK;
}

void size_dialog_client(HWND dlg, int client_w, int client_h, HWND owner, LPCWSTR title) {
    SetWindowTextW(dlg, title);
    RECT rc{0, 0, client_w, client_h};
    AdjustWindowRectEx(&rc, static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                       static_cast<DWORD>(GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
    SetWindowPos(dlg, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
    center_dialog(dlg, owner);
}

// ============================================================================
// 1. 工具条按钮编辑器 (ToolBar::Buttons)
// ============================================================================
struct ToolbarDialogState {
    HWND owner{};
    HFONT font{};
    std::vector<Button> items;
    HIMAGELIST images{};  // [local-patch] 图片组，用于图片索引预览
    int current = -1;
    bool loading = false;

    static int style_to_type(BYTE s) {
        for (int t = 4; t > 0; --t)
            if ((s & button_styles[t]) == button_styles[t]) return t;
        return 0;
    }

    void save_current(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(items.size())) return;
        auto& b = items[current];
        int type = static_cast<int>(SendDlgItemMessageW(dlg, IDC_COMBO_KIND, CB_GETCURSEL, 0, 0));
        if (type < 0 || type > 4) type = 0;
        b.style = button_styles[type];
        if (type == 4) {
            b.image = -1;
            b.text.clear();
            b.tip.clear();
            b.state = TBSTATE_ENABLED;
        } else {
            b.text = get_item_utf8(dlg, IDC_EDIT_TEXT);
            b.tip = get_item_utf8(dlg, IDC_EDIT_TIP);
            b.image = get_item_int(dlg, IDC_EDIT_NUM1, -1);
            BYTE st = TBSTATE_ENABLED;
            if (IsDlgButtonChecked(dlg, IDC_CHK_1) == BST_CHECKED) st |= TBSTATE_CHECKED;
            if (IsDlgButtonChecked(dlg, IDC_CHK_2) == BST_CHECKED) st |= TBSTATE_PRESSED;
            if (IsDlgButtonChecked(dlg, IDC_CHK_3) == BST_CHECKED) st &= ~TBSTATE_ENABLED;
            if (IsDlgButtonChecked(dlg, IDC_CHK_4) == BST_CHECKED) st |= TBSTATE_HIDDEN;
            if (IsDlgButtonChecked(dlg, IDC_CHK_5) == BST_CHECKED) st |= TBSTATE_INDETERMINATE;
            b.state = st;
        }
    }

    void load_current(HWND dlg) {
        loading = true;
        bool has = (current >= 0 && current < static_cast<int>(items.size()));
        int ids[] = {IDC_EDIT_TEXT, IDC_EDIT_TIP, IDC_EDIT_NUM1, IDC_COMBO_KIND,
                     IDC_CHK_1, IDC_CHK_2, IDC_CHK_3, IDC_CHK_4, IDC_CHK_5};
        for (int id : ids) EnableWindow(GetDlgItem(dlg, id), has);
        if (has) {
            const auto& b = items[current];
            int type = style_to_type(b.style);
            SendDlgItemMessageW(dlg, IDC_COMBO_KIND, CB_SETCURSEL, type, 0);
            set_item_utf8(dlg, IDC_EDIT_TEXT, b.text);
            set_item_utf8(dlg, IDC_EDIT_TIP, b.tip);
            set_item_int(dlg, IDC_EDIT_NUM1, b.image);
            CheckDlgButton(dlg, IDC_CHK_1, (b.state & TBSTATE_CHECKED) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_CHK_2, (b.state & TBSTATE_PRESSED) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_CHK_3, !(b.state & TBSTATE_ENABLED) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_CHK_4, (b.state & TBSTATE_HIDDEN) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_CHK_5, (b.state & TBSTATE_INDETERMINATE) ? BST_CHECKED : BST_UNCHECKED);
        } else {
            set_item_utf8(dlg, IDC_EDIT_TEXT, "");
            set_item_utf8(dlg, IDC_EDIT_TIP, "");
            set_item_utf8(dlg, IDC_EDIT_NUM1, "");
        }
        InvalidateRect(GetDlgItem(dlg, IDC_PIC), nullptr, TRUE);  // [local-patch] 刷新图片预览
        loading = false;
    }

    std::wstring format_row(int i) const {
        static constexpr const wchar_t* kTypeNames[] = {L"普通", L"多选", L"单选", L"下拉", L"分隔条"};
        const int t = style_to_type(items[i].style);
        std::wstring row = std::to_wstring(i) + L": ";
        if (t == 4) row += L"──── 分隔条 ────";
        else row += (items[i].text.empty() ? L"(无标题)" : edk::os::to_wide(items[i].text)) + L" [" + kTypeNames[t] + L"]";
        return row;
    }

    void update_row_label(HWND dlg, int idx) {
        if (idx < 0 || idx >= static_cast<int>(items.size())) return;
        HWND lb = GetDlgItem(dlg, IDC_LIST);
        if (!lb) return;
        const int count = static_cast<int>(SendMessageW(lb, LB_GETCOUNT, 0, 0));
        if (idx >= count) return;
        const int top = static_cast<int>(SendMessageW(lb, LB_GETTOPINDEX, 0, 0));
        SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        SendMessageW(lb, LB_DELETESTRING, static_cast<WPARAM>(idx), 0);
        std::wstring row = format_row(idx);
        SendMessageW(lb, LB_INSERTSTRING, static_cast<WPARAM>(idx), reinterpret_cast<LPARAM>(row.c_str()));
        SendMessageW(lb, LB_SETCURSEL, static_cast<WPARAM>(idx), 0);
        if (top >= 0) SendMessageW(lb, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
        SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(lb, nullptr, FALSE);
    }

    void refresh_list(HWND dlg, int select_idx) {
        HWND lb = GetDlgItem(dlg, IDC_LIST);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            std::wstring row = format_row(i);
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        if (items.empty()) current = -1;
        else current = std::clamp(select_idx, 0, static_cast<int>(items.size()) - 1);
        if (current >= 0) SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_current(dlg);
    }
};

INT_PTR CALLBACK toolbar_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<ToolbarDialogState*>(GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<ToolbarDialogState*>(lp);
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        st->font = create_ui_font();
        size_dialog_client(dlg, 560, 380, st->owner, L"设置工具条按钮");
        make_ctrl(dlg, st->font, L"STATIC", L"按钮列表:", 0, 0, 14, 12, 180, 20, -1);
        make_ctrl(dlg, st->font, L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP,
                  WS_EX_CLIENTEDGE, 14, 34, 210, 252, IDC_LIST);
        make_ctrl(dlg, st->font, L"BUTTON", L"新增按钮", BS_PUSHBUTTON | WS_TABSTOP, 0, 14, 294, 98, 28, IDC_BTN_ADD);
        make_ctrl(dlg, st->font, L"BUTTON", L"新增分隔条", BS_PUSHBUTTON | WS_TABSTOP, 0, 122, 294, 102, 28, IDC_BTN_ADD2);
        make_ctrl(dlg, st->font, L"BUTTON", L"删除", BS_PUSHBUTTON | WS_TABSTOP, 0, 14, 330, 64, 28, IDC_BTN_DEL);
        make_ctrl(dlg, st->font, L"BUTTON", L"上移", BS_PUSHBUTTON | WS_TABSTOP, 0, 86, 330, 64, 28, IDC_BTN_UP);
        make_ctrl(dlg, st->font, L"BUTTON", L"下移", BS_PUSHBUTTON | WS_TABSTOP, 0, 158, 330, 66, 28, IDC_BTN_DOWN);

        int rx = 240;
        make_ctrl(dlg, st->font, L"STATIC", L"按钮标题:", 0, 0, rx, 36, 76, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 80, 34, 224, 24, IDC_EDIT_TEXT);
        make_ctrl(dlg, st->font, L"STATIC", L"动态提示:", 0, 0, rx, 70, 76, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 80, 68, 224, 24, IDC_EDIT_TIP);
        make_ctrl(dlg, st->font, L"STATIC", L"图片索引:", 0, 0, rx, 104, 76, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 80, 102, 70, 24, IDC_EDIT_NUM1);
        // [local-patch] 图片索引实时预览（自绘，从图片组取对应图片）
        make_ctrl(dlg, st->font, L"STATIC", L"", SS_OWNERDRAW, 0, rx + 156, 92, 46, 40, IDC_PIC);
        make_ctrl(dlg, st->font, L"STATIC", L"(-1 无图片)", 0, 0, rx + 208, 104, 96, 20, -1);
        make_ctrl(dlg, st->font, L"STATIC", L"按钮类型:", 0, 0, rx, 138, 76, 20, -1);
        HWND cb = make_ctrl(dlg, st->font, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, rx + 80, 136, 224, 160, IDC_COMBO_KIND);
        for (auto* label : {L"普通按钮", L"多选按钮", L"单选按钮", L"下拉按钮", L"分隔条"})
            SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));

        make_ctrl(dlg, st->font, L"STATIC", L"初始状态:", 0, 0, rx, 174, 76, 20, -1);
        make_ctrl(dlg, st->font, L"BUTTON", L"选中", BS_AUTOCHECKBOX | WS_TABSTOP, 0, rx + 80, 172, 70, 22, IDC_CHK_1);
        make_ctrl(dlg, st->font, L"BUTTON", L"按下", BS_AUTOCHECKBOX | WS_TABSTOP, 0, rx + 158, 172, 70, 22, IDC_CHK_2);
        make_ctrl(dlg, st->font, L"BUTTON", L"禁止", BS_AUTOCHECKBOX | WS_TABSTOP, 0, rx + 236, 172, 70, 22, IDC_CHK_3);
        make_ctrl(dlg, st->font, L"BUTTON", L"隐藏", BS_AUTOCHECKBOX | WS_TABSTOP, 0, rx + 80, 200, 70, 22, IDC_CHK_4);
        make_ctrl(dlg, st->font, L"BUTTON", L"变灰", BS_AUTOCHECKBOX | WS_TABSTOP, 0, rx + 158, 200, 70, 22, IDC_CHK_5);

        make_ctrl(dlg, st->font, L"BUTTON", L"确定", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 360, 330, 88, 28, IDOK);
        make_ctrl(dlg, st->font, L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0, 456, 330, 88, 28, IDCANCEL);
        st->refresh_list(dlg, 0);
        return TRUE;
    }
    if (msg == WM_DESTROY && st && st->font) {
        DeleteObject(st->font);
        st->font = nullptr;
        return FALSE;
    }
    if (msg == WM_DRAWITEM && st) {  // [local-patch] 图片索引预览绘制
        auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (dis && dis->CtlID == IDC_PIC) {
            FillRect(dis->hDC, &dis->rcItem, reinterpret_cast<HBRUSH>(GetSysColorBrush(COLOR_WINDOW)));
            FrameRect(dis->hDC, &dis->rcItem, reinterpret_cast<HBRUSH>(GetSysColorBrush(COLOR_3DDKSHADOW)));
            const int idx = get_item_int(dlg, IDC_EDIT_NUM1, -1);
            if (st->images && idx >= 0 && idx < ImageList_GetImageCount(st->images)) {
                IMAGEINFO ii{};
                if (ImageList_GetImageInfo(st->images, idx, &ii)) {
                    HICON icon = ImageList_GetIcon(st->images, idx, ILD_NORMAL);
                    if (icon) {
                        const int cx = ii.rcImage.right - ii.rcImage.left;
                        const int cy = ii.rcImage.bottom - ii.rcImage.top;
                        const int px = dis->rcItem.left + ((dis->rcItem.right - dis->rcItem.left) - cx) / 2;
                        const int py = dis->rcItem.top + ((dis->rcItem.bottom - dis->rcItem.top) - cy) / 2;
                        DrawIconEx(dis->hDC, px, py, icon, 0, 0, 0, nullptr, DI_NORMAL);
                        DestroyIcon(icon);
                    }
                }
            } else {
                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, GetSysColor(COLOR_GRAYTEXT));
                DrawTextW(dis->hDC, L"无图片", -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            return TRUE;
        }
        return FALSE;
    }
    if (msg != WM_COMMAND || !st) return FALSE;
    const int id = LOWORD(wp), code = HIWORD(wp);
    if (id == IDC_LIST && code == LBN_SELCHANGE) {
        st->save_current(dlg);
        int next = static_cast<int>(SendDlgItemMessageW(dlg, IDC_LIST, LB_GETCURSEL, 0, 0));
        st->current = next;
        st->load_current(dlg);
        return TRUE;
    }
    if (id == IDC_EDIT_NUM1 && code == EN_CHANGE && !st->loading) {  // [local-patch] 输入索引即时刷新预览
        InvalidateRect(GetDlgItem(dlg, IDC_PIC), nullptr, TRUE);
        return TRUE;
    }
    if (id == IDC_EDIT_TEXT && code == EN_CHANGE && !st->loading && st->current >= 0) {
        st->save_current(dlg);
        st->update_row_label(dlg, st->current);
        return TRUE;
    }
    if (id == IDC_COMBO_KIND && code == CBN_SELCHANGE && !st->loading && st->current >= 0) {
        st->save_current(dlg);
        int cur = st->current;
        st->refresh_list(dlg, cur);
        return TRUE;
    }
    switch (id) {
    case IDC_BTN_ADD: {
        st->save_current(dlg);
        Button b{-1, TBSTATE_ENABLED, BTNS_BUTTON, edk::os::from_wide(L"新按钮"), ""};
        int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
        st->items.insert(st->items.begin() + pos, std::move(b));
        st->refresh_list(dlg, pos);
        return TRUE;
    }
    case IDC_BTN_ADD2: {
        st->save_current(dlg);
        Button b{-1, TBSTATE_ENABLED, BTNS_SEP, "", ""};
        int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
        st->items.insert(st->items.begin() + pos, std::move(b));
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
    case IDOK:
        st->save_current(dlg);
        EndDialog(dlg, IDOK);
        return TRUE;
    case IDCANCEL:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

// ============================================================================
// 2. 状态条项目编辑器 (StatusBar::Parts)
// ============================================================================
struct StatusDialogState {
    HWND owner{};
    HFONT font{};
    std::vector<Part> items;
    int current = -1;
    bool loading = false;

    static int style_to_index(int s) {
        for (int i = 0; i < 3; ++i)
            if (part_styles[i] == s) return i;
        return 0;
    }

    void save_current(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(items.size())) return;
        auto& p = items[current];
        p.text = get_item_utf8(dlg, IDC_EDIT_TEXT);
        p.tip = get_item_utf8(dlg, IDC_EDIT_TIP);
        p.width = get_item_int(dlg, IDC_EDIT_NUM1, 100);
        p.image = get_item_int(dlg, IDC_EDIT_NUM2, -1);
        int kind = static_cast<int>(SendDlgItemMessageW(dlg, IDC_COMBO_KIND, CB_GETCURSEL, 0, 0));
        p.style = part_styles[std::clamp(kind, 0, 2)];
    }

    void load_current(HWND dlg) {
        loading = true;
        bool has = (current >= 0 && current < static_cast<int>(items.size()));
        for (int id : {IDC_EDIT_TEXT, IDC_EDIT_TIP, IDC_EDIT_NUM1, IDC_EDIT_NUM2, IDC_COMBO_KIND})
            EnableWindow(GetDlgItem(dlg, id), has);
        if (has) {
            const auto& p = items[current];
            set_item_utf8(dlg, IDC_EDIT_TEXT, p.text);
            set_item_utf8(dlg, IDC_EDIT_TIP, p.tip);
            set_item_int(dlg, IDC_EDIT_NUM1, p.width);
            set_item_int(dlg, IDC_EDIT_NUM2, p.image);
            SendDlgItemMessageW(dlg, IDC_COMBO_KIND, CB_SETCURSEL, style_to_index(p.style), 0);
        }
        loading = false;
    }

    void refresh_list(HWND dlg, int select_idx) {
        HWND lb = GetDlgItem(dlg, IDC_LIST);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            std::wstring row = std::to_wstring(i) + L": " +
                (items[i].text.empty() ? L"(空)" : edk::os::to_wide(items[i].text)) +
                L" (宽=" + (items[i].width < 0 ? L"自动" : std::to_wstring(items[i].width)) + L")";
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        current = items.empty() ? -1 : std::clamp(select_idx, 0, static_cast<int>(items.size()) - 1);
        if (current >= 0) SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_current(dlg);
    }
};

INT_PTR CALLBACK status_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<StatusDialogState*>(GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<StatusDialogState*>(lp);
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        st->font = create_ui_font();
        size_dialog_client(dlg, 540, 340, st->owner, L"设置状态条栏目");
        make_ctrl(dlg, st->font, L"STATIC", L"栏目列表:", 0, 0, 14, 12, 180, 20, -1);
        make_ctrl(dlg, st->font, L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP,
                  WS_EX_CLIENTEDGE, 14, 34, 200, 214, IDC_LIST);
        make_ctrl(dlg, st->font, L"BUTTON", L"新增栏目", BS_PUSHBUTTON | WS_TABSTOP, 0, 14, 256, 96, 28, IDC_BTN_ADD);
        make_ctrl(dlg, st->font, L"BUTTON", L"删除", BS_PUSHBUTTON | WS_TABSTOP, 0, 118, 256, 96, 28, IDC_BTN_DEL);
        make_ctrl(dlg, st->font, L"BUTTON", L"上移", BS_PUSHBUTTON | WS_TABSTOP, 0, 14, 292, 96, 28, IDC_BTN_UP);
        make_ctrl(dlg, st->font, L"BUTTON", L"下移", BS_PUSHBUTTON | WS_TABSTOP, 0, 118, 292, 96, 28, IDC_BTN_DOWN);

        int rx = 230;
        make_ctrl(dlg, st->font, L"STATIC", L"栏目文本:", 0, 0, rx, 36, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 34, 218, 24, IDC_EDIT_TEXT);
        make_ctrl(dlg, st->font, L"STATIC", L"动态提示:", 0, 0, rx, 70, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 68, 218, 24, IDC_EDIT_TIP);
        make_ctrl(dlg, st->font, L"STATIC", L"栏目宽度:", 0, 0, rx, 104, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 102, 100, 24, IDC_EDIT_NUM1);
        make_ctrl(dlg, st->font, L"STATIC", L"(-1 填充余宽)", 0, 0, rx + 184, 104, 112, 20, -1);
        make_ctrl(dlg, st->font, L"STATIC", L"图片索引:", 0, 0, rx, 138, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 136, 100, 24, IDC_EDIT_NUM2);
        make_ctrl(dlg, st->font, L"STATIC", L"边框样式:", 0, 0, rx, 172, 74, 20, -1);
        HWND cb = make_ctrl(dlg, st->font, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, rx + 78, 170, 218, 120, IDC_COMBO_KIND);
        for (auto* label : {L"凹入边框", L"无边框", L"凸出边框"})
            SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));

        make_ctrl(dlg, st->font, L"BUTTON", L"确定", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 344, 292, 88, 28, IDOK);
        make_ctrl(dlg, st->font, L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0, 440, 292, 88, 28, IDCANCEL);
        st->refresh_list(dlg, 0);
        return TRUE;
    }
    if (msg == WM_DESTROY && st && st->font) { DeleteObject(st->font); st->font = nullptr; return FALSE; }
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
        Part p{100, 0, -1, edk::os::from_wide(L"新栏目"), ""};
        int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
        st->items.insert(st->items.begin() + pos, std::move(p));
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

// ============================================================================
// 3. 树型框项目编辑器 (TreeBox::Items)
// ============================================================================
struct TreeDialogState {
    HWND owner{};
    HFONT font{};
    std::vector<Node> items;
    int current = -1;
    bool loading = false;

    void save_current(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(items.size())) return;
        auto& n = items[current];
        n.text = get_item_utf8(dlg, IDC_EDIT_TEXT);
        n.level = std::max(1, get_item_int(dlg, IDC_EDIT_NUM1, 1));
        n.image = get_item_int(dlg, IDC_EDIT_NUM2, -1);
        n.selected = get_item_int(dlg, IDC_EDIT_NUM3, -1);
        n.data = get_item_int(dlg, IDC_EDIT_NUM4, 0);
        uint32_t f = n.flags & ~3u;
        if (IsDlgButtonChecked(dlg, IDC_CHK_1) == BST_CHECKED) f |= 1u;
        if (IsDlgButtonChecked(dlg, IDC_CHK_2) == BST_CHECKED) f |= 2u;
        n.flags = f;
    }

    void load_current(HWND dlg) {
        loading = true;
        bool has = (current >= 0 && current < static_cast<int>(items.size()));
        for (int id : {IDC_EDIT_TEXT, IDC_EDIT_NUM1, IDC_EDIT_NUM2, IDC_EDIT_NUM3, IDC_EDIT_NUM4, IDC_CHK_1, IDC_CHK_2})
            EnableWindow(GetDlgItem(dlg, id), has);
        if (has) {
            const auto& n = items[current];
            set_item_utf8(dlg, IDC_EDIT_TEXT, n.text);
            set_item_int(dlg, IDC_EDIT_NUM1, std::max(1, n.level));
            set_item_int(dlg, IDC_EDIT_NUM2, n.image);
            set_item_int(dlg, IDC_EDIT_NUM3, n.selected);
            set_item_int(dlg, IDC_EDIT_NUM4, n.data);
            CheckDlgButton(dlg, IDC_CHK_1, (n.flags & 1u) ? BST_CHECKED : BST_UNCHECKED);
            CheckDlgButton(dlg, IDC_CHK_2, (n.flags & 2u) ? BST_CHECKED : BST_UNCHECKED);
        }
        loading = false;
    }

    void refresh_list(HWND dlg, int select_idx) {
        HWND lb = GetDlgItem(dlg, IDC_LIST);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            int lv = std::max(1, items[i].level);
            std::wstring indent(static_cast<size_t>((lv - 1) * 2), L' ');
            std::wstring row = indent + L"[" + std::to_wstring(lv) + L"] " + edk::os::to_wide(items[i].text);
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        current = items.empty() ? -1 : std::clamp(select_idx, 0, static_cast<int>(items.size()) - 1);
        if (current >= 0) SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_current(dlg);
    }
};

INT_PTR CALLBACK tree_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<TreeDialogState*>(GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<TreeDialogState*>(lp);
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        st->font = create_ui_font();
        size_dialog_client(dlg, 540, 360, st->owner, L"设置树型框项目");
        make_ctrl(dlg, st->font, L"STATIC", L"树型项目:", 0, 0, 14, 12, 180, 20, -1);
        make_ctrl(dlg, st->font, L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP,
                  WS_EX_CLIENTEDGE, 14, 34, 210, 234, IDC_LIST);
        make_ctrl(dlg, st->font, L"BUTTON", L"新增同级", BS_PUSHBUTTON | WS_TABSTOP, 0, 14, 276, 100, 28, IDC_BTN_ADD);
        make_ctrl(dlg, st->font, L"BUTTON", L"新增子项", BS_PUSHBUTTON | WS_TABSTOP, 0, 124, 276, 100, 28, IDC_BTN_ADD2);
        make_ctrl(dlg, st->font, L"BUTTON", L"删除", BS_PUSHBUTTON | WS_TABSTOP, 0, 14, 312, 64, 28, IDC_BTN_DEL);
        make_ctrl(dlg, st->font, L"BUTTON", L"上移", BS_PUSHBUTTON | WS_TABSTOP, 0, 86, 312, 64, 28, IDC_BTN_UP);
        make_ctrl(dlg, st->font, L"BUTTON", L"下移", BS_PUSHBUTTON | WS_TABSTOP, 0, 158, 312, 66, 28, IDC_BTN_DOWN);

        int rx = 240;
        make_ctrl(dlg, st->font, L"STATIC", L"项目文本:", 0, 0, rx, 36, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 34, 206, 24, IDC_EDIT_TEXT);
        make_ctrl(dlg, st->font, L"STATIC", L"缩进层次:", 0, 0, rx, 70, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 68, 100, 24, IDC_EDIT_NUM1);
        make_ctrl(dlg, st->font, L"STATIC", L"图片索引:", 0, 0, rx, 104, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 102, 100, 24, IDC_EDIT_NUM2);
        make_ctrl(dlg, st->font, L"STATIC", L"选中图片:", 0, 0, rx, 138, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 136, 100, 24, IDC_EDIT_NUM3);
        make_ctrl(dlg, st->font, L"STATIC", L"项目数值:", 0, 0, rx, 172, 74, 20, -1);
        make_ctrl(dlg, st->font, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, rx + 78, 170, 100, 24, IDC_EDIT_NUM4);
        make_ctrl(dlg, st->font, L"BUTTON", L"加粗显示", BS_AUTOCHECKBOX | WS_TABSTOP, 0, rx + 78, 206, 90, 22, IDC_CHK_1);
        make_ctrl(dlg, st->font, L"BUTTON", L"默认展开", BS_AUTOCHECKBOX | WS_TABSTOP, 0, rx + 178, 206, 90, 22, IDC_CHK_2);

        make_ctrl(dlg, st->font, L"BUTTON", L"确定", BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 344, 312, 88, 28, IDOK);
        make_ctrl(dlg, st->font, L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 0, 440, 312, 88, 28, IDCANCEL);
        st->refresh_list(dlg, 0);
        return TRUE;
    }
    if (msg == WM_DESTROY && st && st->font) { DeleteObject(st->font); st->font = nullptr; return FALSE; }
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
        int lv = (st->current >= 0) ? std::max(1, st->items[st->current].level) : 1;
        Node n{edk::os::from_wide(L"新项目"), -1, -1, 0, 0, lv};
        int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
        st->items.insert(st->items.begin() + pos, std::move(n));
        st->refresh_list(dlg, pos);
        return TRUE;
    }
    case IDC_BTN_ADD2: {
        st->save_current(dlg);
        int lv = (st->current >= 0) ? std::max(1, st->items[st->current].level) + 1 : 1;
        Node n{edk::os::from_wide(L"子项目"), -1, -1, 0, 0, lv};
        int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
        st->items.insert(st->items.begin() + pos, std::move(n));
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

// ============================================================================
// [local-patch] 现代化对话框外观（白底 + 圆角 + 自绘按钮/列表行）
// 与「选择夹 - 子夹管理」对话框保持同一套视觉：主色 #2D7FF9、行高 30、圆角 6
// ============================================================================
constexpr COLORREF kUiAccent   = RGB(45, 127, 249);   // #2D7FF9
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

// 让子控件自身按圆角裁剪，四角才不会露出直角
void ui_round_window(HWND child, int radius) {
    if (!child || !IsWindow(child)) return;
    RECT r{};
    GetClientRect(child, &r);
    if (r.right <= 0 || r.bottom <= 0) return;
    HRGN rgn = CreateRoundRectRgn(0, 0, r.right + 1, r.bottom + 1, radius * 2, radius * 2);
    if (rgn) SetWindowRgn(child, rgn, TRUE);
}

// 依据子控件当前屏幕位置，在父窗口 DC 上画一圈圆角描边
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

// 对话框内悬停按钮的跟踪与重绘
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
// 4. 超级列表框 报表列 & 表项编辑器 (ListView::Columns / ListView::Items)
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

} // namespace detail

abi::bool_t EDK_WINAPI customize_dialog(abi::hunit_t unit, int property, abi::bool_t* modified, void*) {
    using namespace detail;
    if (!modified) return FALSE;
    *modified = FALSE;
    auto u = find(list_view::window_of(unit));
    if (!u) return FALSE;
    HWND owner = resolve_dialog_owner(u->window);
    try {
        if (auto tb = std::dynamic_pointer_cast<Toolbar>(u); tb && property == Toolbar::Buttons) {
            tb->sync();
            ToolbarDialogState st{owner, nullptr, tb->buttons, tb->images[0]};
            if (run_modal_dialog(owner, 560, 380, toolbar_dlg_proc, reinterpret_cast<LPARAM>(&st))) {
                tb->buttons = std::move(st.items);
                tb->blob(Toolbar::Buttons) = write_entries(tb->buttons);
                tb->render();
                *modified = TRUE;
            }
            return TRUE;
        }
        if (auto sb = std::dynamic_pointer_cast<Status>(u); sb && property == Status::Parts) {
            StatusDialogState st{owner, nullptr, sb->parts};
            if (run_modal_dialog(owner, 540, 340, status_dlg_proc, reinterpret_cast<LPARAM>(&st))) {
                sb->parts = std::move(st.items);
                sb->snapshot(Status::Parts);
                sb->render();
                *modified = TRUE;
            }
            return TRUE;
        }
        if (auto tr = std::dynamic_pointer_cast<Tree>(u); tr && property == Tree::Items) {
            tr->snapshot(Tree::Items);
            std::vector<Node> nodes;
            if (!tr->blob(Tree::Items).empty()) {
                edk::archive_reader in(tr->blob(Tree::Items));
                while (in.remaining()) {
                    Node n;
                    n.text = read_string(in);
                    in >> n.image >> n.selected >> n.data >> n.flags >> n.level;
                    nodes.push_back(std::move(n));
                }
                std::vector<std::string*> texts;
                texts.reserve(nodes.size());
                for (auto& n : nodes) texts.push_back(&n.text);
                normalize_text_batch(texts);
            }
            TreeDialogState st{owner, nullptr, std::move(nodes)};
            if (run_modal_dialog(owner, 540, 360, tree_dlg_proc, reinterpret_cast<LPARAM>(&st))) {
                edk::bytes data;
                edk::archive_writer out(data);
                for (const auto& n : st.items) {
                    write_string(out, n.text);
                    out << n.image << n.selected << n.data << n.flags << n.level;
                }
                tr->blob(Tree::Items) = std::move(data);
                tr->apply(Tree::Items);
                *modified = TRUE;
            }
            return TRUE;
        }
    } catch (const std::exception&) {
        return FALSE;
    }
    return FALSE;
}

} // namespace iext::units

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
