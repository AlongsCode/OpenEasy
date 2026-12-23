#include "../library.hpp"

// 命令 15「刷新」

#ifndef __E_STATIC_LIB
namespace dx_meta_15 {
constexpr abi::cmd_info command{
    .m_szName = "刷新",
    .m_szEgName = "Update",
    .m_szExplain = "刷新所有输入设备的状态，在检查输入设备的状态前调用此函数。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 15, edirectx_fnCDXInputUpdate, dx::entry<15>, dx_meta_15::command)
