#include "../library.hpp"

// 类型 6「音量类型」
namespace {

constexpr std::array elements{
    edk::enum_item("主音量", "Master", 4, nullptr),
    edk::enum_item("波形", "WaveOut", 4104, nullptr),
    edk::enum_item("麦克", "Microphone", 4099, nullptr),
    edk::enum_item("CD", "CD", 4101, nullptr),
    edk::enum_item("电话线", "TelphoneLine", 4102, nullptr),
    edk::enum_item("线路输入", "LineIn", 4098, nullptr),
    edk::enum_item("软件合成器", "MIDI", 4100, nullptr),
};

} // namespace

EDK_DEFINE_ENUM(eMMedia, 6,
    "音量类型", "VolumeType", "", elements)
