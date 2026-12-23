#include "../library.hpp"

// 命令 167「取材质状态」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_167 {
    bool signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetTextureEnabled, dx::entry<167>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 167, edirectx_fn_CDXSurface_GetTextureEnabled, dx_meta_167::signature,
    (edk::command_desc{"取材质状态", "GetTextureEnabled",
        "取当前页面是否可以做为材质", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
