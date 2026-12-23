#include "../library.hpp"

// 类型 2「文本语音常量」
namespace {

constexpr std::array elements{
    edk::enum_item("字符串", "String", 0, nullptr),
    edk::enum_item("文本文件名", "TextFileName", 1, nullptr),
    edk::enum_item("XML文件名", "XMLFileName", 2, nullptr),
    edk::enum_item("中文识别", "ChineseReco", 0, nullptr),
    edk::enum_item("英文识别", "EnglishReco", 1, nullptr),
    edk::enum_item("系统作用域", "SystemField", 0, nullptr),
    edk::enum_item("程序作用域", "DialogField", 1, nullptr),
};

} // namespace

EDK_DEFINE_ENUM(ESpeechEngine, 2,
    "文本语音常量", "TextSpeechConst", "提供文本语音支持库中所要使用的常量枚举值", elements)
