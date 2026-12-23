#include "../library.hpp"

// 命令 16「task拷贝构造函数」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "task拷贝构造函数",
    .m_szEgName = "StopTask",
    .m_szExplain = "停止一个运行中的任务。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ObjectCopy | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 16, btdownload_fnTaskInfoCopyConstruct,
    bt::command<16>, command)
