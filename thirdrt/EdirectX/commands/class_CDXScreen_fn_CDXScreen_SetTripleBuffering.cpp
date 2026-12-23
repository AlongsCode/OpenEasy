#include "../library.hpp"

// 命令 90「设置支持多缓冲」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_90 {
    void signature(edk::self<support_types::CDXScreen> self, bool 标志);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_SetTripleBuffering, dx::entry<90>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 90, edirectx_fn_CDXScreen_SetTripleBuffering, dx_meta_90::signature,
    (edk::command_desc{"设置支持多缓冲", "SetTripleBuffering",
        "设置是否支持多个后台缓冲页面", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("标志", "是否支持多个缓冲页面"))
