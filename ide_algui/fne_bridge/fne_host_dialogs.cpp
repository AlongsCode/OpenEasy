// 独立沙盒宿主：选择夹字符串数组编解码与子夹管理对话框

#include "fne_host_internal.hpp"

#include <algorithm>
#include <cstring>
#include <cwchar>

namespace easycore_ide::fne_host {


bool decode_tab_string_array(const uint8_t* data, int32_t size, abi::lang unit_lang,
                             std::vector<std::string>& out) {
    out.clear();
    if (!data || size <= 0) return true;
    size_t pos = 0;
    const size_t total = static_cast<size_t>(size);
    if (pos + 2 > total) return false;
    uint16_t wcnt = 0;
    std::memcpy(&wcnt, data + pos, 2);
    pos += 2;
    uint32_t cnt = wcnt;
    if (wcnt == 0xFFFFu) {
        if (pos + 4 > total) return false;
        std::memcpy(&cnt, data + pos, 4);
        pos += 4;
    }
    if (cnt > 4096u) return false;
    out.reserve(cnt);
    for (uint32_t i = 0; i < cnt; ++i) {
        if (pos + 4 > total) return false;
        int32_t slen = 0;
        std::memcpy(&slen, data + pos, 4);
        pos += 4;
        if (slen < 0 || pos + static_cast<size_t>(slen) > total) return false;
        std::string raw(reinterpret_cast<const char*>(data + pos), static_cast<size_t>(slen));
        pos += static_cast<size_t>(slen);
        const size_t nul = raw.find('\0');
        if (nul != std::string::npos) raw.resize(nul);
        out.push_back(decode_lib_str(raw.c_str(), unit_lang));
    }
    return true;
}

std::vector<uint8_t> encode_tab_string_array(const std::vector<std::string>& items, abi::lang unit_lang) {
    std::vector<uint8_t> buf;
    auto push_bytes = [&](const void* p, size_t n) {
        const size_t off = buf.size();
        buf.resize(off + n);
        std::memcpy(buf.data() + off, p, n);
    };
    const uint32_t cnt = static_cast<uint32_t>(items.size());
    if (cnt < 0xFFFFu) {
        const uint16_t w = static_cast<uint16_t>(cnt);
        push_bytes(&w, 2);
    } else {
        const uint16_t m = 0xFFFFu;
        push_bytes(&m, 2);
        push_bytes(&cnt, 4);
    }
    for (const auto& s : items) {
        const std::string enc = encode_lib_str(s, unit_lang);
        const int32_t len = static_cast<int32_t>(enc.size());
        push_bytes(&len, 4);
        if (len > 0) push_bytes(enc.data(), static_cast<size_t>(len));
    }
    return buf;
}

namespace {
// 子夹管理对话框的自绘辅助：白底刷子、颜色压暗与圆角填充/描边。
constexpr UINT_PTR kTabManageBtnSubclassId = 0x544D4242u;

HBRUSH dialog_white_brush() {
    static HBRUSH s_white = ::CreateSolidBrush(RGB(255, 255, 255));
    return s_white;
}

COLORREF darken_color(COLORREF c, int percent) {
    auto adjust = [percent](int v) { return (v * (100 - percent)) / 100; };
    return RGB(adjust(GetRValue(c)), adjust(GetGValue(c)), adjust(GetBValue(c)));
}

void fill_round_rect_color(HDC hdc, const RECT& rc, int radius, COLORREF color) {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    HRGN rgn = ::CreateRoundRectRgn(rc.left, rc.top, rc.right + 1, rc.bottom + 1, radius, radius);
    if (!rgn) return;
    HBRUSH br = ::CreateSolidBrush(color);
    ::FillRgn(hdc, rgn, br);
    ::DeleteObject(br);
    ::DeleteObject(rgn);
}

void stroke_round_rect_color(HDC hdc, const RECT& rc, int radius, COLORREF color) {
    HPEN pen = ::CreatePen(PS_SOLID, 1, color);
    HGDIOBJ old_pen = ::SelectObject(hdc, pen);
    HGDIOBJ old_br = ::SelectObject(hdc, ::GetStockObject(HOLLOW_BRUSH));
    ::RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    ::SelectObject(hdc, old_br);
    ::SelectObject(hdc, old_pen);
    ::DeleteObject(pen);
}

struct TabManageDlgState {
    HWND owner = nullptr;
    HFONT font = nullptr;
    HFONT font_title = nullptr;
    int hover_button = 0;
    std::wstring title;
    std::vector<std::string> items;
    std::vector<int> orig_indices;
    int current = -1;
    bool loading = false;

    static constexpr int kList = 1001, kEdit = 1002, kAdd = 1003, kDel = 1004, kUp = 1005, kDown = 1006;

    std::wstring format_row(size_t i) const {
        return std::to_wstring(i) + L": " +
               (items[i].empty() ? L"(无标题)" : utf8_to_wide(items[i]));
    }

    void save_cur(HWND dlg) {
        if (loading || current < 0 || current >= static_cast<int>(items.size())) return;
        HWND ed = ::GetDlgItem(dlg, kEdit);
        const int len = ::GetWindowTextLengthW(ed);
        std::wstring w(static_cast<size_t>(std::max(0, len)) + 1, L'\0');
        const int got = ::GetWindowTextW(ed, w.data(), len + 1);
        w.resize(static_cast<size_t>(std::max(0, got)));
        items[static_cast<size_t>(current)] = wide_to_utf8(w);
    }

    void load_cur(HWND dlg) {
        loading = true;
        const bool has = (current >= 0 && current < static_cast<int>(items.size()));
        ::EnableWindow(::GetDlgItem(dlg, kEdit), has);
        ::SetDlgItemTextW(dlg, kEdit, has ? utf8_to_wide(items[static_cast<size_t>(current)]).c_str() : L"");
        loading = false;
    }

    void update_row_label(HWND dlg, int idx) {
        if (idx < 0 || idx >= static_cast<int>(items.size())) return;
        HWND lb = ::GetDlgItem(dlg, kList);
        if (!lb) return;
        const int count = static_cast<int>(::SendMessageW(lb, LB_GETCOUNT, 0, 0));
        if (idx >= count) return;
        const int top = static_cast<int>(::SendMessageW(lb, LB_GETTOPINDEX, 0, 0));
        ::SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        ::SendMessageW(lb, LB_DELETESTRING, static_cast<WPARAM>(idx), 0);
        const std::wstring row = format_row(static_cast<size_t>(idx));
        ::SendMessageW(lb, LB_INSERTSTRING, static_cast<WPARAM>(idx), reinterpret_cast<LPARAM>(row.c_str()));
        ::SendMessageW(lb, LB_SETCURSEL, static_cast<WPARAM>(idx), 0);
        if (top >= 0) ::SendMessageW(lb, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
        ::SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        ::InvalidateRect(lb, nullptr, FALSE);
    }

    void refresh(HWND dlg, int sel) {
        HWND lb = ::GetDlgItem(dlg, kList);
        ::SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < items.size(); ++i) {
            const std::wstring row = format_row(i);
            ::SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        current = items.empty() ? -1 : std::clamp(sel, 0, static_cast<int>(items.size()) - 1);
        if (current >= 0) ::SendMessageW(lb, LB_SETCURSEL, current, 0);
        load_cur(dlg);
    }

    // 首/尾行时置灰上移/下移。
    void sync_nav_buttons(HWND dlg) {
        const int count = static_cast<int>(items.size());
        ::EnableWindow(::GetDlgItem(dlg, kUp), current > 0);
        ::EnableWindow(::GetDlgItem(dlg, kDown), current >= 0 && current + 1 < count);
    }
};

LRESULT CALLBACK tab_manage_button_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                                 UINT_PTR uid, DWORD_PTR ref) {
    auto* st = reinterpret_cast<TabManageDlgState*>(ref);
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, tab_manage_button_subclass_proc, uid);
        return ::DefSubclassProc(hwnd, msg, wp, lp);
    }
    if (st && msg == WM_MOUSEMOVE) {
        const int id = ::GetDlgCtrlID(hwnd);
        if (st->hover_button != id) {
            st->hover_button = id;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        ::TrackMouseEvent(&tme);
    } else if (st && msg == WM_MOUSELEAVE) {
        const int id = ::GetDlgCtrlID(hwnd);
        if (st->hover_button == id) {
            st->hover_button = 0;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

INT_PTR CALLBACK tab_manage_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<TabManageDlgState*>(::GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<TabManageDlgState*>(lp);
        ::SetWindowLongPtrW(dlg, DWLP_USER, lp);
        LOGFONTW lf{};
        lf.lfHeight = -16;
        lf.lfWeight = FW_NORMAL;
        lf.lfCharSet = DEFAULT_CHARSET;
        lf.lfQuality = CLEARTYPE_QUALITY;
        wcsncpy_s(lf.lfFaceName, L"Microsoft YaHei UI", _TRUNCATE);
        st->font = ::CreateFontIndirectW(&lf);
        lf.lfHeight = -22;
        lf.lfWeight = FW_SEMIBOLD;
        st->font_title = ::CreateFontIndirectW(&lf);
        ::SetWindowTextW(dlg, st->title.empty() ? L"子夹管理" : st->title.c_str());
        RECT rc{0, 0, 560, 484};
        ::AdjustWindowRectEx(&rc, static_cast<DWORD>(::GetWindowLongPtrW(dlg, GWL_STYLE)), FALSE,
                             static_cast<DWORD>(::GetWindowLongPtrW(dlg, GWL_EXSTYLE)));
        const int dw = rc.right - rc.left, dh = rc.bottom - rc.top;
        int x = (::GetSystemMetrics(SM_CXSCREEN) - dw) / 2;
        int y = (::GetSystemMetrics(SM_CYSCREEN) - dh) / 2;
        RECT pr{};
        if (st->owner && ::IsWindow(st->owner) && ::IsWindowVisible(st->owner) && ::GetWindowRect(st->owner, &pr)) {
            x = pr.left + ((pr.right - pr.left) - dw) / 2;
            y = pr.top + ((pr.bottom - pr.top) - dh) / 2;
        }
        ::SetWindowPos(dlg, nullptr, x, y, dw, dh, SWP_NOZORDER);

        auto mk = [&](LPCWSTR cls, LPCWSTR txt, DWORD sty, DWORD ex, int cx, int cy, int cw, int ch, int id) {
            HWND h = ::CreateWindowExW(ex, cls, txt, sty | WS_CHILD | WS_VISIBLE, cx, cy, cw, ch,
                                       dlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            if (h && st->font) ::SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), FALSE);
            return h;
        };
        auto hover = [&](HWND h) {
            if (h) ::SetWindowSubclass(h, tab_manage_button_subclass_proc, kTabManageBtnSubclassId,
                                       reinterpret_cast<DWORD_PTR>(st));
        };
        // 列表按外框内缩 3px 摆放，让对话框自绘的 1px 圆角边框可见。
        mk(L"LISTBOX", L"", LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                WS_VSCROLL | WS_TABSTOP, 0, 23, 87, 324, 294, TabManageDlgState::kList);
        mk(L"STATIC", L"子夹名称", 0, 0, 20, 402, 70, 20, -1);
        mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, 96, 394, 444, 32, TabManageDlgState::kEdit);
        hover(mk(L"BUTTON", L"新增子夹", BS_OWNERDRAW | WS_TABSTOP, 0, 370, 92, 170, 34, TabManageDlgState::kAdd));
        hover(mk(L"BUTTON", L"删除子夹", BS_OWNERDRAW | WS_TABSTOP, 0, 370, 138, 170, 34, TabManageDlgState::kDel));
        hover(mk(L"BUTTON", L"上移", BS_OWNERDRAW | WS_TABSTOP, 0, 370, 184, 170, 34, TabManageDlgState::kUp));
        hover(mk(L"BUTTON", L"下移", BS_OWNERDRAW | WS_TABSTOP, 0, 370, 230, 170, 34, TabManageDlgState::kDown));
        hover(mk(L"BUTTON", L"取消", BS_OWNERDRAW | WS_TABSTOP, 0, 364, 436, 84, 32, IDCANCEL));
        hover(mk(L"BUTTON", L"确定", BS_OWNERDRAW | BS_DEFPUSHBUTTON | WS_TABSTOP, 0, 460, 436, 84, 32, IDOK));
        st->refresh(dlg, 0);
        st->sync_nav_buttons(dlg);
        return TRUE;
    }
    if (msg == WM_ERASEBKGND) {
        RECT rc{};
        ::GetClientRect(dlg, &rc);
        HBRUSH bg = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(reinterpret_cast<HDC>(wp), &rc, bg);
        ::DeleteObject(bg);
        return TRUE;
    }
    if (msg == WM_CTLCOLORDLG) return reinterpret_cast<INT_PTR>(dialog_white_brush());
    if (msg == WM_CTLCOLORSTATIC) {
        HDC hdc = reinterpret_cast<HDC>(lp);
        ::SetTextColor(hdc, RGB(0x33, 0x33, 0x33));
        ::SetBkColor(hdc, RGB(255, 255, 255));
        return reinterpret_cast<INT_PTR>(dialog_white_brush());
    }
    if (msg == WM_MEASUREITEM) {
        auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if (mis && mis->CtlID == static_cast<UINT>(TabManageDlgState::kList)) {
            mis->itemHeight = 30;
            return TRUE;
        }
        return FALSE;
    }
    if (msg == WM_DRAWITEM && st) {
        auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (!dis) return FALSE;
        if (dis->CtlID == static_cast<UINT>(TabManageDlgState::kList)) {
            RECT item = dis->rcItem;
            HBRUSH def = ::CreateSolidBrush(RGB(255, 255, 255));
            ::FillRect(dis->hDC, &item, def);
            ::DeleteObject(def);
            wchar_t text[512]{};
            int len = 0;
            if (dis->itemID != static_cast<UINT>(-1)) {
                len = static_cast<int>(::SendMessageW(dis->hwndItem, LB_GETTEXT, dis->itemID,
                                                      reinterpret_cast<LPARAM>(text)));
            }
            const bool sel = (dis->itemState & ODS_SELECTED) != 0;
            if (sel) {
                RECT hr = item;
                hr.left += 6;
                hr.right -= 6;
                hr.top += 4;
                hr.bottom -= 4;
                fill_round_rect_color(dis->hDC, hr, 6, RGB(0x2D, 0x7F, 0xF9));
            }
            if (len > 0) {
                HGDIOBJ old_font = st->font ? ::SelectObject(dis->hDC, st->font) : nullptr;
                ::SetBkMode(dis->hDC, TRANSPARENT);
                ::SetTextColor(dis->hDC, sel ? RGB(255, 255, 255) : RGB(0x33, 0x33, 0x33));
                RECT tr = item;
                tr.left += 16;
                tr.right -= 8;
                ::DrawTextW(dis->hDC, text, len, &tr,
                            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                if (old_font) ::SelectObject(dis->hDC, old_font);
            }
            return TRUE;
        }
        if (dis->CtlType == ODT_BUTTON) {
            const bool primary = (dis->CtlID == static_cast<UINT>(IDOK));
            const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
            const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
            COLORREF back = RGB(0xF2, 0xF3, 0xF5), fore = RGB(0x33, 0x33, 0x33);
            if (disabled) {
                back = RGB(0xF7, 0xF7, 0xF7);
                fore = RGB(0xB0, 0xB0, 0xB0);
            } else if (primary) {
                back = RGB(0x2D, 0x7F, 0xF9);
                fore = RGB(255, 255, 255);
            } else if (st->hover_button == static_cast<int>(dis->CtlID)) {
                back = RGB(0xE9, 0xEB, 0xEF);
            }
            if (pressed) back = darken_color(back, 8);
            HBRUSH def = ::CreateSolidBrush(RGB(255, 255, 255));
            ::FillRect(dis->hDC, &dis->rcItem, def);
            ::DeleteObject(def);
            fill_round_rect_color(dis->hDC, dis->rcItem, 6, back);
            wchar_t label[128]{};
            ::GetWindowTextW(dis->hwndItem, label, 128);
            HGDIOBJ old_font = st->font ? ::SelectObject(dis->hDC, st->font) : nullptr;
            ::SetBkMode(dis->hDC, TRANSPARENT);
            ::SetTextColor(dis->hDC, fore);
            RECT tr = dis->rcItem;
            ::DrawTextW(dis->hDC, label, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            if (old_font) ::SelectObject(dis->hDC, old_font);
            return TRUE;
        }
        return FALSE;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(dlg, &ps);
        RECT rc{};
        ::GetClientRect(dlg, &rc);
        HBRUSH bg = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(hdc, &rc, bg);
        ::DeleteObject(bg);
        ::SetBkMode(hdc, TRANSPARENT);
        if (st && st->font_title) {
            HGDIOBJ old_font = ::SelectObject(hdc, st->font_title);
            ::SetTextColor(hdc, RGB(0x1A, 0x1A, 0x1A));
            RECT tr{20, 14, rc.right - 20, 46};
            ::DrawTextW(hdc, L"子夹管理", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            ::SelectObject(hdc, old_font);
        }
        if (st && st->font) {
            HGDIOBJ old_font = ::SelectObject(hdc, st->font);
            ::SetTextColor(hdc, RGB(0x8A, 0x8A, 0x8A));
            RECT sr{20, 46, rc.right - 20, 70};
            ::DrawTextW(hdc, L"管理页签名称与排列顺序", -1, &sr,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            ::SelectObject(hdc, old_font);
        }
        HPEN pen = ::CreatePen(PS_SOLID, 1, RGB(0xE8, 0xE8, 0xE8));
        HGDIOBJ old_pen = ::SelectObject(hdc, pen);
        ::MoveToEx(hdc, 20, 76, nullptr);
        ::LineTo(hdc, rc.right - 20, 76);
        ::SelectObject(hdc, old_pen);
        ::DeleteObject(pen);
        RECT lr{20, 84, 350, 384};
        stroke_round_rect_color(hdc, lr, 6, RGB(0xE0, 0xE0, 0xE0));
        ::EndPaint(dlg, &ps);
        return TRUE;
    }
    if (msg == WM_DESTROY && st) {
        if (st->font) { ::DeleteObject(st->font); st->font = nullptr; }
        if (st->font_title) { ::DeleteObject(st->font_title); st->font_title = nullptr; }
        return FALSE;
    }
    if (msg != WM_COMMAND || !st) return FALSE;
    const int id = LOWORD(wp), code = HIWORD(wp);
    if (id == TabManageDlgState::kList && code == LBN_SELCHANGE) {
        st->save_cur(dlg);
        st->current = static_cast<int>(::SendDlgItemMessageW(dlg, TabManageDlgState::kList, LB_GETCURSEL, 0, 0));
        st->load_cur(dlg);
        st->sync_nav_buttons(dlg);
        return TRUE;
    }
    if (id == TabManageDlgState::kEdit && code == EN_CHANGE && !st->loading && st->current >= 0) {
        st->save_cur(dlg);
        st->update_row_label(dlg, st->current);
        return TRUE;
    }
    switch (id) {
        case TabManageDlgState::kAdd: {
            st->save_cur(dlg);
            const std::string nm = "子夹" + std::to_string(st->items.size() + 1);
            const int pos = st->current >= 0 ? st->current + 1 : static_cast<int>(st->items.size());
            st->items.insert(st->items.begin() + pos, nm);
            st->orig_indices.insert(st->orig_indices.begin() + pos, -1);
            st->refresh(dlg, pos);
            st->sync_nav_buttons(dlg);
            return TRUE;
        }
        case TabManageDlgState::kDel:
            if (st->items.size() > 1 && st->current >= 0 && st->current < static_cast<int>(st->items.size())) {
                const int pos = st->current;
                st->items.erase(st->items.begin() + pos);
                st->orig_indices.erase(st->orig_indices.begin() + pos);
                st->refresh(dlg, pos);
            }
            st->sync_nav_buttons(dlg);
            return TRUE;
        case TabManageDlgState::kUp:
            st->save_cur(dlg);
            if (st->current > 0) {
                std::swap(st->items[static_cast<size_t>(st->current)], st->items[static_cast<size_t>(st->current - 1)]);
                std::swap(st->orig_indices[static_cast<size_t>(st->current)], st->orig_indices[static_cast<size_t>(st->current - 1)]);
                st->refresh(dlg, st->current - 1);
            }
            st->sync_nav_buttons(dlg);
            return TRUE;
        case TabManageDlgState::kDown:
            st->save_cur(dlg);
            if (st->current >= 0 && st->current + 1 < static_cast<int>(st->items.size())) {
                std::swap(st->items[static_cast<size_t>(st->current)], st->items[static_cast<size_t>(st->current + 1)]);
                std::swap(st->orig_indices[static_cast<size_t>(st->current)], st->orig_indices[static_cast<size_t>(st->current + 1)]);
                st->refresh(dlg, st->current + 1);
            }
            st->sync_nav_buttons(dlg);
            return TRUE;
        case IDOK:
            st->save_cur(dlg);
            if (st->items.empty()) {
                st->items.push_back("子夹1");
                st->orig_indices.push_back(-1);
            }
            ::EndDialog(dlg, IDOK);
            return TRUE;
        case IDCANCEL:
            ::EndDialog(dlg, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

} // namespace

bool run_tab_manage_dialog(HWND owner, const std::string& prop_name_utf8,
                           std::vector<std::string>& io_items,
                           std::vector<int>* out_orig_indices ) {
    if (io_items.empty()) io_items.push_back("子夹1");
    TabManageDlgState st{};
    st.owner = owner;
    st.title = prop_name_utf8.empty() ? L"子夹管理" : utf8_to_wide(prop_name_utf8);
    st.items = io_items;
    st.orig_indices.resize(st.items.size());
    for (size_t i = 0; i < st.orig_indices.size(); ++i) st.orig_indices[i] = static_cast<int>(i);
    alignas(4) struct {
        DLGTEMPLATE tmpl;
        WORD menu;
        WORD wndClass;
        WORD title;
    } mem{};
    mem.tmpl.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    mem.tmpl.cx = 280;
    mem.tmpl.cy = 230;
    if (::DialogBoxIndirectParamW(::GetModuleHandleW(nullptr), &mem.tmpl, owner, tab_manage_dlg_proc,
                                  reinterpret_cast<LPARAM>(&st)) == IDOK) {
        io_items = std::move(st.items);
        if (out_orig_indices) *out_orig_indices = std::move(st.orig_indices);
        return true;
    }
    return false;
}

} // namespace easycore_ide::fne_host
