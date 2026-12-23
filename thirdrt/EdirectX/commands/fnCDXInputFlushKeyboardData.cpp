#include "../library.hpp"

// 命令 17「清空键盘数据」

#ifndef __E_STATIC_LIB
namespace dx_meta_17 {
constexpr abi::cmd_info command{
    .m_szName = "清空键盘数据",
    .m_szEgName = "FlushKeyboardData",
    .m_szExplain = "清空所有的键盘数据。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 17, edirectx_fnCDXInputFlushKeyboardData, dx::entry<17>, dx_meta_17::command)
