#pragma once

#include "control.hpp"

namespace iext::list_view {

// 私有属性从 0 开始，宿主单独处理左边、顶边等 8 个通用属性。
enum class Property {
    Border, TextColor, TextBackColor, BackColor, Font, View, Align, AutoArrange,
    WrapText, Columns, NoHeader, HeaderImages, ClickableHeader, FullRow, Grid,
    DragColumns, Images, StateImages, HotTrack, HandCursor, UnderlineCold,
    UnderlineHot, Editable, Sort, CheckBoxes, FlatScroll, SingleSelect,
    Current, ShowSelection, Items, EditingText,
    DoubleClickEdit, SortOnClick, Alternate, AlternateColor, AlternateColor2, EditColumn
};

struct Properties {
    std::int32_t border = 1, textColor = 0, textBackColor = 0xffffff, backColor = 0xffffff;
    std::int32_t view = 0, align = 0, autoArrange = 1, wrapText = 1;
    std::int32_t noHeader = 0, clickableHeader = 1, fullRow = 0, grid = 0, dragColumns = 0;
    std::int32_t hotTrack = 0, handCursor = 1, underlineHot = 1, underlineCold = 1;
    std::int32_t editable = 0, dblClickEdit = 0, sort = 0, checkBoxes = 0, flatScroll = 0;
    std::int32_t singleSelect = 1, current = -1, showSelection = 0;
    std::int32_t sortOnClick = 0, alternate = 0, alternateColor = 0xFCFAF7;
    std::int32_t alternateColor2 = CLR_DEFAULT, editColumn = -1;
    edk::bytes font, headerImages, images, columns, stateImages, items;

    static Properties load(abi::byte_t* data, int size);
    HGLOBAL save(int* size = nullptr) const;
    void convert(abi::pfn_cnv_t convert, std::intptr_t param);
    bool get(Property index, abi::unit_property_value& value);
    bool set(Property index, const abi::unit_property_value& value);
};

// 报表列和表项是紧凑记录，文本以 NUL 结束，数值字段为小端 int32。
struct Column {
    std::uint8_t imageOnRight;
    int image, alignment, width;
    std::string title;
};
struct Item {
    std::uint8_t subItem;
    int image, stateImage, indent, data;
    std::string title, tip;
};
std::vector<Column> read_columns(const edk::bytes& data);
std::vector<Item> read_items(const edk::bytes& data);

} // namespace iext::list_view
