#include "../library.hpp"

// 命令 84「取当前调色板句柄」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_84 {
    std::int32_t signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetPalette2, dx::entry<84>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 84, edirectx_fn_CDXScreen_GetPalette2, dx_meta_84::signature,
    (edk::command_desc{"取当前调色板句柄", "GetCurrentPalette",
        "取当前的调色板句柄", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
