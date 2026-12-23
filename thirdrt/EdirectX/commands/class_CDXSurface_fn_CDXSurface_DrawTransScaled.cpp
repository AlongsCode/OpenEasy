#include "../library.hpp"

// 命令 149「缩放透空块复制」

#ifndef __E_STATIC_LIB
namespace dx_meta_149 {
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
    {
        .m_szName = "比例因子",
        .m_szExplain = "块复制过程中的放大或缩小比例值。默认值为1",
        .m_dtType = abi::sdt_float,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "缩放透空块复制",
    .m_szEgName = "DrawTransScaled",
    .m_szExplain = "从当前页面复制一块经过一定比例的放大或缩小的像素区域到目的页面。比例因子小于1则为缩小源页面上像素的颜色值如果和关键色相同，则不会被复制到目的页面，目的页面上出现透空效果",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 149, edirectx_fn_CDXSurface_DrawTransScaled, dx::entry<149>, dx_meta_149::command)
