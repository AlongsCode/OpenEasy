#pragma once

#include "../library.hpp"
#include <windows.h>
#include <commctrl.h>

namespace iext::list_view {

HWND window_of(abi::hunit_t unit) noexcept;

// 成员命令的首个 ABI 实参是窗体、组件编号对。窗口生命周期由核心库管理。
struct Control {
    HWND window;

    int columns() const { return Header_GetItemCount(ListView_GetHeader(window)); }
    std::wstring caption(int row, int column) const;
    std::wstring column_caption(int column) const;
    LVITEMW item(int row, int column, UINT mask) const;
    LVCOLUMNW column(int index, UINT mask) const;
    void set_item(int row, int column, LVITEMW item) const;
};

inline int alignment(int value) {
    return value == 1 ? LVCFMT_CENTER : value == 2 ? LVCFMT_RIGHT : LVCFMT_LEFT;
}

inline void set_state_image(HWND window, int row, int image) {
    if (image >= -1 && image <= 14)
        ListView_SetItemState(window, row, INDEXTOSTATEIMAGEMASK(image + 1), LVIS_STATEIMAGEMASK);
}

} // namespace iext::list_view

template<>
struct edk::detail::scalar_traits<iext::list_view::Control> {
    static iext::list_view::Control read(const abi::mdata_inf& value) {
        const auto id = value.m_unit;
        const auto unit = edk::host::notify(abi::NotifySys::NrsGetAndCheckUnitPtr, id.form_id, id.unit_id);
        const auto window = iext::list_view::window_of(unit);
        if (!window) throw edk::runtime_error("超级列表框尚未创建");
        return {window};
    }
};
