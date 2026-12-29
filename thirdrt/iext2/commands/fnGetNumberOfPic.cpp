#include "../units/image_list.hpp"
#include <shellapi.h>

// 命令 29「取图片组图片数」

namespace {
std::int32_t fnGetNumberOfPic(edk::bytes_view 图片组数据) {
    return iext2::Images::fast_count(图片组数据);
}
} // namespace

EDK_DEFINE_NAMED_CMD(iext2, 29, iext2_fnGetNumberOfPic, fnGetNumberOfPic,
                     (edk::command_desc{"取图片组图片数", "GetNumberOfPic", "返回指定图片组数据中所包含图片的数目",
                                        2}),
                     edk::arg("图片组数据", "本参数提供希望获得其中图片数目的图片组数据"))
