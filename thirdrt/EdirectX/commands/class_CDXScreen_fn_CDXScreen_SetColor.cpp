#include "../library.hpp"

// 命令 70「置调色板颜色」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_70 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 颜色值,
        std::int32_t 红色值,
        std::int32_t 绿色值,
        std::int32_t 兰色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_SetColor, dx::entry<70>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 70, edirectx_fn_CDXScreen_SetColor, dx_meta_70::signature,
    (edk::command_desc{"置调色板颜色", "SetColor",
        "设置当前的调色板的颜色值", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("颜色值", "欲设置调色板上的颜色值"),
    edk::arg("红色值", "欲设置的颜色值中红色的数量，取值在0到255之间"),
    edk::arg("绿色值", "欲设置的颜色值中绿色的数量，取值在0到255之间"),
    edk::arg("兰色值", "欲设置的颜色值中兰色的数量，取值在0到255之间"))
