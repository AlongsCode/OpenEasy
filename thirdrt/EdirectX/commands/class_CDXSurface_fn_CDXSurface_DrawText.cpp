#include "../library.hpp"

// 命令 127「写区域文字」

#ifndef __E_STATIC_LIB
namespace dx_meta_127 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "输出文本",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "颜色值",
        .m_szExplain = "文本的颜色值",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "区域",
        .m_szExplain = "输出文本的矩形区域",
        .m_dtType = abi::local_type(12),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "写区域文字",
    .m_szEgName = "DrawText",
    .m_szExplain = "在指定的矩形区域内画文字",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 127, edirectx_fn_CDXSurface_DrawText, dx::entry<127>, dx_meta_127::command)
