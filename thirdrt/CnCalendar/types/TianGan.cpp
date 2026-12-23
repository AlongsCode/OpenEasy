#include "../library.hpp"

// 类型 1「天干」
namespace {

constexpr std::array elements{
    edk::enum_item("甲", "", 1, nullptr),
    edk::enum_item("乙", "", 2, nullptr),
    edk::enum_item("丙", "", 3, nullptr),
    edk::enum_item("丁", "", 4, nullptr),
    edk::enum_item("戊", "", 5, nullptr),
    edk::enum_item("己", "", 6, nullptr),
    edk::enum_item("庚", "", 7, nullptr),
    edk::enum_item("辛", "", 8, nullptr),
    edk::enum_item("壬", "", 9, nullptr),
    edk::enum_item("癸", "", 10, nullptr),
};

} // namespace

EDK_DEFINE_ENUM(CnCalendar, 1,
    "天干", "TianGan", "", elements, abi::os_win | abi::os_linux)
