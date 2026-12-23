#include "../library.hpp"

// 命令 57「取最后键虚拟值」

#ifndef __E_STATIC_LIB
namespace dx_meta_57 {
constexpr abi::cmd_info command{
    .m_szName = "取最后键虚拟值",
    .m_szEgName = "GetLastKeyChar",
    .m_szExplain = "获取最后键值并把它转化为虚拟键值。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 57, edirectx_fnCDXInputGetLastKeyChar, dx::entry<57>, dx_meta_57::command)
