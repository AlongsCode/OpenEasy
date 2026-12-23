#include "../library.hpp"

// 命令 276「置下一个精灵」

#ifndef __E_STATIC_LIB
namespace dx_meta_276 {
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
    .m_szName = "置下一个精灵",
    .m_szEgName = "SetNext",
    .m_szExplain = "将指定的精灵对象置为当前精灵的下一个对象。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 276, edirectx_fn_CDXSprite_SetNext, dx::entry<276>, dx_meta_276::command)
