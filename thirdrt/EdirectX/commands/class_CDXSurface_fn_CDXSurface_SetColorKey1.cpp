#include "../library.hpp"

// 命令 156「置关键色」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_156 {
    bool signature(edk::self<support_types::CDXSurface> self, std::int32_t 关键色);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_SetColorKey1, dx::entry<156>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 156, edirectx_fn_CDXSurface_SetColorKey1, dx_meta_156::signature,
    (edk::command_desc{"置关键色", "SetColorKey1",
        "设置关键颜色，关键颜色在页面透空复制的时候会完全透明", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("关键色"))
