#include "../library.hpp"

// 类型 15「内存类别」
namespace {

constexpr std::array elements{
    edk::enum_item("显存", "VideoMemory", 0, ""),
    edk::enum_item("系统主存", "SystemMemory", 1, ""),
    edk::enum_item("优化选择", "VideoThenSys", 2, "优先选择显存，如果显存不符合要求，然后再选择系统主存"),
};

} // namespace

EDK_DEFINE_ENUM(EdirectX, 15,
    "内存类别", "MemKindConst", "创建页面的时候，选择新建页面所在的内存位置", elements)
