#include "../library.hpp"

// 命令 155「缩放旋转透空块复制」

#ifndef __E_STATIC_LIB
namespace dx_meta_155 {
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
        .m_szExplain = "源页面上的复制区域",
        .m_dtType = abi::local_type(12),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "转角",
        .m_szExplain = "源页面的转角",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "缩放比例",
        .m_szExplain = "源页面的缩放比例",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "缩放旋转透空块复制",
    .m_szEgName = "DrawTransRotoZoom",
    .m_szExplain = "将源页面按一定的角度旋转，一定的比例放缩后复制到目的页面，源页面上像素的颜色值如果和关键色相同，则不会被复制到目的页面，目的页面上出现透空效果",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 155, edirectx_fn_CDXSurface_DrawTransRotoZoom, dx::entry<155>, dx_meta_155::command)
