#include "../library.hpp"

// 命令 116「画水平线」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_116 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 起点横坐标,
        std::int32_t 终点横坐标,
        std::int32_t 起终点纵坐标,
        std::int32_t 颜色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_HLine, dx::entry<116>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 116, edirectx_fn_CDXSurface_HLine, dx_meta_116::signature,
    (edk::command_desc{"画水平线", "HLine",
        "在指定位置画一条指定颜色的水平线", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("起点横坐标"),
    edk::arg("终点横坐标"),
    edk::arg("起终点纵坐标"),
    edk::arg("颜色值", "欲画线的颜色值"))
