#include "../library.hpp"

// 命令 13「input析构函数」

#ifndef __E_STATIC_LIB
namespace dx_meta_13 {
constexpr abi::cmd_info command{
    .m_szName = "input析构函数",
    .m_szEgName = "~des",
    .m_szExplain = nullptr,
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 13, edirectx_fnCDXInputDestruct, dx::entry<13>, dx_meta_13::command)
