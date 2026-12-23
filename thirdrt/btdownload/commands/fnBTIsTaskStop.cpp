#include "../library.hpp"

// 命令 24「是否停止」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "是否停止",
    .m_szEgName = "IsStopTask",
    .m_szExplain = "返回当前任务是否收到停止消息，主要用在回调函数中，如果任务已收到停止消息，就要马上从回调函数中返回。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 24, btdownload_fnBTIsTaskStop,
    bt::command<24>, command)
