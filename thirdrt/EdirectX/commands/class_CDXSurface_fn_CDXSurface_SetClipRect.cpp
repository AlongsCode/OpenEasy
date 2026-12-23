#include "../library.hpp"

// 命令 173「置剪裁矩形」

#ifndef __E_STATIC_LIB
namespace dx_meta_173 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "剪裁矩形",
        .m_szExplain = "",
        .m_dtType = abi::local_type(12),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置剪裁矩形",
    .m_szEgName = "SetClipRect",
    .m_szExplain = "设置当前页面的剪裁矩形",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 173, edirectx_fn_CDXSurface_SetClipRect, dx::entry<173>, dx_meta_173::command)
