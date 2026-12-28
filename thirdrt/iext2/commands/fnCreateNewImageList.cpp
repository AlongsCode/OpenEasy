#include "../units/image_list.hpp"
#include <shellapi.h>

// 命令 30「建空图片组」

namespace {
edk::bytes fnCreateNewImageList(std::int32_t 单一图片宽度, std::int32_t 单一图片高度) {
    return iext2::Images(单一图片宽度, 单一图片高度).save_and_cache();
}
} // namespace

EDK_DEFINE_NAMED_CMD(iext2, 30, iext2_fnCreateNewImageList, fnCreateNewImageList,
                     (edk::command_desc{
                         "建空图片组", "CreateNewImageList",
                         "根据指定参数创建一份空白的图片组数据，成功返回所创建图片组的数据，失败返回空字节集", 2}),
                     edk::arg("单一图片宽度", "本参数指定图片组中单一图片的宽度，单位为像素"),
                     edk::arg("单一图片高度", "本参数指定图片组中单一图片的高度，单位为像素"))
