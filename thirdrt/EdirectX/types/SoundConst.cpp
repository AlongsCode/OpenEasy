#include "../library.hpp"

// 类型 14「声音常量」
namespace {

constexpr std::array elements{
    edk::enum_item("正常3D模式", "DS3DMODE_NORMAL", 0, "正常3D处理模式。"),
    edk::enum_item("关联3D模式", "DS3DMODE_HEADRELATIVE ", 1, "关联3D处理模式。"),
    edk::enum_item("关闭3D模式", "DS3DMODE_DISABLE", 2, "关闭3D处理模式。"),
    edk::enum_item("左声道", "lvol", 0, ""),
    edk::enum_item("右声道", "rvol ", 1, ""),
};

} // namespace

EDK_DEFINE_ENUM(EdirectX, 14,
    "声音常量", "SoundConst", "一些有关声音的常量", elements)
