#include "../library.hpp"

// 命令 170「取斜度」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_170 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetPitch, dx::entry<170>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 170, edirectx_fn_CDXSurface_GetPitch, dx_meta_170::signature,
    (edk::command_desc{"取斜度", "GetPitch",
        "取页面斜度", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
