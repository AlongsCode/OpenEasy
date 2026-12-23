#include "../library.hpp"

// 命令 126「写文字」
// 所属类 support_types::CDXSurface

#ifndef __E_STATIC_LIB
namespace dx_meta_126 {
    bool signature(
        edk::self<support_types::CDXSurface> self,
        std::int32_t 起点横坐标,
        std::int32_t 起点纵坐标,
        std::int32_t 颜色值,
        std::string_view 输出文本);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXSurface_TextXY, dx::entry<126>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 126, edirectx_fn_CDXSurface_TextXY, dx_meta_126::signature,
    (edk::command_desc{"写文字", "TextXY",
        "在指定位置画文字", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("起点横坐标"),
    edk::arg("起点纵坐标"),
    edk::arg("颜色值", "文本的颜色值"),
    edk::arg("输出文本"))
