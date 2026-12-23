#include "../library.hpp"

// 类型 8「矢量组件类型」
namespace {

constexpr std::array elements{
    edk::enum_item("矢量精灵", "VectorElementSprite", 1, "矢量精灵类型。"),
    edk::enum_item("矢量按钮", "VectorElementButton", 2, "矢量按钮类型。"),
    edk::enum_item("矢量图形", "VectorElementShape", 3, "矢量图形类型。"),
    edk::enum_item("矢量编辑框", "VectorElementEditText", 4, "矢量编辑框类型。"),
};

} // namespace

EDK_DEFINE_ENUM(EVectorAFrame, 8,
    "矢量组件类型", "VectorElementType", "定义了矢量组件类型常量。", elements, abi::os_win | abi::os_linux)
