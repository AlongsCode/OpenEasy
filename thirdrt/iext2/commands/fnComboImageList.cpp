#include "../units/image_list.hpp"
#include <shellapi.h>

// 命令 25「合并图片组」

namespace {
edk::bytes fnComboImageList(edk::bytes_view 图片组数据1, edk::bytes_view 图片组数据2) {
    iext2::Images first(图片组数据1), second(图片组数据2);
    if (!first.get() || !second.get())
        return {};
    for (int i = 0; i < second.count(); ++i) {
        HICON icon = ImageList_GetIcon(second.get(), i, ILD_TRANSPARENT);
        if (!icon)
            return {};
        int index = ImageList_AddIcon(first.get(), icon);
        DestroyIcon(icon);
        if (index < 0)
            return {};
    }
    return first.save();
}
} // namespace

EDK_DEFINE_NAMED_CMD(
    iext2, 25, iext2_fnComboImageList, fnComboImageList,
    (edk::command_desc{
        "合并图片组", "ComboImageList",
        "将两份图片组数据合并到一起形成新的图片组数据，成功返回合并后的图片组数据，失败返回空字节集", 2}),
    edk::arg("图片组数据1", "本参数提供即将被合并的图片组数据"),
    edk::arg("图片组数据2", "本参数提供即将被合并的图片组数据"))
