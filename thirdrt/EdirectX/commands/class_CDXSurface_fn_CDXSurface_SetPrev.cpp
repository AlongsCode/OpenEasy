#include "../library.hpp"

// 命令 181「置上个页面」

#ifndef __E_STATIC_LIB
namespace dx_meta_181 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "页面",
        .m_szExplain = "",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置上个页面",
    .m_szEgName = "SetPrev",
    .m_szExplain = "设置参数页面为上一个页面",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 181, edirectx_fn_CDXSurface_SetPrev, dx::entry<181>, dx_meta_181::command)
