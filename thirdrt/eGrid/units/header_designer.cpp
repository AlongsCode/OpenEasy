#include "grid.hpp"

#include <algorithm>
#include <commctrl.h>

// 属性「表头」的可视化设计对话框：设置表头行数/列数、列标题、列宽（含自适应）与行标题。
namespace egrid {
namespace {

bool is_window_on_screen(HWND w) {
    if (!w || !IsWindow(w) || !IsWindowVisible(w) || IsIconic(w))
        return false;
    RECT rc{};
    if (!GetWindowRect(w, &rc) || rc.right <= rc.left || rc.bottom <= rc.top)
        return false;
    HMONITOR mon = MonitorFromRect(&rc, MONITOR_DEFAULTTONULL);
    if (!mon)
        return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi))
        return false;
    RECT inter{};
    if (!IntersectRect(&inter, &rc, &mi.rcWork))
        return false;
    if (!IsZoomed(w) && rc.top < mi.rcWork.top)
        return false;
    return (inter.right - inter.left) >= std::min<int>(rc.right - rc.left, 120) &&
           (inter.bottom - inter.top) >= std::min<int>(rc.bottom - rc.top, 48);
}

constexpr int id_list = 1000;
constexpr int id_rows = 1001;
constexpr int id_cols = 1002;
constexpr int id_width = 1003;
constexpr int id_auto = 1004;

constexpr int kind_column = 0;
constexpr int kind_row = 1;

// 与主界面一致的浅色卡片风格：微软雅黑、浅灰底、白色卡片、蓝色主按钮。
constexpr COLORREF palette_background = RGB(0xf2, 0xf3, 0xf5);
constexpr COLORREF palette_card = RGB(0xff, 0xff, 0xff);
constexpr COLORREF palette_border = RGB(0xe4, 0xe7, 0xed);
constexpr COLORREF palette_text = RGB(0x30, 0x31, 0x35);
constexpr COLORREF palette_hint = RGB(0x90, 0x93, 0x99);
constexpr COLORREF palette_primary = RGB(0x4c, 0x6f, 0xff);
constexpr COLORREF palette_primary_pressed = RGB(0x3a, 0x55, 0xd8);

HFONT make_ui_font(int points, bool bold) {
    HDC screen = GetDC(nullptr);
    const int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSY) : 96;
    if (screen)
        ReleaseDC(nullptr, screen);
    const int height = -MulDiv(points, dpi, 72);
    return CreateFontW(height, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                       L"Microsoft YaHei UI");
}

struct Designer {
    Grid *grid{};
    HWND owner{};
    HWND window{}, list{}, rows_edit{}, cols_edit{}, width_edit{}, auto_check{};
    HFONT font{};
    HBRUSH card_brush{};
    std::vector<std::wstring> titles;
    std::vector<std::wstring> row_titles;
    std::vector<int> widths;
    std::vector<bool> autos;
    bool syncing{};
    bool committed{};
    ~Designer() {
        if (font)
            DeleteObject(font);
        if (card_brush)
            DeleteObject(card_brush);
    }
};

struct Selection {
    int kind{-1};
    int index{-1};
};

std::wstring text_of(HWND window) {
    std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(window)) + 1, L'\0');
    text.resize(GetWindowTextW(window, text.data(), static_cast<int>(text.size())));
    return text;
}

int number_of(HWND edit, int fallback) {
    const auto text = text_of(edit);
    wchar_t *end{};
    const long value = wcstol(text.c_str(), &end, 10);
    return end == text.c_str() ? fallback : static_cast<int>(value);
}

Selection selected(Designer &d) {
    const auto index = static_cast<int>(SendMessageW(d.list, LVM_GETNEXTITEM, static_cast<WPARAM>(-1), LVNI_SELECTED));
    if (index < 0)
        return {};
    LVITEMW item{.mask = LVIF_PARAM, .iItem = index};
    if (!SendMessageW(d.list, LVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&item)))
        return {};
    const auto data = static_cast<unsigned>(static_cast<ULONG_PTR>(item.lParam));
    return {static_cast<int>(data >> 16), static_cast<int>(data & 0xffffu)};
}

void set_subitem(Designer &d, int row, int column, const std::wstring &text) {
    ListView_SetItemText(d.list, row, column, const_cast<wchar_t *>(text.c_str()));
}

void populate(Designer &d) {
    ListView_DeleteAllItems(d.list);
    d.syncing = true;
    int row = 0;
    for (int col = 0; col < static_cast<int>(d.titles.size()); ++col) {
        LVITEMW item{.mask = LVIF_TEXT | LVIF_PARAM, .iItem = row, .iSubItem = 0,
                     .pszText = d.titles[static_cast<std::size_t>(col)].data(),
                     .lParam = static_cast<LPARAM>((kind_column << 16) | col)};
        ListView_InsertItem(d.list, &item);
        set_subitem(d, row, 1, L"列标题");
        set_subitem(d, row, 2, std::to_wstring(col));
        const bool auto_width = col < static_cast<int>(d.autos.size()) && d.autos[static_cast<std::size_t>(col)];
        set_subitem(d, row, 3, auto_width ? std::wstring(L"自动")
                                          : std::to_wstring(col < static_cast<int>(d.widths.size())
                                                                ? d.widths[static_cast<std::size_t>(col)]
                                                                : 0));
        ++row;
    }
    for (int index = 0; index < static_cast<int>(d.row_titles.size()); ++index) {
        LVITEMW item{.mask = LVIF_TEXT | LVIF_PARAM, .iItem = row, .iSubItem = 0,
                     .pszText = d.row_titles[static_cast<std::size_t>(index)].data(),
                     .lParam = static_cast<LPARAM>((kind_row << 16) | index)};
        ListView_InsertItem(d.list, &item);
        set_subitem(d, row, 1, L"行标题");
        set_subitem(d, row, 2, std::to_wstring(index));
        set_subitem(d, row, 3, L"");
        ++row;
    }
    d.syncing = false;
}

void sync_fields(Designer &d) {
    const auto current = selected(d);
    const bool column = current.kind == kind_column && current.index >= 0 &&
                        current.index < static_cast<int>(d.widths.size());
    d.syncing = true;
    EnableWindow(d.auto_check, column);
    if (column) {
        const bool auto_width = d.autos[static_cast<std::size_t>(current.index)];
        SetWindowTextW(d.width_edit, std::to_wstring(d.widths[static_cast<std::size_t>(current.index)]).c_str());
        EnableWindow(d.width_edit, auto_width ? FALSE : TRUE);
        SendMessageW(d.auto_check, BM_SETCHECK, auto_width ? BST_CHECKED : BST_UNCHECKED, 0);
    } else {
        SetWindowTextW(d.width_edit, L"");
        EnableWindow(d.width_edit, FALSE);
        SendMessageW(d.auto_check, BM_SETCHECK, BST_UNCHECKED, 0);
    }
    d.syncing = false;
}

void update_selected_width(Designer &d, bool auto_width) {
    if (d.syncing)
        return;
    const auto current = selected(d);
    if (current.kind != kind_column || current.index < 0 || current.index >= static_cast<int>(d.widths.size()))
        return;
    const auto index = static_cast<std::size_t>(current.index);
    if (auto_width) {
        d.autos[index] = SendMessageW(d.auto_check, BM_GETCHECK, 0, 0) == BST_CHECKED;
    } else {
        d.widths[index] = std::clamp(number_of(d.width_edit, d.widths[index]), 0, 0xffff);
    }
    const auto row = ListView_GetNextItem(d.list, -1, LVNI_SELECTED);
    if (row >= 0)
        set_subitem(d, row, 3, d.autos[index] ? std::wstring(L"自动") : std::to_wstring(d.widths[index]));
    EnableWindow(d.width_edit, d.autos[index] ? FALSE : TRUE);
}

bool commit(Designer &d) {
    auto *grid = d.grid;
    if (!grid || !IsWindow(grid->window))
        return false;
    const int fixed_rows = std::clamp(number_of(d.rows_edit, grid->num(HeadRowCount)), 0, grid->rows());
    const int fixed_cols = std::clamp(number_of(d.cols_edit, grid->num(HeadColCount)), 0, grid->cols());
    grid->num(HeadRowCount) = fixed_rows;
    grid->num(HeadColCount) = fixed_cols;
    grid->widths.resize(static_cast<std::size_t>(grid->cols()), std::max(0, grid->num(ColWidth)));
    grid->auto_widths.resize(static_cast<std::size_t>(grid->cols()), false);
    grid->header_columns.resize(d.titles.size());
    for (std::size_t col = 0; col < d.titles.size(); ++col) {
        const bool is_auto = col < d.autos.size() && d.autos[col];
        const int col_width = col < d.widths.size() ? std::clamp(d.widths[col], 0, 0xffff)
                                                    : std::max(0, grid->num(ColWidth));
        auto &column = grid->header_columns[col];
        column.title = d.titles[col];
        column.width = is_auto ? -1 : col_width;
        if (col < grid->widths.size()) {
            grid->auto_widths[col] = is_auto;
            if (!is_auto)
                grid->widths[col] = col_width;
        }
    }
    grid->header_rows = d.row_titles;
    grid->write_header();
    grid->apply(HeaderData);
    d.committed = true;
    return true;
}

void close_designer(Designer &d, HWND window) {
    if (d.owner && IsWindow(d.owner)) {
        EnableWindow(d.owner, TRUE);
        if (is_window_on_screen(d.owner))
            SetActiveWindow(d.owner);
    }
    DestroyWindow(window);
}

void create_controls(Designer &d) {
    const auto instance = GetModuleHandleW(nullptr);
    const auto font = d.font;
    auto create = [&](LPCWSTR cls, LPCWSTR text, DWORD style, int x, int y, int width, int height, int id) {
        auto child = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, width, height, d.window,
                                     reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
        if (child)
            SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return child;
    };
    create(L"STATIC", L"表头行数:", SS_LEFT, 20, 20, 60, 18, 0);
    d.rows_edit = create(L"EDIT", L"", WS_BORDER | ES_NUMBER | ES_RIGHT, 84, 17, 50, 22, id_rows);
    create(L"STATIC", L"表头列数:", SS_LEFT, 148, 20, 60, 18, 0);
    d.cols_edit = create(L"EDIT", L"", WS_BORDER | ES_NUMBER | ES_RIGHT, 212, 17, 50, 22, id_cols);
    create(L"STATIC", L"双击标题可修改文字；选中列标题可设置列宽。", SS_LEFT, 276, 20, 340, 18, 0);

    d.list = create(WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_EDITLABELS,
                    20, 48, 596, 360, id_list);
    ListView_SetExtendedListViewStyle(d.list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(d.list, palette_card);
    ListView_SetTextBkColor(d.list, palette_card);
    ListView_SetTextColor(d.list, palette_text);
    const std::pair<LPCWSTR, int> columns[] = {{L"标题", 230}, {L"类型", 70}, {L"序号", 50}, {L"列宽", 80}};
    for (int index = 0; index < static_cast<int>(std::size(columns)); ++index) {
        LVCOLUMNW column{.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM,
                         .cx = columns[index].second,
                         .pszText = const_cast<wchar_t *>(columns[index].first),
                         .iSubItem = index};
        ListView_InsertColumn(d.list, index, &column);
    }
    if (auto header = reinterpret_cast<HWND>(SendMessageW(d.list, LVM_GETHEADER, 0, 0)))
        SendMessageW(header, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

    create(L"STATIC", L"列宽:", SS_LEFT, 20, 424, 34, 18, 0);
    d.width_edit = create(L"EDIT", L"", WS_BORDER | ES_NUMBER | ES_RIGHT, 58, 421, 56, 22, id_width);
    d.auto_check = create(L"BUTTON", L"自动调整列宽", BS_AUTOCHECKBOX | WS_TABSTOP, 126, 421, 110, 22, id_auto);
    create(L"BUTTON", L"确定", BS_OWNERDRAW | WS_TABSTOP, 446, 418, 82, 28, IDOK);
    create(L"BUTTON", L"取消", BS_OWNERDRAW | WS_TABSTOP, 536, 418, 80, 28, IDCANCEL);

    SetWindowTextW(d.rows_edit, std::to_wstring(d.grid->num(HeadRowCount)).c_str());
    SetWindowTextW(d.cols_edit, std::to_wstring(d.grid->num(HeadColCount)).c_str());
    populate(d);
    sync_fields(d);
}

LRESULT CALLBACK designer_proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE) {
        auto state = static_cast<CREATESTRUCTW *>(reinterpret_cast<void *>(lp))->lpCreateParams;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        return DefWindowProcW(window, message, wp, lp);
    }
    auto *d = reinterpret_cast<Designer *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!d)
        return DefWindowProcW(window, message, wp, lp);
    if (message == WM_CREATE) {
        d->window = window;
        d->font = make_ui_font(9, false);
        d->card_brush = CreateSolidBrush(palette_card);
        create_controls(*d);
        return 0;
    }
    if (message == WM_CLOSE) {
        close_designer(*d, window);
        return 0;
    }
    if (message == WM_NCDESTROY) {
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
        return DefWindowProcW(window, message, wp, lp);
    }
    if (message == WM_ERASEBKGND) {
        RECT client{};
        GetClientRect(window, &client);
        HBRUSH brush = CreateSolidBrush(palette_background);
        FillRect(reinterpret_cast<HDC>(wp), &client, brush);
        DeleteObject(brush);
        return 1;
    }
    if (message == WM_PAINT) {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        RECT client{};
        GetClientRect(window, &client);
        HBRUSH background = CreateSolidBrush(palette_background);
        FillRect(dc, &client, background);
        DeleteObject(background);
        HBRUSH card = CreateSolidBrush(palette_card);
        HPEN border = CreatePen(PS_SOLID, 1, palette_border);
        HGDIOBJ old_brush = SelectObject(dc, card);
        HGDIOBJ old_pen = SelectObject(dc, border);
        RoundRect(dc, 8, 8, client.right - 8, client.bottom - 8, 12, 12);
        SelectObject(dc, old_brush);
        SelectObject(dc, old_pen);
        DeleteObject(card);
        DeleteObject(border);
        EndPaint(window, &ps);
        return 0;
    }
    if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORBTN || message == WM_CTLCOLOREDIT) {
        auto dc = reinterpret_cast<HDC>(wp);
        SetTextColor(dc, palette_text);
        SetBkColor(dc, palette_card);
        SetBkMode(dc, OPAQUE);
        return reinterpret_cast<LRESULT>(d->card_brush ? d->card_brush : GetStockObject(WHITE_BRUSH));
    }
    if (message == WM_DRAWITEM) {
        auto *item = reinterpret_cast<DRAWITEMSTRUCT *>(lp);
        if (item->CtlID != IDOK && item->CtlID != IDCANCEL)
            return FALSE;
        const bool primary = item->CtlID == IDOK;
        const bool pressed = (item->itemState & ODS_SELECTED) != 0;
        HDC dc = item->hDC;
        RECT box = item->rcItem;
        const COLORREF fill = primary ? (pressed ? palette_primary_pressed : palette_primary)
                                     : (pressed ? RGB(0xec, 0xee, 0xf2) : palette_card);
        const COLORREF line = primary ? fill : palette_border;
        const COLORREF text = primary ? RGB(0xff, 0xff, 0xff) : RGB(0x60, 0x64, 0x6b);
        HBRUSH brush = CreateSolidBrush(fill);
        HPEN pen = CreatePen(PS_SOLID, 1, line);
        HGDIOBJ old_brush = SelectObject(dc, brush);
        HGDIOBJ old_pen = SelectObject(dc, pen);
        RoundRect(dc, box.left, box.top, box.right, box.bottom, 10, 10);
        SelectObject(dc, old_brush);
        SelectObject(dc, old_pen);
        DeleteObject(brush);
        DeleteObject(pen);
        wchar_t caption[64]{};
        GetWindowTextW(item->hwndItem, caption, static_cast<int>(std::size(caption)));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, text);
        HGDIOBJ old_font = SelectObject(dc, d->font ? d->font : GetStockObject(DEFAULT_GUI_FONT));
        RECT label = box;
        if (pressed)
            OffsetRect(&label, 0, 1);
        DrawTextW(dc, caption, -1, &label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, old_font);
        if (item->itemState & ODS_FOCUS) {
            RECT focus = box;
            InflateRect(&focus, -4, -4);
            DrawFocusRect(dc, &focus);
        }
        return TRUE;
    }
    if (message == WM_COMMAND) {
        const int id = LOWORD(wp);
        const int code = HIWORD(wp);
        if (id == IDOK) {
            if (commit(*d))
                close_designer(*d, window);
            return 0;
        }
        if (id == IDCANCEL) {
            close_designer(*d, window);
            return 0;
        }
        if (id == id_width && code == EN_CHANGE) {
            update_selected_width(*d, false);
            return 0;
        }
        if (id == id_auto && code == BN_CLICKED) {
            update_selected_width(*d, true);
            return 0;
        }
        if ((id == id_rows || id == id_cols) && code == EN_KILLFOCUS) {
            const auto edit = reinterpret_cast<HWND>(lp);
            const int fallback = id == id_rows ? d->grid->num(HeadRowCount) : d->grid->num(HeadColCount);
            const int limit = id == id_rows ? d->grid->rows() : d->grid->cols();
            SetWindowTextW(edit, std::to_wstring(std::clamp(number_of(edit, fallback), 0, limit)).c_str());
            return 0;
        }
        return 0;
    }
    if (message == WM_NOTIFY) {
        auto *header = reinterpret_cast<NMHDR *>(lp);
        if (header->idFrom != id_list)
            return 0;
        if (header->code == LVN_ENDLABELEDITW) {
            auto *edit = reinterpret_cast<NMLVDISPINFOW *>(lp);
            if (!edit->item.pszText)
                return FALSE;
            const auto index = static_cast<int>(edit->item.lParam & 0xffffu);
            const auto kind = static_cast<int>(static_cast<unsigned>(edit->item.lParam) >> 16);
            if (kind == kind_column && index >= 0 && index < static_cast<int>(d->titles.size()))
                d->titles[static_cast<std::size_t>(index)] = edit->item.pszText;
            else if (kind == kind_row && index >= 0 && index < static_cast<int>(d->row_titles.size()))
                d->row_titles[static_cast<std::size_t>(index)] = edit->item.pszText;
            return TRUE;
        }
        if (header->code == LVN_ITEMCHANGED) {
            sync_fields(*d);
            return 0;
        }
        if (header->code == NM_DBLCLK) {
            const auto item = ListView_GetNextItem(d->list, -1, LVNI_SELECTED);
            if (item >= 0)
                ListView_EditLabel(d->list, item);
            return 0;
        }
        return 0;
    }
    if (message == WM_GETDLGCODE)
        return DLGC_WANTALLKEYS;
    return DefWindowProcW(window, message, wp, lp);
}

bool design_header(Grid &grid, bool &modified) {
    modified = false;
    if (!IsWindow(grid.window))
        return false;
    constexpr wchar_t class_name[] = L"EDKAdvancedGridHeaderDesigner";
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{.lpfnWndProc = &designer_proc,
                 .hInstance = instance,
                 .hCursor = LoadCursorW(nullptr, IDC_ARROW),
                 .hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1),
                 .lpszClassName = class_name};
    RegisterClassW(&wc);

    Designer state;
    state.grid = &grid;
    state.titles.resize(static_cast<std::size_t>(grid.cols()));
    state.widths = grid.widths;
    state.autos = grid.auto_widths;
    state.widths.resize(state.titles.size(), std::max(0, grid.num(ColWidth)));
    state.autos.resize(state.titles.size(), false);
    state.row_titles.resize(static_cast<std::size_t>(grid.rows()));
    for (int col = 0; col < grid.cols(); ++col)
        state.titles[static_cast<std::size_t>(col)] = col < static_cast<int>(grid.header_columns.size())
                                                         ? grid.header_columns[static_cast<std::size_t>(col)].title
                                                         : grid.read_cell({0, col}).text;
    for (int row = 0; row < grid.rows(); ++row)
        state.row_titles[static_cast<std::size_t>(row)] = row < static_cast<int>(grid.header_rows.size())
                                                              ? grid.header_rows[static_cast<std::size_t>(row)]
                                                              : grid.read_cell({row, 0}).text;

    const HWND root = GetAncestor(grid.window, GA_ROOT);
    const HWND owner = is_window_on_screen(root) ? root : nullptr;
    state.owner = owner;
    // 设计期由 IDE 触发时前台窗口就是 IDE 主窗口，以它的中心为准；运行期则用表格所属的顶层窗口。
    HWND anchor_window = owner;
    if (HWND foreground = GetForegroundWindow()) {
        if (foreground != owner && is_window_on_screen(foreground))
            anchor_window = foreground;
    }
    RECT anchor{};
    if (!anchor_window || !GetWindowRect(anchor_window, &anchor) || IsRectEmpty(&anchor)) {
        anchor_window = owner;
        if (!owner || !GetWindowRect(owner, &anchor) || IsRectEmpty(&anchor)) {
            POINT pt{};
            GetCursorPos(&pt);
            MONITORINFO cursor_mon{sizeof(cursor_mon)};
            if (GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &cursor_mon))
                anchor = cursor_mon.rcWork;
            else
                anchor = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        }
    }
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &monitor))
        monitor.rcWork = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    // 只取锚窗口与所在显示器工作区的交集，避免跨屏窗口把对话框挤到另一块屏幕。
    RECT scope = anchor;
    if (scope.left < monitor.rcWork.left)
        scope.left = monitor.rcWork.left;
    if (scope.top < monitor.rcWork.top)
        scope.top = monitor.rcWork.top;
    if (scope.right > monitor.rcWork.right)
        scope.right = monitor.rcWork.right;
    if (scope.bottom > monitor.rcWork.bottom)
        scope.bottom = monitor.rcWork.bottom;
    if (scope.right <= scope.left || scope.bottom <= scope.top)
        scope = monitor.rcWork;
    const int width = 660;
    const int height = 520;
    int left = scope.left + ((scope.right - scope.left) - width) / 2;
    int top = scope.top + ((scope.bottom - scope.top) - height) / 2;
    const int lowest_left = monitor.rcWork.right - width;
    const int lowest_top = monitor.rcWork.bottom - height;
    if (left < monitor.rcWork.left)
        left = monitor.rcWork.left;
    if (left > lowest_left)
        left = lowest_left;
    if (left < monitor.rcWork.left)
        left = monitor.rcWork.left;
    if (top < monitor.rcWork.top)
        top = monitor.rcWork.top;
    if (top > lowest_top)
        top = lowest_top;
    if (top < monitor.rcWork.top)
        top = monitor.rcWork.top;
    auto window = CreateWindowExW(WS_EX_DLGMODALFRAME, class_name, L"表头设置", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                                  left, top, width, height, owner, nullptr, instance, &state);
    if (!window)
        return false;
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    SetForegroundWindow(window);
    if (owner && IsWindow(owner))
        EnableWindow(owner, FALSE);
    MSG msg{};
    BOOL status = TRUE;
    while (IsWindow(window) && (status = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        if (!IsWindow(window))
            break;
        if (!IsDialogMessageW(window, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (owner && IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        if (is_window_on_screen(owner))
            SetActiveWindow(owner);
    }
    if (IsWindow(window))
        DestroyWindow(window);
    if (status == 0)
        PostQuitMessage(static_cast<int>(msg.wParam));
    modified = state.committed;
    return true;
}

} // namespace

abi::bool_t EDK_WINAPI customize(abi::hunit_t handle, int property, abi::bool_t *changed, void *) {
    if (!changed || property != HeaderData)
        return FALSE;
    *changed = FALSE;
    auto unit = find(window_of(handle));
    if (!unit)
        return FALSE;
    auto *grid = dynamic_cast<Grid *>(unit.get());
    if (!grid)
        return FALSE;
    try {
        bool modified = false;
        if (!design_header(*grid, modified))
            return FALSE;
        *changed = modified ? TRUE : FALSE;
        return TRUE;
    } catch (const std::exception &) {
        return FALSE;
    }
}

} // namespace egrid
