#include "../library.hpp"

// 命令 176「取系统类型」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_176 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetSIMDType, dx::entry<176>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 176, edirectx_fn_CDXSurface_GetSIMDType, dx_meta_176::signature,
    (edk::command_desc{"取系统类型", "GetSIMDType",
        "是否支持多媒体增强指令集", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
