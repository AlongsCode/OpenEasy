#include "../library.hpp"

// 命令 263「置精灵旋转角度」

#ifndef __E_STATIC_LIB
namespace dx_meta_263 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "精灵旋转角度",
        .m_szExplain = "",
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置精灵旋转角度",
    .m_szEgName = "SetAngle",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 263, edirectx_fn_CDXSprite_SetAngle, dx::entry<263>, dx_meta_263::command)
