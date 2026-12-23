#include "../library.hpp"

// 命令 42「置键盘独占」

#ifndef __E_STATIC_LIB
namespace dx_meta_42 {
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
    .m_szName = "置键盘独占",
    .m_szEgName = "SetKeyboardExclusive",
    .m_szExplain = "设置键盘是否为独占模式。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 42, edirectx_fnCDXInputSetKeyboardExclusive, dx::entry<42>, dx_meta_42::command)
