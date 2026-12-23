#include "../library.hpp"

// 命令 36「置鼠标模式」

#ifndef __E_STATIC_LIB
namespace dx_meta_36 {
constexpr abi::cmd_info command{
    .m_szName = "置鼠标模式",
    .m_szEgName = "SetMouseAbs",
    .m_szExplain = "置鼠标轴模式为绝对轴模式。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 36, edirectx_fnCDXInputSetMouseAbs, dx::entry<36>, dx_meta_36::command)
