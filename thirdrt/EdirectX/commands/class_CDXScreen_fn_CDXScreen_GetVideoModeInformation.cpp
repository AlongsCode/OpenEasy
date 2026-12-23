#include "../library.hpp"

// 命令 86「取视频模式信息」
// 所属类 support_types::CDXScreen

#ifndef __E_STATIC_LIB
namespace dx_meta_86 {
    bool signature(
        edk::self<support_types::CDXScreen> self,
        std::int32_t 索引,
        edk::byref<std::int32_t> 宽度,
        edk::byref<std::int32_t> 高度,
        edk::byref<std::int32_t> 色深);
}
#endif

EDK_DETAIL_CMD_ENTRY(edirectx_fn_CDXScreen_GetVideoModeInformation, dx::entry<86>)
EDK_DETAIL_NAMED_CMD_METADATA(EdirectX, 86, edirectx_fn_CDXScreen_GetVideoModeInformation, dx_meta_86::signature,
    (edk::command_desc{"取视频模式信息", "GetVideoModeInformation",
        "取当前显卡支持的视频模式信息", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
    edk::arg("索引", "欲从视频信息数组中取出信息的索引，该索引以1开始"),
    edk::arg("宽度", "视频模式信息的宽度值，作为返回值"),
    edk::arg("高度", "视频模式信息的高度值，作为返回值"),
    edk::arg("色深", "视频模式信息的色深值，作为返回值"))
