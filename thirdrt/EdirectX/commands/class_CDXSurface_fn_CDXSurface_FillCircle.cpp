#include "../library.hpp"

// 命令 122「填充圆」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_122 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 圆心横坐标,
        std::int32_t 圆心纵坐标,
        std::int32_t 半径长,
        std::int32_t 颜色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_FillCircle, dx::entry<122>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 122, edirectx_fn_CDXSurface_FillCircle, dx_meta_122::signature,
    (edk::command_desc{"填充圆", "FillCircle",
        "在指定位置填充一个指定颜色的圆", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("圆心横坐标"),
    edk::arg("圆心纵坐标"),
    edk::arg("半径长"),
    edk::arg("颜色值", "欲画圆的填充颜色值"))
