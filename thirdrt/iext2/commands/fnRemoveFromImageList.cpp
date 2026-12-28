#include "../units/image_list.hpp"
#include <shellapi.h>

// 命令 28「删除图片组图片」

namespace {
bool fnRemoveFromImageList(edk::byref<edk::bytes> 图片组数据变量, std::int32_t 欲删除图片位置,
                           std::optional<std::int32_t> 欲删除图片数目) {
    iext2::Images images(图片组数据变量.get());
    if (欲删除图片位置 < 0 || 欲删除图片位置 >= images.count())
        return false;
    int count = std::min(欲删除图片数目.value_or(1), images.count() - 欲删除图片位置);
    for (int i = 0; i < count; ++i)
        if (!ImageList_Remove(images.get(), 欲删除图片位置))
            return false;
    图片组数据变量.set(images.save_and_cache());
    return true;
}
} // namespace

EDK_DEFINE_NAMED_CMD(iext2, 28, iext2_fnRemoveFromImageList, fnRemoveFromImageList,
                     (edk::command_desc{"删除图片组图片", "RemoveFromImageList",
                                        "删除图片组数据中指定位置处的图片，成功返回真，失败返回假", 2}),
                     edk::arg("图片组数据变量",
                              "本参数提供即将被处理的图片组数据，处理后的图片组数据也被存放回此变量中"),
                     edk::arg("欲删除图片位置", "本参数提供即将被删除图片所处的索引位置，位置值从 0 开始"),
                     edk::arg("欲删除图片数目", "如果本参数被省略，默认值为 1 "))
