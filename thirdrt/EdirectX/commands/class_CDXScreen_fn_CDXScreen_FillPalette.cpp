#include "../library.hpp"

// 命令 74「填充调色板」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_74 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 红色值,
        std::int32_t 绿色值,
        std::int32_t 兰色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_FillPalette, dx::entry<74>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 74, edirectx_fn_CDXScreen_FillPalette, dx_meta_74::signature,
    (edk::command_desc{"填充调色板", "FillPalette",
        "填充所有的调色板为单一的颜色", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("红色值", "欲设置的颜色值中红色的数量，取值在0到255之间"),
    edk::arg("绿色值", "欲设置的颜色值中绿色的数量，取值在0到255之间"),
    edk::arg("兰色值", "欲设置的颜色值中兰色的数量，取值在0到255之间"))
