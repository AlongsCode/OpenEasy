#include "../library.hpp"

// 命令 278「置上一个精灵」

#ifndef __E_STATIC_LIB
namespace dx_meta_278 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "精灵对象",
        .m_szExplain = "",
        .m_dtType = abi::local_type(9),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置上一个精灵",
    .m_szEgName = "SetPrev",
    .m_szExplain = "将指定的精灵对象置为当前精灵的上一个对象。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 278, edirectx_fn_CDXSprite_SetPrev, dx::entry<278>, dx_meta_278::command)
