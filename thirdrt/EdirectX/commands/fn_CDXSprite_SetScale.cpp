#include "../library.hpp"

// 命令 265「置精灵比例」

#ifndef __E_STATIC_LIB
namespace dx_meta_265 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "精灵比例",
        .m_szExplain = "",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置精灵比例",
    .m_szEgName = "SetScale",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 265, edirectx_fn_CDXSprite_SetScale, dx::entry<265>, dx_meta_265::command)
