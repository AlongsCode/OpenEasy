#include "../library.hpp"

// 命令 159「恢复页面」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_159 {
    bool signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_Restore, dx::entry<159>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 159, edirectx_fn_CDXSurface_Restore, dx_meta_159::signature,
    (edk::command_desc{"恢复页面", "Restore",
        "当页面和位图丢失的时候，该方法可以恢复丢失的页面和位图", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
