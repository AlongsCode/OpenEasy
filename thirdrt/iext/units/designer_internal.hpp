#pragma once

#include "bars.hpp"
#include "tree.hpp"
#include "../list_view/window.hpp"

#include <string>

namespace iext::units::detail {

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

HWND resolve_dialog_owner(HWND unit_hwnd);
void center_dialog(HWND dlg, HWND owner);
HFONT create_ui_font();
HWND make_ctrl(HWND parent, HFONT font, LPCWSTR cls, LPCWSTR text, DWORD style, DWORD ex_style,
               int x, int y, int w, int h, int id);
std::string get_item_utf8(HWND dlg, int id);
int get_item_int(HWND dlg, int id, int fallback = 0);
void set_item_utf8(HWND dlg, int id, const std::string& utf8);
void set_item_int(HWND dlg, int id, int v);
bool run_modal_dialog(HWND owner, int width_px, int height_px, DLGPROC proc, LPARAM param);
void size_dialog_client(HWND dlg, int client_w, int client_h, HWND owner, LPCWSTR title);

} // namespace iext::units::detail
