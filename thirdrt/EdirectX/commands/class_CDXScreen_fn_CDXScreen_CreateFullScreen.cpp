#include "../library.hpp"

// 命令 63「创建全屏模式」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_63 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 窗口句柄,
        std::int32_t 屏幕宽度,
        std::int32_t 屏幕高度,
        std::int32_t 像素位数,
        bool 标志);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_CreateFullScreen, dx::entry<63>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 63, edirectx_fn_CDXScreen_CreateFullScreen, dx_meta_63::signature,
    (edk::command_desc{"创建全屏模式", "CreateFullScreen",
        "初始化屏幕为全屏模式。成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("窗口句柄", "创建全屏模式的主窗口句柄"),
    edk::arg("屏幕宽度", "全屏模式下的屏幕宽度，单位为像素"),
    edk::arg("屏幕高度", "全屏模式下的屏幕高度，单位为像素"),
    edk::arg("像素位数", "单个像素的数据长度，例如8，16，24，32等"),
    edk::arg("标志", "是否允许老的VGA显示模式的分辨率"))
