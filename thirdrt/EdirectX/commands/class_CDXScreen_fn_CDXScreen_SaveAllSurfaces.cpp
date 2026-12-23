#include "../library.hpp"

// 命令 103「保存页面」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_103 {
    bool signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_SaveAllSurfaces, dx::entry<103>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 103, edirectx_fn_CDXScreen_SaveAllSurfaces, dx_meta_103::signature,
    (edk::command_desc{"保存页面", "SaveAllSurfaces",
        "保存当前的所有页面", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
