#include "../library.hpp"

// 命令 51「取控制器灵敏值」

#ifndef __E_STATIC_LIB
namespace dx_meta_51 {
constexpr abi::cmd_info command{
    .m_szName = "取控制器灵敏值",
    .m_szEgName = "GetJoystickSensitivity",
    .m_szExplain = "。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_float,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 51, edirectx_fnCDXInputGetJoystickSensitivity, dx::entry<51>, dx_meta_51::command)
