#include "../library.hpp"

// 命令 257「置延迟」

#ifndef __E_STATIC_LIB
namespace dx_meta_257 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "延迟",
        .m_szExplain = "Used for game timing, the time till the next frame.",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置延迟",
    .m_szEgName = "SetDelay",
    .m_szExplain = "设置两个祯之间的延时。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 257, edirectx_fn_CDXSprite_SetDelay, dx::entry<257>, dx_meta_257::command)
