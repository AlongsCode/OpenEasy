#include "../library.hpp"

// 命令 91「是否支持多缓冲」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_91 {
    bool signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetTripleBuffering, dx::entry<91>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 91, edirectx_fn_CDXScreen_GetTripleBuffering, dx_meta_91::signature,
    (edk::command_desc{"是否支持多缓冲", "GetTripleBuffering",
        "取得是否支持多个后台缓冲页面", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
