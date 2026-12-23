#include "../library.hpp"

// 命令 125「反转颜色」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_125 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 起点横坐标,
        std::int32_t 起点纵坐标,
        std::int32_t 终点横坐标,
        std::int32_t 终点纵坐标);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_InvertColors, dx::entry<125>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 125, edirectx_fn_CDXSurface_InvertColors, dx_meta_125::signature,
    (edk::command_desc{"反转颜色", "InvertColors",
        "反转制定位置线段的颜色。注：页面的色深不能大于8", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("起点横坐标"),
    edk::arg("起点纵坐标"),
    edk::arg("终点横坐标"),
    edk::arg("终点纵坐标"))
