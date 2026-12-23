#include "../library.hpp"

// 命令 56「取控制器类型」

#ifndef __E_STATIC_LIB
namespace dx_meta_56 {
constexpr abi::cmd_info command{
    .m_szName = "取控制器类型",
    .m_szEgName = "GetJoystickType",
    .m_szExplain = "获取控制器的类型。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 56, edirectx_fnCDXInputGetJoystickType, dx::entry<56>, dx_meta_56::command)
