#include "../library.hpp"

// 命令 54「是否游戏毯」

#ifndef __E_STATIC_LIB
namespace dx_meta_54 {
constexpr abi::cmd_info command{
    .m_szName = "是否游戏毯",
    .m_szEgName = "IsGamePad",
    .m_szExplain = "系统是否有游戏毯。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 54, edirectx_fnCDXInputIsGamePad, dx::entry<54>, dx_meta_54::command)
