#include "../library.hpp"

// 命令 104「重新装入页面」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_104 {
    bool signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_ReloadAllSurfaces, dx::entry<104>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 104, edirectx_fn_CDXScreen_ReloadAllSurfaces, dx_meta_104::signature,
    (edk::command_desc{"重新装入页面", "ReloadAllSurfaces",
        "重新装入所有页面", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
