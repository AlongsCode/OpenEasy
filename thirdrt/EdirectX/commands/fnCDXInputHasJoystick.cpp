#include "../library.hpp"

// 命令 52「是否有控制器」

#ifndef __E_STATIC_LIB
namespace dx_meta_52 {
constexpr abi::cmd_info command{
    .m_szName = "是否有控制器",
    .m_szEgName = "HasJoystick",
    .m_szExplain = "系统中是否有控制器。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 52, edirectx_fnCDXInputHasJoystick, dx::entry<52>, dx_meta_52::command)
