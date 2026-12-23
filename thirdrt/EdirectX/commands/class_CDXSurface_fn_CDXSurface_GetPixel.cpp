#include "../library.hpp"

// 命令 114「取像素颜色」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_114 {
    std::int32_t signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 横坐标,
        std::int32_t 纵坐标);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetPixel, dx::entry<114>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 114, edirectx_fn_CDXSurface_GetPixel, dx_meta_114::signature,
    (edk::command_desc{"取像素颜色", "GetPixel",
        "取指定像素的颜色值", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("横坐标", "像素的横坐标"),
    edk::arg("纵坐标", "像素的纵坐标"))
