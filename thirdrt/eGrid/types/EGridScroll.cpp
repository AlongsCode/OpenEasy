#include "../library.hpp"

// 类型 10「表格滚动条」
namespace {

constexpr std::array elements{
    edk::enum_item("滚动到顶部", "Top", 6, "SB_TOP"),
    edk::enum_item("滚动到底部", "Bottom", 7, "SB_BOTTOM"),
    edk::enum_item("向下滚动一行", "LineDown", 1, "SB_LINEDOWN"),
    edk::enum_item("向上滚动一行", "LineUp", 0, "SB_LINEUP"),
    edk::enum_item("向下滚动一页", "PageDown", 3, "SB_PAGEDOWN"),
    edk::enum_item("向上滚动一页", "PageUp", 2, "SB_PAGEUP"),
    edk::enum_item("滚动到左边", "Left", 6, "SB_LEFT，滚动到最左边"),
    edk::enum_item("滚动到右边", "Right", 7, "SB_RIGHT，滚动到最右边"),
    edk::enum_item("向左滚动", "LineLeft", 0, "SB_LINELEFT"),
    edk::enum_item("向右滚动", "LineRight", 1, "SB_LINERIGHT"),
    edk::enum_item("向左滚动一页", "PageLeft", 2, "SB_PAGELEFT"),
    edk::enum_item("向右滚动一页", "PageRight", 3, "SB_PAGERIGHT"),
    edk::enum_item("滚动到绝对位置", "ThumbPosition", 4,
                   "SB_THUMBPOSITION，滚动到一个绝对位置。当前位置在nPos中指定。"),
    edk::enum_item("滚动到指定位置", "ThumbTrack", 5,
                   "SB_THUMBTRACK，拖动滚动框到指定位置。当前位置在nPos中指定。"),
    edk::enum_item("结束滚动", "EndScroll", 8, "SB_ENDSCROLL"),
};

} // namespace

EDK_DEFINE_ENUM(eGrid, 10,
    "表格滚动条", "EGridScroll", "提供“横向滚动条被改变”“纵向滚动条被改变”事件中所使用的滚动条通知代码常量", elements)
