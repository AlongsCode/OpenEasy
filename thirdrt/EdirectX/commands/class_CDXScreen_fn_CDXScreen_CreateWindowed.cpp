#include "../library.hpp"

// 命令 64「创建窗口模式」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_64 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 窗口句柄,
        std::int32_t 缓冲区宽度,
        std::int32_t 缓冲区高度);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_CreateWindowed, dx::entry<64>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 64, edirectx_fn_CDXScreen_CreateWindowed, dx_meta_64::signature,
    (edk::command_desc{"创建窗口模式", "CreateWindowed",
        "初始化屏幕为窗口模式。成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("窗口句柄", "创建全屏模式的主窗口句柄"),
    edk::arg("缓冲区宽度", "窗口模式下后台缓冲区的宽度，单位为像素"),
    edk::arg("缓冲区高度", "窗口模式下后台缓冲区的高度，单位为像素"))
