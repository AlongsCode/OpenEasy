#include "../library.hpp"

// 命令 267「置阴影偏移量」

#ifndef __E_STATIC_LIB
namespace dx_meta_267 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "X轴阴影偏移量",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "Y轴阴影偏移量",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置阴影偏移量",
    .m_szEgName = "SetShadowOffset",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 267, edirectx_fn_CDXSprite_SetShadowOffset, dx::entry<267>, dx_meta_267::command)
