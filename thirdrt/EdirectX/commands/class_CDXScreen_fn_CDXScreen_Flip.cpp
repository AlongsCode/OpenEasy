#include "../library.hpp"

// 命令 69「交换页面」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_69 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        bool 异步标志,
        bool 是否拉伸,
        bool 显示祯率);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_Flip, dx::entry<69>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 69, edirectx_fn_CDXScreen_Flip, dx_meta_69::signature,
    (edk::command_desc{"交换页面", "Flip",
        "将后台缓冲区中的内容显示在屏幕上。成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("异步标志", "当该值为真，则等待到系统默认的时间再交换页面，为假则立刻交换页面"),
    edk::arg("是否拉伸", "当处于窗口显示模式的时候，如果该值为真，则将拉伸后台缓冲页面为窗口的大小"),
    edk::arg("显示祯率", "是否在左上角显示每秒的显示的祯数"))
