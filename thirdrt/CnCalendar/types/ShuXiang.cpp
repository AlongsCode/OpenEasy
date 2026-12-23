#include "../library.hpp"

// 类型 3「属相」
namespace {

constexpr std::array elements{
    edk::enum_item("鼠", "", 1, nullptr),
    edk::enum_item("牛", "", 2, nullptr),
    edk::enum_item("虎", "", 3, nullptr),
    edk::enum_item("兔", "", 4, nullptr),
    edk::enum_item("龙", "", 5, nullptr),
    edk::enum_item("蛇", "", 6, nullptr),
    edk::enum_item("马", "", 7, nullptr),
    edk::enum_item("羊", "", 8, nullptr),
    edk::enum_item("猴", "", 9, nullptr),
    edk::enum_item("鸡", "", 10, nullptr),
    edk::enum_item("狗", "", 11, nullptr),
    edk::enum_item("猪", "", 12, nullptr),
};

} // namespace

EDK_DEFINE_ENUM(CnCalendar, 3,
    "属相", "ShuXiang", "", elements, abi::os_win | abi::os_linux)
