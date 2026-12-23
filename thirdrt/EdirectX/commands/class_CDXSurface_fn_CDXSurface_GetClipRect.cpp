#include "../library.hpp"

// 命令 172「取剪裁矩形」

#ifndef __E_STATIC_LIB
namespace dx_meta_172 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "剪裁矩形",
        .m_szExplain = "作为返回值",
        .m_dtType = abi::local_type(12),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取剪裁矩形",
    .m_szEgName = "GetClipRect",
    .m_szExplain = "取当前页面的剪裁矩形",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 172, edirectx_fn_CDXSurface_GetClipRect, dx::entry<172>, dx_meta_172::command)
