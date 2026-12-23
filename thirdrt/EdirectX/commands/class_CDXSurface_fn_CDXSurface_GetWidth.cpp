#include "../library.hpp"

// 命令 168「取宽度」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_168 {
    std::int32_t signature(edk::self<support_types::CDXSurface> self);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_GetWidth, dx::entry<168>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 168, edirectx_fn_CDXSurface_GetWidth, dx_meta_168::signature,
    (edk::command_desc{"取宽度", "GetWidth",
        "取页面宽度", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
