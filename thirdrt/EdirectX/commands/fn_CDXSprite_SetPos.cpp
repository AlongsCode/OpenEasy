#include "../library.hpp"

// 命令 248「置精灵位置」

#ifndef __E_STATIC_LIB
namespace dx_meta_248 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "X坐标",
        .m_szExplain = "精灵的X坐标。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "Y坐标",
        .m_szExplain = "精灵的Y坐标。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置精灵位置",
    .m_szEgName = "SetPos",
    .m_szExplain = "设置精灵的当前位置。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 248, edirectx_fn_CDXSprite_SetPos, dx::entry<248>, dx_meta_248::command)
