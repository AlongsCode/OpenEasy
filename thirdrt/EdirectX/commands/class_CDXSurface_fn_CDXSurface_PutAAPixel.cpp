#include "../library.hpp"

// 命令 113「置像素透明色」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_113 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 横坐标,
        std::int32_t 纵坐标,
        std::int32_t 颜色值,
        std::int32_t 透明值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_PutAAPixel, dx::entry<113>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 113, edirectx_fn_CDXSurface_PutAAPixel, dx_meta_113::signature,
    (edk::command_desc{"置像素透明色", "PutAAPixel",
        "设置指定像素的透明颜色", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("横坐标", "像素的横坐标"),
    edk::arg("纵坐标", "像素的纵坐标"),
    edk::arg("颜色值", "像素的颜色值"),
    edk::arg("透明值", "像素的透明值"))
