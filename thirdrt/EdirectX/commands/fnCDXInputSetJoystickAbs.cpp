#include "../library.hpp"

// 命令 37「置控制器模式」

#ifndef __E_STATIC_LIB
namespace dx_meta_37 {
constexpr abi::cmd_info command{
    .m_szName = "置控制器模式",
    .m_szEgName = "SetJoystickAbs",
    .m_szExplain = "置控制器模式为绝对轴模式。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 37, edirectx_fnCDXInputSetJoystickAbs, dx::entry<37>, dx_meta_37::command)
