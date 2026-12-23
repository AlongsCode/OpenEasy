#include "../library.hpp"

// 命令 117「画矩形」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_117 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 左上点横坐标,
        std::int32_t 左上点纵坐标,
        std::int32_t 右下点横坐标,
        std::int32_t 右下点纵坐标,
        std::int32_t 颜色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_Rect, dx::entry<117>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 117, edirectx_fn_CDXSurface_Rect, dx_meta_117::signature,
    (edk::command_desc{"画矩形", "Rect",
        "在指定位置画一个指定颜色的矩形", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("左上点横坐标"),
    edk::arg("左上点纵坐标"),
    edk::arg("右下点横坐标"),
    edk::arg("右下点纵坐标"),
    edk::arg("颜色值", "欲画矩形的边框颜色值"))
