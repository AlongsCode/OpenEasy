#include "../library.hpp"

// 命令 164「取设备环境」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_164 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetDC, dx::entry<164>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 164, edirectx_fn_CDXSurface_GetDC, dx_meta_164::signature,
    (edk::command_desc{"取设备环境", "GetDC",
        "取当前的设备环境句柄", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
