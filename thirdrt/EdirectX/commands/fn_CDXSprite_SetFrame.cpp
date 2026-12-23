#include "../library.hpp"

// 命令 254「置当前祯」

#ifndef __E_STATIC_LIB
namespace dx_meta_254 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "当前祯",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置当前祯",
    .m_szEgName = "SetFrame",
    .m_szExplain = "置精灵的当前祯。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 254, edirectx_fn_CDXSprite_SetFrame, dx::entry<254>, dx_meta_254::command)
