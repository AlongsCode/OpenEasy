#include "../library.hpp"

// 命令 130「剪裁矩形」

#ifndef __E_STATIC_LIB
namespace dx_meta_130 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "矩形区域",
        .m_szExplain = "被剪裁的矩形区域",
        .m_dtType = abi::local_type(12),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "剪裁矩形",
    .m_szEgName = "ClipRect",
    .m_szExplain = "根据页面的剪裁区域剪裁一个矩形",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 130, edirectx_fn_CDXSurface_ClipRect, dx::entry<130>, dx_meta_130::command)
