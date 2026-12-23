#include "../library.hpp"

// 命令 123「画圆角矩形」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_123 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 左上点横坐标,
        std::int32_t 左上点纵坐标,
        std::int32_t 右下点横坐标,
        std::int32_t 右下点纵坐标,
        std::int32_t 圆角半径长,
        std::int32_t 颜色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_RoundedRect, dx::entry<123>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 123, edirectx_fn_CDXSurface_RoundedRect, dx_meta_123::signature,
    (edk::command_desc{"画圆角矩形", "RoundedRect",
        "在指定位置画一个圆角矩形", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("左上点横坐标"),
    edk::arg("左上点纵坐标"),
    edk::arg("右下点横坐标"),
    edk::arg("右下点纵坐标"),
    edk::arg("圆角半径长"),
    edk::arg("颜色值", "欲画圆角矩形的边框颜色值"))
