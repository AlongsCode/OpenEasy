#include "../library.hpp"

// 命令 163「解锁」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_163 {
    bool signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_UnLock, dx::entry<163>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 163, edirectx_fn_CDXSurface_UnLock, dx_meta_163::signature,
    (edk::command_desc{"解锁", "UnLock",
        "解除已经锁定的页面", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
