#include "../library.hpp"

// 命令 50「取鼠标灵敏值」

#ifndef __E_STATIC_LIB
namespace dx_meta_50 {
constexpr abi::cmd_info command{
    .m_szName = "取鼠标灵敏值",
    .m_szEgName = "GetMouseSensitivity",
    .m_szExplain = "获取鼠标灵敏值。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_float,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 50, edirectx_fnCDXInputGetMouseSensitivity, dx::entry<50>, dx_meta_50::command)
