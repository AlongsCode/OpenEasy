#include "../library.hpp"

// 命令 165「释放设备环境」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_165 {
    bool signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_ReleaseDC, dx::entry<165>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 165, edirectx_fn_CDXSurface_ReleaseDC, dx_meta_165::signature,
    (edk::command_desc{"释放设备环境", "ReleaseDC",
        "释放设备环境句柄", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
