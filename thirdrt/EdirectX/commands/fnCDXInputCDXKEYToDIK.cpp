#include "../library.hpp"

// 命令 58「转换键」

#ifndef __E_STATIC_LIB
namespace dx_meta_58 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键值",
        .m_szExplain = "要转换的键值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "转换键",
    .m_szEgName = "CDXKEYToDIK",
    .m_szExplain = "转换一个键值为DirectX中对应的键值。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 58, edirectx_fnCDXInputCDXKEYToDIK, dx::entry<58>, dx_meta_58::command)
