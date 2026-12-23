#include "../library.hpp"

// 命令 78「平滑变换」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_78 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 红色值,
        std::int32_t 绿色值,
        std::int32_t 兰色值,
        std::int32_t 等待时间);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_FadeTo, dx::entry<78>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 78, edirectx_fn_CDXScreen_FadeTo, dx_meta_78::signature,
    (edk::command_desc{"平滑变换", "FadeTo",
        "平滑的转变当前的调色板为特定的颜色", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("红色值", "欲转换调色板到的颜色中的红色成份值"),
    edk::arg("绿色值", "欲转换调色板到的颜色中的绿色成份值"),
    edk::arg("兰色值", "欲转换调色板到的颜色中的兰色成份值"),
    edk::arg("等待时间", "调色板淡出过程中的等待时间，取值范围是：0不等待，10大约1秒， 25大约2秒，25大约4秒，100大约8秒"))
