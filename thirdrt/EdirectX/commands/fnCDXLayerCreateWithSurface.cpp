#include "../library.hpp"

// 命令 3「页面创建」

#ifndef __E_STATIC_LIB
namespace dx_meta_3 {
const abi::arg_info arguments[] = {
    {
        .m_szName = "页面",
        .m_szExplain = "本参数的表示要创建的页面。",
        .m_dtType = abi::local_type(10),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "页面创建",
    .m_szEgName = "CreateWithSurface",
    .m_szExplain = "通过一个已知的页面来创建本页面。",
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

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 3, edirectx_fnCDXLayerCreateWithSurface, dx::entry<3>, dx_meta_3::command)
