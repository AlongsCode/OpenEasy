#include "../library.hpp"

// 命令 55「取控制器键数」

#ifndef __E_STATIC_LIB
namespace dx_meta_55 {
constexpr abi::cmd_info command{
    .m_szName = "取控制器键数",
    .m_szEgName = "GetNumberOfJoystickButtons",
    .m_szExplain = "获取控制器中按键的个数。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 55, edirectx_fnCDXInputGetNumberOfJoystickButtons, dx::entry<55>, dx_meta_55::command)
