#include "../library.hpp"

// 类型 1「像素类型」
namespace {

constexpr std::array elements{
    edk::enum_item("黑白", "BW", 0, nullptr),
    edk::enum_item("GRAY", "GRAY", 1, nullptr),
    edk::enum_item("RGB", "RGB", 2, nullptr),
    edk::enum_item("PALETTE", "PALETTE", 3, nullptr),
    edk::enum_item("CMY", "CMY", 4, nullptr),
    edk::enum_item("CMYK", "CMYK", 5, nullptr),
    edk::enum_item("YUV", "YUV", 6, nullptr),
    edk::enum_item("YUVK", "YUVK", 7, nullptr),
    edk::enum_item("CIEXYZ", "CIEXYZ", 8, nullptr),
};

} // namespace

EDK_DEFINE_ENUM(twain, 1,
    "像素类型", "PelsType", "本数据类型包括了“像素类型”的常量", elements)
