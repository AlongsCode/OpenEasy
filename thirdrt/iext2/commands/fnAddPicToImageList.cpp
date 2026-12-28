#include "../units/image_list.hpp"
#include <shellapi.h>

// 命令 24「加入图片」

namespace {
std::int32_t fnAddPicToImageList(edk::byref<edk::bytes> 图片组数据变量, edk::bytes_view 欲加入图片,
                                 std::optional<std::int32_t> 图片透明色) {
    iext2::Images images(图片组数据变量.get());
    int index = images.add(欲加入图片, 图片透明色.value_or(-16777216));
    if (index >= 0)
        图片组数据变量.set(images.save_and_cache());
    return index;
}
} // namespace

EDK_DEFINE_NAMED_CMD(
    iext2, 24, iext2_fnAddPicToImageList, fnAddPicToImageList,
    (edk::command_desc{
        "加入图片", "AddPicToImageList",
        "将图片加入到指定图片组数据中，成功返回所加入图片在被加入图片组中的位置索引，该索引值从 0 "
        "开始。如果失败，返回 -1 "
        "。注意如果欲加入图片的尺寸与图片组的单一图片尺寸参数不一致，该图片会被自动分解或缩放后加入",
        2}),
    edk::arg("图片组数据变量", "本参数提供即将被处理的图片组数据，处理后的图片组数据也被存放回此变量中"),
    edk::arg("欲加入图片", "本参数提供即将被加入的图片数据，可以是JPG、BMP、GIF、ICO、CUR等各种格式"),
    edk::arg("图片透明色",
             "本参数指定图片的背景透明色，如果为常量值“#"
             "默认色”，则系统自动取该图片最左上角一点的颜色值为透明色。如果本参数被省略，默认值为常量值“#默认色”"))
