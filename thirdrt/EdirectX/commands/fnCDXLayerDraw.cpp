#include "../library.hpp"

// 命令 9「绘制页面」

#ifndef __E_STATIC_LIB
namespace dx_meta_9 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "目标页面",
        .m_szExplain = "要绘制的目标页面。",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "绘制页面",
    .m_szEgName = "Draw",
    .m_szExplain = "将已创建页面根据滚动位置绘制到指定的页面上。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 9, edirectx_fnCDXLayerDraw, dx::entry<9>, dx_meta_9::command)
