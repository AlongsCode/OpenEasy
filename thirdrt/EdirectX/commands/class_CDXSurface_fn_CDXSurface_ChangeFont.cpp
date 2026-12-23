#include "../library.hpp"

// 命令 160「选择字体」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_160 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::string_view 字体名称,
        std::int32_t 字体宽度,
        std::int32_t 字体高度,
        std::optional<std::int32_t> 字体属性);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_ChangeFont, dx::entry<160>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 160, edirectx_fn_CDXSurface_ChangeFont, dx_meta_160::signature,
    (edk::command_desc{"选择字体", "ChangeFont",
        "选择输出文字的字体", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("字体名称"),
    edk::arg("字体宽度", "单位为像素"),
    edk::arg("字体高度", "单位为像素"),
    edk::arg("字体属性", "取值范围在0到1000。默认为普通字体。例如：400是普通字体，1000是粗体"))
