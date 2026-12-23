#include "../library.hpp"

// 命令 77「淡出」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_77 {
    bool signature(edk::self<support_types::CDXScreen> self, std::int32_t 等待时间);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_FadeOut, dx::entry<77>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 77, edirectx_fn_CDXScreen_FadeOut, dx_meta_77::signature,
    (edk::command_desc{"淡出", "FadeOut",
        "平滑的转变当前的调色板为黑色，这个方法仅仅适合8位颜色模式", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("等待时间", "调色板淡出过程中的等待时间，取值范围是：0不等待，10大约1秒， 25大约2秒，25大约4秒，100大约8秒"))
