#include "../library.hpp"

// 命令 41「置鼠标独占」

#ifndef __E_STATIC_LIB
namespace dx_meta_41 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否独占",
        .m_szExplain = "是否独占",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置鼠标独占",
    .m_szEgName = "SetMouseExclusive",
    .m_szExplain = "设置鼠标是否为独占模式。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 41, edirectx_fnCDXInputSetMouseExclusive, dx::entry<41>, dx_meta_41::command)
