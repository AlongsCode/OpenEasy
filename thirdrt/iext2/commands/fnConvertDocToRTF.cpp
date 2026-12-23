#include "../units/rich.hpp"

// 命令 23「转换文档」

namespace {
std::string fnConvertDocToRTF(edk::byref<std::string> 转换结果存放变量) {
    std::string content;
    bool rtf{};
    auto path = iext2::choose_document(GetActiveWindow(), content, rtf);
    if (!path.empty())
        转换结果存放变量.set(rtf ? content : iext2::translate_rich(content, true));
    return path;
}
} // namespace

EDK_DEFINE_NAMED_CMD(
    iext2, 23, iext2_fnConvertDocToRTF, fnConvertDocToRTF,
    (edk::command_desc{
        "转换文档", "ConvertDoc",
        "显示对话框打开指定文档并将其转换到RTF格式(RTF是国际标准丰富文本格式)"
        "，成功返回被转换文档的文件名且将转换结果存放到指定变量，失败或被用户中止返回空文本。本命令可以自动调用当"
        "前Windows系统中已登记的所有文档转换器以读入各种其它类型文档，譬如Word文档、Excel表格等等",
        1}),
    edk::arg("转换结果存放变量", "本参数提供用作存放转换后的RTF结果文本的变量"))
