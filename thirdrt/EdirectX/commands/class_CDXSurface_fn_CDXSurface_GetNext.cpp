#include "../library.hpp"

// 命令 182「取下个页面」

#ifndef __E_STATIC_LIB
namespace dx_meta_182 {
constexpr abi::cmd_info command{
    .m_szName = "取下个页面",
    .m_szEgName = "GetNext",
    .m_szExplain = "取下一个页面",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::local_type(10),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EdirectX, 182, edirectx_fn_CDXSurface_GetNext, dx::entry<182>, dx_meta_182::command)
