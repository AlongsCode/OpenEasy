#include "../library.hpp"

// 类型 7「块大小」
namespace {

constexpr std::array elements{
    edk::enum_item("KB32", nullptr, 1, "表示每块大小为32KB。"),
    edk::enum_item("KB64", nullptr, 2, "表示每块大小为64KB。"),
    edk::enum_item("KB128", nullptr, 3, "表示每块大小为128KB。"),
    edk::enum_item("KB256", nullptr, 4, "表示每块大小为256KB。"),
    edk::enum_item("KB512", nullptr, 5, "表示每块大小为512KB。"),
    edk::enum_item("KB1024", nullptr, 6, "表示每块大小为1024KB。"),
    edk::enum_item("KB2048", nullptr, 7, "表示每块大小为2048KB。"),
};

} // namespace

EDK_DEFINE_ENUM(btdownload, 7,
    "块大小", "PieceSize", "本数据类型包括了关于块大小的常量。", elements, abi::os_win | abi::os_linux)
