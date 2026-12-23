#include "../library.hpp"

// 命令 12「info析构函数」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "info析构函数",
    .m_szEgName = "StopTask",
    .m_szExplain = "停止一个运行中的任务。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectFree | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 12, btdownload_fnInfoDestroy,
    bt::command<12>, command)
