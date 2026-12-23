#include "../library.hpp"

// 命令 8「移动」

#ifndef __E_STATIC_LIB
namespace dx_meta_8 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "横向偏移",
        .m_szExplain = "本参数的表示移动的横向偏移（X轴），单位为像素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "纵向偏移",
        .m_szExplain = "本参数的表示移动的纵向偏移（Y轴），单位为像素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "移动",
    .m_szEgName = "MoveTo",
    .m_szExplain = "移动已创建页面到指定的位置。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 8, edirectx_fnCDXLayerMoveTo, dx::entry<8>, dx_meta_8::command)
