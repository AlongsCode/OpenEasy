#include "../library.hpp"

// 命令 147「半遮蔽透空块复制」

#ifndef __E_STATIC_LIB
namespace dx_meta_147 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "目的页面",
        .m_szExplain = "",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "横坐标",
        .m_szExplain = "目的页面上的复制起点横坐标",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵坐标",
        .m_szExplain = "目的页面上的复制起点横坐标",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "矩形区域",
        .m_szExplain = "源页面上的复制区域。默认为源页面的整个大小",
        .m_dtType = abi::local_type(12),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "半遮蔽透空块复制",
    .m_szEgName = "DrawTransShadowFast",
    .m_szExplain = "从当前页面复制一块像素区域到目的页面。源页面上的像素颜色覆盖到目的页面上，并产生半遮蔽阴影效果。源页面上像素的颜色值如果和关键色相同，则不会被复制到目的页面，目的页面上出现透空效果",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 147, edirectx_fn_CDXSurface_DrawTransShadowFast, dx::entry<147>, dx_meta_147::command)
