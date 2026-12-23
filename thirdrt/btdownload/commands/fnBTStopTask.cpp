#include "../library.hpp"

// 命令 5「停止本任务」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "停止本任务",
    .m_szEgName = "StopTask",
    .m_szExplain = "停止一个运行中的任务。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 5, btdownload_fnBTStopTask,
    bt::command<5>, command)
