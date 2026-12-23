#include "../library.hpp"

// 命令 95「释放所有页面」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_95 {
    void signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_ReleaseAllSurfaces, dx::entry<95>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 95, edirectx_fn_CDXScreen_ReleaseAllSurfaces, dx_meta_95::signature,
    (edk::command_desc{"释放所有页面", "ReleaseAllSurfaces",
        "释放所有的页面", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
