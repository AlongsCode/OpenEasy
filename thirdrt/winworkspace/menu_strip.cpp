#include "menu_strip.h"
#include <algorithm>
#include <cmath>
#include <cwctype>

namespace workspace {
namespace {
thread_local MenuStrip *g_hook_strip = nullptr;
thread_local HHOOK g_msg_hook = nullptr;

std::wstring menu_caption(HMENU menu, int pos) {
    MENUITEMINFOW m{sizeof(m)};
    m.fMask = MIIM_STRING;
    if (!GetMenuItemInfoW(menu, static_cast<UINT>(pos), TRUE, &m)) return {};
    std::wstring text(m.cch + 1, L'\0');
    m.dwTypeData = text.data();
    m.cch += 1;
    if (!GetMenuItemInfoW(menu, static_cast<UINT>(pos), TRUE, &m)) return {};
    text.resize(m.cch);
    return text;
}

void parse_mnemonic(const std::wstring &raw, std::wstring &plain, wchar_t &key, int &pos) {
    plain.clear();
    plain.reserve(raw.size());
    key = 0;
    pos = -1;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == L'&') {
            if (i + 1 < raw.size()) {
                if (raw[i + 1] == L'&') {
                    plain.push_back(L'&');
                    ++i;
                } else {
                    if (pos < 0) {
                        pos = static_cast<int>(plain.size());
                        key = static_cast<wchar_t>(std::towupper(raw[i + 1]));
                    }
                    plain.push_back(raw[i + 1]);
                    ++i;
                }
            }
        } else {
            plain.push_back(raw[i]);
        }
    }
}
} // namespace

MenuStrip::~MenuStrip() {
    if (g_hook_strip == this) {
        if (g_msg_hook) {
            UnhookWindowsHookEx(g_msg_hook);
            g_msg_hook = nullptr;
        }
        g_hook_strip = nullptr;
    }
    destroy_fonts();
    if (!design_mode && menu && IsMenu(menu)) {
        if (IsWindow(frame) && !GetMenu(frame) && SetMenu(frame, menu)) {
            DrawMenuBar(frame);
            menu = nullptr;
            return;
        }
        DestroyMenu(menu);
        menu = nullptr;
    }
}

void MenuStrip::destroy_fonts() {
    if (font_horz) {
        DeleteObject(font_horz);
        font_horz = nullptr;
    }
    if (font_vert) {
        DeleteObject(font_vert);
        font_vert = nullptr;
    }
}

void MenuStrip::rebuild_fonts() {
    destroy_fonts();
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    LOGFONTW lf{};
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        lf = ncm.lfMenuFont;
    } else {
        GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(lf), &lf);
    }
    font_horz = CreateFontIndirectW(&lf);

    LOGFONTW lfv = lf;
    lfv.lfEscapement = -900;
    lfv.lfOrientation = -900;
    lfv.lfOutPrecision = OUT_TT_PRECIS;
    font_vert = CreateFontIndirectW(&lfv);

    int lf_h = std::abs(lf.lfHeight);
    if (lf_h <= 0) lf_h = 12;
    int sm_cy = GetSystemMetrics(SM_CYMENU);
    v_inset = (sm_cy <= lf_h + 4) ? 2 : (sm_cy - lf_h) / 2;
    item_h = std::max(GetSystemMetrics(SM_CYSMICON) + 2, lf_h + 2 * v_inset);
}

void MenuStrip::rebuild_metrics() {
    rebuild_fonts();
    measure_items();
    invalidate();
}

void MenuStrip::populate_design_preview() {
    items.clear();
    static constexpr const wchar_t *kPreview[] = {
        L"程序(&F)", L"编辑(&E)", L"查看(&V)", L"插入(&I)", L"工具(&T)", L"窗口(&W)", L"帮助(&H)",
    };
    int pos = 0;
    for (const wchar_t *label : kPreview) {
        Item it;
        it.text = label;
        parse_mnemonic(it.text, it.plain, it.access_key, it.access_pos);
        it.menu_pos = pos++;
        it.has_popup = true;
        items.push_back(std::move(it));
    }
    measure_items();
}

void MenuStrip::measure_items() {
    HDC dc = GetDC(host && IsWindow(host) ? host : nullptr);
    HGDIOBJ old = (dc && font_horz) ? SelectObject(dc, font_horz) : nullptr;
    for (auto &it : items) {
        RECT r{};
        if (dc) {
            DrawTextW(dc, it.text.c_str(), static_cast<int>(it.text.size()), &r, DT_CALCRECT | DT_SINGLELINE);
        }
        it.horz_size.cx = (r.right - r.left) + 10;
        it.horz_size.cy = item_h;
        it.v_line_from = 0;
        it.v_line_to = 0;
        if (dc && it.access_pos >= 0 && static_cast<size_t>(it.access_pos) < it.plain.size()) {
            SIZE s0{}, s1{};
            if (it.access_pos > 0)
                GetTextExtentPoint32W(dc, it.plain.c_str(), it.access_pos, &s0);
            GetTextExtentPoint32W(dc, it.plain.c_str(), it.access_pos + 1, &s1);
            it.v_line_from = s0.cx;
            it.v_line_to = s1.cx;
        }
    }
    if (dc) {
        if (old) SelectObject(dc, old);
        ReleaseDC(host && IsWindow(host) ? host : nullptr, dc);
    }
}

bool MenuStrip::attach(HWND owner_frame, HWND host_hwnd, bool design) {
    frame = owner_frame;
    host = host_hwnd;
    design_mode = design;
    frame_active = true;
    rebuild_fonts();
    if (design_mode) {
        populate_design_preview();
        return true;
    }
    update();
    return true;
}

void MenuStrip::adopt_menu(HMENU next) {
    if (design_mode) {
        if (next && IsMenu(next)) DestroyMenu(next);
        return;
    }
    if (menu && menu != next && IsMenu(menu)) DestroyMenu(menu);
    menu = next;
    refresh();
}

void MenuStrip::update() {
    if (design_mode) {
        populate_design_preview();
        invalidate();
        return;
    }
    if (IsWindow(frame)) {
        HMENU next = GetMenu(frame);
        if (next && SetMenu(frame, nullptr)) {
            if (menu && menu != next && IsMenu(menu)) DestroyMenu(menu);
            menu = next;
            DrawMenuBar(frame);
        }
    }
    refresh();
}

void MenuStrip::refresh() {
    if (design_mode) {
        populate_design_preview();
        invalidate();
        return;
    }
    std::vector<Item> next_items;
    if (menu && IsMenu(menu)) {
        const int count = GetMenuItemCount(menu);
        for (int i = 0; i < count; ++i) {
            MENUITEMINFOW mii{sizeof(mii)};
            mii.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_SUBMENU | MIIM_ID;
            if (!GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &mii)) continue;
            if (mii.fType & MFT_SEPARATOR) continue;
            Item it;
            it.text = menu_caption(menu, i);
            if (it.text.empty()) continue;
            parse_mnemonic(it.text, it.plain, it.access_key, it.access_pos);
            it.menu_pos = i;
            it.has_popup = (mii.hSubMenu != nullptr);
            it.cmd_id = it.has_popup ? 0 : mii.wID;
            it.disabled = (mii.fState & (MFS_DISABLED | MFS_GRAYED)) != 0;
            next_items.push_back(std::move(it));
        }
    }
    bool visual_changed = (next_items.size() != items.size());
    if (!visual_changed) {
        for (size_t i = 0; i < next_items.size(); ++i) {
            if (next_items[i].text != items[i].text || next_items[i].disabled != items[i].disabled ||
                next_items[i].has_popup != items[i].has_popup || next_items[i].cmd_id != items[i].cmd_id) {
                visual_changed = true;
                break;
            }
        }
    }
    items = std::move(next_items);
    measure_items();
    if (visual_changed) {
        hover_slot = kNoSlot;
        invalidate();
    }
}

int MenuStrip::thickness() const {
    return std::max(30, item_h + 10);
}

SIZE MenuStrip::ideal_size(int max_width) const {
    const int pad = 2;
    const int sm_cx = GetSystemMetrics(SM_CXSMICON);
    const int cap_sz = std::max(16, item_h - 2);
    const int cap_total = active ? (3 * cap_sz + 8) : 0;
    const int float_h = std::max(24, item_h + 4);

    if (max_width <= 0) {
        int x = pad;
        if (active) x += sm_cx + 4;
        for (const auto &it : items) x += it.horz_size.cx;
        x += cap_total + pad;
        return {std::max(x, 48), float_h};
    }

    int limit = std::max(max_width - pad, 48);
    int x = pad;
    int y = pad;
    int max_x = 0;
    if (active) {
        x += sm_cx + 4;
        max_x = x;
    }
    for (const auto &it : items) {
        if (x > pad && x + it.horz_size.cx > limit) {
            x = pad;
            y += item_h;
        }
        x += it.horz_size.cx;
        if (x > max_x) max_x = x;
    }
    if (active) {
        if (x + cap_total > limit && x > pad) {
            x = pad;
            y += item_h;
        }
        x += cap_total;
        if (x > max_x) max_x = x;
    }
    return {std::max(max_x + pad, 48), std::max(float_h, y + item_h + pad)};
}

void MenuStrip::layout(HWND client, int edge, bool is_floating, bool with_gripper) {
    dock_edge = edge;
    floating = is_floating;
    show_gripper = with_gripper;
    vertical = !floating && (edge == 1 || edge == 2);

    if (design_mode) {
        active = nullptr;
    } else {
        BOOL maximized = FALSE;
        HWND child = client ? reinterpret_cast<HWND>(
                                  SendMessageW(client, WM_MDIGETACTIVE, 0, reinterpret_cast<LPARAM>(&maximized)))
                            : nullptr;
        active = (maximized && child && IsWindow(child)) ? child : nullptr;
    }

    RECT r{};
    if (host && IsWindow(host)) GetClientRect(host, &r);
    const int cw = std::max<int>(0, r.right - r.left);
    const int ch = std::max<int>(0, r.bottom - r.top);

    SetRectEmpty(&icon_rect);
    for (auto &cr : cap_rects) SetRectEmpty(&cr);

    const int sm_cx = GetSystemMetrics(SM_CXSMICON);
    const int sm_cy = GetSystemMetrics(SM_CYSMICON);
    const int grip = gripper_extent();

    if (vertical) {
        const int cap_w = std::max(18, std::min(22, cw - 8));
        const int cap_h = std::max(17, std::min(21, cw - 9));
        int y = grip ? 11 : 4;
        if (active) {
            int ix = std::max(0, (cw - sm_cx) / 2);
            icon_rect = {ix, y, ix + sm_cx, y + sm_cy};
            y += sm_cy + 3;
        }
        int bx = std::max(0, (cw - item_h) / 2);
        for (auto &it : items) {
            it.rc = {bx, y, bx + item_h, y + it.horz_size.cx};
            y += it.horz_size.cx;
        }
        if (active) {
            int cx = std::max(0, (cw - cap_w) / 2);
            int bottom = ch - 5;
            cap_rects[2] = {cx, bottom - cap_h, cx + cap_w, bottom};
            bottom -= cap_h + 2;
            cap_rects[1] = {cx, bottom - cap_h, cx + cap_w, bottom};
            bottom -= cap_h;
            cap_rects[0] = {cx, bottom - cap_h, cx + cap_w, bottom};
        }
    } else if (floating) {
        const int pad = 2;
        const int cap_sz = std::max(16, item_h - 2);
        const int cap_total = active ? (3 * cap_sz + 8) : 0;
        const int base_limit = std::max(cw - pad, 48);
        const int first_limit = active ? std::max(48, base_limit - cap_total) : base_limit;
        int x = pad;
        int y = pad;
        if (active) {
            int iy = y + std::max(0, (item_h - sm_cy) / 2);
            icon_rect = {x, iy, x + sm_cx, iy + sm_cy};
            x += sm_cx + 3;
        }
        for (auto &it : items) {
            const int row_limit = (y == pad) ? first_limit : base_limit;
            if (x > pad && x + it.horz_size.cx > row_limit) {
                x = pad;
                y += item_h;
            }
            it.rc = {x, y, x + it.horz_size.cx, y + item_h};
            x += it.horz_size.cx;
        }
        if (active) {
            int right = cw - 3;
            int cy = pad + std::max(0, (item_h - cap_sz) / 2);
            cap_rects[2] = {right - cap_sz, cy, right, cy + cap_sz};
            right -= cap_sz + 2;
            cap_rects[1] = {right - cap_sz, cy, right, cy + cap_sz};
            right -= cap_sz;
            cap_rects[0] = {right - cap_sz, cy, right, cy + cap_sz};
        }
    } else {
        // Match classic MFC 5.95 CMenuBar pixel geometry:
        // 2px top/bottom EDGE_ETCHED, 3px BDR_RAISEDINNER gripper at x=4..7, items start at x=11,
        // and full-size 22x21 caption buttons anchored cleanly on the right edge.
        const int cap_w = std::max(18, std::min(22, ch - 8));
        const int cap_h = std::max(17, std::min(21, ch - 9));
        const int y_item = std::max(2, (ch - item_h) / 2);
        int x = grip ? 11 : 4;
        if (active) {
            int iy = std::max(2, (ch - sm_cy) / 2);
            icon_rect = {x, iy, x + sm_cx, iy + sm_cy};
            x += sm_cx + 2;
        }
        for (auto &it : items) {
            it.rc = {x, y_item, x + it.horz_size.cx, y_item + item_h};
            x += it.horz_size.cx;
        }
        if (active) {
            int right = cw - 6;
            int cy = std::max(2, (ch - cap_h) / 2);
            cap_rects[2] = {right - cap_w, cy, right, cy + cap_h};
            right -= cap_w + 2;
            cap_rects[1] = {right - cap_w, cy, right, cy + cap_h};
            right -= cap_w;
            cap_rects[0] = {right - cap_w, cy, right, cy + cap_h};
        }
    }
    invalidate();
}

HICON MenuStrip::active_child_icon() const {
    if (!active || !IsWindow(active)) return nullptr;
    auto query = [](HWND w) -> HICON {
        if (!w || !IsWindow(w)) return nullptr;
        HICON h = reinterpret_cast<HICON>(SendMessageW(w, WM_GETICON, ICON_SMALL, 0));
        if (!h) h = reinterpret_cast<HICON>(SendMessageW(w, WM_GETICON, ICON_SMALL2, 0));
        if (!h) h = reinterpret_cast<HICON>(GetClassLongPtrW(w, GCLP_HICONSM));
        if (!h) h = reinterpret_cast<HICON>(SendMessageW(w, WM_GETICON, ICON_BIG, 0));
        if (!h) h = reinterpret_cast<HICON>(GetClassLongPtrW(w, GCLP_HICON));
        return h;
    };
    if (HICON h = query(active)) return h;
    if (HICON h = query(frame)) return h;
    return LoadIconW(nullptr, IDI_APPLICATION);
}

bool MenuStrip::slot_valid(int slot) const {
    if (slot == kIconSlot) return active != nullptr && !IsRectEmpty(&icon_rect);
    return slot >= 0 && slot < static_cast<int>(items.size()) && !items[slot].disabled;
}

int MenuStrip::hit_test_trackable(POINT pt) const {
    if (active && !IsRectEmpty(&icon_rect) && PtInRect(&icon_rect, pt)) return kIconSlot;
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        if (!items[i].disabled && PtInRect(&items[i].rc, pt)) return i;
    }
    return kNoSlot;
}

int MenuStrip::hit_test_caption(POINT pt) const {
    if (!active) return -1;
    for (int i = 0; i < 3; ++i) {
        if (!IsRectEmpty(&cap_rects[i]) && PtInRect(&cap_rects[i], pt)) return i;
    }
    return -1;
}

int MenuStrip::step_trackable(int from, bool prev) const {
    std::vector<int> order;
    order.reserve(items.size() + 1);
    if (active && !IsRectEmpty(&icon_rect)) order.push_back(kIconSlot);
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        if (!items[i].disabled) order.push_back(i);
    }
    if (order.empty()) return kNoSlot;
    auto it = std::find(order.begin(), order.end(), from);
    if (it == order.end()) return prev ? order.back() : order.front();
    const size_t idx = static_cast<size_t>(it - order.begin());
    const size_t next = prev ? (idx + order.size() - 1) % order.size() : (idx + 1) % order.size();
    return order[next];
}

void MenuStrip::invalidate() const {
    if (host && IsWindow(host)) InvalidateRect(host, nullptr, FALSE);
}

void MenuStrip::draw_icon(HDC dc) const {
    if (!active || IsRectEmpty(&icon_rect)) return;
    RECT frame_rc = icon_rect;
    InflateRect(&frame_rc, 1, 1);
    if (track_state == TrackState::Popup && cur_slot == kIconSlot) {
        DrawEdge(dc, &frame_rc, BDR_SUNKENOUTER, BF_RECT);
    } else if ((track_state == TrackState::Button && cur_slot == kIconSlot) ||
               (track_state != TrackState::Popup && hover_slot == kIconSlot)) {
        DrawEdge(dc, &frame_rc, BDR_RAISEDINNER, BF_RECT);
    }
    if (HICON icon = active_child_icon()) {
        const int off = (track_state == TrackState::Popup && cur_slot == kIconSlot) ? 1 : 0;
        DrawIconEx(dc, icon_rect.left + off, icon_rect.top + off, icon,
                   icon_rect.right - icon_rect.left, icon_rect.bottom - icon_rect.top,
                   0, nullptr, DI_NORMAL);
    }
}

void MenuStrip::draw_item(HDC dc, int index) const {
    const auto &it = items[index];
    RECT rc = it.rc;
    if (IsRectEmpty(&rc)) return;

    const bool pressed = (track_state == TrackState::Popup && cur_slot == index);
    const bool hot = !pressed && !it.disabled &&
                     ((track_state == TrackState::Button && cur_slot == index) ||
                      (track_state != TrackState::Popup && hover_slot == index));

    int dx = 0, dy = 0;
    if (pressed) {
        DrawEdge(dc, &rc, BDR_SUNKENOUTER, BF_RECT);
        dx = 1;
        dy = 1;
    } else if (hot) {
        DrawEdge(dc, &rc, BDR_RAISEDINNER, BF_RECT);
    }

    const COLORREF clr = (it.disabled || !frame_active) ? GetSysColor(COLOR_GRAYTEXT)
                                                        : GetSysColor(COLOR_MENUTEXT);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, clr);

    if (!vertical) {
        HGDIOBJ old_font = font_horz ? SelectObject(dc, font_horz) : nullptr;
        RECT tr = rc;
        OffsetRect(&tr, dx, dy);
        DrawTextW(dc, it.text.c_str(), static_cast<int>(it.text.size()), &tr,
                  DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        if (old_font) SelectObject(dc, old_font);
    } else {
        int prev_gm = SetGraphicsMode(dc, GM_ADVANCED);
        HGDIOBJ old_font = font_vert ? SelectObject(dc, font_vert) : nullptr;
        RECT tr{rc.right - v_inset + dx, rc.top + 5 + dy,
                rc.right - v_inset + dx + it.horz_size.cx, rc.top + 5 + dy + it.horz_size.cy};
        DrawTextW(dc, it.plain.c_str(), static_cast<int>(it.plain.size()), &tr,
                  DT_SINGLELINE | DT_NOCLIP | DT_NOPREFIX);
        if (old_font) SelectObject(dc, old_font);
        if (it.access_pos >= 0 && it.v_line_to > it.v_line_from) {
            HPEN pen = CreatePen(PS_SOLID, 1, clr);
            HGDIOBJ old_pen = SelectObject(dc, pen);
            int lx = rc.left + v_inset + dx;
            MoveToEx(dc, lx, rc.top + 5 + it.v_line_from + dy, nullptr);
            LineTo(dc, lx, rc.top + 5 + it.v_line_to + dy);
            SelectObject(dc, old_pen);
            DeleteObject(pen);
        }
        SetGraphicsMode(dc, prev_gm);
    }
}

void MenuStrip::draw_captions(HDC dc) const {
    if (!active) return;
    static constexpr UINT kFlags[3] = {DFCS_CAPTIONMIN, DFCS_CAPTIONRESTORE, DFCS_CAPTIONCLOSE};
    for (int i = 0; i < 3; ++i) {
        if (IsRectEmpty(&cap_rects[i])) continue;
        RECT rc = cap_rects[i];
        UINT st = kFlags[i];
        if (cap_down == i && cap_pushed) st |= DFCS_PUSHED;
        if (!frame_active) st |= DFCS_INACTIVE;
        DrawFrameControl(dc, &rc, DFC_CAPTION, st);
    }
}

LRESULT CALLBACK MenuStrip::msg_filter(int code, WPARAM wp, LPARAM lp) {
    if (code == MSGF_MENU && g_hook_strip && lp) {
        if (g_hook_strip->on_menu_input(*reinterpret_cast<MSG *>(lp))) return 1;
    }
    return CallNextHookEx(g_msg_hook, code, wp, lp);
}

bool MenuStrip::on_menu_input(MSG &m) {
    if (!host || !IsWindow(host) || !frame || !IsWindow(frame)) return false;

    switch (m.message) {
    case WM_MOUSEMOVE: {
        POINT pt = m.pt;
        ScreenToClient(host, &pt);
        if (pt.x != last_mouse.x || pt.y != last_mouse.y) {
            last_mouse = pt;
            int hit = hit_test_trackable(pt);
            if (hit != kNoSlot && hit != cur_slot) {
                next_slot = hit;
                loop_popup = true;
                PostMessageW(frame, WM_CANCELMODE, 0, 0);
            }
        }
        break;
    }
    case WM_LBUTTONDOWN: {
        POINT pt = m.pt;
        ScreenToClient(host, &pt);
        int hit = hit_test_trackable(pt);
        if (hit != kNoSlot && hit == cur_slot) {
            loop_popup = false;
            PostMessageW(frame, WM_CANCELMODE, 0, 0);
            return true;
        }
        if (hit_test_caption(pt) >= 0) {
            loop_popup = false;
            PostMessageW(frame, WM_CANCELMODE, 0, 0);
        }
        break;
    }
    case WM_KEYDOWN: {
        if (!vertical) {
            if ((m.wParam == VK_LEFT && process_left_arrow) ||
                (m.wParam == VK_RIGHT && process_right_arrow)) {
                int target = step_trackable(cur_slot, m.wParam == VK_LEFT);
                if (target != kNoSlot && target != cur_slot) {
                    next_slot = target;
                    loop_popup = true;
                    PostMessageW(frame, WM_CANCELMODE, 0, 0);
                    return true;
                }
            }
        }
        break;
    }
    case WM_SYSKEYDOWN:
        if (m.wParam == VK_MENU) ignore_alt_up = true;
        break;
    default:
        break;
    }
    return false;
}

void MenuStrip::popup_once(int slot) {
    if (!IsWindow(host) || !IsWindow(frame)) return;
    RECT rc_item{};
    if (slot == kIconSlot) {
        if (!active || !IsWindow(active)) return;
        rc_item = icon_rect;
    } else if (slot >= 0 && slot < static_cast<int>(items.size())) {
        rc_item = items[slot].rc;
    } else {
        return;
    }

    RECT rc_scr = rc_item;
    MapWindowPoints(host, nullptr, reinterpret_cast<POINT *>(&rc_scr), 2);

    UINT flags = TPM_LEFTBUTTON;
    int x = rc_scr.left;
    int y = rc_scr.bottom;
    if (vertical && dock_edge == 1) {
        flags |= TPM_LEFTALIGN | TPM_TOPALIGN | TPM_HORIZONTAL;
        x = rc_scr.right;
        y = rc_scr.top;
    } else if (vertical && dock_edge == 2) {
        flags |= TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_HORIZONTAL;
        x = rc_scr.left;
        y = rc_scr.top;
    } else if (!floating && dock_edge == 4) {
        flags |= TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_VERTICAL;
        x = rc_scr.left;
        y = rc_scr.top;
    } else {
        flags |= TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL;
        x = rc_scr.left;
        y = rc_scr.bottom;
    }

    TPMPARAMS tpm{sizeof(tpm), rc_scr};

    if (slot == kIconSlot) {
        HMENU sys = GetSystemMenu(active, FALSE);
        if (!sys || !IsMenu(sys)) return;
        EnableMenuItem(sys, SC_RESTORE, MF_BYCOMMAND | MF_ENABLED);
        EnableMenuItem(sys, SC_MAXIMIZE, MF_BYCOMMAND | MF_GRAYED);
        EnableMenuItem(sys, SC_SIZE, MF_BYCOMMAND | MF_GRAYED);
        EnableMenuItem(sys, SC_MOVE, MF_BYCOMMAND | MF_GRAYED);
        current_popup = sys;
        UINT cmd = static_cast<UINT>(TrackPopupMenuEx(sys, flags | TPM_RETURNCMD, x, y, frame, &tpm));
        current_popup = nullptr;
        if (cmd && IsWindow(active)) PostMessageW(active, WM_SYSCOMMAND, cmd, 0);
        return;
    }

    const auto &it = items[slot];
    if (!menu || !IsMenu(menu)) return;
    HMENU sub = GetSubMenu(menu, it.menu_pos);
    if (!sub) {
        if (it.cmd_id) PostMessageW(frame, WM_COMMAND, it.cmd_id, 0);
        return;
    }
    current_popup = sub;
    TrackPopupMenuEx(sub, flags, x, y, frame, &tpm);
    current_popup = nullptr;
}

void MenuStrip::track_popup(int slot) {
    if (design_mode || track_state == TrackState::Popup || !slot_valid(slot)) return;
    if (!IsWindow(host) || !IsWindow(frame)) return;

    cur_slot = slot;
    loop_popup = true;

    while (loop_popup && IsWindow(host) && IsWindow(frame) && slot_valid(cur_slot)) {
        loop_popup = false;
        next_slot = kNoSlot;
        track_state = TrackState::Popup;
        hover_slot = kNoSlot;
        process_left_arrow = true;
        process_right_arrow = true;

        POINT cur{};
        GetCursorPos(&cur);
        ScreenToClient(host, &cur);
        last_mouse = cur;

        invalidate();
        UpdateWindow(host);

        g_hook_strip = this;
        g_msg_hook = SetWindowsHookExW(WH_MSGFILTER, msg_filter, nullptr, GetCurrentThreadId());

        popup_once(cur_slot);

        if (g_msg_hook) {
            UnhookWindowsHookEx(g_msg_hook);
            g_msg_hook = nullptr;
        }
        if (g_hook_strip == this) g_hook_strip = nullptr;

        if (loop_popup && slot_valid(next_slot)) {
            cur_slot = next_slot;
        } else {
            loop_popup = false;
        }
    }

    track_state = TrackState::None;
    cur_slot = kNoSlot;
    hover_slot = kNoSlot;
    current_popup = nullptr;
    if (IsWindow(host)) {
        POINT cur{};
        GetCursorPos(&cur);
        ScreenToClient(host, &cur);
        RECT r{};
        GetClientRect(host, &r);
        if (PtInRect(&r, cur)) hover_slot = hit_test_trackable(cur);
        invalidate();
    }
}

void MenuStrip::on_menu_select(WPARAM wp, LPARAM lp) {
    if (track_state != TrackState::Popup) return;
    const UINT flags = HIWORD(wp);
    HMENU hm = reinterpret_cast<HMENU>(lp);
    if (flags == 0xFFFF && !hm) return;
    process_right_arrow = (flags & MF_POPUP) == 0;
    process_left_arrow = (hm == current_popup);
}

void MenuStrip::on_frame_nc_activate(bool active_state) {
    if (frame_active == active_state) return;
    frame_active = active_state;
    if (!frame_active) {
        hover_slot = kNoSlot;
        if (track_state == TrackState::Button) {
            track_state = TrackState::None;
            cur_slot = kNoSlot;
        }
    }
    invalidate();
    if (host && IsWindow(host)) UpdateWindow(host);
}

bool MenuStrip::mnemonic(WPARAM key) {
    if (design_mode || track_state == TrackState::Popup) return false;
    const wchar_t upper = static_cast<wchar_t>(std::towupper(static_cast<wchar_t>(key)));
    if (upper == L'-' && active && !IsRectEmpty(&icon_rect)) {
        track_popup(kIconSlot);
        return true;
    }
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        if (!items[i].disabled && items[i].access_key && items[i].access_key == upper) {
            track_popup(i);
            return true;
        }
    }
    return false;
}

bool MenuStrip::open_first() {
    if (design_mode || track_state == TrackState::Popup) return false;
    int target = step_trackable(kNoSlot, false);
    if (target == kNoSlot) return false;
    track_popup(target);
    return true;
}

void MenuStrip::paint_to(HDC dc) const {
    RECT rc{};
    GetClientRect(host, &rc);
    const int w = std::max<int>(1, rc.right - rc.left);
    const int h = std::max<int>(1, rc.bottom - rc.top);

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = mem ? CreateCompatibleBitmap(dc, w, h) : nullptr;
    HGDIOBJ old_bmp = (mem && bmp) ? SelectObject(mem, bmp) : nullptr;
    HDC target = (mem && bmp) ? mem : dc;

    FillRect(target, &rc, GetSysColorBrush(COLOR_BTNFACE));
    if (!floating) {
        RECT border = rc;
        if (!vertical) {
            DrawEdge(target, &border, EDGE_ETCHED, BF_TOP | BF_BOTTOM);
            if (show_gripper) {
                RECT grip{4, 4, 7, std::max<LONG>(4, rc.bottom - 4)};
                DrawEdge(target, &grip, BDR_RAISEDINNER, BF_RECT);
            }
        } else {
            DrawEdge(target, &border, EDGE_ETCHED, BF_LEFT | BF_RIGHT);
            if (show_gripper) {
                RECT grip{4, 4, std::max<LONG>(4, rc.right - 4), 7};
                DrawEdge(target, &grip, BDR_RAISEDINNER, BF_RECT);
            }
        }
    }
    draw_icon(target);
    for (int i = 0; i < static_cast<int>(items.size()); ++i) draw_item(target, i);
    draw_captions(target);

    if (mem && bmp) {
        BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old_bmp);
        DeleteObject(bmp);
        DeleteDC(mem);
    } else if (mem) {
        DeleteDC(mem);
    }
}

bool MenuStrip::handle_host_message(UINT msg, WPARAM wp, LPARAM lp, LRESULT &out) {
    switch (msg) {
    case WM_ERASEBKGND:
        out = 1;
        return true;

    case WM_PRINTCLIENT: {
        if (wp) paint_to(reinterpret_cast<HDC>(wp));
        out = 0;
        return true;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(host, &ps);
        paint_to(dc);
        EndPaint(host, &ps);
        out = 0;
        return true;
    }

    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
        rebuild_metrics();
        return false;

    case WM_MOUSEMOVE: {
        if (design_mode) return false;
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        if (cap_down >= 0) {
            bool pushed = (hit_test_caption(pt) == cap_down);
            if (pushed != cap_pushed) {
                cap_pushed = pushed;
                invalidate();
            }
            out = 0;
            return true;
        }
        if (!tracking_mouse) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, host, 0};
            if (TrackMouseEvent(&tme)) tracking_mouse = true;
        }
        int hit = hit_test_trackable(pt);
        if (hit != hover_slot) {
            hover_slot = hit;
            invalidate();
        }
        out = 0;
        return true;
    }

    case WM_MOUSELEAVE:
        tracking_mouse = false;
        if (hover_slot != kNoSlot) {
            hover_slot = kNoSlot;
            invalidate();
        }
        out = 0;
        return true;

    case WM_LBUTTONDOWN: {
        if (design_mode) return false;
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        int cap = hit_test_caption(pt);
        if (cap >= 0) {
            cap_down = cap;
            cap_pushed = true;
            SetCapture(host);
            invalidate();
            out = 0;
            return true;
        }
        int hit = hit_test_trackable(pt);
        if (hit != kNoSlot) {
            track_popup(hit);
            out = 0;
            return true;
        }
        return false;
    }

    case WM_LBUTTONUP: {
        if (design_mode || cap_down < 0) return false;
        POINT pt{static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))};
        int idx = cap_down;
        bool fire = (hit_test_caption(pt) == idx);
        cap_down = -1;
        cap_pushed = false;
        if (GetCapture() == host) ReleaseCapture();
        invalidate();
        if (fire && active && IsWindow(active)) {
            static constexpr WPARAM kCmds[3] = {SC_MINIMIZE, SC_RESTORE, SC_CLOSE};
            PostMessageW(active, WM_SYSCOMMAND, kCmds[idx], 0);
        }
        out = 0;
        return true;
    }

    case WM_CAPTURECHANGED:
        if (cap_down >= 0) {
            cap_down = -1;
            cap_pushed = false;
            invalidate();
        }
        return false;

    default:
        return false;
    }
}
} // namespace workspace
