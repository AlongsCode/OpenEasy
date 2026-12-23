#include "../units/image_list.hpp"
#include <shellapi.h>

// 命令 31「取图片组图片」

namespace {
edk::bytes fnGetPicOfImageList(edk::bytes_view 图片组数据, std::int32_t 欲获取图片位置,
                               std::optional<std::int32_t> 透明填充色) {
    return iext2::Images(图片组数据).bitmap(欲获取图片位置, 透明填充色.value_or(0xffffff));
}
} // namespace

EDK_DEFINE_NAMED_CMD(
    iext2, 31, iext2_fnGetPicOfImageList, fnGetPicOfImageList,
    (edk::command_desc{"取图片组图片", "GetPicOfImageList",
                       "返回图片组数据中所包含的指定图片，成功返回所获取图片的数据，失败返回空字节集", 2}),
    edk::arg("图片组数据", "本参数提供希望获得其中图片的图片组数据"),
    edk::arg("欲获取图片位置", "本参数提供希望被获取图片在图片组中所处的索引位置，位置值从 0 开始"),
    edk::arg("透明填充色", "本参数指定用作填充图片透明背景部分的颜色。如果被省略，默认值为常量值“#白色”"))
