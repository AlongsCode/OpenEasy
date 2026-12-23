#include "../library.hpp"

// 命令 75「转换调色板」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_75 {
    bool signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GreyScale, dx::entry<75>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 75, edirectx_fn_CDXScreen_GreyScale, dx_meta_75::signature,
    (edk::command_desc{"转换调色板", "GreyScale",
        "转换当前的调色板为单色的调色板", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
