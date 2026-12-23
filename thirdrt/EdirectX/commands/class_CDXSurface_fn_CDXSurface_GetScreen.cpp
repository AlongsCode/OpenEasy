#include "../library.hpp"

// 命令 175「取屏幕」

#ifndef __E_STATIC_LIB
namespace dx_meta_175 {
constexpr abi::cmd_info command{
    .m_szName = "取屏幕",
    .m_szEgName = "GetScreen",
    .m_szExplain = "取页面所在的屏幕值",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(6),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 175, edirectx_fn_CDXSurface_GetScreen, dx::entry<175>, dx_meta_175::command)
