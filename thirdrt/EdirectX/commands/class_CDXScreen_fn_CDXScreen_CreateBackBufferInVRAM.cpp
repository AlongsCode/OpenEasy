#include "../library.hpp"

// 命令 89「设置建缓冲位置」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_89 {
    void signature(edk::self<support_types::CDXScreen> self, bool 标志);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_CreateBackBufferInVRAM, dx::entry<89>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 89, edirectx_fn_CDXScreen_CreateBackBufferInVRAM, dx_meta_89::signature,
    (edk::command_desc{"设置建缓冲位置", "CreateBackBufferInVRAM",
        "是否在视频存储器中创建后台缓冲页面，还是在系统的随机存储器中创建后台缓冲页面", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("标志", "该值为真代表在视频存储器中创建后台缓冲页面，为假代表在系统的随机存储器中创建后台缓冲页面"))
