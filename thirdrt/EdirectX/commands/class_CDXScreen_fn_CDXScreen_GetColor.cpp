#include "../library.hpp"

// 命令 71「取调色板颜色」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_71 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 颜色值,
        edk::byref<std::int32_t> 红色值,
        edk::byref<std::int32_t> 绿色值,
        edk::byref<std::int32_t> 兰色值);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetColor, dx::entry<71>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 71, edirectx_fn_CDXScreen_GetColor, dx_meta_71::signature,
    (edk::command_desc{"取调色板颜色", "GetColor",
        "取当前的调色板的颜色值", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("颜色值", "欲取调色板中的颜色值"),
    edk::arg("红色值", "取出的颜色值中红色的数量"),
    edk::arg("绿色值", "取出的颜色值中绿色的数量"),
    edk::arg("兰色值", "取出的颜色值中兰色的数量"))
