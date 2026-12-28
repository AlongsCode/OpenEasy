#include "../units/image_list.hpp"
#include <shellapi.h>

// 命令 26「提取加入图片」

namespace {
std::int32_t fnExtractAddPic(edk::byref<edk::bytes> 图片组数据变量, std::string_view 图标所在文件,
                             std::optional<std::int32_t> 图标索引, std::optional<bool> 提取小图标) {
    iext2::Images images(图片组数据变量.get());
    auto path = edk::os::to_wide(图标所在文件);
    HICON icon{};
    bool small_icon = 提取小图标.value_or(false);
    if (!images.get() ||
        !ExtractIconExW(path.c_str(), 图标索引.value_or(0), small_icon ? nullptr : &icon,
                        small_icon ? &icon : nullptr, 1) ||
        !icon)
        return -1;
    int index = ImageList_AddIcon(images.get(), icon);
    DestroyIcon(icon);
    if (index >= 0)
        图片组数据变量.set(images.save_and_cache());
    return index;
}
} // namespace

EDK_DEFINE_NAMED_CMD(
    iext2, 26, iext2_fnExtractAddPic, fnExtractAddPic,
    (edk::command_desc{"提取加入图片", "ExtractAddPic",
                       "从指定文件中提取其中的某一图标，并将其加入到图片组中。成功返回所加入图标在被加入图片组中的"
                       "位置索引，该索引值从 0 开始。如果失败，返回 -1 ",
                       2}),
    edk::arg("图片组数据变量", "本参数提供即将被处理的图片组数据，处理后的图片组数据也被存放回此变量中"),
    edk::arg("图标所在文件", "本参数提供图标资源所在的文件名(譬如EXE、DLL或ICO等文件)"),
    edk::arg("图标索引",
             "本参数提供被提取图标在指定文件内所有图标中的索引位置，从 0 开始。如果本参数被省略，默认值为 0 "),
    edk::arg("提取小图标",
             "如果本参数为真，将从图标所在文件中提取小图标（通常为16*16大小）；如果为假，则提供大图标（通常为32*"
             "32大小）。如果本参数为真但没有相应小图标，自动提取相同索引处的大图标。如果本参数被省略，默认为假。"))
