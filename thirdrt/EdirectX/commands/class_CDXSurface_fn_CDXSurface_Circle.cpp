#include "../library.hpp"

// 命令 121「画圆」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_121 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 圆心横坐标,
        std::int32_t 圆心纵坐标,
        std::int32_t 半径长,
        std::int32_t 颜色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_Circle, dx::entry<121>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 121, edirectx_fn_CDXSurface_Circle, dx_meta_121::signature,
    (edk::command_desc{"画圆", "Circle",
        "在指定位置画一个圆", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("圆心横坐标"),
    edk::arg("圆心纵坐标"),
    edk::arg("半径长"),
    edk::arg("颜色值", "欲画圆的边框线颜色值"))
