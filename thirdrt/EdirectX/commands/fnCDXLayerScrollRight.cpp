#include "../library.hpp"

// 命令 7「向右滚动」

#ifndef __E_STATIC_LIB
namespace dx_meta_7 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "偏移",
        .m_szExplain = "本参数的表示滚动的偏移，单位为像素。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "向右滚动",
    .m_szEgName = "ScrollRight",
    .m_szExplain = "对已创建页面向右滚动。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 7, edirectx_fnCDXLayerScrollRight, dx::entry<7>, dx_meta_7::command)
