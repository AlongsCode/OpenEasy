#include "../library.hpp"

// 类型 4「节气」
namespace {

constexpr std::array elements{
    edk::enum_item("立春", "", 1, nullptr),
    edk::enum_item("雨水", "", 2, nullptr),
    edk::enum_item("惊蛰", "", 3, nullptr),
    edk::enum_item("春分", "", 4, nullptr),
    edk::enum_item("清明", "", 5, nullptr),
    edk::enum_item("谷雨", "", 6, nullptr),
    edk::enum_item("立夏", "", 7, nullptr),
    edk::enum_item("小满", "", 8, nullptr),
    edk::enum_item("芒种", "", 9, nullptr),
    edk::enum_item("夏至", "", 10, nullptr),
    edk::enum_item("小暑", "", 11, nullptr),
    edk::enum_item("大暑", "", 12, nullptr),
    edk::enum_item("立秋", "", 13, nullptr),
    edk::enum_item("处暑", "", 14, nullptr),
    edk::enum_item("白露", "", 15, nullptr),
    edk::enum_item("秋分", "", 16, nullptr),
    edk::enum_item("寒露", "", 17, nullptr),
    edk::enum_item("霜降", "", 18, nullptr),
    edk::enum_item("立冬", "", 19, nullptr),
    edk::enum_item("小雪", "", 20, nullptr),
    edk::enum_item("大雪", "", 21, nullptr),
    edk::enum_item("冬至", "", 22, nullptr),
    edk::enum_item("小寒", "", 23, nullptr),
    edk::enum_item("大寒", "", 24, nullptr),
};

} // namespace

EDK_DEFINE_ENUM(CnCalendar, 4,
    "节气", "JieQi", "", elements, abi::os_win | abi::os_linux)
