#include "../units/rich.hpp"

// 命令 32「RTF到纯文本」

namespace {
std::string fnRTFToText(std::string_view RTF文本) {
    return iext2::translate_rich(RTF文本, false);
}
} // namespace

EDK_DEFINE_NAMED_CMD(iext2, 32, iext2_fnRTFToText, fnRTFToText,
                     (edk::command_desc{"RTF到纯文本", "RTFToText",
                                        "取出并返回指定RTF丰富格式文本数据中的纯文本内容", 1}),
                     edk::arg("RTF文本", "本参数提供欲转换的RTF文本数据"))
