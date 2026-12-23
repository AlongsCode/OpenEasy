#include "../library.hpp"

// 命令 106「取祯率」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_106 {
    std::int32_t signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetFPS, dx::entry<106>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 106, edirectx_fn_CDXScreen_GetFPS, dx_meta_106::signature,
    (edk::command_desc{"取祯率", "GetFPS",
        "取每秒显示的祯数", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
