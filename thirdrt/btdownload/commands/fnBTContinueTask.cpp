#include "../library.hpp"

// 命令 4「继续本任务」

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "任务内容",
        .m_szExplain = "如果提供本参数，则更新当前任务内容。如果被省略，保持当前任务内容不变。",
        .m_dtType = abi::sdt_bin,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "继续本任务",
    .m_szEgName = "ContinueTask",
    .m_szExplain = "继续下载一个暂停的任务。如果发现下载的文件丢失或数据有误，可在“重新检查完整性”后指定新的任务内容。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 4, btdownload_fnBTContinueTask,
    bt::command<4>, command)
