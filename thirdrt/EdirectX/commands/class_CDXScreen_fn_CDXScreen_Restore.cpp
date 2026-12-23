#include "../library.hpp"

// 命令 68「恢复页面」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_68 {
    bool signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_Restore, dx::entry<68>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 68, edirectx_fn_CDXScreen_Restore, dx_meta_68::signature,
    (edk::command_desc{"恢复页面", "Restore",
        "恢复已经丢失的页面。成功返回真，失败返回假", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
