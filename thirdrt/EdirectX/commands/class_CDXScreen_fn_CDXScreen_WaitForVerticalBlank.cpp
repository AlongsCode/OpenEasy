#include "../library.hpp"

// 命令 88「等待空白调整」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_88 {
    bool signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_WaitForVerticalBlank, dx::entry<88>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 88, edirectx_fn_CDXScreen_WaitForVerticalBlank, dx_meta_88::signature,
    (edk::command_desc{"等待空白调整", "WaitForVerticalBlank",
        "等待垂直的空白调整", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
