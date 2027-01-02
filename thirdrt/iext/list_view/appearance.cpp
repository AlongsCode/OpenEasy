#include "../units/native.hpp"
#include "window.hpp"
#include <shlwapi.h>

namespace iext::list_view {
namespace {
constexpr DWORD view_styles[] = {LVS_ICON, LVS_SMALLICON, LVS_LIST, LVS_REPORT};

DWORD extended_style(const Properties& p) {
    DWORD style = LVS_EX_SUBITEMIMAGES | LVS_EX_INFOTIP | LVS_EX_DOUBLEBUFFER;
    if (p.view == 3) {
        if (p.fullRow) style |= LVS_EX_FULLROWSELECT;
        if (p.grid) style |= LVS_EX_GRIDLINES;
        if (!p.noHeader && p.dragColumns) style |= LVS_EX_HEADERDRAGDROP;
    }
    if (p.hotTrack) {
        style |= LVS_EX_TRACKSELECT | LVS_EX_ONECLICKACTIVATE;
        if (p.underlineHot) style |= LVS_EX_UNDERLINEHOT;
        if (p.underlineCold) style |= LVS_EX_UNDERLINECOLD;
    }
    if (p.checkBoxes) style |= LVS_EX_CHECKBOXES;
    if (p.flatScroll) style |= LVS_EX_FLATSB;
    return style;
}

COLORREF background(COLORREF color) {
    return color == CLR_DEFAULT ? GetSysColor(COLOR_BTNFACE) : color;
}

class ItemRedrawPause {
public:
    explicit ItemRedrawPause(const Window& list)
        : list_(list), paused_(IsWindowVisible(list.window) && !GetPropW(list.window, L"SysSetRedraw")) {
        if (paused_) SendMessageW(list_.window, WM_SETREDRAW, FALSE, 0);
    }

    ~ItemRedrawPause() {
        if (!paused_ || window_state(list_.window).get() != &list_) return;
        SendMessageW(list_.window, WM_SETREDRAW, TRUE, 0);
        RedrawWindow(list_.window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    }

private:
    const Window& list_;
    const bool paused_;
};

} // namespace

DWORD list_style(const Properties& p) {
    DWORD style = WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | view_styles[std::clamp(p.view, 0, 3)];
    if (p.view <= 1) {
        if (p.align == 1) style |= LVS_ALIGNLEFT;
        if (p.autoArrange) style |= LVS_AUTOARRANGE;
        if (!p.wrapText) style |= LVS_NOLABELWRAP;
    }
    if (p.view == 3) {
        if (p.noHeader) style |= LVS_NOCOLUMNHEADER;
        else if (!p.clickableHeader) style |= LVS_NOSORTHEADER;
    }
    if (p.editable) style |= LVS_EDITLABELS;
    if (p.sort == 1) style |= LVS_SORTASCENDING;
    if (p.sort == 2) style |= LVS_SORTDESCENDING;
    if (p.singleSelect) style |= LVS_SINGLESEL;
    if (p.showSelection) style |= LVS_SHOWSELALWAYS;
    return style;
}

Window::~Window() {
    if (font) DeleteObject(font);
    if (headerImages) ImageList_Destroy(headerImages);
    if (savedCheckImages) ImageList_Destroy(savedCheckImages);
}

void Window::set_border() const { units::set_border(window, props.border); }
void Window::set_font() { units::update_font(window, font, props.font); }
using units::load_images;

void Window::set_images(Property target) {
    auto header = ListView_GetHeader(window);
    if (target == Property::HeaderImages) {
        auto next = load_images(props.headerImages);
        if (next) ImageList_SetBkColor(next, background(CLR_DEFAULT));
        if (header) Header_SetImageList(header, next);
        if (auto old = std::exchange(headerImages, next)) ImageList_Destroy(old);
        if (props.view == 3) ListView_Scroll(window, 0, 0);
        return;
    }
    const bool state = target == Property::StateImages;
    auto next = load_images(state ? props.stateImages : props.images);
    const bool keep_default = state && props.checkBoxes && next && !savedCheckImages;
    if (state && props.checkBoxes && !next) {
        if (!savedCheckImages) return;
        next = std::exchange(savedCheckImages, nullptr);
    }
    auto old = ListView_SetImageList(window, next, state ? LVSIL_STATE : props.view == 0 ? LVSIL_NORMAL : LVSIL_SMALL);
    if (header && !state) Header_SetImageList(header, headerImages);
    if (keep_default) savedCheckImages = old;
    else if (old && old != next) ImageList_Destroy(old);
    if (props.view == 3) ListView_Scroll(window, 0, 0);
}

void Window::fill_columns() {
    if (props.view != 3) return;
    int index = 0;
    for (const auto& c : read_columns(props.columns)) {
        auto title = edk::os::to_wide(c.title);
        LVCOLUMNW col{};
        col.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
        col.fmt = alignment(c.alignment) | (c.imageOnRight ? LVCFMT_BITMAP_ON_RIGHT : 0);
        if (c.image >= 0) {
            col.mask |= LVCF_IMAGE;
            col.fmt |= LVCFMT_IMAGE;
        }
        col.iImage = c.image;
        col.cx = c.width;
        col.iSubItem = index;
        col.pszText = title.data();
        ListView_InsertColumn(window, index, &col);
        ++index;
    }
}

void Window::fill_items() {
    const auto rows = read_items(props.items);
    const ItemRedrawPause redraw(*this);
    ListView_DeleteAllItems(window);
    const auto count = std::ranges::count_if(rows, [](const Item& item) { return !item.subItem; });
    // 实体列表框用 LVM_SETITEMCOUNT 预分配，实际表项仍由 INSERTITEM 建立。
    if (count) ListView_SetItemCount(window, static_cast<int>(count));
    int row = -1, next = 0, subItem = 0;
    for (const auto& entry : rows) {
        auto title = edk::os::to_wide(entry.title);
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_IMAGE;
        item.pszText = title.data();
        item.iImage = entry.image;
        if (entry.subItem) {
            if (row >= 0) set_item(row, ++subItem, item);
            continue;
        }
        subItem = 0;
        item.mask |= LVIF_PARAM | LVIF_INDENT;
        item.iItem = next;
        item.lParam = entry.data;
        item.iIndent = entry.indent;
        if (entry.stateImage >= 0 && entry.stateImage <= 14) {
            item.mask |= LVIF_STATE;
            item.stateMask = LVIS_STATEIMAGEMASK;
            item.state = INDEXTOSTATEIMAGEMASK(entry.stateImage + 1);
        }
        row = ListView_InsertItem(window, &item);
        if (row >= 0) {
            ++next;
            if (!entry.tip.empty()) {
                if (static_cast<size_t>(row) >= tips.size()) tips.resize(static_cast<size_t>(row) + 1);
                tips[row] = edk::os::to_wide(entry.tip);
            }
        }
    }
}

void Window::select_current() const {
    if (!props.singleSelect) return;
    if (props.current < 0) {
        ListView_SetItemState(window, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    } else {
        ListView_SetItemState(window, props.current, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
}

void Window::initialize() {
    ListView_SetUnicodeFormat(window, TRUE);
    ListView_SetExtendedListViewStyle(window, extended_style(props));
    set_border();
    set_font();
    if (!props.images.empty()) set_images(Property::Images);
    if (!props.stateImages.empty()) set_images(Property::StateImages);
    if (props.view == 3) set_images(Property::HeaderImages);
    if (props.hotTrack)
        ListView_SetHotCursor(window, LoadCursorW(nullptr, props.handCursor ? IDC_HAND : IDC_ARROW));
    ListView_SetTextColor(window, props.textColor);
    ListView_SetTextBkColor(window, background(props.textBackColor));
    ListView_SetBkColor(window, background(props.backColor));
    fill_columns();
    fill_items();
    select_current();
}

bool Window::update(Property p) {
    switch (p) {
    case Property::Border: set_border(); break;
    case Property::TextColor: ListView_SetTextColor(window, props.textColor); break;
    case Property::TextBackColor: ListView_SetTextBkColor(window, background(props.textBackColor)); break;
    case Property::BackColor: ListView_SetBkColor(window, background(props.backColor)); break;
    case Property::Font: set_font(); break;
    case Property::Images: case Property::HeaderImages: case Property::StateImages: set_images(p); break;
    case Property::Current: select_current(); break;
    case Property::Items: fill_items(); return false;
    case Property::WrapText:
    case Property::NoHeader:
    case Property::SingleSelect:
    case Property::ShowSelection:
    case Property::Editable: {
        auto style = GetWindowLongW(window, GWL_STYLE);
        const DWORD mask =
            p == Property::WrapText ? LVS_NOLABELWRAP :
            p == Property::NoHeader ? LVS_NOCOLUMNHEADER :
            p == Property::SingleSelect ? LVS_SINGLESEL :
            p == Property::ShowSelection ? LVS_SHOWSELALWAYS : LVS_EDITLABELS;
        SetWindowLongW(window, GWL_STYLE, (style & ~mask) | (list_style(props) & mask));
        break;
    }
    case Property::FullRow: case Property::Grid: case Property::DragColumns: {
        constexpr auto mask = LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_HEADERDRAGDROP;
        ListView_SetExtendedListViewStyleEx(window, mask, extended_style(props) & mask);
        break;
    }
    case Property::Align: case Property::AutoArrange: return props.view <= 1;
    case Property::Columns: case Property::ClickableHeader: return props.view == 3;
    case Property::HandCursor: case Property::UnderlineHot: case Property::UnderlineCold: return props.hotTrack != 0;
    case Property::SortOnClick: case Property::EditColumn: case Property::DoubleClickEdit: return false;
    case Property::Alternate: case Property::AlternateColor: case Property::AlternateColor2: break;
    default: return true; // 宿主按新属性重建窗口。
    }
    InvalidateRect(window, nullptr, TRUE);
    return false;
}

} // namespace iext::list_view
