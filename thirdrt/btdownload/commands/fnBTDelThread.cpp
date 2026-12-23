#include "../library.hpp"

// 命令 7「减少连接」

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "减少连接",
    .m_szEgName = "DelConnect",
    .m_szExplain = "减少一个连接。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(btdownload, 7, btdownload_fnBTDelThread,
    bt::command<7>, command)
