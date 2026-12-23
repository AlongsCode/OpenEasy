#include "../library.hpp"

// 命令 100「是否全屏」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_100 {
    bool signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_IsFullScreen, dx::entry<100>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 100, edirectx_fn_CDXScreen_IsFullScreen, dx_meta_100::signature,
    (edk::command_desc{"是否全屏", "IsFullScreen",
        "当前是否为全屏模式", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
