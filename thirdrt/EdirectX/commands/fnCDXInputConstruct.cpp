#include "../library.hpp"

// 命令 12「input构造函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_12 {
constexpr abi::cmd_info command{
    .m_szName = "input构造函数",
    .m_szEgName = "con",
    .m_szExplain = nullptr,
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 12, edirectx_fnCDXInputConstruct, dx::entry<12>, dx_meta_12::command)
