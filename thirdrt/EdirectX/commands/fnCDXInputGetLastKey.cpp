#include "../library.hpp"

// 命令 44「取最后按键」

#ifndef __E_STATIC_LIB
namespace dx_meta_44 {
constexpr abi::cmd_info command{
    .m_szName = "取最后按键",
    .m_szEgName = "GetLastKey",
    .m_szExplain = "获取最后一次的按键值。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 44, edirectx_fnCDXInputGetLastKey, dx::entry<44>, dx_meta_44::command)
