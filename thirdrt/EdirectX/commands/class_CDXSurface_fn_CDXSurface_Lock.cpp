#include "../library.hpp"

// 命令 162「锁定」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_162 {
    bool signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_Lock, dx::entry<162>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 162, edirectx_fn_CDXSurface_Lock, dx_meta_162::signature,
    (edk::command_desc{"锁定", "Lock",
        "锁定页面", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
