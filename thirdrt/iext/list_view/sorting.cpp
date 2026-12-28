#include "window.hpp"
#include <shlwapi.h>
#include <cmath>
#include <cwchar>

namespace iext::list_view {
namespace {

class PauseRedraw {
public:
    explicit PauseRedraw(HWND window)
        : window_(window), paused_(IsWindowVisible(window) && !GetPropW(window, L"SysSetRedraw")) {
        if (paused_) SendMessageW(window_, WM_SETREDRAW, FALSE, 0);
    }

    ~PauseRedraw() {
        if (!paused_ || !IsWindow(window_)) return;
        SendMessageW(window_, WM_SETREDRAW, TRUE, 0);
        RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    }

private:
    HWND window_;
    bool paused_;
};

// 排序前把整行内容取出来，重新插入后能完整还原图片、状态图片、缩进和数值。
struct RowSnapshot {
    std::vector<std::wstring> cells;
    std::vector<int> images;
    std::wstring key, tip;
    LPARAM data{};
    int stateImage{-1}, indent{};
    bool selected{}, focused{};
};

bool as_number(const std::wstring& text, double& value) {
    if (text.empty()) return false;
    wchar_t* end = nullptr;
    const double parsed = std::wcstod(text.c_str(), &end);
    if (end != text.c_str() + text.size() || !std::isfinite(parsed)) return false;
    value = parsed;
    return true;
}

// 纯数字按数值比较（“2” < “10”），并与非数字分区比较以保证严格弱序无传递环。
int compare(const std::wstring& left, const std::wstring& right) {
    double a{}, b{};
    const bool na = as_number(left, a);
    const bool nb = as_number(right, b);
    if (na && nb) return a < b ? -1 : a > b ? 1 : 0;
    if (na != nb) return na ? -1 : 1;
    return StrCmpLogicalW(left.c_str(), right.c_str());
}

} // namespace

void Window::sort_rows(int column, bool descending) {
    if (!IsWindow(window) || props.view != 3) return;
    end_edit(true);
    const int columns = std::max(1, Control::columns());
    const int count = ListView_GetItemCount(window);
    column = std::clamp(column, 0, columns - 1);
    if (count <= 0) {
        sortColumn = column;
        sortDescending = descending;
        update_sort_arrow();
        return;
    }

    std::vector<RowSnapshot> rows(static_cast<size_t>(count));
    for (int row = 0; row < count; ++row) {
        auto& snapshot = rows[static_cast<size_t>(row)];
        snapshot.cells.reserve(columns);
        snapshot.images.reserve(columns);
        for (int col = 0; col < columns; ++col) {
            snapshot.images.push_back(item(row, col, LVIF_IMAGE).iImage);
            snapshot.cells.push_back(caption(row, col));
        }
        snapshot.key = snapshot.cells[static_cast<size_t>(column)];
        const auto state = static_cast<UINT>(ListView_GetItemState(window, row,
            LVIS_SELECTED | LVIS_FOCUSED | LVIS_STATEIMAGEMASK));
        snapshot.selected = (state & LVIS_SELECTED) != 0;
        snapshot.focused = (state & LVIS_FOCUSED) != 0;
        const auto image = (state & LVIS_STATEIMAGEMASK) >> 12;
        snapshot.stateImage = image ? static_cast<int>(image) - 1 : -1;
        const auto extra = item(row, 0, LVIF_PARAM | LVIF_INDENT);
        snapshot.data = extra.lParam;
        snapshot.indent = extra.iIndent;
        if (static_cast<size_t>(row) < tips.size()) snapshot.tip = tips[static_cast<size_t>(row)];
    }

    std::stable_sort(rows.begin(), rows.end(), [descending](const RowSnapshot& left, const RowSnapshot& right) {
        const int order = compare(left.key, right.key);
        return descending ? order > 0 : order < 0;
    });

    const PauseRedraw pause(window);
    ListView_DeleteAllItems(window);
    tips.clear();
    int row = 0;
    for (const auto& snapshot : rows) {
        LVITEMW main{};
        main.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM | LVIF_INDENT;
        main.iItem = row;
        main.pszText = const_cast<wchar_t*>(snapshot.cells[0].c_str());
        main.iImage = snapshot.images[0];
        main.lParam = snapshot.data;
        main.iIndent = snapshot.indent;
        if (snapshot.stateImage >= 0) {
            main.mask |= LVIF_STATE;
            main.stateMask = LVIS_STATEIMAGEMASK;
            main.state = INDEXTOSTATEIMAGEMASK(snapshot.stateImage + 1);
        }
        if (ListView_InsertItem(window, &main) < 0) continue;
        for (int col = 1; col < columns; ++col) {
            LVITEMW cell{};
            cell.mask = LVIF_TEXT | LVIF_IMAGE;
            cell.pszText = const_cast<wchar_t*>(snapshot.cells[static_cast<size_t>(col)].c_str());
            cell.iImage = snapshot.images[static_cast<size_t>(col)];
            set_item(row, col, cell);
        }
        if (!snapshot.tip.empty()) {
            if (tips.size() <= static_cast<size_t>(row)) tips.resize(static_cast<size_t>(row) + 1);
            tips[static_cast<size_t>(row)] = snapshot.tip;
        }
        if (snapshot.selected) ListView_SetItemState(window, row, LVIS_SELECTED, LVIS_SELECTED);
        if (snapshot.focused) {
            ListView_SetItemState(window, row, LVIS_FOCUSED, LVIS_FOCUSED);
            ListView_EnsureVisible(window, row, FALSE);
        }
        ++row;
    }
    sortColumn = column;
    sortDescending = descending;
    update_sort_arrow();
}

void Window::update_sort_arrow() {
    const auto header = ListView_GetHeader(window);
    if (!header) return;
    for (int index = 0, count = Header_GetItemCount(header); index < count; ++index) {
        HDITEMW item{};
        item.mask = HDI_FORMAT;
        if (!Header_GetItem(header, index, &item)) continue;
        const auto format = (item.fmt & ~(HDF_SORTUP | HDF_SORTDOWN)) |
            (index == sortColumn ? (sortDescending ? HDF_SORTDOWN : HDF_SORTUP) : 0);
        if (format == item.fmt) continue;
        item.fmt = format;
        Header_SetItem(header, index, &item);
    }
}

} // namespace iext::list_view
