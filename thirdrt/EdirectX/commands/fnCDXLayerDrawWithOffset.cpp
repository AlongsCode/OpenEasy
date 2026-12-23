#include "../library.hpp"

// 命令 10「偏移绘制」

#ifndef __E_STATIC_LIB
namespace dx_meta_10 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "目标页面",
        .m_szExplain = "要绘制的目标页面。",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "横向偏移",
        .m_szExplain = "本参数的表示的横向偏移（X轴），单位为像素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵向偏移",
        .m_szExplain = "本参数的表示的纵向偏移（Y轴），单位为像素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "偏移绘制",
    .m_szEgName = "DrawWithOffset",
    .m_szExplain = "将已创建页面根据滚动位置及指定位置绘制到指定的页面上。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 10, edirectx_fnCDXLayerDrawWithOffset, dx::entry<10>, dx_meta_10::command)
