#include "../library.hpp"

// 类型 1「控制台颜色」
#ifndef __E_STATIC_LIB
namespace {

constexpr std::array elements{
    edk::enum_item("黑色", nullptr, 1, "黑色"),
    edk::enum_item("红褐", nullptr, 2, "红褐色"),
    edk::enum_item("墨绿", nullptr, 3, "墨绿色"),
    edk::enum_item("褐绿", nullptr, 4, "褐绿色"),
    edk::enum_item("藏青", nullptr, 5, "藏青色"),
    edk::enum_item("紫红", nullptr, 6, "紫红色"),
    edk::enum_item("深青", nullptr, 7, "深青色"),
    edk::enum_item("银白", nullptr, 8, "银白色"),
    edk::enum_item("灰色", nullptr, 9, "灰色"),
    edk::enum_item("红色", nullptr, 10, "红色"),
    edk::enum_item("绿色", nullptr, 11, "绿色"),
    edk::enum_item("黄色", nullptr, 12, "黄色"),
    edk::enum_item("蓝色", nullptr, 13, "蓝色"),
    edk::enum_item("品红", nullptr, 14, "品红色"),
    edk::enum_item("艳青", nullptr, 15, "艳青"),
    edk::enum_item("白色", nullptr, 16, "白色"),
};

} // namespace

EDK_DEFINE_ENUM(console, 1,
    "控制台颜色", "ConsoleColor", "本数据类型包括了控制台颜色常量", elements, abi::os_win | abi::os_linux)
#endif
