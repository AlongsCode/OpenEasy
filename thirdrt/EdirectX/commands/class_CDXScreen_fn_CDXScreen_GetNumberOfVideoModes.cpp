#include "../library.hpp"

// 命令 85「取视频模式数」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_85 {
    std::int32_t signature(edk::self<support_types::CDXScreen> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetNumberOfVideoModes, dx::entry<85>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 85, edirectx_fn_CDXScreen_GetNumberOfVideoModes, dx_meta_85::signature,
    (edk::command_desc{"取视频模式数", "GetNumberOfVideoModes",
        "取当前显卡支持的视频模式数量", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
