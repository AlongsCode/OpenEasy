#include "../library.hpp"

// 命令 3「暂停本任务」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "暂停本任务",
    .m_szEgName = "PauseTask",
    .m_szExplain = "暂停一个正在下载的任务，可以用“继续本任务”方法使本任务继续运行。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 3, btdownload_fnBTPauseTask,
    bt::command<3>, command)
