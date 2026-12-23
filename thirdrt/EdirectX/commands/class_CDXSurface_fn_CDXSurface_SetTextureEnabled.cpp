#include "../library.hpp"

// 命令 166「置材质状态」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_166 {
    void signature(edk::self<support_types::CDXSurface> self, bool 状态);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_SetTextureEnabled, dx::entry<166>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 166, edirectx_fn_CDXSurface_SetTextureEnabled, dx_meta_166::signature,
    (edk::command_desc{"置材质状态", "SetTextureEnabled",
        "设置当前页面是否可以做为材质", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("状态"))
