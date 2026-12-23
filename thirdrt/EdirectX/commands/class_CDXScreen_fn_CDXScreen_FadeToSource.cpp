#include "../library.hpp"

// 命令 99「淡入到缓冲图片」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_99 {
    bool signature(edk::self<support_types::CDXScreen> self, std::int32_t 等待时间);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_FadeToSource, dx::entry<99>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 99, edirectx_fn_CDXScreen_FadeToSource, dx_meta_99::signature,
    (edk::command_desc{"淡入到缓冲图片", "FadeToSource",
        "淡入当前屏幕页面到缓冲页面的图片", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("等待时间", "整个淡入过程经历的时间"))
