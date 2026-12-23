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
void Outlook::refresh() {
    RECT r{};
    GetClientRect(window, &r);
    auto layout = rows();
    int h = std::max(12, num(FolderHeight));
    for (auto &row : layout)
        if (row.item == -1) {
            auto &f = folders[row.folder];
            if (!IsWindow(f.child))
                continue;
            if (row.folder != num(FolderIndex)) {
                ShowWindow(f.child, SW_HIDE);
                continue;
            }
            auto count = std::count_if(folders.begin(), folders.end(), [](auto &v) { return !v.hidden; });
            SetWindowPos(f.child, nullptr, 0, row.rect.bottom, r.right, std::max(0L, r.bottom - LONG(count * h)),
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    InvalidateRect(window, nullptr, TRUE);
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
    if (num(FolderIndex) != fi) {
        num(FolderIndex) = fi;
        num(ItemIndex) = -1;
        scroll_offset = 0;
        fire(1, {fi});
    }
    if (auto i = at(f->items, ii); i && !i->hidden && !i->disabled) {
        num(ItemIndex) = ii;
        fire(0, {fi, ii});
    }
    refresh();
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
            scroll_offset = std::clamp(scroll_offset - (GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA) * h, 0,
                                       std::max(0, (int(f->items.size()) - 1) * h));
            refresh();
        }
        return 0;
    }
    if (m == WM_MOUSEMOVE || m == WM_LBUTTONDOWN || m == WM_RBUTTONUP || m == WM_LBUTTONDBLCLK) {
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        for (auto &row : rows())
            if (PtInRect(&row.rect, pt)) {
                int f = row.folder, i = row.item;
                if (m == WM_LBUTTONDOWN) {
                    SetFocus(window);
                    if (i < 0)
                        fire(5, {f});
                    select(f, i);
                    auto selected = at(folders, f);
                    if (selected && at(selected->items, i) && !selected->items[i].disabled && IsWindow(window)) {
                        drag_folder = f;
                        drag_item = i;
                        drag_origin = pt;
                        SetCapture(window);
                    }
                } else if (m == WM_RBUTTONUP) {
                    if (i < 0)
                        fire(6, {f});
                    else
                        fire(7, {f, i});
                } else if (m == WM_LBUTTONDBLCLK && i >= 0)
                    fire(8, {f, i});
                else if (m == WM_MOUSEMOVE && (hover_folder != f || hover_item != i)) {
                    tooltip.show(window, i < 0 ? folders[f].tip : folders[f].items[i].tip);
                    hover_folder = f;
                    hover_item = i;
                    InvalidateRect(window, nullptr, FALSE);
                    TRACKMOUSEEVENT e{sizeof e, TME_LEAVE, window, 0};
                    TrackMouseEvent(&e);
                }
                break;
            }
        return 0;
    }
    if (m == WM_MOUSELEAVE) {
        hover_folder = hover_item = -1;
        InvalidateRect(window, nullptr, FALSE);
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m != WM_PAINT)
        return {};
    PAINTSTRUCT ps{};
    auto dc = BeginPaint(window, &ps);
    RECT client{};
    GetClientRect(window, &client);
    auto fill = [&](const RECT &rc, COLORREF c) {
        SetDCBrushColor(dc, c);
        FillRect(dc, &rc, (HBRUSH)GetStockObject(DC_BRUSH));
    };
    fill(client, color(num(BackColor), COLOR_APPWORKSPACE));
    SetBkMode(dc, TRANSPARENT);
    for (auto &row : rows()) {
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
    EndPaint(window, &ps);
    return 0;
}
} // namespace iext3