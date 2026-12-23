#include "../library.hpp"

// 命令 20「置鼠标灵敏度」

#ifndef __E_STATIC_LIB
namespace dx_meta_20 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "灵敏度",
        .m_szExplain = "鼠标的灵敏度。",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置鼠标灵敏度",
    .m_szEgName = "SetMouseSensitivity",
    .m_szExplain = "设置鼠标灵敏度。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 20, edirectx_fnCDXInputSetMouseSensitivity, dx::entry<20>, dx_meta_20::command)
