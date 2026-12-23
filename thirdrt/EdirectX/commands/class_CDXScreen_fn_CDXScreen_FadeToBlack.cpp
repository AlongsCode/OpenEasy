#include "../library.hpp"

// 命令 98「淡入到黑色」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_98 {
    bool signature(edk::self<support_types::CDXScreen> self, std::int32_t 等待时间);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_FadeToBlack, dx::entry<98>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 98, edirectx_fn_CDXScreen_FadeToBlack, dx_meta_98::signature,
    (edk::command_desc{"淡入到黑色", "FadeToBlack",
        "淡入屏幕页面到黑色", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("等待时间", "整个淡入过程经历的时间"))
