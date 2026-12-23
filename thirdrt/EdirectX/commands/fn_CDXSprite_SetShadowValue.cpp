#include "../library.hpp"

// 命令 268「置阴影值」

#ifndef __E_STATIC_LIB
namespace dx_meta_268 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "阴影值",
        .m_szExplain = "必须为0-256之间的数字。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置阴影值",
    .m_szEgName = "SetShadowValue",
    .m_szExplain = "设置阴影值。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 268, edirectx_fn_CDXSprite_SetShadowValue, dx::entry<268>, dx_meta_268::command)
