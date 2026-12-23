#include "../library.hpp"

// 命令 251「置精灵速度」

#ifndef __E_STATIC_LIB
namespace dx_meta_251 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "X速度",
        .m_szExplain = "精灵在X轴上的移动速度。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "Y速度",
        .m_szExplain = "精灵在Y轴上的移动速度。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置精灵速度",
    .m_szEgName = "SetVel",
    .m_szExplain = "设置精灵的移动速度。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 251, edirectx_fn_CDXSprite_SetVel, dx::entry<251>, dx_meta_251::command)
