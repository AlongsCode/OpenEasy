#include "../library.hpp"

// 命令 283「绘画」

#ifndef __E_STATIC_LIB
namespace dx_meta_283 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "页面对象",
        .m_szExplain = "目标页面对象。",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "ScrnWorldX",
        .m_szExplain = "X location of the upper-left corner of the view within your world.",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "ScrnWorldY",
        .m_szExplain = "Y location of the upper-left corner of the view within your world.",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "BltType",
        .m_szExplain = "what kind of drawing operation you want see header for values",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "绘画",
    .m_szEgName = "Draw",
    .m_szExplain = "Staging area for all blit types.",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 283, edirectx_fn_CDXSprite_Draw, dx::entry<283>, dx_meta_283::command)
