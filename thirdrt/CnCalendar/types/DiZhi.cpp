#include "../library.hpp"

// 类型 2「地支」
namespace {

constexpr std::array elements{
    edk::enum_item("子", "", 1, nullptr),
    edk::enum_item("丑", "", 2, nullptr),
    edk::enum_item("寅", "", 3, nullptr),
    edk::enum_item("卯", "", 4, nullptr),
    edk::enum_item("辰", "", 5, nullptr),
    edk::enum_item("巳", "", 6, nullptr),
    edk::enum_item("午", "", 7, nullptr),
    edk::enum_item("未", "", 8, nullptr),
    edk::enum_item("申", "", 9, nullptr),
    edk::enum_item("酉", "", 10, nullptr),
    edk::enum_item("戌", "", 11, nullptr),
    edk::enum_item("亥", "", 12, nullptr),
};

} // namespace

EDK_DEFINE_ENUM(CnCalendar, 2,
    "地支", "DiZhi", "", elements, abi::os_win | abi::os_linux)
