#include "control.hpp"

namespace iext::list_view {

HWND window_of(abi::hunit_t unit) noexcept {
    if (!unit || unit == abi::nr_err) return nullptr;
    const auto handle = edk::host::notify(abi::NotifySys::NasGetHwndOfCwndObject, unit);
    return handle == abi::nr_err ? nullptr : reinterpret_cast<HWND>(handle);
}

std::wstring Control::caption(int row, int column) const {
    std::wstring text(128, L'\0');
    LVITEMW item{};
    item.iSubItem = column;
    for (;;) {
        item.pszText = text.data();
        item.cchTextMax = static_cast<int>(text.size());
        const auto count = SendMessageW(window, LVM_GETITEMTEXTW, row, reinterpret_cast<LPARAM>(&item));
        if (count < item.cchTextMax - 1) {
            text.resize(count);
            return text;
        }
        text.resize(text.size() * 2);
    }
}

std::wstring Control::column_caption(int index) const {
    std::wstring text(128, L'\0');
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT;
    for (;;) {
        col.pszText = text.data();
        col.cchTextMax = static_cast<int>(text.size());
        if (!SendMessageW(window, LVM_GETCOLUMNW, index, reinterpret_cast<LPARAM>(&col))) return {};
        const auto count = std::char_traits<wchar_t>::length(text.c_str());
        if (count < text.size() - 1) {
            text.resize(count);
            return text;
        }
        text.resize(text.size() * 2);
    }
}

LVITEMW Control::item(int row, int column, UINT mask) const {
    LVITEMW item{};
    item.mask = mask;
    item.iItem = row;
    item.iSubItem = column;
    item.iImage = -1;
    SendMessageW(window, LVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&item));
    return item;
}

LVCOLUMNW Control::column(int index, UINT mask) const {
    LVCOLUMNW col{};
    col.mask = mask;
    col.iImage = -1;
    SendMessageW(window, LVM_GETCOLUMNW, index, reinterpret_cast<LPARAM>(&col));
    return col;
}

void Control::set_item(int row, int column, LVITEMW item) const {
    item.iItem = row;
    item.iSubItem = column;
    SendMessageW(window, LVM_SETITEMW, 0, reinterpret_cast<LPARAM>(&item));
}

} // namespace iext::list_view
