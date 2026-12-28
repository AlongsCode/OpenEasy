#include "window.hpp"
#include <windowsx.h>

namespace iext::list_view {
namespace {

constexpr UINT_PTR editor_subclass = 2;

struct EditSlot {
    std::weak_ptr<Window> list;
    int row{}, column{};
    bool ending{};
};

std::wstring editor_text(HWND editor) {
    const int length = std::max(0, GetWindowTextLengthW(editor));
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(editor, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

void finish_edit(EditSlot* slot, bool commit);

// 第 0 列 LVM_GETSUBITEMRECT 不返回列矩形，用表头的列矩形与行矩形拼出来。
bool cell_bounds(HWND list, int row, int column, RECT& out) {
    if (column > 0) {
        out.left = column;
        return ListView_GetSubItemRect(list, row, column, LVIR_BOUNDS, &out) != FALSE;
    }
    RECT row_rect{};
    if (!ListView_GetItemRect(list, row, &row_rect, LVIR_BOUNDS)) return false;
    RECT column_rect{};
    const HWND header = ListView_GetHeader(list);
    if (header && Header_GetItemRect(header, 0, &column_rect)) {
        MapWindowPoints(header, list, reinterpret_cast<POINT*>(&column_rect), 2);
        out = {column_rect.left, row_rect.top, column_rect.right, row_rect.bottom};
        return out.right > out.left;
    }
    out = row_rect;
    return true;
}

LRESULT CALLBACK editor_proc(HWND editor, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto slot = reinterpret_cast<EditSlot*>(data);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(editor, editor_proc, editor_subclass);
        delete slot;
        return DefSubclassProc(editor, msg, wp, lp);
    }
    if (msg == WM_GETDLGCODE) return DLGC_WANTALLKEYS;
    if (msg == WM_KEYDOWN) {
        if (wp == VK_RETURN || wp == VK_TAB) {
            finish_edit(slot, true);
            return 0;
        }
        if (wp == VK_ESCAPE) {
            finish_edit(slot, false);
            return 0;
        }
    } else if (msg == WM_KILLFOCUS) {
        finish_edit(slot, true);
    }
    return DefSubclassProc(editor, msg, wp, lp);
}

// 提交或取消并销毁编辑框；销毁会连带释放 slot，之后不可再访问它。
void finish_edit(EditSlot* slot, bool commit) {
    const auto list = slot->list.lock();
    if (!list || slot->ending || !list->editor) return;
    slot->ending = true;
    const int row = slot->row, column = slot->column;
    const HWND editor = std::exchange(list->editor, nullptr);
    const std::wstring text = commit ? editor_text(editor) : std::wstring{};
    DestroyWindow(editor);
    if (!commit || !IsWindow(list->window)) {
        list->props.editColumn = -1;
        return;
    }
    auto previous = std::move(list->editingText);
    list->editingText = edk::os::from_wide(text);
    const bool accept = list->fire(EndEdit, {row});
    list->editingText = std::move(previous);
    list->props.editColumn = -1;
    if (accept && IsWindow(list->window) && row >= 0 && row < ListView_GetItemCount(list->window))
        ListView_SetItemText(list->window, row, column, const_cast<wchar_t*>(text.c_str()));
}

} // namespace

bool Window::begin_edit(int row, int column) {
    if (!IsWindow(window) || id.design || props.view != 3) return false;
    if (row < 0 || row >= ListView_GetItemCount(window)) return false;
    if (column < 0 || column >= std::max(1, Control::columns())) return false;
    end_edit(true);
    ListView_EnsureVisible(window, row, FALSE);
    RECT cell{};
    if (!cell_bounds(window, row, column, cell)) return false;
    props.editColumn = column;
    if (!fire(BeginEdit, {row})) {
        props.editColumn = -1;
        return false;
    }
    const auto state = window_state(window);
    if (!state) {
        props.editColumn = -1;
        return false;
    }
    const auto text = caption(row, column);
    const HWND editor = CreateWindowExW(0, L"EDIT", text.c_str(),
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | ES_LEFT,
        cell.left, cell.top, std::max<int>(cell.right - cell.left, 32), std::max<int>(cell.bottom - cell.top, 18),
        window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!editor) {
        props.editColumn = -1;
        return false;
    }
    SendMessageW(editor, WM_SETFONT, SendMessageW(window, WM_GETFONT, 0, 0), TRUE);
    SendMessageW(editor, EM_SETSEL, 0, -1);
    auto slot = std::make_unique<EditSlot>();
    slot->list = state;
    slot->row = row;
    slot->column = column;
    if (!SetWindowSubclass(editor, editor_proc, editor_subclass, reinterpret_cast<DWORD_PTR>(slot.get()))) {
        DestroyWindow(editor);
        props.editColumn = -1;
        return false;
    }
    this->editor = editor;
    slot.release();
    SetFocus(editor);
    return true;
}

void Window::end_edit(bool commit) {
    const HWND editor = this->editor;
    if (!editor) return;
    DWORD_PTR data{};
    if (!GetWindowSubclass(editor, editor_proc, editor_subclass, &data)) {
        this->editor = nullptr;
        DestroyWindow(editor);
        return;
    }
    finish_edit(reinterpret_cast<EditSlot*>(data), commit);
}

} // namespace iext::list_view
