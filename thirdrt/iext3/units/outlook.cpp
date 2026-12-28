#include "controls.hpp"
#include <windowsx.h>
namespace iext3 {
namespace {
COLORREF color(int value, int fallback) {
    return value == -16777216 ? GetSysColor(fallback) : static_cast<COLORREF>(value);
}
} // namespace
std::vector<Row> Outlook::rows() {
    RECT r{};
    GetClientRect(window, &r);
    std::vector<Row> result;
    int top = 0, h = std::max(12, num(FolderHeight));
    int count = int(std::count_if(folders.begin(), folders.end(), [](auto &f) { return !f.hidden; }));
    int available = std::max(0, int(r.bottom) - h * count);
    int selected = num(FolderIndex);
    for (int i = 0; i < int(folders.size()); i++) {
        auto &f = folders[i];
        if (f.hidden)
            continue;
        result.push_back({{0, top, r.right, top + h}, i, -1});
        top += h;
        if (i != selected)
            continue;
        if (!f.child) {
            int row_height = num(RangeStyle) ? std::max(20L, small_icons.size().cy + 4)
                                             : std::max(38L, large_icons.size().cy + 22);
            int limit = top + available, y = top - scroll_offset;
            for (int j = 0; j < int(f.items.size()); j++) {
                if (f.items[j].hidden)
                    continue;
                if (y >= top && y + row_height <= limit)
                    result.push_back({{0, y, r.right, y + row_height}, i, j});
                y += row_height;
            }
        }
        top += available;
    }
    return result;
}
void Outlook::reset_backbuffer() {
    if (backbuf_dc) {
        if (backbuf_old)
            SelectObject(backbuf_dc, backbuf_old);
        DeleteDC(backbuf_dc);
        backbuf_dc = nullptr;
        backbuf_old = nullptr;
    }
    if (backbuf_bmp) {
        DeleteObject(backbuf_bmp);
        backbuf_bmp = nullptr;
    }
    backbuf_w = backbuf_h = 0;
}
void Outlook::refresh() {
    RECT r{};
    GetClientRect(window, &r);
    auto layout = rows();
    int h = std::max(12, num(FolderHeight));
    int count = int(std::count_if(folders.begin(), folders.end(), [](auto &v) { return !v.hidden; }));
    int active = num(FolderIndex);
    for (int idx = 0; idx < int(folders.size()); ++idx) {
        auto &f = folders[idx];
        if (!IsWindow(f.child))
            continue;
        if (f.hidden || idx != active) {
            if (IsWindowVisible(f.child))
                ShowWindow(f.child, SW_HIDE);
        }
    }
    for (auto &row : layout)
        if (row.item == -1 && row.folder == active) {
            auto &f = folders[row.folder];
            if (!IsWindow(f.child))
                continue;
            const int cx = 0;
            const int cy = row.rect.bottom;
            const int cw = r.right;
            const int ch = std::max(0L, r.bottom - LONG(count * h));
            RECT cur{};
            GetWindowRect(f.child, &cur);
            MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<LPPOINT>(&cur), 2);
            if (!IsWindowVisible(f.child) || cur.left != cx || cur.top != cy ||
                (cur.right - cur.left) != cw || (cur.bottom - cur.top) != ch) {
                SetWindowPos(f.child, nullptr, cx, cy, cw, ch,
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }
        }
    InvalidateRect(window, nullptr, FALSE);
}
void Outlook::apply(int p) {
    if (p < 0 || p == Items)
        unpack();
    if (p < 0 || p == FolderFont)
        set_font(FolderFont);
    if (p < 0 || p == ItemFont)
        update_font(window, item_font, blob(ItemFont));
    if (p < 0 || p == BigImageList)
        large_icons.load(blob(BigImageList));
    if (p < 0 || p == SmallImageList)
        small_icons.load(blob(SmallImageList));
    if (p < 0 || p == FolderIcon)
        folders_icons.load(blob(FolderIcon));
    if (p < 0 || p == FolderBackImage)
        background.load(blob(FolderBackImage));
    if (p == FolderIndex) {
        scroll_offset = 0;
        num(ItemIndex) = -1;
        fire(1, {num(FolderIndex)});
    }
    if (p == ItemIndex)
        fire(0, {num(FolderIndex), num(ItemIndex)});
    refresh();
}
void Outlook::snapshot(int p) {
    if (p == Items && dirty)
        pack();
}
void Outlook::select(int fi, int ii) {
    auto f = at(folders, fi);
    if (!f || f->hidden || f->disabled)
        return;
    bool changed = false;
    if (num(FolderIndex) != fi) {
        num(FolderIndex) = fi;
        num(ItemIndex) = -1;
        scroll_offset = 0;
        changed = true;
        fire(1, {fi});
    }
    if (auto i = at(f->items, ii); i && !i->hidden && !i->disabled) {
        if (num(ItemIndex) != ii)
            changed = true;
        num(ItemIndex) = ii;
        fire(0, {fi, ii});
    }
    if (changed && IsWindow(window))
        refresh();
}
void Outlook::paint_content(HDC dc, const RECT &client, const RECT &clip) {
    auto fill = [&](const RECT &rc, COLORREF c) {
        SetDCBrushColor(dc, c);
        FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    };
    fill(clip, color(num(BackColor), COLOR_APPWORKSPACE));
    SetBkMode(dc, TRANSPARENT);
    (void)client;
    for (auto &row : rows()) {
        RECT visible{};
        if (!IntersectRect(&visible, &row.rect, &clip))
            continue;
        auto &f = folders[row.folder];
        bool head = row.item < 0,
             selected = num(FolderIndex) == row.folder && (head || num(ItemIndex) == row.item);
        auto &item = head ? static_cast<Item &>(f) : f.items[row.item];
        bool hot = hover_folder == row.folder && hover_item == row.item;
        auto rc = row.rect;
        int flags = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
        if (head) {
            fill(rc, color(num(selected ? FolderSelBgColor
                               : hot    ? FolderBgHoverColor
                                        : FolderBgColor),
                           COLOR_BTNFACE));
            int img = f.background[(hot ? 2 : 0) + (selected ? 1 : 0)];
            if (img >= 0 && background.handle)
                ImageList_DrawEx(background.handle, img, dc, rc.left, rc.top, rc.right - rc.left,
                                 rc.bottom - rc.top, CLR_NONE, CLR_NONE, ILD_NORMAL);
            if (!num(FlatStyle))
                DrawEdge(dc, &rc, selected ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | BF_ADJUST);
            if (img < 0 || num(ShowIconOnImage))
                folders_icons.draw(dc, f.icon, rc.left + 3, (rc.top + rc.bottom - folders_icons.size().cy) / 2);
            if (f.icon >= 0)
                rc.left += folders_icons.size().cx + 4;
            flags |= DT_CENTER;
            if (img >= 0 && !num(ShowTextOnImage))
                continue;
        } else {
            if (selected)
                fill(rc, GetSysColor(COLOR_HIGHLIGHT));
            auto &images = num(RangeStyle) ? small_icons : large_icons;
            auto sz = images.size();
            if (num(RangeStyle)) {
                images.draw(dc, item.icon, rc.left + 4, (rc.top + rc.bottom - sz.cy) / 2);
                rc.left += sz.cx + 8;
            } else {
                images.draw(dc, item.icon, (rc.left + rc.right - sz.cx) / 2, rc.top + 2);
                if (images.handle)
                    rc.top += sz.cy;
                flags |= DT_CENTER;
            }
        }
        SelectObject(dc, (head ? font : item_font) ? (head ? font : item_font) : GetStockObject(DEFAULT_GUI_FONT));
        int prop = head ? (selected ? FolderSelTextColor
                           : hot    ? FolderTextHoverColor
                                    : FolderTextColor)
                        : (selected ? ItemSelTextColor
                           : hot    ? ItemTextHoverColor
                                    : ItemTextColor);
        SetTextColor(dc, item.disabled
                             ? GetSysColor(COLOR_GRAYTEXT)
                             : color(num(prop), selected && !head ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT));
        auto label = edk::os::u8_to_os_string(item.text);
        DrawTextW(dc, label.c_str(), -1, &rc, flags);
    }
}
void Outlook::paint_buffered(HDC target, const RECT &paint_rect, bool use_cache) {
    if (!target)
        return;
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0)
        return;

    RECT clip{};
    if (!IntersectRect(&clip, &client, &paint_rect))
        return;
    const int cw = clip.right - clip.left;
    const int ch = clip.bottom - clip.top;
    if (cw <= 0 || ch <= 0)
        return;

    if (use_cache) {
        if (!backbuf_dc || !backbuf_bmp || backbuf_w != width || backbuf_h != height) {
            reset_backbuffer();
            if (HDC mem = CreateCompatibleDC(target)) {
                if (HBITMAP bmp = CreateCompatibleBitmap(target, width, height)) {
                    backbuf_dc = mem;
                    backbuf_bmp = bmp;
                    backbuf_old = SelectObject(mem, bmp);
                    backbuf_w = width;
                    backbuf_h = height;
                } else {
                    DeleteDC(mem);
                }
            }
        }
        if (backbuf_dc && backbuf_bmp) {
            int saved = SaveDC(backbuf_dc);
            IntersectClipRect(backbuf_dc, clip.left, clip.top, clip.right, clip.bottom);
            paint_content(backbuf_dc, client, clip);
            BitBlt(target, clip.left, clip.top, cw, ch, backbuf_dc, clip.left, clip.top, SRCCOPY);
            if (saved)
                RestoreDC(backbuf_dc, saved);
            return;
        }
    } else {
        if (HDC mem = CreateCompatibleDC(target)) {
            if (HBITMAP bmp = CreateCompatibleBitmap(target, width, height)) {
                HGDIOBJ old_bmp = SelectObject(mem, bmp);
                int saved = SaveDC(mem);
                IntersectClipRect(mem, clip.left, clip.top, clip.right, clip.bottom);
                paint_content(mem, client, clip);
                BitBlt(target, clip.left, clip.top, cw, ch, mem, clip.left, clip.top, SRCCOPY);
                if (saved)
                    RestoreDC(mem, saved);
                SelectObject(mem, old_bmp);
                DeleteObject(bmp);
                DeleteDC(mem);
                return;
            }
            DeleteDC(mem);
        }
    }

    int saved = SaveDC(target);
    IntersectClipRect(target, clip.left, clip.top, clip.right, clip.bottom);
    paint_content(target, client, clip);
    if (saved)
        RestoreDC(target, saved);
}
Reply Outlook::message(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && w == VK_F2) {
        edit_name();
        return 0;
    }
    if (m == WM_CAPTURECHANGED) {
        drag_folder = drag_item = -1;
    }
    if (m == WM_LBUTTONUP && drag_item >= 0) {
        int f = drag_folder, src = drag_item;
        drag_folder = drag_item = -1;
        ReleaseCapture();
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        if (abs(pt.x - drag_origin.x) >= GetSystemMetrics(SM_CXDRAG) ||
            abs(pt.y - drag_origin.y) >= GetSystemMetrics(SM_CYDRAG)) {
            for (auto row : rows())
                if (row.folder == f && row.item >= 0 && row.item != src && PtInRect(&row.rect, pt)) {
                    if (fire(4, {f, src})) {
                        auto folder = at(folders, f);
                        if (folder && at(folder->items, src) && at(folder->items, row.item)) {
                            auto &items = folder->items;
                            Item item = std::move(items[src]);
                            items.erase(items.begin() + src);
                            items.insert(items.begin() + row.item, std::move(item));
                            num(ItemIndex) = row.item;
                            dirty = true;
                            refresh();
                        }
                    }
                    break;
                }
        }
        return 0;
    }
    if (m == WM_SIZE) {
        refresh();
        return {};
    }
    if (m == WM_MOUSEWHEEL) {
        if (auto f = at(folders, num(FolderIndex))) {
            int h = num(RangeStyle) ? std::max(20L, small_icons.size().cy + 4)
                                    : std::max(38L, large_icons.size().cy + 22);
            int next = std::clamp(scroll_offset - (GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA) * h, 0,
                                  std::max(0, (int(f->items.size()) - 1) * h));
            if (next != scroll_offset) {
                scroll_offset = next;
                refresh();
            }
        }
        return 0;
    }
    auto invalidate_row = [&](const std::vector<Row> &layout, int f, int i) {
        if (f < 0)
            return;
        for (const auto &row : layout) {
            if (row.folder == f && row.item == i) {
                InvalidateRect(window, &row.rect, FALSE);
                return;
            }
        }
        InvalidateRect(window, nullptr, FALSE);
    };
    if (m == WM_MOUSEMOVE || m == WM_LBUTTONDOWN || m == WM_RBUTTONUP || m == WM_LBUTTONDBLCLK) {
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        auto layout = rows();
        const Row *hit = nullptr;
        for (const auto &row : layout) {
            if (PtInRect(&row.rect, pt)) {
                hit = &row;
                break;
            }
        }
        if (m == WM_MOUSEMOVE) {
            int f = hit ? hit->folder : -1;
            int i = hit ? hit->item : -1;
            if (!tracking_mouse) {
                TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, window, 0};
                tracking_mouse = TrackMouseEvent(&e) != FALSE;
            }
            if (hover_folder != f || hover_item != i) {
                int old_f = hover_folder, old_i = hover_item;
                hover_folder = f;
                hover_item = i;
                if (f >= 0)
                    tooltip.show(window, i < 0 ? folders[f].tip : folders[f].items[i].tip);
                else
                    tooltip.show(window, {});
                invalidate_row(layout, old_f, old_i);
                invalidate_row(layout, f, i);
            }
            return 0;
        }
        if (hit) {
            int f = hit->folder, i = hit->item;
            if (m == WM_LBUTTONDOWN) {
                SetFocus(window);
                if (i < 0)
                    fire(5, {f});
                select(f, i);
                if (IsWindow(window)) {
                    int next_f = -1, next_i = -1;
                    for (const auto &row : rows()) {
                        if (PtInRect(&row.rect, pt)) {
                            next_f = row.folder;
                            next_i = row.item;
                            break;
                        }
                    }
                    if (hover_folder != next_f || hover_item != next_i) {
                        hover_folder = next_f;
                        hover_item = next_i;
                        if (next_f >= 0)
                            tooltip.show(window,
                                         next_i < 0 ? folders[next_f].tip : folders[next_f].items[next_i].tip);
                        else
                            tooltip.show(window, {});
                        InvalidateRect(window, nullptr, FALSE);
                    }
                    auto selected = at(folders, f);
                    if (selected && at(selected->items, i) && !selected->items[i].disabled) {
                        drag_folder = f;
                        drag_item = i;
                        drag_origin = pt;
                        SetCapture(window);
                    }
                }
            } else if (m == WM_RBUTTONUP) {
                if (i < 0)
                    fire(6, {f});
                else
                    fire(7, {f, i});
            } else if (m == WM_LBUTTONDBLCLK && i >= 0) {
                fire(8, {f, i});
            }
        }
        return 0;
    }
    if (m == WM_MOUSELEAVE) {
        tracking_mouse = false;
        if (hover_folder != -1 || hover_item != -1) {
            int old_f = hover_folder, old_i = hover_item;
            hover_folder = hover_item = -1;
            tooltip.show(window, {});
            invalidate_row(rows(), old_f, old_i);
        }
        return 0;
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_DISPLAYCHANGE) {
        reset_backbuffer();
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (m == WM_SYSCOLORCHANGE || m == WM_THEMECHANGED || m == WM_ENABLE) {
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    }
    if (m == WM_SETFONT) {
        auto res = DefSubclassProc(window, m, w, FALSE);
        if (LOWORD(l))
            InvalidateRect(window, nullptr, FALSE);
        return res;
    }
    if (m == WM_SETTEXT || m == WM_UPDATEUISTATE)
        return DefWindowProcW(window, m, w, l);
    if (m == WM_PRINTCLIENT) {
        RECT client{};
        GetClientRect(window, &client);
        paint_buffered(reinterpret_cast<HDC>(w), client, false);
        return 0;
    }
    if (m != WM_PAINT)
        return {};
    PAINTSTRUCT ps{};
    if (HDC dc = BeginPaint(window, &ps)) {
        if (!IsRectEmpty(&ps.rcPaint))
            paint_buffered(dc, ps.rcPaint, true);
    }
    EndPaint(window, &ps);
    return 0;
}
} // namespace iext3