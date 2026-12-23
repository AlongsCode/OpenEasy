#include "controls.hpp"
#include "properties.hpp"
#include <windowsx.h>
#include <shlwapi.h>

namespace vclbase {
namespace {
constexpr int default_color = -16777216;
COLORREF background_color(int color, int system) {
    if (color == default_color || (static_cast<unsigned>(color) & 0xff000000u) == 0xff000000u)
        return GetSysColor(system);
    return static_cast<COLORREF>(color);
}

void fill(HDC dc, const RECT &area, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void draw_cell(HDC dc, RECT area, std::string_view text, COLORREF bg, COLORREF fg, bool horiz, bool vert) {
    fill(dc, area, bg);
    if (horiz)
        fill(dc, {area.left, area.bottom - 1, area.right, area.bottom}, GetSysColor(COLOR_3DFACE));
    if (vert)
        fill(dc, {area.right - 1, area.top, area.right, area.bottom}, GetSysColor(COLOR_3DFACE));
    area.left += 4;
    area.right -= 3;
    auto wide = edk::os::to_wide(text);
    SetTextColor(dc, fg);
    DrawTextW(dc, wide.data(), static_cast<int>(wide.size()), &area,
              DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
}

int scroll(HWND window, int bar, WPARAM wp, int offset, int count, int page) {
    int next = offset;
    switch (LOWORD(wp)) {
    case SB_LINEUP:
        --next;
        break;
    case SB_LINEDOWN:
        ++next;
        break;
    case SB_PAGEUP:
        next -= page;
        break;
    case SB_PAGEDOWN:
        next += page;
        break;
    case SB_TOP:
        next = 0;
        break;
    case SB_BOTTOM:
        next = count;
        break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
        SCROLLINFO info{sizeof(info), SIF_TRACKPOS};
        if (GetScrollInfo(window, bar, &info))
            next = info.nTrackPos;
        break;
    }
    default:
        break;
    }
    return std::clamp(next, 0, std::max(0, count - page));
}
void scrollbar(HWND window, int bar, int count, int page, int offset) {
    SCROLLINFO info{sizeof(info),           SIF_RANGE | SIF_PAGE | SIF_POS, 0,
                    std::max(count - 1, 0), UINT(std::max(page, 0)),        offset};
    SetScrollInfo(window, bar, &info, TRUE);
}

using CommitEditor = void (*)(Control &);
LRESULT CALLBACK editor_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR token, DWORD_PTR data) {
    auto fn = reinterpret_cast<CommitEditor>(data);
    auto ctrl = std::dynamic_pointer_cast<Control>(find(reinterpret_cast<HWND>(token)));
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, editor_proc, token);
    if (msg == WM_CHAR) {
        auto list = std::dynamic_pointer_cast<ValueList>(ctrl);
        if (list && list->editCol == 1 && list->editRow >= 0 && list->editRow < int(list->rows.size())) {
            auto &mask = list->rows[list->editRow].editMask;
            if (!mask.empty() && apply_edit_mask(hwnd, mask, static_cast<wchar_t>(wp)))
                return 0;
        }
    }
    if (ctrl && msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) {
        if (wp == VK_ESCAPE) {
            ctrl->edit = nullptr;
            DestroyWindow(hwnd);
            InvalidateRect(ctrl->window, nullptr, FALSE);
        } else
            fn(*ctrl);
        SetFocus(ctrl->window);
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
void install_editor(Control &ctrl, HWND editor, CommitEditor fn) {
    if (!editor)
        return;
    SendMessageW(editor, WM_SETFONT,
                 reinterpret_cast<WPARAM>(ctrl.font ? ctrl.font : GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    SetWindowSubclass(editor, editor_proc, reinterpret_cast<UINT_PTR>(ctrl.window),
                      reinterpret_cast<DWORD_PTR>(fn));
    SetFocus(editor);
    SendMessageW(editor, EM_SETSEL, 0, -1);
}

struct GridGeometry {
    int cellWidth, cellHeight, columns, rows, fixedCols, fixedRows, firstCol, firstRow;
    int column_at(int i) const {
        return i < fixedCols ? i : firstCol + i - fixedCols;
    }
    int row_at(int i) const {
        return i < fixedRows ? i : firstRow + i - fixedRows;
    }
    int x(int col) const {
        return (col < fixedCols ? col : fixedCols + col - firstCol) * cellWidth;
    }
    int y(int row) const {
        return (row < fixedRows ? row : fixedRows + row - firstRow) * cellHeight;
    }
};
GridGeometry grid_geometry(Grid &grid) {
    namespace P = property::Grid;
    int cols = std::clamp(grid.num(P::ColCount), 0, 1000000), rows = std::clamp(grid.num(P::RowCount), 0, 1000000);
    int fixedCols = std::clamp(grid.num(P::FixedCols), 0, cols),
        fixedRows = std::clamp(grid.num(P::FixedRows), 0, rows);
    return {std::clamp(grid.num(P::DefaultColWidth), 1, 16000),
            std::clamp(grid.num(P::DefaultRowHeight), 1, 16000),
            cols,
            rows,
            fixedCols,
            fixedRows,
            std::clamp(grid.num(P::LeftCol), fixedCols, cols),
            std::clamp(grid.num(P::TopRow), fixedRows, rows)};
}

struct ValueGeometry {
    int title, cellHeight, keyWidth, valueWidth, firstRow;
};
ValueGeometry value_geometry(ValueList &list, RECT client) {
    namespace P = property::ValueList;
    int ch = std::clamp(list.num(P::DefaultRowHeight), 14, 1000);
    int width = std::max(32L, client.right - client.left);
    int keyWidth =
        list.num(P::doAutoColResize) ? width / 2 : std::clamp(list.num(P::DefaultColWidth), 25, width - 7);
    return {list.num(P::doColumnTitles) ? ch : 0, ch, keyWidth, width - keyWidth,
            std::clamp(list.num(P::TopRow), 0, int(list.rows.size()))};
}
std::pair<std::string_view, std::string_view> titles(std::string_view value) {
    if (value.empty())
        return {"Key", "Value"};
    auto split = value.find_first_of("\r\n|");
    if (split == value.npos)
        return {value, {}};
    auto second = value.find_first_not_of("\r\n|", split);
    return {value.substr(0, split), second == value.npos ? std::string_view{} : value.substr(second)};
}

COMBOBOXEXITEMW combo_entry(const ComboItem &item, int index, std::wstring &title) {
    title = edk::os::to_wide(item.text);
    COMBOBOXEXITEMW info{};
    info.mask = CBEIF_TEXT | CBEIF_IMAGE | CBEIF_SELECTEDIMAGE | CBEIF_OVERLAY | CBEIF_INDENT | CBEIF_LPARAM;
    info.iItem = index;
    info.pszText = title.data();
    info.iImage = item.image;
    info.iSelectedImage = item.selectedImage;
    info.iOverlay = item.overlayImage;
    info.iIndent = item.indent;
    info.lParam = item.data;
    return info;
}
HIMAGELIST read_image_list(edk::bytes_view bytes) {
    if (bytes.size() >= 8 && memcmp(bytes.data(), "MITL", 4) == 0)
        bytes = bytes.subspan(8);
    if (bytes.empty())
        return nullptr;
    auto stream = SHCreateMemStream(bytes.data(), static_cast<UINT>(bytes.size()));
    if (!stream)
        return nullptr;
    auto list = ImageList_Read(stream);
    stream->Release();
    return list;
}
} // namespace

bool Grid::contains(int col, int row) {
    namespace P = property::Grid;
    return col >= 0 && row >= 0 && col < num(P::ColCount) && row < num(P::RowCount);
}
void Grid::redraw() {
    InvalidateRect(window, nullptr, FALSE);
}
void Grid::apply(int property) {
    namespace P = property::Grid;
    Control::apply(property);
    if (property == -1 || property == P::HasBorder)
        set_border(window, num(P::HasBorder) ? 3 : 0);
    if (property == -1 || property == P::ScrollBars) {
        ShowScrollBar(window, SB_HORZ, (num(P::ScrollBars) & 1) != 0);
        ShowScrollBar(window, SB_VERT, (num(P::ScrollBars) & 2) != 0);
    }
    if (property == P::EditorMode) {
        if (num(P::EditorMode))
            begin_edit();
        else
            end_edit();
    }
    auto grid = grid_geometry(*this);
    RECT client{};
    GetClientRect(window, &client);
    scrollbar(window, SB_HORZ, grid.columns, client.right / grid.cellWidth, grid.firstCol - grid.fixedCols);
    scrollbar(window, SB_VERT, grid.rows, client.bottom / grid.cellHeight, grid.firstRow - grid.fixedRows);
    redraw();
}
void Grid::snapshot(int property) {
    namespace P = property::Grid;
    auto grid = grid_geometry(*this);
    RECT rc{};
    GetClientRect(window, &rc);
    switch (property) {
    case P::GridHeight:
        num(property) = rc.bottom;
        break;
    case P::GridWidth:
        num(property) = rc.right;
        break;
    case P::VisibleColCount:
        num(property) = std::min(grid.columns, int(rc.right) / grid.cellWidth);
        break;
    case P::VisibleRowCount:
        num(property) = std::min(grid.rows, int(rc.bottom) / grid.cellHeight);
        break;
    case P::EditorMode:
        num(property) = edit != nullptr;
        break;
    default:
        break;
    }
}
void Grid::paint(HDC dc) {
    namespace P = property::Grid;
    auto grid = grid_geometry(*this);
    RECT client{};
    GetClientRect(window, &client);
    fill(dc, client, GetSysColor(COLOR_WINDOW));
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    const int activeCol = num(P::Col), activeRow = num(P::Row);
    for (int y = 0; y < client.bottom; y += grid.cellHeight) {
        int row = grid.row_at(y / grid.cellHeight);
        if (row >= grid.rows)
            break;
        for (int x = 0; x < client.right; x += grid.cellWidth) {
            int col = grid.column_at(x / grid.cellWidth);
            if (col >= grid.columns)
                break;
            bool fixed = col < grid.fixedCols || row < grid.fixedRows;
            bool selected = row == activeRow && (col == activeCol || num(P::RowSelect));
            auto cell = cells.find({col, row});
            auto caption = cell == cells.end() ? std::string_view{} : std::string_view(cell->second);
            auto bg = selected ? GetSysColor(COLOR_HIGHLIGHT)
                      : fixed  ? background_color(num(P::FixedColor), COLOR_BTNFACE)
                               : GetSysColor(COLOR_WINDOW);
            auto fg = GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT);
            draw_cell(dc, {x, y, x + grid.cellWidth, y + grid.cellHeight}, caption, bg, fg,
                      num(fixed ? P::FixedHorzLine : P::HorzLine) != 0,
                      num(fixed ? P::FixedVertLine : P::VertLine) != 0);
            if (selected && col == activeCol && num(P::DrawFocusSelected) && GetFocus() == window) {
                RECT focus{x + 2, y + 2, x + grid.cellWidth - 2, y + grid.cellHeight - 2};
                DrawFocusRect(dc, &focus);
            }
        }
    }
}
void Grid::select(int col, int row) {
    namespace P = property::Grid;
    if (!contains(col, row) || (col == num(P::Col) && row == num(P::Row)))
        return;
    end_edit();
    if (!emit(2, {event_int(row), event_int(col)}))
        return;
    num(P::Col) = col;
    num(P::Row) = row;
    auto grid = grid_geometry(*this);
    RECT rc{};
    GetClientRect(window, &rc);
    if (col >= grid.fixedCols) {
        int visible = std::max(1, int(rc.right) / grid.cellWidth - grid.fixedCols);
        if (col < grid.firstCol)
            num(P::LeftCol) = col;
        if (col >= grid.firstCol + visible)
            num(P::LeftCol) = col - visible + 1;
    }
    if (row >= grid.fixedRows) {
        int visible = std::max(1, int(rc.bottom) / grid.cellHeight - grid.fixedRows);
        if (row < grid.firstRow)
            num(P::TopRow) = row;
        if (row >= grid.firstRow + visible)
            num(P::TopRow) = row - visible + 1;
    }
    redraw();
    if (num(P::AlwaysShowEditor))
        begin_edit();
}
void Grid::begin_edit() {
    namespace P = property::Grid;
    if (edit || !num(P::Editing) || !contains(num(P::Col), num(P::Row)))
        return;
    auto geometry = grid_geometry(*this);
    editCell = {num(P::Col), num(P::Row)};
    auto found = cells.find(editCell);
    auto text = edk::os::to_wide(found == cells.end() ? std::string_view{} : std::string_view(found->second));
    edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                           geometry.x(editCell.first), geometry.y(editCell.second), geometry.cellWidth,
                           geometry.cellHeight, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    install_editor(*this, edit, [](Control &unit) { static_cast<Grid &>(unit).end_edit(); });
}
void Grid::end_edit() {
    auto editor = std::exchange(edit, nullptr);
    if (!editor)
        return;
    auto [col, row] = editCell;
    if (contains(col, row))
        cells[editCell] = window_text(editor);
    DestroyWindow(editor);
    editCell = {-1, -1};
    redraw();
}
Reply Grid::message(UINT msg, WPARAM wp, LPARAM lp) {
    namespace P = property::Grid;
    if (msg == WM_ERASEBKGND)
        return 1;
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        paint(dc);
        EndPaint(window, &ps);
        return 0;
    }
    if (msg == WM_PRINTCLIENT) {
        paint(reinterpret_cast<HDC>(wp));
        return 0;
    }
    if (msg == WM_SIZE) {
        auto grid = grid_geometry(*this);
        scrollbar(window, SB_HORZ, grid.columns, LOWORD(lp) / grid.cellWidth, grid.firstCol - grid.fixedCols);
        scrollbar(window, SB_VERT, grid.rows, HIWORD(lp) / grid.cellHeight, grid.firstRow - grid.fixedRows);
        redraw();
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        SetFocus(window);
        auto grid = grid_geometry(*this);
        select(grid.column_at(std::max(0, GET_X_LPARAM(lp)) / grid.cellWidth),
               grid.row_at(std::max(0, GET_Y_LPARAM(lp)) / grid.cellHeight));
        if (msg == WM_LBUTTONDBLCLK)
            begin_edit();
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        int col = num(P::Col), row = num(P::Row);
        switch (wp) {
        case VK_LEFT:
            --col;
            break;
        case VK_RIGHT:
            ++col;
            break;
        case VK_UP:
            --row;
            break;
        case VK_DOWN:
            ++row;
            break;
        case VK_RETURN:
        case VK_F2:
            begin_edit();
            return 0;
        case VK_TAB:
            if (num(P::Tabs)) {
                col += GetKeyState(VK_SHIFT) < 0 ? -1 : 1;
                break;
            }
            return {};
        default:
            return Control::message(msg, wp, lp);
        }
        select(col, row);
        return 0;
    }
    if (msg == WM_VSCROLL || msg == WM_HSCROLL || msg == WM_MOUSEWHEEL) {
        end_edit();
        auto grid = grid_geometry(*this);
        RECT rc{};
        GetClientRect(window, &rc);
        if (msg == WM_HSCROLL) {
            int page = std::max(1, int(rc.right) / grid.cellWidth - grid.fixedCols);
            num(P::LeftCol) = grid.fixedCols + scroll(window, SB_HORZ, wp, grid.firstCol - grid.fixedCols,
                                                      grid.columns - grid.fixedCols, page);
            scrollbar(window, SB_HORZ, grid.columns - grid.fixedCols, page, num(P::LeftCol) - grid.fixedCols);
        } else {
            int page = std::max(1, int(rc.bottom) / grid.cellHeight - grid.fixedRows);
            int offset = grid.firstRow - grid.fixedRows;
            int next = msg == WM_MOUSEWHEEL
                           ? std::clamp(offset - GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 3, 0,
                                        std::max(0, grid.rows - grid.fixedRows - page))
                           : scroll(window, SB_VERT, wp, offset, grid.rows - grid.fixedRows, page);
            num(P::TopRow) = grid.fixedRows + next;
            scrollbar(window, SB_VERT, grid.rows - grid.fixedRows, page, next);
        }
        redraw();
        return 0;
    }
    if (msg == WM_COMMAND && reinterpret_cast<HWND>(lp) == edit && HIWORD(wp) == EN_KILLFOCUS) {
        end_edit();
        return 0;
    }
    return Control::message(msg, wp, lp);
}
Reply Grid::parent(UINT message, WPARAM wp, LPARAM lp) {
    return Control::parent(message, wp, lp);
}

Combo::~Combo() {
    if (images)
        ImageList_Destroy(images);
}
bool Combo::add(ComboItem item) {
    std::wstring title;
    auto info = combo_entry(item, int(items.size()), title);
    auto position = SendMessageW(window, CBEM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&info));
    if (position < 0 || static_cast<size_t>(position) > items.size())
        return false;
    items.insert(items.begin() + position, std::move(item));
    return true;
}
bool Combo::update(int index) {
    std::wstring title;
    auto info = combo_entry(items.at(index), index, title);
    return SendMessageW(window, CBEM_SETITEMW, 0, reinterpret_cast<LPARAM>(&info)) != FALSE;
}
void Combo::apply(int property) {
    namespace P = property::Combo;
    Control::apply(property);
    auto child = reinterpret_cast<HWND>(SendMessageW(window, CBEM_GETCOMBOCONTROL, 0, 0));
    auto editor = reinterpret_cast<HWND>(SendMessageW(window, CBEM_GETEDITCONTROL, 0, 0));
    if (property == -1 || property == P::ImageList) {
        auto next = read_image_list(blob(P::ImageList));
        SendMessageW(window, CBEM_SETIMAGELIST, 0, reinterpret_cast<LPARAM>(next));
        if (auto previous = std::exchange(images, next))
            ImageList_Destroy(previous);
    }
    if (property == -1 || property == P::Text) {
        auto value = edk::os::to_wide(str(P::Text));
        SetWindowTextW(editor ? editor : window, value.c_str());
    }
    if (property == -1 || property == P::ItemIndex)
        SendMessageW(child, CB_SETCURSEL, num(P::ItemIndex), 0);
    if (property == -1 || property == P::MaxLength)
        SendMessageW(child, CB_LIMITTEXT, std::max(0, num(P::MaxLength)), 0);
    if (property == -1 || property == P::DropDownCount)
        SendMessageW(child, CB_SETMINVISIBLE, std::max(1, num(P::DropDownCount)), 0);
    if (property == P::DropedDown)
        SendMessageW(child, CB_SHOWDROPDOWN, num(P::DropedDown) != 0, 0);
}
void Combo::snapshot(int property) {
    namespace P = property::Combo;
    auto combo = reinterpret_cast<HWND>(SendMessageW(window, CBEM_GETCOMBOCONTROL, 0, 0));
    if (property == P::ItemIndex)
        num(property) = int(SendMessageW(combo, CB_GETCURSEL, 0, 0));
    if (property == P::DropedDown)
        num(property) = SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) != 0;
    if (property == P::Text) {
        auto editor = reinterpret_cast<HWND>(SendMessageW(window, CBEM_GETEDITCONTROL, 0, 0));
        str(property) = window_text(editor ? editor : combo);
    }
}
Reply Combo::parent(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NOTIFY) {
        auto &header = *reinterpret_cast<NMHDR *>(lp);
        if (header.code == CBEN_BEGINEDIT)
            fire(0);
        if (header.code == CBEN_ENDEDITW)
            fire(1);
    } else if (msg == WM_COMMAND) {
        switch (HIWORD(wp)) {
        case CBN_SELCHANGE:
            fire(2);
            break;
        case CBN_EDITCHANGE:
            fire(3);
            break;
        case CBN_DROPDOWN:
            fire(4);
            break;
        }
    }
    return Control::parent(msg, wp, lp);
}

ValueListItem *ValueList::find_row(std::string_view key) {
    auto result = std::find_if(rows.begin(), rows.end(), [&](auto &item) { return item.key == key; });
    return result == rows.end() ? nullptr : &*result;
}
void ValueList::redraw() {
    InvalidateRect(window, nullptr, FALSE);
}
void ValueList::apply(int property) {
    namespace P = property::ValueList;
    Control::apply(property);
    if (property == -1 || property == P::Font)
        set_font(P::Font);
    if (property == -1 || property == P::BorderStyle)
        set_border(window, num(P::BorderStyle));
    if (property == -1 || property == P::ScrollBars)
        ShowScrollBar(window, SB_VERT, (num(P::ScrollBars) & 2) != 0);
    if (property == -1 || property == P::Strings) {
        std::vector<ValueListItem> next;
        std::string_view text = str(P::Strings);
        while (!text.empty()) {
            auto end = text.find('\n');
            auto line = text.substr(0, end);
            if (line.ends_with('\r'))
                line.remove_suffix(1);
            auto delimiter = line.find('=');
            ValueListItem row;
            row.key = line.substr(0, delimiter);
            if (delimiter != line.npos)
                row.value = line.substr(delimiter + 1);
            next.push_back(std::move(row));
            if (end == text.npos)
                break;
            text.remove_prefix(end + 1);
        }
        rows = std::move(next);
    }
    if (property == -1 || property == P::Row || property == P::Col) {
        selTop = selBottom = num(P::Row);
        selLeft = selRight = num(P::Col);
    }
    if (property == P::EditorMode) {
        if (num(P::EditorMode))
            begin_edit();
        else
            end_edit();
    }
    redraw();
}
void ValueList::snapshot(int property) {
    namespace P = property::ValueList;
    RECT r{};
    GetClientRect(window, &r);
    auto geometry = value_geometry(*this, r);
    switch (property) {
    case P::RowCount:
        num(property) = int(rows.size());
        break;
    case P::ColCount:
        num(property) = 2;
        break;
    case P::GridWidth:
        num(property) = r.right;
        break;
    case P::GridHeight:
        num(property) = r.bottom;
        break;
    case P::VisibleRowCount:
        num(property) = std::max(0L, (r.bottom - geometry.title) / geometry.cellHeight);
        break;
    case P::VisibleColCount:
        num(property) = 2;
        break;
    case P::EditorMode:
        num(property) = edit != nullptr;
        break;
    case P::Row:
        num(property) = selTop;
        break;
    case P::Col:
        num(property) = selLeft;
        break;
    default:
        break;
    }
}
void ValueList::paint(HDC dc) {
    namespace P = property::ValueList;
    RECT client{};
    GetClientRect(window, &client);
    auto geometry = value_geometry(*this, client);
    auto bg = background_color(num(P::Color), COLOR_WINDOW);
    fill(dc, client, bg);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    if (geometry.title) {
        auto [key, value] = titles(str(P::TitleCaptions));
        auto color = background_color(num(P::FixedColor), COLOR_BTNFACE);
        auto fg = GetSysColor(COLOR_BTNTEXT);
        draw_cell(dc, {0, 0, geometry.keyWidth, geometry.title}, key, color, fg, true, true);
        draw_cell(dc, {geometry.keyWidth, 0, client.right, geometry.title}, value, color, fg, true, true);
    }
    for (int y = geometry.title, index = geometry.firstRow; y < client.bottom && index < int(rows.size());
         y += geometry.cellHeight, ++index) {
        const auto &item = rows[index];
        for (int col = 0; col < 2; col++) {
            RECT r{col ? geometry.keyWidth : 0, y, col ? client.right : geometry.keyWidth,
                   y + geometry.cellHeight};
            bool selected = index >= selTop && index <= selBottom && col >= selLeft && col <= selRight;
            auto colors = GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT);
            draw_cell(dc, r, col ? item.value : item.key, selected ? GetSysColor(COLOR_HIGHLIGHT) : bg, colors,
                      num(P::goHorzLine) != 0, num(P::goVertLine) != 0);
        }
    }
}
void ValueList::begin_edit() {
    namespace P = property::ValueList;
    if (edit || !num(P::goEditing) || selTop < 0 || selTop >= int(rows.size()))
        return;
    auto &item = rows[selTop];
    bool value = selLeft == 1;
    if ((value && item.readOnly) || (!value && !num(P::keyEdit)))
        return;
    if (value && item.editStyle == 2) {
        fire(0);
        return;
    }
    RECT r{};
    GetClientRect(window, &r);
    auto g = value_geometry(*this, r);
    int y = g.title + (selTop - g.firstRow) * g.cellHeight;
    if (y < g.title || y >= r.bottom)
        return;
    auto text = edk::os::to_wide(value ? item.value : item.key);
    const bool pick = value && item.editStyle == 1;
    editRow = selTop;
    editCol = selLeft;
    edit = CreateWindowExW(WS_EX_CLIENTEDGE, pick ? L"COMBOBOX" : L"EDIT", text.c_str(),
                           WS_CHILD | WS_VISIBLE | (pick ? CBS_DROPDOWN | WS_VSCROLL : ES_AUTOHSCROLL),
                           value ? g.keyWidth : 0, y, value ? g.valueWidth : g.keyWidth,
                           g.cellHeight + (pick ? 120 : 0), window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!edit)
        return;
    if (pick) {
        std::wstring options = edk::os::to_wide(item.pickList);
        size_t start = 0;
        while (start < options.size()) {
            auto end = options.find_first_of(L"\r\n", start);
            auto entry = options.substr(start, end == options.npos ? options.npos : end - start);
            SendMessageW(edit, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.c_str()));
            if (end == options.npos)
                break;
            start = options.find_first_not_of(L"\r\n", end);
            if (start == options.npos)
                break;
        }
        SendMessageW(edit, CB_LIMITTEXT, std::max(0, item.maxLength), 0);
        SendMessageW(edit, CB_SHOWDROPDOWN, TRUE, 0);
    } else if (value && item.maxLength > 0) {
        SendMessageW(edit, EM_SETLIMITTEXT, item.maxLength, 0);
    }
    install_editor(*this, edit, [](Control &unit) { static_cast<ValueList &>(unit).end_edit(); });
}
void ValueList::end_edit() {
    namespace P = property::ValueList;
    auto editor = std::exchange(edit, nullptr);
    if (!editor)
        return;
    auto text = window_text(editor);
    DestroyWindow(editor);
    int row = std::exchange(editRow, -1), col = std::exchange(editCol, -1);
    if (row < 0 || row >= int(rows.size()))
        return;
    if (col == 0 && num(P::keyUnique))
        for (int i = 0; i < int(rows.size()); ++i)
            if (i != row && rows[i].key == text)
                return;
    auto &item = rows[row];
    auto &field = col ? item.value : item.key;
    if (field != text) {
        emit(10, {event_int(row), event_int(col), event_text(text.c_str())});
        if (row < int(rows.size()))
            (col ? rows[row].value : rows[row].key) = std::move(text);
        fire(2);
        if (row < int(rows.size())) {
            auto current = rows[row];
            emit(4, {event_int(row), event_int(col), event_text(current.key.c_str()),
                     event_text(current.value.c_str())});
        }
    }
    redraw();
}
Reply ValueList::message(UINT message, WPARAM wp, LPARAM lp) {
    namespace P = property::ValueList;
    if (message == WM_ERASEBKGND)
        return 1;
    if (message == WM_PAINT) {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        paint(dc);
        EndPaint(window, &ps);
        return 0;
    }
    if (message == WM_PRINTCLIENT) {
        paint(reinterpret_cast<HDC>(wp));
        return 0;
    }
    RECT client{};
    GetClientRect(window, &client);
    auto geometry = value_geometry(*this, client);
    auto select = [&](int row, int col) {
        if (row < 0 || row >= int(rows.size()) || col < 0 || col > 1)
            return;
        if (row == selTop && col == selLeft)
            return;
        end_edit();
        if (!emit(9, {event_int(row), event_int(col)}))
            return;
        selTop = selBottom = row;
        selLeft = selRight = col;
        num(P::Row) = row;
        num(P::Col) = col;
        int page = std::max(1L, (client.bottom - geometry.title) / geometry.cellHeight);
        if (row < geometry.firstRow)
            num(P::TopRow) = row;
        else if (row >= geometry.firstRow + page)
            num(P::TopRow) = row - page + 1;
        scrollbar(window, SB_VERT, int(rows.size()), page, num(P::TopRow));
        redraw();
        if (num(P::goAlwaysShowEditor))
            begin_edit();
    };
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) {
        SetFocus(window);
        int y = GET_Y_LPARAM(lp) - geometry.title;
        if (y >= 0)
            select(geometry.firstRow + y / geometry.cellHeight, GET_X_LPARAM(lp) >= geometry.keyWidth);
        fire(message == WM_LBUTTONDBLCLK ? 13 : 12);
        if (message == WM_LBUTTONDBLCLK)
            begin_edit();
        return 0;
    }
    if (message == WM_KEYDOWN) {
        switch (wp) {
        case VK_LEFT:
            select(selTop, 0);
            return 0;
        case VK_RIGHT:
            select(selTop, 1);
            return 0;
        case VK_UP:
            select(selTop - 1, selLeft);
            return 0;
        case VK_DOWN:
            select(selTop + 1, selLeft);
            return 0;
        case VK_RETURN:
        case VK_F2:
            begin_edit();
            return 0;
        case VK_DELETE:
            if (num(P::keyDelete) && selTop >= 0 && selTop < int(rows.size())) {
                int former = selTop;
                rows.erase(rows.begin() + former);
                selTop = selBottom = std::min(former, std::max(0, int(rows.size()) - 1));
                emit(8, {event_int(former), event_int(former)});
                redraw();
            }
            return 0;
        default:
            break;
        }
    }
    if (message == WM_VSCROLL || message == WM_MOUSEWHEEL || message == WM_SIZE) {
        int page = std::max(1L, (client.bottom - geometry.title) / geometry.cellHeight);
        int position = geometry.firstRow;
        if (message == WM_VSCROLL)
            position = scroll(window, SB_VERT, wp, position, int(rows.size()), page);
        if (message == WM_MOUSEWHEEL)
            position -= GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 3;
        position = std::clamp(position, 0, std::max(0, int(rows.size()) - page));
        if (message != WM_SIZE && position != num(P::TopRow)) {
            end_edit();
            num(P::TopRow) = position;
            fire(11);
        }
        scrollbar(window, SB_VERT, int(rows.size()), page, position);
        redraw();
        if (message != WM_SIZE)
            return 0;
    }
    if (message == WM_COMMAND && edit && reinterpret_cast<HWND>(lp) == edit) {
        if (HIWORD(wp) == EN_KILLFOCUS || HIWORD(wp) == CBN_KILLFOCUS) {
            end_edit();
            return 0;
        }
        if (HIWORD(wp) == EN_CHANGE || HIWORD(wp) == CBN_EDITCHANGE)
            fire(3);
    }
    return Control::message(message, wp, lp);
}
Reply ValueList::parent(UINT msg, WPARAM wp, LPARAM lp) {
    return Control::parent(msg, wp, lp);
}
} // namespace vclbase
