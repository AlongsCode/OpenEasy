#include "../library.hpp"

// 命令 40「控制器停止振动」

#ifndef __E_STATIC_LIB
namespace dx_meta_40 {
constexpr abi::cmd_info command{
    .m_szName = "控制器停止振动",
    .m_szEgName = "EndFeedback",
    .m_szExplain = "控制器停止振动。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 40, edirectx_fnCDXInputStartFeedback, dx::entry<40>, dx_meta_40::command)
